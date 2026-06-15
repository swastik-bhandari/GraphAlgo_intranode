#pragma once

#include <mpi.h>

#include <string>
#include <vector>

#include "graph_types.hpp"

namespace gah {

// Distributed graph under 1D row partitioning. Each rank owns the contiguous
// vertex block [vbegin, vend) and stores local CSR for exactly those vertices
// (an edge is owned by the rank that owns its source vertex). Neighbor ids in
// col_idx are GLOBAL vertex ids.
struct DistributedGraph {
    MPI_Comm comm = MPI_COMM_NULL;
    int rank = 0;
    int size = 0;

    VertexId global_n = 0;  // total vertices across all ranks
    EdgeIndex global_m = 0;  // total directed edges across all ranks

    VertexId vbegin = 0;  // first owned vertex (global id)
    VertexId vend = 0;    // one past last owned vertex
    VertexId local_n = 0; // vend - vbegin

    std::vector<EdgeIndex> row_ptr;  // size local_n + 1 (indexed by local id)
    std::vector<VertexId> col_idx;   // local edges; global neighbor ids

    EdgeIndex local_edges() const {
        return static_cast<EdgeIndex>(col_idx.size());
    }
    bool owns(VertexId v) const { return v >= vbegin && v < vend; }
    VertexId to_local(VertexId v) const { return v - vbegin; }
    VertexId degree_local(VertexId local_v) const {
        return row_ptr[local_v + 1] - row_ptr[local_v];
    }
};

// Build the distributed graph from a Matrix Market file over `comm`.
//
// NOTE (simplification, see CLAUDE.md): every rank currently reads and parses
// the whole file, then keeps only the edges it owns. This is simple and
// correct for the small/medium test graphs; parallel/striped I/O is a future
// optimization, not needed before correctness is established.
DistributedGraph load_distributed_mtx(const std::string& path, MPI_Comm comm);

}  // namespace gah
