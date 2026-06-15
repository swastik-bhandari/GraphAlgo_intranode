#include "serial_bfs.hpp"

#include <queue>

namespace gah {

std::vector<VertexId> serial_bfs(const SerialGraph& g, VertexId source) {
    std::vector<VertexId> dist(static_cast<std::size_t>(g.n), -1);
    if (source < 0 || source >= g.n) return dist;

    std::queue<VertexId> q;
    dist[source] = 0;
    q.push(source);

    while (!q.empty()) {
        const VertexId u = q.front();
        q.pop();
        for (EdgeIndex e = g.row_ptr[u]; e < g.row_ptr[u + 1]; ++e) {
            const VertexId v = g.col_idx[e];
            if (dist[v] == -1) {
                dist[v] = dist[u] + 1;
                q.push(v);
            }
        }
    }
    return dist;
}

}  // namespace gah
