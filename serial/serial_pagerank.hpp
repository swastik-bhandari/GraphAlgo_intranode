#pragma once

#include <vector>

#include "serial_graph.hpp"

namespace gah {

// Serial PageRank — the correctness oracle for the distributed variants.
// Push formulation with explicit dangling-mass redistribution, run for a fixed
// number of iterations (reproducible; no convergence threshold). Returns the
// rank vector (sums to ~1).
//
//   base    = (1-d)/N + d * dangling_mass / N
//   rank'[v]= base + d * sum_{u->v, outdeg(u)>0} rank[u]/outdeg(u)
//
// The dangling formula MUST stay identical to the distributed variants or the
// tolerance comparison will fail.
std::vector<double> serial_pagerank(const SerialGraph& g, double damping,
                                    int iterations);

}  // namespace gah
