// Correctness test: distributed PageRank must match the serial reference within
// a small tolerance after a fixed number of iterations (CLAUDE.md NON-NEGOTIABLE
// RULE 1). PageRank is floating point, so unlike BFS this is a tolerance check,
// not exact equality. Correctness only — no timing. Exit code 0 = pass, 1 = fail.
#include <mpi.h>

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "distributed_graph.hpp"
#include "distributed_pagerank.hpp"
#include "serial_graph.hpp"
#include "serial_pagerank.hpp"

using namespace gah;

namespace {

std::string parse_opt(int argc, char** argv, const std::string& flag,
                      const std::string& fallback) {
    for (int i = 1; i + 1 < argc; ++i)
        if (std::string(argv[i]) == flag) return argv[i + 1];
    return fallback;
}

// Same harness-facing signature for every comm-model => selectable by name.
PageRankVariant select_variant(const std::string& name) {
    if (name == "p2p") return &pagerank_p2p;
    if (name == "rma") return &pagerank_rma;
    if (name == "neighbor") return &pagerank_neighbor;
    if (name == "am") return &pagerank_am;
    if (name == "rma_batched") return &pagerank_rma_batched;
    if (name == "p2p_peredge") return &pagerank_p2p_peredge;
    return nullptr;
}

}  // namespace

int main(int argc, char** argv) {
    MPI_Init(&argc, &argv);
    int rank = 0, size = 0;
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &size);

    const std::string path = parse_opt(argc, argv, "--graph",
                                       "data/test_directed.mtx");
    const std::string variant_name = parse_opt(argc, argv, "--variant", "p2p");
    const double damping = std::stod(parse_opt(argc, argv, "--damping", "0.85"));
    const int iters = std::stoi(parse_opt(argc, argv, "--iters", "50"));
    const double tol = 1e-9;  // fixed iterations => deterministic; tol is slack

    const PageRankVariant pagerank = select_variant(variant_name);
    if (pagerank == nullptr) {
        if (rank == 0)
            std::printf("FAIL: unknown --variant '%s'\n", variant_name.c_str());
        MPI_Finalize();
        return 1;
    }

    DistributedGraph g = load_distributed_mtx(path, MPI_COMM_WORLD);

    // Serial oracle on the root only.
    SerialGraph sg;
    if (rank == 0) sg = load_serial_mtx(path);

    // Layout to reassemble owned ranks into a global vector on the root (owned
    // range [vbegin, vend) is contiguous and rank-ordered).
    std::vector<int> counts(size), displs(size);
    int my_ln = static_cast<int>(g.local_n);
    int my_vb = static_cast<int>(g.vbegin);
    MPI_Gather(&my_ln, 1, MPI_INT, counts.data(), 1, MPI_INT, 0, MPI_COMM_WORLD);
    MPI_Gather(&my_vb, 1, MPI_INT, displs.data(), 1, MPI_INT, 0, MPI_COMM_WORLD);

    std::vector<double> lrank = pagerank(g, damping, iters);

    std::vector<double> grank;
    if (rank == 0) grank.resize(static_cast<std::size_t>(g.global_n));
    MPI_Gatherv(lrank.data(), my_ln, MPI_DOUBLE,
                rank == 0 ? grank.data() : nullptr, counts.data(),
                displs.data(), MPI_DOUBLE, 0, MPI_COMM_WORLD);

    int ok = 1;
    if (rank == 0) {
        const std::vector<double> ref = serial_pagerank(sg, damping, iters);
        double max_abs_err = 0.0;
        for (VertexId v = 0; v < g.global_n; ++v) {
            const double err = std::fabs(grank[v] - ref[v]);
            if (err > max_abs_err) max_abs_err = err;
            if (err > tol) {
                ok = 0;
                std::printf("    v=%lld  rank=%.12f  ref=%.12f  |err|=%.3e\n",
                            (long long)v, grank[v], ref[v], err);
            }
        }
        std::printf("[variant=%s] iters=%d damping=%.2f  max|err|=%.3e  %s\n",
                    variant_name.c_str(), iters, damping, max_abs_err,
                    ok ? "PASS: distributed PageRank matches serial reference"
                       : "FAIL: see mismatches above");
    }

    MPI_Bcast(&ok, 1, MPI_INT, 0, MPI_COMM_WORLD);
    MPI_Finalize();
    return ok ? 0 : 1;
}
