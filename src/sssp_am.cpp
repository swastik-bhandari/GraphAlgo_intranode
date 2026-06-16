#include "distributed_sssp.hpp"

#include <mpi.h>

#include <cstdio>
#include <vector>

#include "partition.hpp"

namespace gah {

// Distributed SSSP, comm-model 4 — RMA + ACTIVE MESSAGES (Approach B; see
// CLAUDE.md). Same transport as bfs_am/pagerank_am: to relax a remote owner r,
// the origin claims a mailbox slot with MPI_Fetch_and_op(SUM) on r's head
// counter, then MPI_Puts an SsspMsg (passive target, lock_all + flush). The
// "active" part is the receiver-side handler that drains its mailbox each round
// and applies each proposal with a MIN.
//
// Mailbox capacity = incoming remote-edge count (computed once via Alltoall):
// each such edge fires at most once per round (its source is processed once per
// round if active), so the fixed-size mailbox is reused, drained + reset each
// round.
std::vector<Weight> sssp_am(const DistributedGraph& g, VertexId source) {
    const int P = g.size;
    std::vector<Weight> dist(static_cast<std::size_t>(g.local_n), SSSP_INF);

    // --- Setup: size each rank's mailbox to its incoming remote-edge count ---
    std::vector<int> send_count(P, 0);
    for (const VertexId v : g.col_idx) {
        const int r = owner(v, g.global_n, P);
        if (r != g.rank) ++send_count[r];
    }
    std::vector<int> recv_count(P, 0);
    MPI_Alltoall(send_count.data(), 1, MPI_INT, recv_count.data(), 1, MPI_INT,
                 g.comm);
    long long capacity = 0;
    for (int r = 0; r < P; ++r) capacity += recv_count[r];

    MPI_Datatype msg_type;
    MPI_Type_contiguous(static_cast<int>(sizeof(SsspMsg)), MPI_BYTE, &msg_type);
    MPI_Type_commit(&msg_type);

    // --- Windows: head counter + payload mailbox (passive target) -----------
    long long* head = nullptr;
    SsspMsg* mailbox = nullptr;
    MPI_Win win_head, win_box;
    MPI_Win_allocate(sizeof(long long), sizeof(long long), MPI_INFO_NULL,
                     g.comm, &head, &win_head);
    MPI_Win_allocate(static_cast<MPI_Aint>(capacity) * sizeof(SsspMsg),
                     static_cast<int>(sizeof(SsspMsg)), MPI_INFO_NULL, g.comm,
                     &mailbox, &win_box);
    *head = 0;
    MPI_Win_lock_all(0, win_head);
    MPI_Win_lock_all(0, win_box);

    std::vector<VertexId> frontier;
    if (g.owns(source)) {
        dist[g.to_local(source)] = 0;
        frontier.push_back(source);
    }
    const long long one = 1;

    while (true) {
        std::vector<VertexId> next_frontier;
        std::vector<char> changed(static_cast<std::size_t>(g.local_n), 0);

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

        // Reset my mailbox head, then barrier so it is zero before any remote
        // Fetch_and_op arrives this round.
        *head = 0;
        MPI_Win_sync(win_head);
        MPI_Barrier(g.comm);

        // Inject: settle local relaxations directly; push remote ones as AMs.
        for (const VertexId u : frontier) {
            const VertexId lu = g.to_local(u);
            const Weight du = dist[lu];
            for (EdgeIndex e = g.row_ptr[lu]; e < g.row_ptr[lu + 1]; ++e) {
                const VertexId v = g.col_idx[e];
                const Weight nd = du + edge_weight(u, v);
                const int r = owner(v, g.global_n, P);
                if (r == g.rank) {
                    relax_local(v, nd);
                } else {
                    long long slot = 0;
                    MPI_Fetch_and_op(&one, &slot, MPI_LONG_LONG, r, 0, MPI_SUM,
                                     win_head);
                    MPI_Win_flush_local(r, win_head);  // slot now valid
                    const SsspMsg m{v, nd};
                    MPI_Put(&m, 1, msg_type, r, slot, 1, msg_type, win_box);
                    MPI_Win_flush_local(r, win_box);  // m consumed; safe to reuse
                }
            }
        }

        // Complete outgoing RMA, then barrier so all puts into my mailbox have
        // landed before I drain.
        MPI_Win_flush_all(win_box);
        MPI_Win_flush_all(win_head);
        MPI_Barrier(g.comm);
        MPI_Win_sync(win_box);
        MPI_Win_sync(win_head);

        // Handler: drain mailbox and apply each relaxation with a MIN.
        const long long n = *head;
        if (n > capacity) {  // safety: bound proven, but guard anyway
            std::fprintf(stderr,
                         "[rank %d] BUG: mailbox overflow n=%lld cap=%lld\n",
                         g.rank, n, capacity);
            MPI_Abort(g.comm, 1);
        }
        for (long long i = 0; i < n; ++i)
            relax_local(mailbox[i].v, mailbox[i].d);

        long long local_next = static_cast<long long>(next_frontier.size());
        long long global_next = 0;
        MPI_Allreduce(&local_next, &global_next, 1, MPI_LONG_LONG, MPI_SUM,
                      g.comm);
        if (global_next == 0) break;

        frontier.swap(next_frontier);
    }

    MPI_Win_unlock_all(win_box);
    MPI_Win_unlock_all(win_head);
    MPI_Win_free(&win_box);
    MPI_Win_free(&win_head);
    MPI_Type_free(&msg_type);
    return dist;
}

}  // namespace gah
