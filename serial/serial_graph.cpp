#include "serial_graph.hpp"

#include <algorithm>

namespace gah {

SerialGraph build_serial_graph(const MtxData& data) {
    SerialGraph g;
    g.n = data.n;
    g.row_ptr.assign(static_cast<std::size_t>(g.n) + 1, 0);

    // Pass 1: degree of every vertex (counts stored at row_ptr[v + 1]).
    for_each_directed_edge(data, [&](VertexId u, VertexId /*v*/) {
        ++g.row_ptr[static_cast<std::size_t>(u) + 1];
    });

    // Prefix sum -> row offsets.
    for (VertexId v = 0; v < g.n; ++v)
        g.row_ptr[v + 1] += g.row_ptr[v];

    g.m = g.row_ptr[g.n];
    g.col_idx.resize(static_cast<std::size_t>(g.m));

    // Pass 2: scatter neighbors using a per-vertex write cursor.
    std::vector<EdgeIndex> cursor(g.row_ptr.begin(), g.row_ptr.end() - 1);
    for_each_directed_edge(data, [&](VertexId u, VertexId v) {
        g.col_idx[static_cast<std::size_t>(cursor[u]++)] = v;
    });

    // Sort each adjacency list for deterministic comparison.
    for (VertexId v = 0; v < g.n; ++v) {
        std::sort(g.col_idx.begin() + g.row_ptr[v],
                  g.col_idx.begin() + g.row_ptr[v + 1]);
    }
    return g;
}

SerialGraph load_serial_mtx(const std::string& path) {
    return build_serial_graph(load_mtx(path));
}

}  // namespace gah
