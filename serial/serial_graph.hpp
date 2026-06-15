#pragma once

#include <string>
#include <vector>

#include "graph_types.hpp"
#include "mtx_loader.hpp"

namespace gah {

// Full in-memory CSR graph held on a single process. This is the correctness
// oracle: distributed results are validated against algorithms run on this
// structure (see CLAUDE.md NON-NEGOTIABLE RULE 1).
struct SerialGraph {
    VertexId n = 0;                  // vertex count
    EdgeIndex m = 0;                 // directed edge count (== col_idx.size())
    std::vector<EdgeIndex> row_ptr;  // size n + 1
    std::vector<VertexId> col_idx;   // size m, neighbor ids, sorted per vertex

    VertexId degree(VertexId v) const { return row_ptr[v + 1] - row_ptr[v]; }
};

// Build a CSR graph from parsed Matrix Market data (applies symmetry
// expansion via for_each_directed_edge). Neighbor lists are sorted ascending
// for deterministic comparison against distributed output.
SerialGraph build_serial_graph(const MtxData& data);

// Convenience: load_mtx + build_serial_graph.
SerialGraph load_serial_mtx(const std::string& path);

}  // namespace gah
