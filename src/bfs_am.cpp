#include "distributed_bfs.hpp"

#include <mpi.h>

#include <cstdio>
#include <vector>

#include "partition.hpp"

namespace gah {

// Distributed level-synchronous BFS using the RMA + ACTIVE-MESSAGES model
// (comm-model 4, Approach B). See header / CLAUDE.md for the design rationale.
//
// Transport (one-sided RMA, passive target): to "send" vertex v to its owner r,
// the origin atomically claims a slot index with MPI_Fetch_and_op(SUM) on r's
// head counter, then MPI_Puts v into r's mailbox at that slot. The "active"
// semantics come from the receiver-side handler that drains the mailbox after
// each level and applies BFS logic. Slot capacity is bounded exactly by the
// number of remote in-edges into a rank's owned vertices (each such edge can
// fire at most once over the whole BFS), so the mailbox never overflows.
std::vector<VertexId> bfs_am(const DistributedGraph& g, VertexId source) {
    const int P = g.size;
    std::vector<VertexId> dist(static_cast<std::size_t>(g.local_n), -1);

    // --- Setup: size each rank's mailbox to its incoming remote-edge count ---
    // send_count[r] = #owned edges whose target is owned by r (r != me).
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

    // --- Windows: head counter + payload mailbox (passive target) -----------
    long long* head = nullptr;
    VertexId* mailbox = nullptr;
    MPI_Win win_head, win_box;
    MPI_Win_allocate(sizeof(long long), sizeof(long long), MPI_INFO_NULL,
                     g.comm, &head, &win_head);
    MPI_Win_allocate(static_cast<MPI_Aint>(capacity) * sizeof(VertexId),
                     sizeof(VertexId), MPI_INFO_NULL, g.comm, &mailbox,
                     &win_box);
    *head = 0;
    MPI_Win_lock_all(0, win_head);
    MPI_Win_lock_all(0, win_box);

    std::vector<VertexId> frontier;
    if (g.owns(source)) {
        dist[g.to_local(source)] = 0;
        frontier.push_back(source);
    }

    const long long one = 1;
    VertexId level = 0;

    while (true) {
        // Reset my mailbox head, then barrier so it is zero before any remote
        // Fetch_and_op arrives.
        *head = 0;
        MPI_Win_sync(win_head);
        MPI_Barrier(g.comm);

        std::vector<VertexId> next_frontier;

        // Inject: settle local neighbors directly; push remote ones as AMs.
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
                    long long slot = 0;
                    MPI_Fetch_and_op(&one, &slot, MPI_LONG_LONG, r, 0, MPI_SUM,
                                     win_head);
                    MPI_Win_flush_local(r, win_head);  // slot now valid
                    MPI_Put(&v, 1, MPI_INT64_T, r, slot, 1, MPI_INT64_T,
                            win_box);
                    MPI_Win_flush_local(r, win_box);  // v consumed; safe to reuse
                }
            }
        }

        // Complete all my outgoing RMA, then barrier so every rank's puts into
        // my mailbox have landed before I drain.
        MPI_Win_flush_all(win_box);
        MPI_Win_flush_all(win_head);
        MPI_Barrier(g.comm);
        MPI_Win_sync(win_box);
        MPI_Win_sync(win_head);

        // Handler: drain mailbox and apply BFS discovery.
        const long long n = *head;
        if (n > capacity) {  // safety: bound proven, but guard anyway
            std::fprintf(stderr,
                         "[rank %d] BUG: mailbox overflow n=%lld cap=%lld\n",
                         g.rank, n, capacity);
            MPI_Abort(g.comm, 1);
        }
        for (long long i = 0; i < n; ++i) {
            const VertexId v = mailbox[i];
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

    MPI_Win_unlock_all(win_box);
    MPI_Win_unlock_all(win_head);
    MPI_Win_free(&win_box);
    MPI_Win_free(&win_head);
    return dist;
}

}  // namespace gah
