#include "distributed_sssp.hpp"

#include <mpi.h>

#include <vector>

#include "partition.hpp"

namespace gah {

// Distributed SSSP, comm-model 1 — nonblocking point-to-point. Mirrors bfs_p2p:
// each round the active frontier relaxes its out-edges, local relaxations are
// applied directly and remote ones are queued per owner, sizes are negotiated
// with Alltoall, and SsspMsg payloads move via Isend/Irecv. Termination uses an
// Allreduce on the global count of vertices that changed.
std::vector<Weight> sssp_p2p(const DistributedGraph& g, VertexId source) {
    const int P = g.size;
    std::vector<Weight> dist(static_cast<std::size_t>(g.local_n), SSSP_INF);

    std::vector<VertexId> frontier;
    if (g.owns(source)) {
        dist[g.to_local(source)] = 0;
        frontier.push_back(source);
    }
    std::vector<MPI_Request> reqs;

    while (true) {
        std::vector<std::vector<SsspMsg>> sendbuf(P);
        std::vector<VertexId> next_frontier;
        std::vector<char> changed(static_cast<std::size_t>(g.local_n), 0);

        // Apply a relaxation to a locally-owned vertex; enqueue it once if it
        // improves (so it relaxes its own edges next round).
        auto relax_local = [&](VertexId v, Weight nd) {
            const VertexId lv = g.to_local(v);
            if (nd < dist[lv]) {
                dist[lv] = nd;
                if (!changed[lv]) {
                    changed[lv] = 1;
                    next_frontier.push_back(v);
                }
            }
        };

        for (const VertexId u : frontier) {
            const VertexId lu = g.to_local(u);
            const Weight du = dist[lu];
            for (EdgeIndex e = g.row_ptr[lu]; e < g.row_ptr[lu + 1]; ++e) {
                const VertexId v = g.col_idx[e];
                const Weight nd = du + edge_weight(u, v);
                const int r = owner(v, g.global_n, P);
                if (r == g.rank)
                    relax_local(v, nd);
                else
                    sendbuf[r].push_back({v, nd});
            }
        }

        std::vector<int> sendcounts(P, 0), recvcounts(P, 0);
        for (int r = 0; r < P; ++r)
            sendcounts[r] = static_cast<int>(sendbuf[r].size());
        MPI_Alltoall(sendcounts.data(), 1, MPI_INT, recvcounts.data(), 1,
                     MPI_INT, g.comm);

        std::vector<std::vector<SsspMsg>> recvbuf(P);
        reqs.clear();
        for (int r = 0; r < P; ++r) {
            if (recvcounts[r] > 0) {
                recvbuf[r].resize(recvcounts[r]);
                MPI_Request req;
                MPI_Irecv(recvbuf[r].data(),
                          recvcounts[r] * static_cast<int>(sizeof(SsspMsg)),
                          MPI_BYTE, r, 0, g.comm, &req);
                reqs.push_back(req);
            }
        }
        for (int r = 0; r < P; ++r) {
            if (sendcounts[r] > 0) {
                MPI_Request req;
                MPI_Isend(sendbuf[r].data(),
                          sendcounts[r] * static_cast<int>(sizeof(SsspMsg)),
                          MPI_BYTE, r, 0, g.comm, &req);
                reqs.push_back(req);
            }
        }
        if (!reqs.empty())
            MPI_Waitall(static_cast<int>(reqs.size()), reqs.data(),
                        MPI_STATUSES_IGNORE);

        for (int r = 0; r < P; ++r)
            for (const SsspMsg& m : recvbuf[r]) relax_local(m.v, m.d);

        long long local_next = static_cast<long long>(next_frontier.size());
        long long global_next = 0;
        MPI_Allreduce(&local_next, &global_next, 1, MPI_LONG_LONG, MPI_SUM,
                      g.comm);
        if (global_next == 0) break;

        frontier.swap(next_frontier);
    }
    return dist;
}

}  // namespace gah
