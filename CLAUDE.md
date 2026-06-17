# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

# MPI Communication Model Comparison for Graph Algorithms

## Current status
**Graph layer + BFS + PageRank + SSSP across all 4 comm-models + config-driven
benchmark harness + mpiP call-site profiling (correctness verified; timing/profiling
mechanisms in place, no valid results yet — RULE 2).** Built so far:
- CMake build (`graphio`, `graphdist`, `algorithms` libs) + MPI smoke test (`hello_mpi`).
- Matrix Market (`.mtx`) loader, serial CSR oracle (`serial/`), and the distributed graph
  with 1D row partitioning (`graphs/`).
- `partition_check` harness: per-rank vertex/edge counts; verifies exact coverage.
- **Serial BFS** (`serial/serial_bfs.*`) and **all 4 distributed BFS comm-models**, sharing
  one harness-facing signature (`BfsVariant` in `include/distributed_bfs.hpp`), so they are
  swappable by name:
  - `src/bfs_p2p.cpp` — model 1, nonblocking p2p (Isend/Irecv; Alltoall sizes).
  - `src/bfs_rma.cpp` — model 2, one-sided RMA (per-level inbox window, MPI_Accumulate/BOR
    inside fence epochs; no size negotiation).
  - `src/bfs_neighbor.cpp` — model 3, neighborhood collectives (static dist-graph comm built
    once via MPI_Dist_graph_create_adjacent; Neighbor_alltoall(v) per level).
  - `src/bfs_am.cpp` — model 4, RMA + active messages (see resolved decision below).
  - All use Allreduce only for termination (control flow, not the payload path).
- `tests/test_bfs.cpp` (selectable via `--variant p2p|rma|neighbor|am`) asserts each model ==
  serial reference. `ctest` runs one test per model; all pass on 1/3/4 ranks.
- **Serial PageRank** (`serial/serial_pagerank.*`) and **all 4 distributed PageRank
  comm-models**, sharing `PageRankVariant` (`include/distributed_pagerank.hpp`):
  - `src/pagerank_p2p.cpp` — model 1, push contributions via Isend/Irecv (Alltoall sizes).
  - `src/pagerank_rma.cpp` — model 2, `next` accumulator in a window, MPI_Accumulate(SUM)
    inside fence epochs (PageRank's remote op is a fixed-location sum, so no handler needed).
  - `src/pagerank_neighbor.cpp` — model 3, static dist-graph comm + Neighbor_alltoall(v) per
    iteration. NOTE: guards null buffers for ranks with zero in/out neighbors (reachable on
    directed graphs; `bfs_neighbor.cpp` shares this latent edge case but the symmetric BFS
    test graph never triggers it).
  - `src/pagerank_am.cpp` — model 4, RMA + active messages (Approach B): Fetch_and_op(SUM)
    claims a mailbox slot, MPI_Put delivers a `RankMsg`, receiver drains + applies each iter.
    Mailbox sized once to incoming remote-edge count, reused per iteration.
  - Push formulation with explicit dangling-mass redistribution; `pagerank_base()` (Allreduce
    of dangling mass) is shared so every variant matches the serial formula exactly.
- `tests/test_pagerank.cpp` (`--variant`, `--damping`, `--iters`) compares the gathered rank
  vector to the serial oracle within tolerance on the **directed** graph `data/test_directed.mtx`
  (has a dangling vertex). `ctest` runs one test per model; all pass on 1/3/4 ranks (max|err|=0).
- **Serial SSSP** (`serial/serial_sssp.*`, Dijkstra oracle) and **all 4 distributed SSSP
  comm-models**, sharing `SsspVariant` (`include/distributed_sssp.hpp`). SSSP is weighted BFS:
  label-correcting Bellman-Ford with an active frontier; each variant mirrors the matching BFS
  comm-model with the discovery test replaced by a distance-improvement (MIN) test.
  - Edge weights come from `edge_weight(u,v)` (`include/edge_weight.hpp`) — deterministic from
    the two GLOBAL endpoint ids (range [1,16], symmetric), so serial and distributed agree by
    construction. Our `.mtx` test graphs are `pattern` (topology-only loader), so this is how
    SSSP becomes genuinely weighted without changing the graph layer. Integer weights => EXACT
    correctness comparison (like BFS), not tolerance (like PageRank).
  - `sssp_rma.cpp` uses MPI_Accumulate(**MPI_MIN**) into a per-vertex inbox window (the SSSP
    analogue of BFS's BOR and PageRank's SUM). `sssp_am.cpp` mailbox carries `SsspMsg{v,d}`,
    drained + MIN-applied each round. `sssp_neighbor.cpp` reuses the null-buffer guard.
- `tests/test_sssp.cpp` (`--variant`) asserts exact match vs the Dijkstra oracle on the
  symmetric test graph; `ctest` runs one test per model. All pass on 1/3/4 ranks, both graphs.

- **Benchmark harness** (`harness/benchmark.cpp`, target `benchmark`): config-driven driver
  that runs any algorithm × any comm-model and appends raw per-trial results to a CSV under
  `results/`. Config is key=value (`harness/example_bench.conf`); any key is overridable with
  `--key value` (CLI wins). Selects the variant via the existing `BfsVariant`/`PageRankVariant`
  function pointers — algorithm code is untouched (keeps the Phase-8 swap point clean).
  - Comm vs compute split WITHOUT instrumenting algorithms: `harness/comm_profiler.cpp` is a
    coarse PMPI shim (wraps the MPI calls the variants use) accumulating time-in-MPI into one
    bucket, enabled only around the measured call. `compute = total − comm`. Phase 8 (IPMPI)
    upgrades this to per-call-site resolution feeding the same CSV columns. ONE PMPI tool per
    build — the `benchmark` target links the shim; an IPMPI build links IPMPI instead.
  - RULE 2: detects single-node by hostname (robust vs MPICH `ch3:sock`, which is TCP even on
    one host) and prints a prominent NOT-VALID-RESULT warning + tags every CSV row
    `single_node=1`. `results/HYPOTHESES.md` exists for logging single-node patterns.
  - Warmup + repeated trials; records max-over-ranks (slowest-rank) total/comm/compute.
  - **Results pipeline**: `scripts/run_sweep.sh` runs the full algorithm×model sweep into
    `results/bench.csv`; `scripts/aggregate_results.py` (pandas+matplotlib) produces
    `results/generated/{summary.csv, decision_matrix.md, plots/*.png}`. If ANY input row is
    `single_node=1` the aggregator hard-watermarks every artifact "MECHANISM CHECK — NOT VALID
    (RULE 2)" and the decision matrix is pipeline-validation only. `results/generated/` is
    gitignored; a real (cluster) decision matrix is promoted out of it and committed
    deliberately. Two single-node patterns are already logged as H-001/H-002 in HYPOTHESES.md.

- **Call-site MPI profiling** (Phase 8, the differentiator) via **LLNL mpiP** — we chose
  mpiP over IPMPI (better maintained, its core feature is exactly per-call-site resolution).
  See `profiling/README.md` for the full story; key points:
  - Built from source by `scripts/build_mpiP.sh` (reproducible). Three local adaptations the
    script captures: `--disable-mpi-partitioned` (MPICH 4.2.3 const-array clash), compile
    mpiP's one Fortran helper against the system MPICH `mpif.h` (our MPICH is
    `--disable-fortran`), and **add neighborhood-collective wrappers** (mpiP omits
    `MPI_Neighbor_alltoall(v)`, which comm-model 3 needs).
  - `cmake -DUSE_MPIP=ON` (separate `build-mpip/` tree) swaps the Phase-7 PMPI shim for mpiP
    (both are PMPI tools — only one per build), compiles the whole program `-g -no-pie`, and
    the driver brackets the timed region with `MPI_Pcontrol` + sets `MPIP="-f results"`.
  - Run via `scripts/run_mpiP.sh` (uses `setarch -R` to disable ASLR; without it the mpiP
    collector can't resolve non-collector ranks' shared-lib addresses). Verified: all 8
    algorithm×model combos resolve every MPI call site to `file:line`, 0 unknown, on 4 ranks.
  - `third_party/` and `build-mpip/` are gitignored; rebuild via the scripts.

