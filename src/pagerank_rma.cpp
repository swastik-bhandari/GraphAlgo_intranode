#include "distributed_pagerank.hpp"

#include <mpi.h>

#include <algorithm>
#include <vector>

#include "partition.hpp"

namespace gah {

// PageRank, comm-model 2 — one-sided RMA. A window holds the per-iteration
// accumulator `next`; remote contributions are added with MPI_Accumulate(SUM)
// of doubles inside fence epochs. PageRank's remote op is exactly a
// fixed-location sum, so RMA fits it naturally (no software handler needed).
std::vector<double> pagerank_rma(const DistributedGraph& g, double damping,
                                 int iters) {
    const int P = g.size;
    const double d = damping;
    std::vector<double> rank(static_cast<std::size_t>(g.local_n), 1.0 / g.global_n);
    std::vector<double> next(static_cast<std::size_t>(g.local_n), 0.0);

    MPI_Win win;
    MPI_Win_create(next.empty() ? nullptr : next.data(),
                   static_cast<MPI_Aint>(next.size() * sizeof(double)),
                   sizeof(double), MPI_INFO_NULL, g.comm, &win);

    for (int it = 0; it < iters; ++it) {
        const double base = pagerank_base(g, rank, d);

        // Local part written before the epoch (no concurrent remote access).
        std::fill(next.begin(), next.end(), base);
        for (VertexId lu = 0; lu < g.local_n; ++lu) {
            const VertexId deg = g.degree_local(lu);
            if (deg == 0) continue;
            const double contrib = d * rank[lu] / deg;
            for (EdgeIndex e = g.row_ptr[lu]; e < g.row_ptr[lu + 1]; ++e) {
                const VertexId v = g.col_idx[e];
                if (owner(v, g.global_n, P) == g.rank)
                    next[g.to_local(v)] += contrib;
            }
        }

        // Stage remote contributions BEFORE opening the epoch: an MPI_Accumulate
        // origin buffer must stay valid + unmodified until the fence closes
        // (MPICH/UCX reads it lazily), so a per-iteration local `contrib` would
        // be reused before its accumulate fires. Hold the values in `outbox` for
        // the whole epoch and accumulate from there.
        struct Acc { int rank; MPI_Aint disp; double contrib; };
        std::vector<Acc> outbox;
        for (VertexId lu = 0; lu < g.local_n; ++lu) {
            const VertexId deg = g.degree_local(lu);
            if (deg == 0) continue;
            const double contrib = d * rank[lu] / deg;
            for (EdgeIndex e = g.row_ptr[lu]; e < g.row_ptr[lu + 1]; ++e) {
                const VertexId v = g.col_idx[e];
                const int r = owner(v, g.global_n, P);
                if (r != g.rank) {
                    const MPI_Aint disp =
                        static_cast<MPI_Aint>(v - block_begin(g.global_n, P, r));
                    outbox.push_back({r, disp, contrib});
                }
            }
        }

        MPI_Win_fence(0, win);  // open: only remote contributions in this epoch
        for (const Acc& a : outbox)
            MPI_Accumulate(&a.contrib, 1, MPI_DOUBLE, a.rank, a.disp, 1,
                           MPI_DOUBLE, MPI_SUM, win);
        MPI_Win_fence(0, win);  // close: all accumulates landed

        rank = next;
    }

    MPI_Win_free(&win);
    return rank;
}

}  // namespace gah
