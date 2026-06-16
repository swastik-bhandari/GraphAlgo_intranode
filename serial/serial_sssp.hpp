#pragma once

#include <vector>

#include "edge_weight.hpp"
#include "graph_types.hpp"
#include "serial_graph.hpp"

namespace gah {

// Serial single-source shortest paths — the correctness oracle for distributed
// SSSP. Edge weights come from edge_weight(u, v) (see edge_weight.hpp), so this
// MUST stay identical to the distributed variants' weighting. Returns the
// shortest-path distance to every vertex from `source`; entries are SSSP_INF
// for unreachable vertices. dist[source] == 0. Weights are positive, so this is
// Dijkstra's algorithm.
std::vector<Weight> serial_sssp(const SerialGraph& g, VertexId source);

}  // namespace gah
