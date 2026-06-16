#include "serial_pagerank.hpp"

namespace gah {

std::vector<double> serial_pagerank(const SerialGraph& g, double damping,
                                    int iterations) {
    const VertexId N = g.n;
    const double d = damping;
    std::vector<double> rank(static_cast<std::size_t>(N), 1.0 / N);

    for (int it = 0; it < iterations; ++it) {
        // Mass held by dangling (out-degree 0) vertices, redistributed evenly.
        double dangling = 0.0;
        for (VertexId v = 0; v < N; ++v)
            if (g.degree(v) == 0) dangling += rank[v];

        const double base = (1.0 - d) / N + d * dangling / N;
        std::vector<double> next(static_cast<std::size_t>(N), base);

        for (VertexId u = 0; u < N; ++u) {
            const VertexId deg = g.degree(u);
            if (deg == 0) continue;
            const double contrib = d * rank[u] / deg;
            for (EdgeIndex e = g.row_ptr[u]; e < g.row_ptr[u + 1]; ++e)
                next[g.col_idx[e]] += contrib;
        }
        rank.swap(next);
    }
    return rank;
}

}  // namespace gah
