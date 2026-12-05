// Serial baseline timer (revision). Times the serial oracles in serial/ —
// the same code the correctness tests compare against — so the paper can show
// whether the distributed models beat a single core. No MPI.
//
//   ./build/serial_bench --algorithm pagerank --graph data/email-Enron.mtx \
//       --warmup 1 --trials 6 --out results/revision.csv
//
// Rows use the same CSV columns as benchmark.cpp with model=serial, ranks=1,
// transport=none, comm_s=0, so scripts can read both files the same way.
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <string>
#include <vector>

#include "serial_bfs.hpp"
#include "serial_graph.hpp"
#include "serial_pagerank.hpp"
#include "serial_sssp.hpp"

using namespace gah;

namespace {
std::string opt(int argc, char** argv, const std::string& k,
                const std::string& def) {
    for (int i = 1; i + 1 < argc; ++i)
        if (argv[i] == k) return argv[i + 1];
    return def;
}
}  // namespace

int main(int argc, char** argv) {
    const std::string algo = opt(argc, argv, "--algorithm", "bfs");
    const std::string graph = opt(argc, argv, "--graph", "data/test_small.mtx");
    const std::string out = opt(argc, argv, "--out", "results/revision.csv");
    const long long source = std::stoll(opt(argc, argv, "--source", "0"));
    const int iters = std::stoi(opt(argc, argv, "--iters", "50"));
    const double damping = std::stod(opt(argc, argv, "--damping", "0.85"));
    const int warmup = std::stoi(opt(argc, argv, "--warmup", "1"));
    const int trials = std::stoi(opt(argc, argv, "--trials", "5"));

    const SerialGraph g = load_serial_mtx(graph);
    volatile double sink = 0;
    auto run = [&]() {
        if (algo == "bfs") {
            auto d = serial_bfs(g, source);
            if (!d.empty()) sink += static_cast<double>(d[0]);
        } else if (algo == "pagerank") {
            auto r = serial_pagerank(g, damping, iters);
            if (!r.empty()) sink += r[0];
        } else if (algo == "sssp") {
            auto d = serial_sssp(g, source);
            if (!d.empty()) sink += static_cast<double>(d[0]);
        } else {
            std::fprintf(stderr, "unknown --algorithm %s\n", algo.c_str());
            std::exit(1);
        }
    };

    for (int i = 0; i < warmup; ++i) run();

    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::path(out).parent_path(), ec);
    const bool fresh = !std::filesystem::exists(out);
    std::FILE* csv = std::fopen(out.c_str(), "a");
    if (csv && fresh)
        std::fprintf(csv,
                     "timestamp,algorithm,model,graph,vertices,edges,ranks,"
                     "mpi,transport,single_node,trial,total_s,comm_s,"
                     "compute_s,comm_pct\n");
    for (int t = 0; t < trials; ++t) {
        const auto t0 = std::chrono::steady_clock::now();
        run();
        const double s = std::chrono::duration<double>(
                             std::chrono::steady_clock::now() - t0).count();
        if (csv)
            std::fprintf(csv,
                         "%lld,%s,serial,%s,%lld,%lld,1,\"none\",none,1,%d,"
                         "%.6e,0,%.6e,0.0\n",
                         (long long)std::time(nullptr), algo.c_str(),
                         graph.c_str(), (long long)g.n, (long long)g.m, t, s, s);
        std::printf("trial %d: %.6e s\n", t, s);
    }
    if (csv) std::fclose(csv);
    return 0;
}
