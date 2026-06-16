#pragma once

#include <cstdint>
#include <limits>

#include "graph_types.hpp"

namespace gah {

// Edge weight type and "unreachable" sentinel for SSSP. Integer weights keep
// SSSP correctness EXACT (like BFS), not tolerance-based (like PageRank).
using Weight = std::int64_t;
constexpr Weight SSSP_INF = std::numeric_limits<Weight>::max();

// Deterministic positive edge weight derived purely from the two GLOBAL
// endpoint ids. The project's test graphs are Matrix Market `pattern` (no
// stored values) and the loader is topology-only, so SSSP would degenerate to
// BFS without weights. Computing the weight from the endpoint ids — identically
// in the serial oracle and every distributed variant — makes SSSP genuinely
// weighted while guaranteeing serial and distributed agree by construction
// (no weights need to travel with the graph).
//
// Symmetric in (u, v): a `symmetric` .mtx expands (i,j) to both i->j and j->i,
// and both directions must get the same weight. Range [1, 16] gives a spread
// that makes shortest paths differ from BFS hop counts.
inline Weight edge_weight(VertexId u, VertexId v) {
    const VertexId a = u < v ? u : v;
    const VertexId b = u < v ? v : u;
    std::uint64_t h = static_cast<std::uint64_t>(a) * 0x9E3779B1u +
                      static_cast<std::uint64_t>(b) * 0x85EBCA77u;
    h ^= h >> 13;
    h *= 0xC2B2AE3Du;
    h ^= h >> 16;
    return static_cast<Weight>(1 + (h % 16));
}

}  // namespace gah
