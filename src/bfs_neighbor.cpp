#include "distributed_bfs.hpp"

#include <mpi.h>

#include <algorithm>
#include <vector>

#include "partition.hpp"

namespace gah {

// Distributed level-synchronous BFS using NEIGHBORHOOD COLLECTIVES
// (comm-model 3). The process-level communication graph is static for the
// whole run (a rank only ever sends a vertex v to owner(v), and those owners
// are exactly the distinct remote owners appearing in its local adjacency), so
// we build a distributed-graph communicator once and exchange the frontier each
// level with MPI_Neighbor_alltoall (sizes) + MPI_Neighbor_alltoallv (payload).
std::vector<VertexId> bfs_neighbor(const DistributedGraph& g, VertexId source) {
    const int P = g.size;
    std::vector<VertexId> dist(static_cast<std::size_t>(g.local_n), -1);

    // Destinations = distinct remote owners of our neighbors (who we send to).
    std::vector<char> is_dest(P, 0);
    for (const VertexId v : g.col_idx) {
        const int r = owner(v, g.global_n, P);
        if (r != g.rank) is_dest[r] = 1;
    }
    std::vector<int> dests;
    for (int r = 0; r < P; ++r)
        if (is_dest[r]) dests.push_back(r);

    // Sources = ranks that send to us. Learn them with a single Alltoall of the
    // "do I send to you" flags (handles general/directed graphs too).
    std::vector<int> recv_flag(P, 0);
    {
        std::vector<int> send_flag(is_dest.begin(), is_dest.end());
        MPI_Alltoall(send_flag.data(), 1, MPI_INT, recv_flag.data(), 1, MPI_INT,
                     g.comm);
    }
    std::vector<int> srcs;
    for (int r = 0; r < P; ++r)
        if (recv_flag[r]) srcs.push_back(r);

    MPI_Comm topo;
    MPI_Dist_graph_create_adjacent(
        g.comm, static_cast<int>(srcs.size()),
        srcs.empty() ? nullptr : srcs.data(), MPI_UNWEIGHTED,
        static_cast<int>(dests.size()), dests.empty() ? nullptr : dests.data(),
        MPI_UNWEIGHTED, MPI_INFO_NULL, /*reorder=*/0, &topo);

    const int out_deg = static_cast<int>(dests.size());
    const int in_deg = static_cast<int>(srcs.size());
    std::vector<int> dest_pos(P, -1);
    for (int i = 0; i < out_deg; ++i) dest_pos[dests[i]] = i;

    std::vector<VertexId> frontier;
    if (g.owns(source)) {
        dist[g.to_local(source)] = 0;
        frontier.push_back(source);
    }
    VertexId level = 0;

    while (true) {
        std::vector<std::vector<VertexId>> outbox(out_deg);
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
                    outbox[dest_pos[r]].push_back(v);
                }
            }
        }

        // Flatten send payload + per-destination counts/displacements.
        std::vector<int> send_sizes(out_deg, 0), sdispls(out_deg, 0);
        EdgeIndex total_send = 0;
        for (int i = 0; i < out_deg; ++i) {
            send_sizes[i] = static_cast<int>(outbox[i].size());
            sdispls[i] = static_cast<int>(total_send);
            total_send += outbox[i].size();
        }
        std::vector<VertexId> sbuf(static_cast<std::size_t>(total_send));
        for (int i = 0; i < out_deg; ++i)
            std::copy(outbox[i].begin(), outbox[i].end(),
                      sbuf.begin() + sdispls[i]);

        // Exchange sizes, then payload, over the topology.
        std::vector<int> recv_sizes(in_deg, 0), rdispls(in_deg, 0);
        MPI_Neighbor_alltoall(send_sizes.data(), 1, MPI_INT, recv_sizes.data(),
                              1, MPI_INT, topo);
        EdgeIndex total_recv = 0;
        for (int i = 0; i < in_deg; ++i) {
            rdispls[i] = static_cast<int>(total_recv);
            total_recv += recv_sizes[i];
        }
        std::vector<VertexId> rbuf(static_cast<std::size_t>(total_recv));
        MPI_Neighbor_alltoallv(sbuf.data(), send_sizes.data(), sdispls.data(),
                               MPI_INT64_T, rbuf.data(), recv_sizes.data(),
                               rdispls.data(), MPI_INT64_T, topo);

        for (const VertexId v : rbuf) {
            const VertexId lv = g.to_local(v);
            if (dist[lv] == -1) {
                dist[lv] = level + 1;
                next_frontier.push_back(v);
            }
        }

        long long local_next = static_cast<long long>(next_frontier.size());
        long long global_next = 0;
        MPI_Allreduce(&local_next, &global_next, 1, MPI_LONG_LONG, MPI_SUM,
                      g.comm);
        if (global_next == 0) break;

        frontier.swap(next_frontier);
        ++level;
    }

    MPI_Comm_free(&topo);
    return dist;
}

}  // namespace gah
