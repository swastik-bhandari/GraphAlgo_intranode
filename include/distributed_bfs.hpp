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

// Comm-model 4 — RMA + active messages (Approach B, level-synchronous; see the
// design notes in CLAUDE.md). One-sided RMA is the transport: a sender claims a
// mailbox slot on the owner with MPI_Fetch_and_op and MPI_Puts the vertex into
// it (passive target). After each level the owner drains its mailbox and runs a
// software handler (the "active" part bare RMA lacks). Barriers/Allreduce are
// used only for level sync and termination, not for moving payload.
std::vector<VertexId> bfs_am(const DistributedGraph& g, VertexId source);

}  // namespace gah
