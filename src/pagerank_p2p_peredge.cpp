#include "distributed_pagerank.hpp"

#include <mpi.h>

#include <vector>

#include "partition.hpp"

namespace gah {

// PageRank, comm-model 1b — PER-EDGE two-sided point-to-point (revision, 2x2
// design). Identical to pagerank_p2p (same Alltoall of counts, same Isend/
// Irecv/Waitall completion) except that every remote edge's RankMsg travels in
// its OWN message: one MPI_Isend and one MPI_Irecv per remote edge per
// iteration, instead of one per destination rank.
//
// This is the "per-edge x two-sided" cell of the 2x2 design:
//                 aggregated          per-edge
//   two-sided     pagerank_p2p        pagerank_p2p_peredge
//   one-sided     pagerank_rma_batched pagerank_rma
//
// Messages from one source all use tag 0; the receiver does not care which
// slot a message lands in because contributions are summed.
std::vector<double> pagerank_p2p_peredge(const DistributedGraph& g,
                                         double damping, int iters) {
    const int P = g.size;
    const double d = damping;
    std::vector<double> rank(static_cast<std::size_t>(g.local_n), 1.0 / g.global_n);
    std::vector<MPI_Request> reqs;

    for (int it = 0; it < iters; ++it) {
        const double base = pagerank_base(g, rank, d);
        std::vector<double> next(static_cast<std::size_t>(g.local_n), base);
        std::vector<std::vector<RankMsg>> sendbuf(P);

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

        std::vector<int> sendcounts(P, 0), recvcounts(P, 0);
        for (int r = 0; r < P; ++r)
            sendcounts[r] = static_cast<int>(sendbuf[r].size());
        MPI_Alltoall(sendcounts.data(), 1, MPI_INT, recvcounts.data(), 1,
                     MPI_INT, g.comm);

        std::vector<std::vector<RankMsg>> recvbuf(P);
        reqs.clear();
        const int msg = static_cast<int>(sizeof(RankMsg));
        for (int r = 0; r < P; ++r) {
            recvbuf[r].resize(recvcounts[r]);
            for (int i = 0; i < recvcounts[r]; ++i) {
                MPI_Request req;
                MPI_Irecv(&recvbuf[r][i], msg, MPI_BYTE, r, 0, g.comm, &req);
                reqs.push_back(req);
            }
        }
        for (int r = 0; r < P; ++r)
            for (int i = 0; i < sendcounts[r]; ++i) {
                MPI_Request req;
                MPI_Isend(&sendbuf[r][i], msg, MPI_BYTE, r, 0, g.comm, &req);
                reqs.push_back(req);
            }
        if (!reqs.empty())
            MPI_Waitall(static_cast<int>(reqs.size()), reqs.data(),
                        MPI_STATUSES_IGNORE);

        for (int r = 0; r < P; ++r)
            for (const RankMsg& m : recvbuf[r]) next[g.to_local(m.v)] += m.val;

        rank.swap(next);
    }
    return rank;
}

}  // namespace gah
