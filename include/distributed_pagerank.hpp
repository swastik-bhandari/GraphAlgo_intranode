#pragma once

#include <vector>

#include "distributed_graph.hpp"
#include "graph_types.hpp"

namespace gah {

// Rank contribution pushed along an edge to a remote owner: "add `val` to the
// rank accumulator of global vertex `v`". Sent as raw bytes between ranks
// (assumes a homogeneous cluster, as elsewhere in this project).
struct RankMsg {
    VertexId v;
    double val;
};

// Per-iteration base term shared by all variants: teleport plus evenly
// redistributed dangling mass, base = (1-d)/N + d*dangling/N. Sums dangling
// mass globally (Allreduce over g.comm). Out-degree is local because the 1D
// partition keeps all out-edges of an owned vertex on its owner. This MUST
// match serial_pagerank's formula or the tolerance test fails.
inline double pagerank_base(const DistributedGraph& g,
                            const std::vector<double>& rank, double damping) {
    double local_dangling = 0.0;
    for (VertexId lu = 0; lu < g.local_n; ++lu)
        if (g.degree_local(lu) == 0) local_dangling += rank[lu];
    double dangling = 0.0;
    MPI_Allreduce(&local_dangling, &dangling, 1, MPI_DOUBLE, MPI_SUM, g.comm);
    return (1.0 - damping) / g.global_n + damping * dangling / g.global_n;
}

// All distributed PageRank variants share this harness-facing signature (the
// PageRank analogue of BfsVariant) so comm-models are swappable by name.
//   in:  1D-partitioned graph, damping factor, fixed iteration count
//   out: rank values for LOCALLY OWNED vertices (size g.local_n, indexed by
//        local id = global_id - g.vbegin).
using PageRankVariant = std::vector<double> (*)(const DistributedGraph&, double,
                                                int);

// Push-based PageRank; each variant differs only in how per-iteration rank
// contributions to remote owners are communicated. Dangling mass is summed via
// Allreduce each iteration (identical to the serial oracle's formula).
//   bfs-equivalent comm models:
std::vector<double> pagerank_p2p(const DistributedGraph& g, double damping,
                                 int iters);  // model 1: nonblocking p2p
std::vector<double> pagerank_rma(const DistributedGraph& g, double damping,
                                 int iters);  // model 2: one-sided RMA
std::vector<double> pagerank_neighbor(const DistributedGraph& g, double damping,
                                      int iters);  // model 3: neighbor coll.
std::vector<double> pagerank_am(const DistributedGraph& g, double damping,
                                int iters);  // model 4: RMA + active messages
// Revision (2x2 design): aggregation x one-sidedness.
std::vector<double> pagerank_rma_batched(const DistributedGraph& g,
                                         double damping,
                                         int iters);  // aggregated one-sided
std::vector<double> pagerank_p2p_peredge(const DistributedGraph& g,
                                         double damping,
                                         int iters);  // per-edge two-sided

}  // namespace gah
