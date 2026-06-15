// Correctness test: distributed BFS (nonblocking p2p) must EXACTLY match the
// serial reference on the test graph (CLAUDE.md NON-NEGOTIABLE RULE 1).
// Correctness only — no timing. Exit code 0 = pass, 1 = fail.
#include <mpi.h>

#include <cstdio>
#include <string>
#include <vector>

#include "distributed_bfs.hpp"
#include "distributed_graph.hpp"
#include "serial_bfs.hpp"
#include "serial_graph.hpp"

using namespace gah;

namespace {

std::string parse_opt(int argc, char** argv, const std::string& flag,
                      const std::string& fallback) {
    for (int i = 1; i + 1 < argc; ++i)
        if (std::string(argv[i]) == flag) return argv[i + 1];
    return fallback;
}

// Same harness-facing signature for every comm-model => selectable by name.
BfsVariant select_variant(const std::string& name) {
    if (name == "p2p") return &bfs_p2p;
    if (name == "rma") return &bfs_rma;
    if (name == "neighbor") return &bfs_neighbor;
    if (name == "am") return &bfs_am;
    return nullptr;
}

}  // namespace

int main(int argc, char** argv) {
    MPI_Init(&argc, &argv);
    int rank = 0, size = 0;
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &size);

    const std::string path = parse_opt(argc, argv, "--graph",
                                       "data/test_small.mtx");
    const std::string variant_name = parse_opt(argc, argv, "--variant", "p2p");
    const BfsVariant bfs = select_variant(variant_name);
    if (bfs == nullptr) {
        if (rank == 0)
            std::printf("FAIL: unknown --variant '%s'\n", variant_name.c_str());
        MPI_Finalize();
        return 1;
    }

    DistributedGraph g = load_distributed_mtx(path, MPI_COMM_WORLD);

    // Serial oracle on the root only.
    SerialGraph sg;
    if (rank == 0) sg = load_serial_mtx(path);

    // Layout to reassemble owned distances into a global array on the root.
    // Owned range [vbegin, vend) is contiguous and rank-ordered, so local_n is
    // the gather count and vbegin is the displacement (in elements).
    std::vector<int> counts(size), displs(size);
    int my_ln = static_cast<int>(g.local_n);
    int my_vb = static_cast<int>(g.vbegin);
    MPI_Gather(&my_ln, 1, MPI_INT, counts.data(), 1, MPI_INT, 0,
               MPI_COMM_WORLD);
    MPI_Gather(&my_vb, 1, MPI_INT, displs.data(), 1, MPI_INT, 0,
               MPI_COMM_WORLD);

    // A few sources to exercise different frontiers / partition boundaries.
    const std::vector<VertexId> sources = {0, 3, 7};
    int all_ok = 1;

    for (const VertexId s : sources) {
        std::vector<VertexId> ldist = bfs(g, s);

        std::vector<VertexId> gdist;
        if (rank == 0) gdist.resize(static_cast<std::size_t>(g.global_n));
        MPI_Gatherv(ldist.data(), my_ln, MPI_INT64_T,
                    rank == 0 ? gdist.data() : nullptr, counts.data(),
                    displs.data(), MPI_INT64_T, 0, MPI_COMM_WORLD);

        if (rank == 0) {
            const std::vector<VertexId> ref = serial_bfs(sg, s);
            const bool ok = (gdist == ref);
            if (ok) {
                std::printf("source=%lld  OK (distributed == serial)\n",
                            (long long)s);
            } else {
                std::printf("source=%lld  MISMATCH:\n", (long long)s);
                for (VertexId v = 0; v < g.global_n; ++v)
                    if (gdist[v] != ref[v])
                        std::printf("    v=%lld  dist=%lld  ref=%lld\n",
                                    (long long)v, (long long)gdist[v],
                                    (long long)ref[v]);
                all_ok = 0;
            }
        }
    }

    MPI_Bcast(&all_ok, 1, MPI_INT, 0, MPI_COMM_WORLD);
    if (rank == 0)
        std::printf("[variant=%s] %s\n", variant_name.c_str(),
                    all_ok ? "PASS: distributed BFS matches serial reference"
                           : "FAIL: see mismatches above");

    MPI_Finalize();
    return all_ok ? 0 : 1;
}
