#include "distributed_pagerank.hpp"

#include <mpi.h>

#include <vector>

#include "partition.hpp"

namespace gah {

// PageRank, comm-model 2b — BATCHED one-sided RMA (revision, 2x2 design).
//
// Same data movement as pagerank_p2p (one RankMsg per remote edge, packed per
// destination rank), but delivered one-sided: every rank exposes a "mailbox"
// window with one slot per remote edge it will receive, and each sender
// writes its whole packed batch for a destination with a SINGLE MPI_Put per
// destination per iteration, inside a fence epoch. The receiver then applies
// the mailbox to its accumulator locally.
//
// This is the "aggregated x one-sided" cell of the 2x2 design:
//                 aggregated          per-edge
//   two-sided     pagerank_p2p        pagerank_p2p_peredge
//   one-sided     pagerank_rma_batched pagerank_rma
//
// The 1D partition and the edge set are fixed across iterations, so the
// per-destination counts and the mailbox offsets are computed once (setup is
// outside the iteration loop but inside the timed call, like the other
// variants' window creation).
std::vector<double> pagerank_rma_batched(const DistributedGraph& g,
                                         double damping, int iters) {
    const int P = g.size;
    const double d = damping;
    std::vector<double> rank(static_cast<std::size_t>(g.local_n), 1.0 / g.global_n);

    // --- setup: static per-destination counts and mailbox offsets ---------
    std::vector<int> sendcounts(P, 0), recvcounts(P, 0);
    for (VertexId lu = 0; lu < g.local_n; ++lu)
        for (EdgeIndex e = g.row_ptr[lu]; e < g.row_ptr[lu + 1]; ++e) {
            const int r = owner(g.col_idx[e], g.global_n, P);
            if (r != g.rank) ++sendcounts[r];
        }
    MPI_Alltoall(sendcounts.data(), 1, MPI_INT, recvcounts.data(), 1, MPI_INT,
                 g.comm);

    // my_offset_for[s] = where source s writes in MY mailbox (in RankMsg units)
    std::vector<int> my_offset_for(P, 0);
    int total_recv = 0;
    for (int s = 0; s < P; ++s) {
        my_offset_for[s] = total_recv;
        total_recv += recvcounts[s];
    }
    // offset_at[r] = where I write in rank r's mailbox
    std::vector<int> offset_at(P, 0);
    MPI_Alltoall(my_offset_for.data(), 1, MPI_INT, offset_at.data(), 1, MPI_INT,
                 g.comm);

    std::vector<RankMsg> mailbox(static_cast<std::size_t>(total_recv));
    MPI_Win win;
    MPI_Win_create(mailbox.empty() ? nullptr : mailbox.data(),
                   static_cast<MPI_Aint>(mailbox.size() * sizeof(RankMsg)),
                   static_cast<int>(sizeof(RankMsg)), MPI_INFO_NULL, g.comm,
                   &win);

    std::vector<std::vector<RankMsg>> sendbuf(P);
    for (int r = 0; r < P; ++r) sendbuf[r].reserve(sendcounts[r]);

    for (int it = 0; it < iters; ++it) {
        const double base = pagerank_base(g, rank, d);
        std::vector<double> next(static_cast<std::size_t>(g.local_n), base);
        for (int r = 0; r < P; ++r) sendbuf[r].clear();

        for (VertexId lu = 0; lu < g.local_n; ++lu) {
            const VertexId deg = g.degree_local(lu);
            if (deg == 0) continue;
            const double contrib = d * rank[lu] / deg;
            for (EdgeIndex e = g.row_ptr[lu]; e < g.row_ptr[lu + 1]; ++e) {
                const VertexId v = g.col_idx[e];
                const int r = owner(v, g.global_n, P);
                if (r == g.rank)
                    next[g.to_local(v)] += contrib;
                else
                    sendbuf[r].push_back({v, contrib});
            }
        }

        // One Put per destination. sendbuf stays untouched until the closing
        // fence, so the lazily-read origin buffers remain valid (see the
        // outbox note in pagerank_rma.cpp).
        MPI_Win_fence(0, win);
        for (int r = 0; r < P; ++r) {
            const int n = static_cast<int>(sendbuf[r].size());
            if (n == 0) continue;
            const int bytes = n * static_cast<int>(sizeof(RankMsg));
            MPI_Put(sendbuf[r].data(), bytes, MPI_BYTE, r,
                    static_cast<MPI_Aint>(offset_at[r]), bytes, MPI_BYTE, win);
        }
        MPI_Win_fence(0, win);

        for (const RankMsg& m : mailbox) next[g.to_local(m.v)] += m.val;
        rank.swap(next);
    }

    MPI_Win_free(&win);
    return rank;
}

}  // namespace gah
