#include "distributed_pagerank.hpp"

#include <mpi.h>

#include <cstdio>
#include <vector>

#include "partition.hpp"

namespace gah {

// PageRank, comm-model 4 — RMA + ACTIVE MESSAGES (Approach B, level/iteration-
// synchronous; see CLAUDE.md). Same transport as bfs_am: to push a rank
// contribution to a remote owner r, the origin atomically claims a mailbox slot
// with MPI_Fetch_and_op(SUM) on r's head counter, then MPI_Puts the RankMsg
// payload (passive target, lock_all + flush). The "active" part is the
// receiver-side handler that drains its mailbox each iteration and applies the
// contributions to its `next` accumulator.
//
// Unlike BFS (where each remote edge fires at most once over the whole run),
// every remote out-edge fires EVERY iteration here — but the per-iteration count
// is still exactly the incoming remote-edge count, so the same fixed-capacity
// mailbox is reused (drained and reset each iteration). Capacity is computed
// once via an Alltoall at setup.
std::vector<double> pagerank_am(const DistributedGraph& g, double damping,
                                int iters) {
    const int P = g.size;
    const double d = damping;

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

    // One MPI datatype per RankMsg so mailbox slots are addressed in whole
    // messages (Put displacement = slot index), not bytes.
    MPI_Datatype msg_type;
    MPI_Type_contiguous(static_cast<int>(sizeof(RankMsg)), MPI_BYTE, &msg_type);
    MPI_Type_commit(&msg_type);

    // --- Windows: head counter + payload mailbox (passive target) -----------
    long long* head = nullptr;
    RankMsg* mailbox = nullptr;
    MPI_Win win_head, win_box;
    MPI_Win_allocate(sizeof(long long), sizeof(long long), MPI_INFO_NULL,
                     g.comm, &head, &win_head);
    MPI_Win_allocate(static_cast<MPI_Aint>(capacity) * sizeof(RankMsg),
                     static_cast<int>(sizeof(RankMsg)), MPI_INFO_NULL, g.comm,
                     &mailbox, &win_box);
    *head = 0;
    MPI_Win_lock_all(0, win_head);
    MPI_Win_lock_all(0, win_box);

    std::vector<double> rank(static_cast<std::size_t>(g.local_n),
                             1.0 / g.global_n);
    const long long one = 1;

    for (int it = 0; it < iters; ++it) {
        const double base = pagerank_base(g, rank, d);
        std::vector<double> next(static_cast<std::size_t>(g.local_n), base);

        // Reset my mailbox head, then barrier so it is zero before any remote
        // Fetch_and_op arrives this iteration.
        *head = 0;
        MPI_Win_sync(win_head);
        MPI_Barrier(g.comm);

        // Inject: settle local contributions directly; push remote ones as AMs.
        for (VertexId lu = 0; lu < g.local_n; ++lu) {
            const VertexId deg = g.degree_local(lu);
            if (deg == 0) continue;
            const double contrib = d * rank[lu] / deg;
            for (EdgeIndex e = g.row_ptr[lu]; e < g.row_ptr[lu + 1]; ++e) {
                const VertexId v = g.col_idx[e];
                const int r = owner(v, g.global_n, P);
                if (r == g.rank) {
                    next[g.to_local(v)] += contrib;
                } else {
                    long long slot = 0;
                    MPI_Fetch_and_op(&one, &slot, MPI_LONG_LONG, r, 0, MPI_SUM,
                                     win_head);
                    MPI_Win_flush_local(r, win_head);  // slot now valid
                    const RankMsg m{v, contrib};
                    MPI_Put(&m, 1, msg_type, r, slot, 1, msg_type, win_box);
                    MPI_Win_flush_local(r, win_box);  // m consumed; safe to reuse
                }
            }
        }

        // Complete all outgoing RMA, then barrier so every rank's puts into my
        // mailbox have landed before I drain.
        MPI_Win_flush_all(win_box);
        MPI_Win_flush_all(win_head);
        MPI_Barrier(g.comm);
        MPI_Win_sync(win_box);
        MPI_Win_sync(win_head);

        // Handler: drain mailbox and apply rank contributions.
        const long long n = *head;
        if (n > capacity) {  // safety: bound proven, but guard anyway
            std::fprintf(stderr,
                         "[rank %d] BUG: mailbox overflow n=%lld cap=%lld\n",
                         g.rank, n, capacity);
            MPI_Abort(g.comm, 1);
        }
        for (long long i = 0; i < n; ++i)
            next[g.to_local(mailbox[i].v)] += mailbox[i].val;

        rank.swap(next);
    }

    MPI_Win_unlock_all(win_box);
    MPI_Win_unlock_all(win_head);
    MPI_Win_free(&win_box);
    MPI_Win_free(&win_head);
    MPI_Type_free(&msg_type);
    return rank;
}

}  // namespace gah
