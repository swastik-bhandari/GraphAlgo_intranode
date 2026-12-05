# GraphAlgo_HPC

**Aggregation Beats One-Sided: An Intra-Node Characterization of MPI Communication Primitives for Irregular Graph Kernels**

This repository contains the artifact accompanying the paper:

> **Aggregation Beats One-Sided: An Intra-Node Characterization of MPI Communication Primitives for Irregular Graph Kernels**

The project evaluates how different MPI communication primitives affect the performance of distributed graph algorithms on a single shared-memory node.

## Key Finding

For push-style graph kernels executed intra-node, communication aggregation dominates communication model choice.

Communication models that aggregate a superstep into a small number of large transfers:

* Nonblocking Point-to-Point (p2p)
* Neighborhood Collectives (neighbor)

consistently outperform per-edge one-sided approaches:

* MPI RMA (rma)
* Active-Message RMA (am)

by **one to three orders of magnitude** across all graphs, algorithms, transports, and rank counts evaluated.

Call-site-resolved profiling shows that the primary source of overhead is:

* Millions of tiny completed RMA operations
* Frequent synchronization barriers
* Per-operation software overhead

rather than data volume itself.

---

# Implemented Algorithms

The framework includes three distributed graph kernels:

| Algorithm | Description                                           |
| --------- | ----------------------------------------------------- |
| BFS       | Level-synchronous Breadth-First Search                |
| PageRank  | Push-based PageRank with dangling-mass redistribution |
| SSSP      | Label-correcting Single-Source Shortest Path          |

Each algorithm is implemented behind a common communication interface so that only the communication model changes.

---

# Communication Models

## 1. Point-to-Point (p2p)

* MPI_Isend
* MPI_Irecv
* MPI_Waitall
* MPI_Alltoall

Updates are aggregated per destination rank and exchanged in batches.

## 2. One-Sided RMA (rma)

* MPI_Accumulate
* MPI_Win_fence

Each remote update becomes an RMA operation.

## 3. Neighborhood Collectives (neighbor)

* MPI_Dist_graph_create_adjacent
* MPI_Neighbor_alltoallv

Communication topology is encoded once and reused throughout execution.

## 4. Active Messages (am)

* MPI_Fetch_and_op
* MPI_Put
* MPI_Win_flush_local

Implements mailbox-style active messaging on top of MPI RMA.

---

# Experimental Platform

* AMD Ryzen 5 7535HS
* 6 physical cores
* Single NUMA domain
* Linux
* MPICH

Two transport configurations were evaluated:

| Transport     | MPI Device |
| ------------- | ---------- |
| TCP Loopback  | ch3:sock   |
| Shared Memory | ch4:ucx    |

---

# Input Graphs

The evaluation uses three SuiteSparse graphs representing different structural regimes:

| Graph          | Characteristics             |
| -------------- | --------------------------- |
| luxembourg_osm | Road network, low degree    |
| delaunay_n15   | Mesh-like graph             |
| email-Enron    | Heavy-tailed social network |


---

# Building

Example:

```bash
mkdir build
cd build

cmake ..
make -j
```

For transport-specific builds:

```bash
# MPICH ch3:sock
export MPICH_DEVICE=ch3:sock

# MPICH ch4:ucx
export MPICH_DEVICE=ch4:ucx
```

---

# Running

Example BFS execution:

```bash
mpirun -n 4 ./bfs_p2p graph.bin
```

Example PageRank execution:

```bash
mpirun -n 6 ./pagerank_neighbor graph.bin
```

Example SSSP execution:

```bash
mpirun -n 4 ./sssp_rma graph.bin
```

---

# Profiling

## Communication Timing

The repository includes a PMPI-based wrapper that separates:

* Communication time
* Computation time

from overall wall-clock execution.

## Call-Site Attribution

MPI call sites can be analyzed using mpiP:

```bash
mpirun -n 4 \
  mpip \
  ./pagerank_am graph.bin
```

This allows attribution of MPI time to:

* Source file
* Source line
* MPI routine

---

# Reproducing the Paper

The complete sweep consists of:

* 3 algorithms
* 4 communication models
* 3 graphs
* ranks ∈ {2,4,6}
* 2 transports

Total configurations:

```text
2 × 3 × 3 × 4 × 3 = 216
```

Each configuration:

* 1 warmup run
* 6 timed runs
* median wall time reported

Execute:

```bash
./scripts/run_sweep.sh
```

Generate plots:

```bash
python scripts/plot_results.py
```

---

## Revision experiments

The NCCI 2026 revision adds a 2x2 PageRank design (`rma_batched`, `p2p_peredge`), a
performance-governor re-run, and serial baselines. Run `scripts/run_revision.sh`, then
`python3 scripts/make_revision_figures.py`. See `REVISION_README.md` and the
"Revision experiments" section of `results/FINDINGS.md`.

# Main Conclusions

1. Aggregation is more important than the one-sided/two-sided distinction.
2. p2p and neighbor consistently form the performance frontier.
3. Per-edge RMA incurs substantial software overhead.
4. Active-message RMA suffers from millions of tiny operations and synchronization costs.
5. TCP loopback is typically ~5× slower than UCX shared memory and can be more than 20× slower.

---

# License

MIT License
