#include "distributed_bfs.hpp"

#include <mpi.h>

#include <algorithm>
#include <vector>

#include "partition.hpp"

namespace gah {

// Distributed level-synchronous BFS using the ONE-SIDED RMA model
// (comm-model 2). Each rank owns an "inbox" of one byte per local vertex,
// exposed in an MPI window. During each level, a rank pushes discovery marks
// into the owners' inboxes with MPI_Accumulate(MPI_BOR) inside a fence epoch;
// after the epoch each rank scans its own inbox for newly reached vertices.
// Termination uses an Allreduce (control flow, not the payload path).
std::vector<VertexId> bfs_rma(const DistributedGraph& g, VertexId source) {
    const int P = g.size;
    std::vector<VertexId> dist(static_cast<std::size_t>(g.local_n), -1);

    // Window-backed inbox: inbox[lv] != 0 means "visit local vertex lv".
    std::vector<unsigned char> inbox(static_cast<std::size_t>(g.local_n), 0);
    MPI_Win win;
    MPI_Win_create(inbox.empty() ? nullptr : inbox.data(),
                   static_cast<MPI_Aint>(inbox.size()), /*disp_unit=*/1,
                   MPI_INFO_NULL, g.comm, &win);

    std::vector<VertexId> frontier;
    if (g.owns(source)) {
        dist[g.to_local(source)] = 0;
        frontier.push_back(source);
    }

    const unsigned char one = 1;
    VertexId level = 0;

    while (true) {
        std::fill(inbox.begin(), inbox.end(), 0);
        std::vector<VertexId> next_frontier;

        MPI_Win_fence(0, win);  // open exposure/access epoch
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
                    // Target-local displacement uses the OWNER's vbegin.
                    const MPI_Aint disp =
                        static_cast<MPI_Aint>(v - block_begin(g.global_n, P, r));
                    MPI_Accumulate(&one, 1, MPI_UNSIGNED_CHAR, r, disp, 1,
                                   MPI_UNSIGNED_CHAR, MPI_BOR, win);
                }
            }
        }
        MPI_Win_fence(0, win);  // close epoch: all accumulates have landed

        // Settle vertices marked by remote ranks this level.
        for (VertexId lv = 0; lv < g.local_n; ++lv) {
            if (inbox[lv] != 0 && dist[lv] == -1) {
                dist[lv] = level + 1;
                next_frontier.push_back(g.vbegin + lv);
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

    MPI_Win_free(&win);
    return dist;
}

}  // namespace gah
