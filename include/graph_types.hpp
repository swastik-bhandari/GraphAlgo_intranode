#pragma once

#include <cstdint>

namespace gah {

// Global vertex identifier. 64-bit so large graphs (Graph500 scale) fit.
using VertexId = std::int64_t;

// Index into an edge/CSR array (also 64-bit: edge counts can exceed 2^31).
using EdgeIndex = std::int64_t;

}  // namespace gah
