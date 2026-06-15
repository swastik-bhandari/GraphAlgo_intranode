#pragma once

#include <vector>

#include "graph_types.hpp"
#include "serial_graph.hpp"

namespace gah {

// Serial breadth-first search — the correctness oracle for distributed BFS.
// Returns BFS level (distance in edges) for every vertex from `source`;
// entries are -1 for vertices unreachable from the source. dist[source] == 0.
std::vector<VertexId> serial_bfs(const SerialGraph& g, VertexId source);

}  // namespace gah
