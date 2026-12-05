// Unified benchmark driver: run ANY algorithm × ANY communication model from a
// config file, measuring communication and computation time separately, and
// append raw per-trial results to results/<...>.csv.
//
//   mpirun -np <N> ./build/benchmark --config harness/example_bench.conf
//   mpirun -np <N> ./build/benchmark --algorithm pagerank --model rma --trials 10
//
// CONFIG: key=value lines (see harness/example_bench.conf). Any key may be
// overridden on the command line with --key value (CLI wins over the file).
//
// CLAUDE.md RULE 2: on a single node MPI uses shared-memory transport, which
// collapses the differences between the four communication models — the very
// thing this study measures. So every run prints a prominent warning and tags
// the CSV: single-node numbers are NOT valid results, only a mechanism check.
#include <mpi.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <string>
#include <vector>

#include "benchmark.hpp"
#include "distributed_bfs.hpp"
#include "distributed_graph.hpp"
#include "distributed_pagerank.hpp"
#include "distributed_sssp.hpp"

using namespace gah;
using gah::bench::Config;

namespace {

std::string trim(const std::string& s) {
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return "";
    const auto e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

// Apply one key=value pair to the config. Unknown keys are reported by caller.
bool apply_kv(Config& c, const std::string& key, const std::string& val) {
    if (key == "algorithm") c.algorithm = val;
    else if (key == "model") c.model = val;
    else if (key == "graph") c.graph = val;
    else if (key == "out") c.out = val;
    else if (key == "source") c.source = std::stoll(val);
    else if (key == "iters") c.iters = std::stoi(val);
    else if (key == "damping") c.damping = std::stod(val);
    else if (key == "warmup") c.warmup = std::stoi(val);
    else if (key == "trials") c.trials = std::stoi(val);
    else return false;
    return true;
}

void load_config_file(Config& c, const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "r");
    if (!f) {
        std::fprintf(stderr, "benchmark: cannot open config '%s'\n",
                     path.c_str());
        return;
    }
    char line[1024];
    while (std::fgets(line, sizeof(line), f)) {
        std::string s = line;
        const auto hash = s.find('#');  // strip full-line + inline comments
        if (hash != std::string::npos) s = s.substr(0, hash);
        s = trim(s);
        if (s.empty()) continue;
        const auto eq = s.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = trim(s.substr(0, eq));
        const std::string val = trim(s.substr(eq + 1));
        if (!apply_kv(c, key, val))
            std::fprintf(stderr, "benchmark: unknown config key '%s'\n",
                         key.c_str());
    }
    std::fclose(f);
}

Config parse_args(int argc, char** argv) {
    Config c;
    // First pass: --config (so CLI --key overrides take precedence after).
    for (int i = 1; i + 1 < argc; ++i)
        if (std::string(argv[i]) == "--config") load_config_file(c, argv[i + 1]);
    // Second pass: --key value overrides.
    for (int i = 1; i + 1 < argc; ++i) {
        std::string a = argv[i];
        if (a == "--config") { ++i; continue; }
        if (a.rfind("--", 0) == 0)
            if (apply_kv(c, a.substr(2), argv[i + 1])) ++i;
    }
    return c;
}

// Run one instance of the selected algorithm × model. Returns false if the
// algorithm/model name is unknown. Touches the result so it cannot be optimized
// away. (Correctness is verified separately by the ctest suite, not here.)
bool run_once(const Config& c, const DistributedGraph& g, volatile double* sink) {
    if (c.algorithm == "bfs") {
        BfsVariant f = c.model == "p2p"        ? &bfs_p2p
                       : c.model == "rma"      ? &bfs_rma
                       : c.model == "neighbor" ? &bfs_neighbor
                       : c.model == "am"       ? &bfs_am
                                               : nullptr;
        if (!f) return false;
        std::vector<VertexId> d = f(g, c.source);
        if (!d.empty()) *sink += static_cast<double>(d[0]);
        return true;
    }
    if (c.algorithm == "pagerank") {
        PageRankVariant f = c.model == "p2p"        ? &pagerank_p2p
                            : c.model == "rma"      ? &pagerank_rma
                            : c.model == "neighbor" ? &pagerank_neighbor
                            : c.model == "am"       ? &pagerank_am
                            : c.model == "rma_batched" ? &pagerank_rma_batched
                            : c.model == "p2p_peredge" ? &pagerank_p2p_peredge
                                                    : nullptr;
        if (!f) return false;
        std::vector<double> r = f(g, c.damping, c.iters);
        if (!r.empty()) *sink += r[0];
        return true;
    }
    if (c.algorithm == "sssp") {
        SsspVariant f = c.model == "p2p"        ? &sssp_p2p
                        : c.model == "rma"      ? &sssp_rma
                        : c.model == "neighbor" ? &sssp_neighbor
                        : c.model == "am"       ? &sssp_am
                                                : nullptr;
        if (!f) return false;
        std::vector<Weight> d = f(g, c.source);
        if (!d.empty()) *sink += static_cast<double>(d[0]);
        return true;
    }
    return false;
}

std::string mpi_banner() {
    char buf[MPI_MAX_LIBRARY_VERSION_STRING];
    int len = 0;
    MPI_Get_library_version(buf, &len);
    return std::string(buf, len > 0 ? static_cast<std::size_t>(len) : 0);
}

std::string mpi_library() {
    std::string s = mpi_banner();
    const auto nl = s.find('\n');  // keep just the first line (version)
    if (nl != std::string::npos) s = s.substr(0, nl);
    return trim(s);
}

// The MPI transport/device is THE recorded experimental variable for the
// intra-node study (ch3:sock TCP-loopback vs ch4:ucx shared-memory). Parse it
// from the library banner ("MPICH Device:    ch4:ucx"); fall back to "unknown".
std::string mpi_transport() {
    const std::string s = mpi_banner();
    const auto p = s.find("Device:");
    if (p == std::string::npos) return "unknown";
    return trim(s.substr(p + 7, s.find('\n', p) - (p + 7)));
}

}  // namespace

