# Intra-node MPI communication-model comparison — findings

> **Scope (read first).** This is an **intra-node** study on ONE 6-core machine.
> Every number below is a real `MPI_Wtime` measurement (no synthetic data). The
> results are valid **for this node and the two measured transports** and are a
> characterization of intra-node behaviour. They **do NOT** predict multi-node
> RDMA-cluster behaviour and must not be presented as doing so (CLAUDE.md RULE 2/3).

## Setup
- **Machine:** AMD Ryzen 5 7535HS, 6 physical cores (12 SMT threads), 1 NUMA node, 14 GB.
- **Governor:** `powersave` (recorded). Robust for the order-of-magnitude results
  below; close calls are judged against the per-cell CV (run-to-run noise).
- **Transports (the experimental variable):**
  - `ch3:sock` — MPICH 4.2.3, TCP loopback.
  - `ch4:ucx` — MPICH 4.3.2, UCX shared-memory.
- **Graphs (SuiteSparse):** delaunay_n15 (mesh, 32.8k v), email-Enron (social,
  36.7k v / 368k e), luxembourg_osm (road, 114.6k v, high diameter).
- **Grid:** 2 transports × 3 graphs × ranks {2,4,6} (pinned `--bind-to core`) ×
  {BFS, PageRank, SSSP} × {p2p, rma, neighbor, am}. 6 trials each (trial 0
  dropped). 216 cells, 0 failures. Raw: `results/bench.csv`; regenerate with
  `scripts/run_sweep.sh`; aggregate with `scripts/aggregate_results.py`.
- **Correctness first:** all 12 algorithm×model combos match the serial oracle on
  every graph and both transports before any timing (RULE 1).

## Headline finding
**Communication batching, not the one-sided vs two-sided distinction, dominates
intra-node performance.** The models that coalesce a round's messages into a few
large transfers — `p2p` (Alltoallv) and `neighbor` (Neighbor_alltoallv) — beat the
per-element one-sided models (`rma`, `am`) by **1–3 orders of magnitude**, on both
transports, all graphs, all algorithms. This holds decisively (winner CVs 1–4%).

Example — PageRank on email-Enron, 6 ranks (median wall seconds):

| transport | p2p | neighbor | rma | am |
|---|---|---|---|---|
| ch3:sock | **0.13** | 0.26 | 24.7 | 179 |
| ch4:ucx | 0.10 | **0.088** | 4.64 | 14.6 |

## Why (call-site-resolved, the differentiator)
mpiP attributes the cost precisely. PageRank/email-Enron/ucx:
- **`p2p`**: MPI time is ~79% in **Alltoall** (600 calls) + Waitall + Allreduce;
  ~1.8k Isend/Irecv total. A handful of batched transfers per iteration.
- **`am`**: **5,831,900** `Fetch_and_op` + **5,831,900** `Put` + **2×5.8M**
  `Win_flush_local` (one set per remote edge per iteration), and the per-level
  drain **Barrier** alone is 42% of MPI time. Millions of individually-completed
  tiny RMA ops vs a few hundred batched collectives.

`rma` sits between the two: its `MPI_Accumulate`s are batched within a fence epoch
(no per-message flush), so it avoids `am`'s flush/barrier storm, but it still
issues one Accumulate per remote edge — far more, smaller messages than `p2p`.

## Secondary findings
1. **`p2p` ≈ `neighbor` (often a tie).** `p2p` wins most cells; `neighbor` wins a
   few (e.g. PageRank/road/sock, SSSP/mesh/sock, PageRank/social/ucx) but always
   within ~1.3×, and some of those sit inside the CV (PageRank/luxembourg CV
   14–17% → a tie). Intra-node, the static neighbor-collective topology does not
   reliably beat a plain Alltoallv.
2. **Transport matters a lot.** `ch4:ucx` (shmem) is ~5–40× faster than `ch3:sock`
   (TCP loopback) for the same cell. The model *gaps shrink* on ucx — TCP
   loopback's per-message overhead is exactly what most punishes the per-edge
   models (am on sock up to ~1400× slower than p2p; on ucx "only" ~100–600×).
3. **Scaling 2→6 ranks.** `rma`/`am` get *slower* with more ranks (more cross-rank
   edges ⇒ more per-element ops); `p2p`/`neighbor` stay roughly flat. See
   `results/generated/plots/scaling.png`.

## Honest caveats
- **Intra-node only.** A real RDMA cluster is a different regime; the one-sided
  models could fare relatively better there (true RMA hardware offload, overlap).
  Re-run the same sweep on a cluster before claiming anything multi-node.
- **`powersave` governor.** Recorded; the order-of-magnitude results are immune,
  but the close `p2p`/`neighbor` calls would be cleaner on `performance`.
- **comm vs compute split** in the CSV is approximate (independent max-over-ranks
  reductions; the two maxes can come from different ranks). Wall time is the
  primary, exact metric; the split is indicative only.
- **`rma`/`am` are the *naive* per-edge one-sided formulation** — the natural way
  to write these push algorithms one-sided, but not the only way. A batched-RMA
  variant (aggregate contributions per target, then one `Accumulate` of a vector
  per neighbor) should close much of the gap; it is a worthwhile future variant
  (logged in HYPOTHESES). As-is, the comparison fairly characterizes the
  *straightforward* one-sided implementations.
- 3 graphs, one node — a characterization, not a universal law.

## One-line takeaway
For these push-style graph algorithms run intra-node, **batch your communication**:
plain nonblocking Alltoallv (`p2p`) is the robust winner; neighbor collectives tie
it; naive per-edge one-sided RMA/active-messages are 1–3 orders of magnitude worse,
and call-site profiling shows it's the millions of tiny flushed RMA ops + drain
barriers that cost — most acutely over TCP loopback.
