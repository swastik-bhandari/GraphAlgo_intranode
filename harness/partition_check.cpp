// partition_check: load a graph distributed over MPI ranks and verify the 1D
// row partition. Prints per-rank vertex/edge counts and confirms the partition
// covers every vertex exactly once. NOT a timing benchmark (see CLAUDE.md
// RULE 2: single-node runs are meaningless for performance) — purely a
// correctness/structure check.
#include <mpi.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "distributed_graph.hpp"

using namespace gah;

namespace {

std::string parse_graph_arg(int argc, char** argv) {
    for (int i = 1; i + 1 < argc; ++i)
        if (std::string(argv[i]) == "--graph") return argv[i + 1];
    return "data/test_small.mtx";
}

}  // namespace

int main(int argc, char** argv) {
    MPI_Init(&argc, &argv);

    const std::string path = parse_graph_arg(argc, argv);
    DistributedGraph g = load_distributed_mtx(path, MPI_COMM_WORLD);

    // Ordered per-rank report.
    for (int r = 0; r < g.size; ++r) {
        if (r == g.rank) {
            std::printf(
                "[rank %d/%d] owns vertices [%lld, %lld)  local_n=%lld  "
                "local_edges=%lld\n",
                g.rank, g.size, (long long)g.vbegin, (long long)g.vend,
                (long long)g.local_n, (long long)g.local_edges());
            std::fflush(stdout);
        }
        MPI_Barrier(MPI_COMM_WORLD);
    }

    // Gather ranges and counts to root for verification.
    std::vector<long long> begins(g.size), ends(g.size), lns(g.size),
        edges(g.size);
    long long my_begin = g.vbegin, my_end = g.vend, my_ln = g.local_n,
              my_edges = g.local_edges();
    MPI_Gather(&my_begin, 1, MPI_LONG_LONG, begins.data(), 1, MPI_LONG_LONG, 0,
               MPI_COMM_WORLD);
    MPI_Gather(&my_end, 1, MPI_LONG_LONG, ends.data(), 1, MPI_LONG_LONG, 0,
               MPI_COMM_WORLD);
    MPI_Gather(&my_ln, 1, MPI_LONG_LONG, lns.data(), 1, MPI_LONG_LONG, 0,
               MPI_COMM_WORLD);
    MPI_Gather(&my_edges, 1, MPI_LONG_LONG, edges.data(), 1, MPI_LONG_LONG, 0,
               MPI_COMM_WORLD);

    int ok = 1;
    if (g.rank == 0) {
        // Coverage: ranges sorted by start must tile [0, global_n) with no gap
        // or overlap. (Block partition already produces rank-ordered ranges,
        // but verify explicitly rather than assume.)
        std::vector<int> order(g.size);
        for (int i = 0; i < g.size; ++i) order[i] = i;
        std::sort(order.begin(), order.end(),
                  [&](int a, int b) { return begins[a] < begins[b]; });

        long long expect = 0, sum_ln = 0, sum_edges = 0;
        for (int idx = 0; idx < g.size; ++idx) {
            const int r = order[idx];
            if (begins[r] != expect) {
                std::printf(
                    "FAIL: coverage gap/overlap at rank %d: begin=%lld "
                    "expected=%lld\n",
                    r, begins[r], expect);
                ok = 0;
            }
            expect = ends[r];
            sum_ln += lns[r];
            sum_edges += edges[r];
        }
        if (expect != g.global_n) {
            std::printf("FAIL: ranges end at %lld, global_n=%lld\n", expect,
                        (long long)g.global_n);
            ok = 0;
        }
        if (sum_ln != g.global_n) {
            std::printf("FAIL: sum of local_n=%lld != global_n=%lld\n", sum_ln,
                        (long long)g.global_n);
            ok = 0;
        }
        if (sum_edges != g.global_m) {
            std::printf("FAIL: sum of local_edges=%lld != global_m=%lld\n",
                        sum_edges, (long long)g.global_m);
            ok = 0;
        }

        std::printf("\nglobal_n=%lld  global_m=%lld  ranks=%d\n",
                    (long long)g.global_n, (long long)g.global_m, g.size);
        std::printf("%s\n", ok ? "PASS: partition covers all vertices exactly "
                                 "once; edge counts consistent"
                               : "FAIL: see messages above");
    }

    MPI_Bcast(&ok, 1, MPI_INT, 0, MPI_COMM_WORLD);
    MPI_Finalize();
    return ok ? 0 : 1;
}
