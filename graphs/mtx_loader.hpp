#pragma once

#include <string>
#include <vector>

#include "graph_types.hpp"

namespace gah {

// Parsed contents of a SuiteSparse / Matrix Market `coordinate` file, treated
// as a graph. Only the sparsity pattern is kept (numeric values, if present,
// are parsed and discarded — graph topology is what we need).
//
// Stored entries are the raw coordinate entries with these normalizations:
//   * indices converted from 1-based (file) to 0-based,
//   * self-loops (i == j) dropped (irrelevant to the graph algorithms here),
//   * NO symmetry expansion — that is applied by consumers via
//     for_each_directed_edge() so serial and distributed builders agree.
struct MtxData {
    VertexId n = 0;        // number of vertices (matrix is required square)
    bool symmetric = false; // true => each stored (i,j) implies (j,i) too
    bool pattern = false;   // true => no numeric values in the file
    std::vector<VertexId> rows;  // 0-based, self-loops removed
    std::vector<VertexId> cols;  // 0-based
    EdgeIndex self_loops = 0;    // count of dropped diagonal entries
};

// Load and parse a Matrix Market coordinate file. Throws std::runtime_error
// on any I/O or format problem (non-square, malformed header, etc.).
MtxData load_mtx(const std::string& path);

// Number of directed edges this data expands to (the unit both graph builders
// and all algorithms count in).
inline EdgeIndex directed_edge_count(const MtxData& m) {
    return static_cast<EdgeIndex>(m.rows.size()) * (m.symmetric ? 2 : 1);
}

// Invoke f(VertexId src, VertexId dst) once per directed edge, applying
// symmetry expansion. Self-loops are already excluded, so for symmetric input
// src != dst always holds for both emitted directions.
template <class F>
void for_each_directed_edge(const MtxData& m, F&& f) {
    const std::size_t k = m.rows.size();
    for (std::size_t e = 0; e < k; ++e) {
        const VertexId i = m.rows[e];
        const VertexId j = m.cols[e];
        f(i, j);
        if (m.symmetric) f(j, i);
    }
}

}  // namespace gah
