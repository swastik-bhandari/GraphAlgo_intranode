#pragma once

#include <vector>

#include "distributed_graph.hpp"
#include "edge_weight.hpp"
#include "graph_types.hpp"

namespace gah {

// Relaxation proposal pushed to a remote owner: "relax global vertex `v` to
// tentative distance `d`" (apply d if it improves v's current distance). Sent as
// raw bytes between ranks (homogeneous cluster, as elsewhere in this project).
struct SsspMsg {
    VertexId v;
    Weight d;
};

// All distributed SSSP variants share this harness-facing signature (the SSSP
// analogue of BfsVariant / PageRankVariant) so comm-models are swappable by
// name.
//   in:  1D-partitioned graph + global source vertex id
//   out: shortest-path distance for LOCALLY OWNED vertices (size g.local_n,
//        indexed by local id = global_id - g.vbegin); SSSP_INF if unreachable.
//        dist[source] == 0.
using SsspVariant = std::vector<Weight> (*)(const DistributedGraph&, VertexId);

// Label-correcting (Bellman-Ford with an active frontier): each round relaxes
// out-edges of vertices whose distance changed last round; a vertex's owner
// applies incoming relaxations with a MIN. SSSP is weighted BFS — every variant
// mirrors the corresponding BFS comm-model, with the discovery test replaced by
// a distance-improvement (MIN) test. Edge weights come from edge_weight(u, v).
std::vector<Weight> sssp_p2p(const DistributedGraph& g,
                             VertexId source);  // model 1: nonblocking p2p
std::vector<Weight> sssp_rma(const DistributedGraph& g,
                             VertexId source);  // model 2: one-sided RMA
std::vector<Weight> sssp_neighbor(const DistributedGraph& g,
                                  VertexId source);  // model 3: neighbor coll.
std::vector<Weight> sssp_am(const DistributedGraph& g,
                            VertexId source);  // model 4: RMA + active messages

}  // namespace gah
