#pragma once

#include "graph_types.hpp"

// 1D row partitioning of the vertex set [0, n) across `p` parts.
//
// Part r owns the contiguous block [block_begin(n,p,r), block_begin(n,p,r+1)).
// This is the standard balanced block decomposition: sizes differ by at most 1,
// blocks are contiguous, and together they cover [0, n) exactly once with no
// overlap. See CLAUDE.md ("start with 1D row partitioning").

namespace gah {

// First vertex owned by part r (0 <= r <= p). r == p yields n.
inline VertexId block_begin(VertexId n, int p, int r) {
    return static_cast<VertexId>((static_cast<__int128>(n) * r) / p);
}

// One past the last vertex owned by part r.
inline VertexId block_end(VertexId n, int p, int r) {
    return block_begin(n, p, r + 1);
}

// Owner part of vertex v, the inverse of block_begin.
// owner(v) = floor(((v+1)*p - 1) / n); valid for 0 <= v < n, p >= 1.
inline int owner(VertexId v, VertexId n, int p) {
    return static_cast<int>(
        (static_cast<__int128>(v) * p + (p - 1)) / n);
}

}  // namespace gah
