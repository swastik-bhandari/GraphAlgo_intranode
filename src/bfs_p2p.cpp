#include "distributed_bfs.hpp"

#include <mpi.h>

#include <vector>

#include "partition.hpp"

namespace gah {

std::vector<VertexId> bfs_p2p(const DistributedGraph& g, VertexId source) {
    const int P = g.size;
    std::vector<VertexId> dist(static_cast<std::size_t>(g.local_n), -1);

    // Current frontier: owned global vertex ids at the current BFS level.
    std::vector<VertexId> frontier;
    if (g.owns(source)) {
        dist[g.to_local(source)] = 0;
        frontier.push_back(source);
    }

    VertexId level = 0;
    std::vector<MPI_Request> reqs;

    while (true) {
        // Expand the frontier. Neighbors owned locally are settled immediately;
        // neighbors owned remotely are queued for their owner.
        std::vector<std::vector<VertexId>> sendbuf(P);
        std::vector<VertexId> next_frontier;

        for (const VertexId u : frontier) {
            const VertexId lu = g.to_local(u);
            for (EdgeIndex e = g.row_ptr[lu]; e < g.row_ptr[lu + 1]; ++e) {
                const VertexId v = g.col_idx[e];
                const int r = owner(v, g.global_n, P);
                if (r == g.rank) {
                    const VertexId lv = g.to_local(v);
                    if (dist[lv] == -1) {
                        dist[lv] = level + 1;
                        next_frontier.push_back(v);
                    }
                } else {
                    sendbuf[r].push_back(v);
                }
            }
        }

        // Negotiate per-peer message sizes, then move payload point-to-point.
        std::vector<int> sendcounts(P, 0), recvcounts(P, 0);
        for (int r = 0; r < P; ++r)
            sendcounts[r] = static_cast<int>(sendbuf[r].size());
        MPI_Alltoall(sendcounts.data(), 1, MPI_INT, recvcounts.data(), 1,
                     MPI_INT, g.comm);

        std::vector<std::vector<VertexId>> recvbuf(P);
        reqs.clear();
        for (int r = 0; r < P; ++r) {
            if (recvcounts[r] > 0) {
                recvbuf[r].resize(recvcounts[r]);
                MPI_Request req;
                MPI_Irecv(recvbuf[r].data(), recvcounts[r], MPI_INT64_T, r, 0,
                          g.comm, &req);
                reqs.push_back(req);
            }
        }
        for (int r = 0; r < P; ++r) {
            if (sendcounts[r] > 0) {
                MPI_Request req;
                MPI_Isend(sendbuf[r].data(), sendcounts[r], MPI_INT64_T, r, 0,
                          g.comm, &req);
                reqs.push_back(req);
            }
        }
        if (!reqs.empty())
            MPI_Waitall(static_cast<int>(reqs.size()), reqs.data(),
                        MPI_STATUSES_IGNORE);

        // Settle vertices other ranks asked us to visit.
        for (int r = 0; r < P; ++r) {
            for (const VertexId v : recvbuf[r]) {
                const VertexId lv = g.to_local(v);
                if (dist[lv] == -1) {
                    dist[lv] = level + 1;
                    next_frontier.push_back(v);
                }
            }
        }

        // Globally empty next frontier => done.
        long long local_next = static_cast<long long>(next_frontier.size());
        long long global_next = 0;
        MPI_Allreduce(&local_next, &global_next, 1, MPI_LONG_LONG, MPI_SUM,
                      g.comm);
        if (global_next == 0) break;

        frontier.swap(next_frontier);
        ++level;
    }

    return dist;
}

}  // namespace gah
