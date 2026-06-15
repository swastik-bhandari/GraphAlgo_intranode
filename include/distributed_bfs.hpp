#pragma once

#include <vector>

#include "distributed_graph.hpp"
#include "graph_types.hpp"

namespace gah {

// Distributed level-synchronous BFS over the 1D row partition, using the
// NONBLOCKING POINT-TO-POINT communication model (the baseline, comm-model 1
// in CLAUDE.md). Frontier vertices destined for remote owners are exchanged
// with MPI_Isend/MPI_Irecv each level.
//
// Returns the distance array for LOCALLY OWNED vertices (size g.local_n,
// indexed by local id = global_id - g.vbegin); -1 for unreachable. The
// distance of global vertex v is held by owner(v).
//
// Note (CLAUDE.md RULE 2): per-level size negotiation and termination use
// small collectives (Alltoall of counts, Allreduce for the global frontier
// size); the model under study is how the frontier *payload* moves, which here
// is point-to-point. No timing is drawn from this — correctness only for now.
std::vector<VertexId> bfs_p2p(const DistributedGraph& g, VertexId source);

}  // namespace gah