int main(int argc, char** argv) {
#ifdef USE_MPIP
    // mpiP reads the MPIP env var at MPI_Init; -f routes its call-site report
    // into results/ instead of the cwd. Do not overwrite a user-set MPIP.
    setenv("MPIP", "-f results", 0);
#endif
    MPI_Init(&argc, &argv);
    int rank = 0, nranks = 0;
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &nranks);

    const Config c = parse_args(argc, argv);

    // Detect single-node by hostname: if every rank reports the same processor
    // name, all ranks are on one physical machine and the timings are invalid
    // (RULE 2). Hostname is the robust signal — it does not depend on the MPI
    // device (MPICH ch3:sock, e.g., uses TCP even on one node, so a
    // shared-memory-domain test would miss it).
    char myname[MPI_MAX_PROCESSOR_NAME] = {0};
    int namelen = 0;
    MPI_Get_processor_name(myname, &namelen);
    std::vector<char> allnames(static_cast<std::size_t>(nranks) *
                               MPI_MAX_PROCESSOR_NAME);
    MPI_Allgather(myname, MPI_MAX_PROCESSOR_NAME, MPI_CHAR, allnames.data(),
                  MPI_MAX_PROCESSOR_NAME, MPI_CHAR, MPI_COMM_WORLD);
    bool single_node = true;
    for (int r = 1; r < nranks; ++r)
        if (std::string(&allnames[static_cast<std::size_t>(r) *
                                  MPI_MAX_PROCESSOR_NAME]) != std::string(myname))
            single_node = false;

    if (rank == 0) {
        std::printf("=== GraphAlgo_HPC benchmark ===\n");
        std::printf("algorithm=%s  model=%s  graph=%s\n", c.algorithm.c_str(),
                    c.model.c_str(), c.graph.c_str());
        std::printf("ranks=%d  warmup=%d  trials=%d\n", nranks, c.warmup,
                    c.trials);
        std::printf("MPI: %s  transport=%s\n", mpi_library().c_str(),
                    mpi_transport().c_str());
        if (single_node) {
            std::printf(
                "\n"
                "################################################################\n"
                "## WARNING: SINGLE-NODE RUN — TIMINGS ARE NOT VALID RESULTS.   ##\n"
                "## All %d ranks are on ONE physical host, so the RDMA          ##\n"
                "## interconnect under study is absent (loopback / shared mem)  ##\n"
                "## and the four communication models collapse together         ##\n"
                "## (CLAUDE.md RULE 2). Use ONLY as a mechanism/sanity check;   ##\n"
                "## log patterns in results/HYPOTHESES.md, never as results.    ##\n"
                "## Valid timing needs a real multi-node RDMA cluster.          ##\n"
                "################################################################\n\n",
                nranks);
        }
    }

    // Pause MPI profiling during graph load + warmup so an mpiP-profiled build
    // attributes call-site cost to the measured algorithm only. MPI_Pcontrol is
    // standard MPI; mpiP interprets it (0=off, 1=on) and stock MPICH ignores it,
    // so this is a safe no-op in the default (PMPI-shim) build.
    MPI_Pcontrol(0);

    DistributedGraph g = load_distributed_mtx(c.graph, MPI_COMM_WORLD);

    // Validate algorithm/model up front with a dry run (also serves as proof the
    // names resolve before we start timing).
    volatile double sink = 0.0;
    if (!run_once(c, g, &sink)) {
        if (rank == 0)
            std::printf("FAIL: unknown algorithm='%s' or model='%s'\n",
                        c.algorithm.c_str(), c.model.c_str());
        MPI_Finalize();
        return 1;
    }

    for (int w = 0; w < c.warmup; ++w) run_once(c, g, &sink);

    // Open the CSV (root only); write a header + metadata if the file is new.
    std::FILE* csv = nullptr;
    if (rank == 0) {
        std::error_code ec;
        std::filesystem::create_directories(
            std::filesystem::path(c.out).parent_path(), ec);
        const bool fresh = !std::filesystem::exists(c.out);
        csv = std::fopen(c.out.c_str(), "a");
        if (csv && fresh)
            std::fprintf(csv,
                         "# GraphAlgo_HPC raw benchmark trials. comm_s = wall "
                         "time in MPI calls (PMPI shim); compute_s = total_s - "
                         "comm_s. transport = MPI device (intra-node study "
                         "variable). single_node=1 => intra-node scope only, "
                         "does not generalize to a multi-node RDMA cluster.\n"
                         "timestamp,algorithm,model,graph,vertices,edges,ranks,"
                         "mpi,transport,single_node,trial,total_s,comm_s,"
                         "compute_s,comm_pct\n");
    }

    const std::string mpi = mpi_library();
    const std::string transport = mpi_transport();
    const long long vtx = static_cast<long long>(g.global_n);
    const long long edg = static_cast<long long>(g.global_m);
    std::vector<double> wall_trials;
    double sum_comm = 0.0, sum_compute = 0.0;

    MPI_Pcontrol(1);  // resume profiling for the timed region (mpiP build)
    for (int t = 0; t < c.trials; ++t) {
        MPI_Barrier(MPI_COMM_WORLD);
#ifndef USE_MPIP
        gah::bench::comm_timer_start();
#endif
        const double t0 = MPI_Wtime();
        run_once(c, g, &sink);
        const double total = MPI_Wtime() - t0;
#ifndef USE_MPIP
        gah::bench::comm_timer_stop();
        const double comm = gah::bench::comm_seconds;
#else
        // mpiP records communication per call site in its own report; the CSV
        // comm column is left 0 here so the two artifacts are not conflated.
        const double comm = 0.0;
#endif
        const double compute = std::max(0.0, total - comm);

        // Wall time of a trial is the slowest rank's total. Report THAT rank's
        // own comm/compute split (not independent max-over-ranks of each, which
        // could mix ranks and overcount): MAXLOC finds the slowest rank, then it
        // broadcasts its breakdown, so mcomm + mcompute == mtotal exactly.
        struct { double val; int rank; } locin{total, rank}, locout{};
        MPI_Allreduce(&locin, &locout, 1, MPI_DOUBLE_INT, MPI_MAXLOC,
                      MPI_COMM_WORLD);
        double mtotal = locout.val, mcomm = comm, mcompute = compute;
        MPI_Bcast(&mcomm, 1, MPI_DOUBLE, locout.rank, MPI_COMM_WORLD);
        MPI_Bcast(&mcompute, 1, MPI_DOUBLE, locout.rank, MPI_COMM_WORLD);

        if (rank == 0) {
            const double pct = mtotal > 0 ? 100.0 * mcomm / mtotal : 0.0;
            wall_trials.push_back(mtotal);
            sum_comm += mcomm;
            sum_compute += mcompute;
            if (csv)
                std::fprintf(csv,
                             "%lld,%s,%s,%s,%lld,%lld,%d,\"%s\",%s,%d,%d,"
                             "%.6e,%.6e,%.6e,%.1f\n",
                             (long long)std::time(nullptr), c.algorithm.c_str(),
                             c.model.c_str(), c.graph.c_str(), vtx, edg, nranks,
                             mpi.c_str(), transport.c_str(), single_node ? 1 : 0,
                             t, mtotal, mcomm, mcompute, pct);
        }
    }
    MPI_Pcontrol(0);  // stop profiling; mpiP report covers the timed region only

    if (rank == 0) {
        if (csv) std::fclose(csv);
        std::sort(wall_trials.begin(), wall_trials.end());
        const double mn = wall_trials.front();
        const double md = wall_trials[wall_trials.size() / 2];
        double mean = 0;
        for (double x : wall_trials) mean += x;
        mean /= wall_trials.size();
        std::printf("trials=%zu  wall(s): min=%.6e median=%.6e mean=%.6e\n",
                    wall_trials.size(), mn, md, mean);
#ifdef USE_MPIP
        std::printf("comm/compute split: see the mpiP call-site report "
                    "(results/benchmark.*.mpiP), written at MPI_Finalize.\n");
#else
        std::printf("mean split: comm=%.6e  compute=%.6e  (comm %.1f%% of total)\n",
                    sum_comm / c.trials, sum_compute / c.trials,
                    mean > 0 ? 100.0 * (sum_comm / c.trials) / mean : 0.0);
#endif
        std::printf("wrote raw trials -> %s\n", c.out.c_str());
        if (single_node)
            std::printf("REMINDER: single-node => mechanism check only, NOT a "
                        "valid result.\n");
    }

    MPI_Finalize();
    return 0;
}
