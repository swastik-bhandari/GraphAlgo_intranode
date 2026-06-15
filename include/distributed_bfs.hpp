#pragma once

#include <vector>

#include "distributed_graph.hpp"
#include "graph_types.hpp"

namespace gah {

// All distributed BFS variants share this harness-facing signature so the
// driver/tests can swap communication models without changing call sites.
//   in:  1D-partitioned graph + global source vertex id
//   out: distance array for LOCALLY OWNED vertices (size g.local_n, indexed by
//        local id = global_id - g.vbegin); -1 for unreachable. dist[source]==0.
using BfsVariant = std::vector<VertexId> (*)(const DistributedGraph&, VertexId);

// Comm-model 1 — nonblocking point-to-point baseline (Isend/Irecv per level;
// Alltoall for size negotiation, Allreduce for termination).
std::vector<VertexId> bfs_p2p(const DistributedGraph& g, VertexId source);

// Comm-model 2 — one-sided RMA. Each rank exposes a per-level "inbox" window;
// remote discoveries are pushed with MPI_Accumulate(MPI_BOR) inside fence
// epochs. No explicit size negotiation (the point of one-sided).
std::vector<VertexId> bfs_rma(const DistributedGraph& g, VertexId source);

// Comm-model 3 — neighborhood collectives. A distributed-graph communicator is
// built once over the static process-adjacency, then each level exchanges the
// frontier with MPI_Neighbor_alltoall(v).
std::vector<VertexId> bfs_neighbor(const DistributedGraph& g, VertexId source);

}  // namespace gah
