#include "distributed_pagerank.hpp"

#include <mpi.h>

#include <algorithm>
#include <vector>

#include "partition.hpp"

namespace gah {

// PageRank, comm-model 3 — NEIGHBORHOOD COLLECTIVES. The process-level
// communication graph (who pushes rank contributions to whom) is identical
// every iteration: a rank only ever sends to the distinct remote owners that
// appear in its local adjacency. So we build a distributed-graph communicator
// once and exchange the per-iteration RankMsg payloads with
// MPI_Neighbor_alltoall (sizes) + MPI_Neighbor_alltoallv (payload). Contribution
// pushing mirrors pagerank_p2p exactly (one RankMsg per remote out-edge); only
// the transport differs.
std::vector<double> pagerank_neighbor(const DistributedGraph& g, double damping,
                                      int iters) {
    const int P = g.size;
    const double d = damping;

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

    // A rank with no in- or out-neighbors passes zero-length buffers to the
    // neighbor collectives. MPICH rejects a NULL buffer pointer even when the
    // count is effectively zero, so route empty vectors through a dummy address.
    // (Directed graphs make in_deg==0 reachable; the symmetric BFS graph never
    // hit it, but bfs_neighbor.cpp shares this latent edge case.)
    alignas(RankMsg) char dummy[sizeof(RankMsg)] = {0};
    auto nz = [&dummy](auto* p) {
        return p ? p : reinterpret_cast<decltype(p)>(dummy);
    };

    // One MPI datatype per RankMsg so neighbor-collective counts/displacements
    // are expressed in whole messages, not bytes.
    MPI_Datatype msg_type;
    MPI_Type_contiguous(static_cast<int>(sizeof(RankMsg)), MPI_BYTE, &msg_type);
    MPI_Type_commit(&msg_type);

    std::vector<double> rank(static_cast<std::size_t>(g.local_n),
                             1.0 / g.global_n);

    for (int it = 0; it < iters; ++it) {
        const double base = pagerank_base(g, rank, d);
        std::vector<double> next(static_cast<std::size_t>(g.local_n), base);
        std::vector<std::vector<RankMsg>> outbox(out_deg);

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
                    outbox[dest_pos[r]].push_back({v, contrib});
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
        std::vector<RankMsg> sbuf(static_cast<std::size_t>(total_send));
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
        std::vector<RankMsg> rbuf(static_cast<std::size_t>(total_recv));
        MPI_Neighbor_alltoallv(nz(sbuf.data()), nz(send_sizes.data()),
                               nz(sdispls.data()), msg_type, nz(rbuf.data()),
                               nz(recv_sizes.data()), nz(rdispls.data()),
                               msg_type, topo);

        for (const RankMsg& m : rbuf) next[g.to_local(m.v)] += m.val;

        rank.swap(next);
    }

    MPI_Type_free(&msg_type);
    MPI_Comm_free(&topo);
    return rank;
}

}  // namespace gah
