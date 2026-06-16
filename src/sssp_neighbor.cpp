#include "distributed_sssp.hpp"

#include <mpi.h>

#include <algorithm>
#include <vector>

#include "partition.hpp"

namespace gah {

// Distributed SSSP, comm-model 3 — neighborhood collectives. The process-level
// communication graph (who relaxes into whom) is static for the whole run, so a
// distributed-graph communicator is built once; each round the per-owner SsspMsg
// proposals are exchanged with MPI_Neighbor_alltoall (sizes) +
// MPI_Neighbor_alltoallv (payload). Relaxation logic mirrors sssp_p2p; only the
// transport differs.
std::vector<Weight> sssp_neighbor(const DistributedGraph& g, VertexId source) {
    const int P = g.size;

    // Destinations = distinct remote owners of our neighbors (who we send to).
    std::vector<char> is_dest(P, 0);
    for (const VertexId v : g.col_idx) {
        const int r = owner(v, g.global_n, P);
        if (r != g.rank) is_dest[r] = 1;
    }
    std::vector<int> dests;
    for (int r = 0; r < P; ++r)
        if (is_dest[r]) dests.push_back(r);

    // Sources = ranks that send to us (learned with one Alltoall of the flags).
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

    // A rank with no in/out neighbors passes zero-length buffers to the neighbor
    // collectives; MPICH rejects a NULL buffer pointer even at count 0, so route
    // empty vectors through a dummy address (see pagerank_neighbor.cpp).
    alignas(SsspMsg) char dummy[sizeof(SsspMsg)] = {0};
    auto nz = [&dummy](auto* p) {
        return p ? p : reinterpret_cast<decltype(p)>(dummy);
    };

    MPI_Datatype msg_type;
    MPI_Type_contiguous(static_cast<int>(sizeof(SsspMsg)), MPI_BYTE, &msg_type);
    MPI_Type_commit(&msg_type);

    std::vector<Weight> dist(static_cast<std::size_t>(g.local_n), SSSP_INF);
    std::vector<VertexId> frontier;
    if (g.owns(source)) {
        dist[g.to_local(source)] = 0;
        frontier.push_back(source);
    }

    while (true) {
        std::vector<VertexId> next_frontier;
        std::vector<char> changed(static_cast<std::size_t>(g.local_n), 0);
        std::vector<std::vector<SsspMsg>> outbox(out_deg);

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
                    outbox[dest_pos[r]].push_back({v, nd});
            }
        }

        // Flatten send payload + per-destination counts/displacements.
        std::vector<int> send_sizes(out_deg, 0), sdispls(out_deg, 0);
        long long total_send = 0;
        for (int i = 0; i < out_deg; ++i) {
            send_sizes[i] = static_cast<int>(outbox[i].size());
            sdispls[i] = static_cast<int>(total_send);
            total_send += static_cast<long long>(outbox[i].size());
        }
        std::vector<SsspMsg> sbuf(static_cast<std::size_t>(total_send));
        for (int i = 0; i < out_deg; ++i)
            std::copy(outbox[i].begin(), outbox[i].end(),
                      sbuf.begin() + sdispls[i]);

        // Exchange sizes, then payload, over the static topology.
        std::vector<int> recv_sizes(in_deg, 0), rdispls(in_deg, 0);
        MPI_Neighbor_alltoall(nz(send_sizes.data()), 1, MPI_INT,
                              nz(recv_sizes.data()), 1, MPI_INT, topo);
        long long total_recv = 0;
        for (int i = 0; i < in_deg; ++i) {
            rdispls[i] = static_cast<int>(total_recv);
            total_recv += recv_sizes[i];
        }
        std::vector<SsspMsg> rbuf(static_cast<std::size_t>(total_recv));
        MPI_Neighbor_alltoallv(nz(sbuf.data()), nz(send_sizes.data()),
                               nz(sdispls.data()), msg_type, nz(rbuf.data()),
                               nz(recv_sizes.data()), nz(rdispls.data()),
                               msg_type, topo);

        for (const SsspMsg& m : rbuf) relax_local(m.v, m.d);

        long long local_next = static_cast<long long>(next_frontier.size());
        long long global_next = 0;
        MPI_Allreduce(&local_next, &global_next, 1, MPI_LONG_LONG, MPI_SUM,
                      g.comm);
        if (global_next == 0) break;

        frontier.swap(next_frontier);
    }

    MPI_Type_free(&msg_type);
    MPI_Comm_free(&topo);
    return dist;
}

}  // namespace gah
