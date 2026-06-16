#include "distributed_sssp.hpp"

#include <mpi.h>

#include <algorithm>
#include <vector>

#include "partition.hpp"

namespace gah {

// Distributed SSSP, comm-model 2 — one-sided RMA. Mirrors bfs_rma, but the
// inbox holds a per-local-vertex tentative distance (not a discovery bit) and
// remote relaxations are pushed with MPI_Accumulate(MPI_MIN) inside fence
// epochs. SSSP's remote op is exactly a fixed-location MIN, so RMA fits it
// naturally (no software handler needed). The inbox is reset to SSSP_INF each
// round; after the epoch each rank relaxes its own distances against it.
std::vector<Weight> sssp_rma(const DistributedGraph& g, VertexId source) {
    const int P = g.size;
    std::vector<Weight> dist(static_cast<std::size_t>(g.local_n), SSSP_INF);

    std::vector<Weight> inbox(static_cast<std::size_t>(g.local_n), SSSP_INF);
    MPI_Win win;
    MPI_Win_create(inbox.empty() ? nullptr : inbox.data(),
                   static_cast<MPI_Aint>(inbox.size() * sizeof(Weight)),
                   sizeof(Weight), MPI_INFO_NULL, g.comm, &win);

    std::vector<VertexId> frontier;
    if (g.owns(source)) {
        dist[g.to_local(source)] = 0;
        frontier.push_back(source);
    }

    while (true) {
        std::fill(inbox.begin(), inbox.end(), SSSP_INF);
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

        // Scan the frontier first: apply local relaxations immediately and
        // STAGE remote proposals. The origin buffer of an MPI_Accumulate must
        // stay valid + unmodified until the epoch closes (MPICH/UCX reads it
        // lazily at the fence), so the value must outlive the loop iteration —
        // a per-iteration local would be reused before the fence. We hold the
        // values in `outbox` for the whole epoch and accumulate from there.
        struct Acc { int rank; MPI_Aint disp; Weight nd; };
        std::vector<Acc> outbox;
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
                    const MPI_Aint disp =
                        static_cast<MPI_Aint>(v - block_begin(g.global_n, P, r));
                    outbox.push_back({r, disp, nd});
                }
            }
        }

        MPI_Win_fence(0, win);  // open: only remote MIN-accumulates this epoch
        for (const Acc& a : outbox)
            MPI_Accumulate(&a.nd, 1, MPI_INT64_T, a.rank, a.disp, 1, MPI_INT64_T,
                           MPI_MIN, win);
        MPI_Win_fence(0, win);  // close: all MIN-accumulates have landed

        // Relax against proposals delivered into my inbox by remote ranks.
        for (VertexId lv = 0; lv < g.local_n; ++lv) {
            if (inbox[lv] < dist[lv]) {
                dist[lv] = inbox[lv];
                if (!changed[lv]) {
                    changed[lv] = 1;
                    next_frontier.push_back(g.vbegin + lv);
                }
            }
        }

        long long local_next = static_cast<long long>(next_frontier.size());
        long long global_next = 0;
        MPI_Allreduce(&local_next, &global_next, 1, MPI_LONG_LONG, MPI_SUM,
                      g.comm);
        if (global_next == 0) break;

        frontier.swap(next_frontier);
    }

    MPI_Win_free(&win);
    return dist;
}

}  // namespace gah
