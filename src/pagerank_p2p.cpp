#include "distributed_pagerank.hpp"

#include <mpi.h>

#include <vector>

#include "partition.hpp"

namespace gah {

// PageRank, comm-model 1 — nonblocking point-to-point. Each iteration pushes
// rank contributions to remote owners with Isend/Irecv (Alltoall for sizes);
// RankMsg payloads move as raw bytes.
std::vector<double> pagerank_p2p(const DistributedGraph& g, double damping,
                                 int iters) {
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
        for (int r = 0; r < P; ++r) {
            if (recvcounts[r] > 0) {
                recvbuf[r].resize(recvcounts[r]);
                MPI_Request req;
                MPI_Irecv(recvbuf[r].data(),
                          recvcounts[r] * static_cast<int>(sizeof(RankMsg)),
                          MPI_BYTE, r, 0, g.comm, &req);
                reqs.push_back(req);
            }
        }
        for (int r = 0; r < P; ++r) {
            if (sendcounts[r] > 0) {
                MPI_Request req;
                MPI_Isend(sendbuf[r].data(),
                          sendcounts[r] * static_cast<int>(sizeof(RankMsg)),
                          MPI_BYTE, r, 0, g.comm, &req);
                reqs.push_back(req);
            }
        }
        if (!reqs.empty())
            MPI_Waitall(static_cast<int>(reqs.size()), reqs.data(),
                        MPI_STATUSES_IGNORE);

        for (int r = 0; r < P; ++r)
            for (const RankMsg& m : recvbuf[r])
                next[g.to_local(m.v)] += m.val;

        rank.swap(next);
    }
    return rank;
}

}  // namespace gah
