#include "distributed_graph.hpp"

#include <algorithm>

#include "mtx_loader.hpp"
#include "partition.hpp"

namespace gah {

DistributedGraph load_distributed_mtx(const std::string& path, MPI_Comm comm) {
    DistributedGraph g;
    g.comm = comm;
    MPI_Comm_rank(comm, &g.rank);
    MPI_Comm_size(comm, &g.size);

    // Whole-file read on every rank (see header note), then keep owned edges.
    const MtxData data = load_mtx(path);

    g.global_n = data.n;
    g.global_m = directed_edge_count(data);

    g.vbegin = block_begin(g.global_n, g.size, g.rank);
    g.vend = block_end(g.global_n, g.size, g.rank);
    g.local_n = g.vend - g.vbegin;

    g.row_ptr.assign(static_cast<std::size_t>(g.local_n) + 1, 0);

    // Pass 1: local degrees (only for edges whose source this rank owns).
    for_each_directed_edge(data, [&](VertexId u, VertexId /*v*/) {
        if (g.owns(u)) ++g.row_ptr[static_cast<std::size_t>(g.to_local(u)) + 1];
    });

    for (VertexId v = 0; v < g.local_n; ++v)
        g.row_ptr[v + 1] += g.row_ptr[v];

    g.col_idx.resize(static_cast<std::size_t>(g.row_ptr[g.local_n]));

    // Pass 2: scatter owned neighbors via a per-local-vertex cursor.
    std::vector<EdgeIndex> cursor(g.row_ptr.begin(), g.row_ptr.end() - 1);
    for_each_directed_edge(data, [&](VertexId u, VertexId v) {
        if (g.owns(u))
            g.col_idx[static_cast<std::size_t>(cursor[g.to_local(u)]++)] = v;
    });

    // Sort each local adjacency list (matches the serial oracle's ordering).
    for (VertexId v = 0; v < g.local_n; ++v) {
        std::sort(g.col_idx.begin() + g.row_ptr[v],
                  g.col_idx.begin() + g.row_ptr[v + 1]);
    }

    return g;
}

}  // namespace gah