Next: **Connected Components · Triangle Counting** — each one prompt, same pattern (serial
oracle + 4 comm-model variants + per-variant correctness test; the benchmark driver's
`run_once` and the mpiP build pick them up for free). Then generate the decision matrix from
`results/`. All correctness is single-node; valid timing/profiling *rankings* still require the
multi-node RDMA cluster (RULE 2/3).

### Loader / graph-layer assumptions (keep serial & distributed in sync)
- Input must be a **square** Matrix Market `coordinate` matrix (treated as a graph).
- **`symmetric`** symmetry => each stored `(i,j)` expands to directed edges `i→j` and `j→i`;
  `general` is taken as already-directed. Expansion happens in one place
  (`for_each_directed_edge`) so the serial oracle and distributed builder always agree.
- **Self-loops (`i==j`) are dropped**; numeric values are parsed and ignored (topology only).
- Edge ownership = owner of the **source** vertex. Neighbor lists are sorted ascending.
- Simplification: every rank reads the whole file then keeps its owned edges. Fine for the
  test graphs; parallel/striped I/O is a deferred optimization, not a correctness concern.

## What this project is
A systematic empirical comparison of MPI communication models for distributed graph
algorithms. The deliverable is a **decision matrix**: which communication model wins for
which algorithm × graph class × scale, validated by call-site-resolved MPI profiling.

This is **algorithm engineering**, not algorithm design. We implement known algorithms
with different system-level communication strategies and measure rigorously.

## The experiment matrix
**5 algorithms × 4 communication models.**

Algorithms: BFS · PageRank · SSSP · Connected Components · Triangle Counting
Communication models:
1. Nonblocking point-to-point (baseline)
2. One-sided RMA
3. Neighborhood collectives
4. RMA with active messages

Implementation order (do NOT try all at once): get **BFS + PageRank** correct and working
across all 4 models first, then expand to the remaining algorithms.

