#include "serial_sssp.hpp"

#include <queue>
#include <utility>

namespace gah {

std::vector<Weight> serial_sssp(const SerialGraph& g, VertexId source) {
    std::vector<Weight> dist(static_cast<std::size_t>(g.n), SSSP_INF);
    if (source < 0 || source >= g.n) return dist;

    // Min-heap keyed on tentative distance (Dijkstra; all weights positive).
    using QItem = std::pair<Weight, VertexId>;  // (distance, vertex)
    std::priority_queue<QItem, std::vector<QItem>, std::greater<QItem>> pq;

    dist[source] = 0;
    pq.push({0, source});

    while (!pq.empty()) {
        const auto [d, u] = pq.top();
        pq.pop();
        if (d > dist[u]) continue;  // stale heap entry
        for (EdgeIndex e = g.row_ptr[u]; e < g.row_ptr[u + 1]; ++e) {
            const VertexId v = g.col_idx[e];
            const Weight nd = d + edge_weight(u, v);
            if (nd < dist[v]) {
                dist[v] = nd;
                pq.push({nd, v});
            }
        }
    }
    return dist;
}

}  // namespace gah
