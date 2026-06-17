# Session notes — resume point (2026-06-17)

Working state for the **intra-node MPI communication-model study**. Read this +
`CLAUDE.md` to resume. Everything below is REAL/measured — no synthetic timing
data. SSSP edge weights are the only synthetic element (deterministic
`edge_weight(u,v)`, documented; doesn't affect timing validity).

## Project status (algorithms)
All committed and correct on BOTH transports (np 2/3/4/6, all 4 comm-models):
- BFS, PageRank, SSSP × {p2p, rma, neighbor, am}. Serial oracles in `serial/`.
- Benchmark harness (`harness/benchmark.cpp`), PMPI comm-timer shim, mpiP
  call-site profiling (ch3:sock build only so far), results aggregator
  (`scripts/aggregate_results.py`) + plots.
- NOT yet done: Connected Components, Triangle Counting (deferred — finish the
  intra-node study first).

## The pivot we're mid-way through: honest intra-node study
Decision (user): reframe from "single-node = NOT VALID" to a **legitimate
intra-node study**, scoped honestly (valid for this node/transport; does NOT
generalize to multi-node RDMA). The MPI transport is THE experimental variable.

### Hardware (this machine)
- AMD Ryzen 5 7535HS: **6 physical cores**, 12 SMT threads, 1 NUMA node, 14 GB RAM.
- Governor currently `powersave` (variable freq) → for clean timing run:
  `sudo cpupower frequency-set -g performance` (user must run; needs sudo).
- Use ranks ∈ {2,4,6} pinned to physical cores; NEVER >6 (avoids SMT/oversubscribe).

### Two MPI transports (both installed, separable by wrapper)
| Transport | Wrappers | Run with | Notes |
|---|---|---|---|
| ch3:sock (MPICH 4.2.3, /usr/local) | `mpicc` `mpicxx` | `mpirun` | TCP loopback; project default; mpiP built against this |
| ch4:ucx (MPICH 4.3.2, system pkg) | `mpicc.mpich` `mpicxx.mpich` | `mpirun.mpich --bind-to core` | UCX shared-memory; modern/representative |

### Build dirs (all gitignored)
- `build/`        — ch3:sock, PMPI shim (default). `cmake -S . -B build`
- `build-mpip/`   — ch3:sock + mpiP call-site profiling. `-DUSE_MPIP=ON`
- `build-ucx/`    — ch4:ucx. `cmake -S . -B build-ucx -DMPI_C_COMPILER=/usr/bin/mpicc.mpich -DMPI_CXX_COMPILER=/usr/bin/mpicxx.mpich`

### Real datasets (data/, gitignored; re-download from SuiteSparse)
- `delaunay_n15.mtx` — mesh (32768 v, ~98k undirected edges), planar/regular
- `luxembourg_osm.mtx` — road (114599 v), high diameter, low degree (BFS/SSSP slow: many rounds)
- `email-Enron.mtx` — social (36692 v, ~184k edges), skewed degree
- All validated: distributed == serial for all 12 combos on both transports.

## KEY BUG FIXED THIS SESSION (commit 2f2fb2d)
ch4:ucx exposed real correctness bugs ch3:sock masked: passing the address of a
loop-local to a lazily-completing one-sided op (origin buffer read at fence/flush
holds a later iteration's value).
- `sssp_rma.cpp`, `pagerank_rma.cpp`: stage values in an `outbox` vector before
  the epoch, Accumulate from there.
- `bfs_am.cpp`: added `MPI_Win_flush_local` after the Put.
Lesson: a second transport is a correctness oracle, not just a perf variable.

## Open tasks (TaskList ids)
**INTRA-NODE STUDY COMPLETE (2026-06-17).** Full sweep done (216 cells, 0 fails);
write-up in `results/FINDINGS.md` (committed b28399d). Headline: batched models
(p2p, neighbor) beat per-element one-sided (rma, am) by 1-3 orders of magnitude
intra-node; mpiP shows am = 5.8M flushed RMA ops/run. 4 build dirs: build
(sock/shim), build-ucx (ucx/shim), build-mpip (sock/mpiP), build-ucx-mpip
(ucx/mpiP). mpiP-ucx at third_party/mpiP-ucx/install. Regenerate results:
`TRIALS=6 WARMUP=1 scripts/run_sweep.sh`.

REMAINING PROJECT WORK (not the study):
- Optional: re-run close p2p-vs-neighbor cells on `performance` governor (sudo).
- Optional future variant: batched-RMA (HYPOTHESES H-003).
- Connected Components, then Triangle Counting (same pattern as SSSP: serial
  oracle + 4 comm-models + per-variant correctness test; harness + mpiP pick
  them up for free). Then the cross-algorithm decision matrix is already produced
  by the aggregator.

1. ✅ Real datasets
2. ✅ Build against ch4:ucx
3. ⬜ Rebuild mpiP for ch4:ucx (system MPICH has Fortran → mpif.h issue gone;
   re-check partitioned-const; parameterize `scripts/build_mpiP.sh` for the wrapper)
4. 🔄 IN PROGRESS — measurement hygiene + variance. DONE so far in `benchmark.cpp`:
   added `mpi_transport()` (parses "MPICH Device:"); CSV now has columns
   `...,graph,vertices,edges,ranks,mpi,transport,single_node,trial,total_s,comm_s,compute_s,comm_pct`.
   STILL TODO: finish startup-banner print of transport; rebuild all build dirs;
   rework `scripts/run_sweep.sh` (both transports via mpirun vs mpirun.mpich,
   `--bind-to core`, ranks {2,4,6}, real graphs, ~10-15 trials/2-3 warmup, write a
   sidecar `results/run_meta.txt` with governor/turbo/CPU/date/binding); add
   stddev/CV (coefficient of variation) + transport dimension to
   `scripts/aggregate_results.py`.
5. ⬜ Reframe scope: change aggregator watermark from "NOT VALID" to
   "INTRA-NODE SCOPE — does not generalize to multi-node RDMA"; update CLAUDE.md
   RULE 2 framing; keep the no-extrapolation guard. Update HYPOTHESES intro.
6. ⬜ Run the full real sweep (transport × algo × model × ranks × graph), pinned,
   idle machine (likely background; road+SSSP are slow). Aggregate → per-transport
   scoped decision matrices + transport-comparison plot + mpiP call-site
   explanation. Write up honestly (weak-but-true is fine).

## Quick correctness re-check command
```
for b in "mpirun build" "mpirun.mpich\ --bind-to\ core build-ucx"; do set -- $b; \
 for t in bfs pagerank sssp; do for v in p2p rma neighbor am; do \
  $1 -np 4 ./$2/test_$t --graph data/email-Enron.mtx --variant $v 2>&1|grep -oE 'PASS|FAIL'|tail -1; \
 done; done; done
```

## Non-negotiables (from CLAUDE.md + user)
1. Correctness before performance (distributed == serial first). 2. Everything
real/validated/justified — weak-but-true OK, no fabrication. 3. Scope claims to
intra-node; never extrapolate to RDMA clusters.