## Tech stack & build
- Language: **C++17**, MPI via an `mpicxx`-family wrapper.
- The MPI **transport is the experimental variable** (two builds, swap by wrapper):
  - ch3:sock — MPICH 4.2.3 (`/usr/local/mpich`): `mpicc`/`mpicxx`, run `mpirun`. TCP loopback.
  - ch4:ucx  — MPICH 4.3.2 (system pkg): `mpicc.mpich`/`mpicxx.mpich`, run `mpirun.mpich`. UCX shmem.
  Record transport + version with every result; both differentiate the comm-models intra-node.
- Build: **CMake**, out-of-source. `build/` (sock), `build-ucx/` (ucx, set MPI_*_COMPILER to the
  `.mpich` wrappers), `build-mpip/` (sock + mpiP). See `SESSION_NOTES.md`.
- Run (pinned): `mpirun.mpich --bind-to core -np <N> ./build-ucx/<binary> <args>`.
- Datasets: SuiteSparse (`.mtx`) — committed `data/test_*`; real graphs gitignored
  (delaunay_n15 / luxembourg_osm / email-Enron, re-fetch via SuiteSparse).

Build commands:
```
cmake -S . -B build && cmake --build build -j
ctest --test-dir build --output-on-failure                        # correctness tests
mpirun -np 4 ./build/partition_check --graph data/test_small.mtx   # graph-layer check
mpirun -np 4 ./build/test_bfs --graph data/test_small.mtx          # distributed BFS vs serial
```

## Project structure (target)
```
src/        algorithm implementations, one comm-model variant per algo
include/
graphs/     loaders (.mtx, SNAP, Graph500), distributed graph representation
harness/    driver, config parsing, timing instrumentation
profiling/  IPMPI integration (call-site resolution)
serial/     serial reference implementations (the correctness oracle)
tests/      correctness checks: distributed result == serial result
data/        small test graphs (committed) + large graphs (gitignored)
results/    raw timings + generated decision matrix
```

## NON-NEGOTIABLE RULES (read these every time)
1. **Correctness before performance.** Every distributed algorithm must produce results
   that exactly match the serial reference on small graphs before any timing work begins.
2. **This is an INTRA-NODE study; scope every timing claim to that regime.** All timing
   runs on ONE 6-core node (AMD Ryzen 5 7535HS). Results are real and valid for the
   intra-node case and the measured transports — they say nothing about multi-node behaviour
   and MUST NOT be presented as predicting an RDMA cluster. The MPI **transport is the primary
   experimental variable**: we compare ch3:sock (MPICH 4.2.3, TCP loopback) vs ch4:ucx (system
   MPICH 4.3.2, UCX shared-memory). Both genuinely differentiate the four comm-models intra-node
   (the earlier assumption that single-node collapses all differences was wrong for these
   transports). Record transport + ranks + governor + binding with every result.
   - Hygiene (non-negotiable for any number we keep): pin with `--bind-to core`; ranks ∈ {2,4,6}
     only (6 physical cores — never oversubscribe onto SMT siblings); `performance` governor;
     idle machine; ≥10 trials + warmup; report the coefficient of variation, and treat any
     "win" smaller than the CV as a tie. A pattern worth chasing but not yet trusted goes in
     `results/HYPOTHESES.md`.
3. **Do NOT extrapolate intra-node results to multi-node RDMA.** A real cluster (InfiniBand /
   EFA class) is a *different* regime; the intra-node winner may not hold there. If/when cluster
   access exists, re-run the same sweep and compare — don't assume. Say "intra-node" in every
   methodology/result sentence.
4. **Profiling is the differentiator.** Call-site-resolved MPI profiling (IPMPI) is what
   turns this from "numbers" into "explanatory characterization." Treat it as a first-class
   feature, not an afterthought.

## Decisions still open (flag, don't silently assume)
- Graph partitioning scheme: start with **1D row partitioning** (simplest, standard for BFS
  and PageRank); revisit 2D later if needed.

## Decisions resolved (record, don't reopen without reason)
- **"RMA with active messages" (comm-model 4) = Approach B, level-synchronous** (decided
  2026-06-15). One-sided RMA is the transport: a sender claims a mailbox slot on the owner
  with MPI_Fetch_and_op(SUM), then MPI_Puts the payload (passive target, lock_all + flush);
  the owner drains its mailbox each level and runs a software handler (the "active" part).
  Mailbox capacity is bounded exactly by incoming remote-edge count (computed once via an
  Alltoall at setup). Barriers/Allreduce do level sync + termination only.
  - Rejected: (A) two-sided AM emulation — wire behavior ≈ model-1 baseline, dilutes the
    comparison; would only be a relabeled fallback. (C) external AM runtime (GASNet/Charm++)
    — measures non-MPI transport, out of scope.
  - Follow-up for the cluster: a fully *asynchronous* AM variant is more natural to the
    model but breaks apples-to-apples comparison; log any async findings in
    `results/HYPOTHESES.md`, don't silently switch.

## Conventions
- Each algorithm exposes the same harness-facing interface so the driver can swap
  comm-model variants without changing benchmark code.
- Timing: measure communication and computation separately; record per-call-site where possible.
- Keep large graph files out of git.
