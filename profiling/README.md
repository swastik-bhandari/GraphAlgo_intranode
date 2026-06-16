# Call-site-resolved MPI profiling (Phase 8) — LLNL mpiP

Profiling is the project's differentiator (CLAUDE.md RULE 4): it turns raw timings
into an *explanatory* characterization by attributing communication cost to each
MPI call site (`file:line`) per communication model. We use
[LLNL mpiP](https://github.com/LLNL/mpiP), a lightweight link-time PMPI profiler.

mpiP and the Phase-7 PMPI comm-timer shim (`harness/comm_profiler.cpp`) are both
PMPI tools, so only one can intercept MPI per build:

| Build | Backend | What you get |
|-------|---------|--------------|
| `cmake -S . -B build` (default) | comm_profiler.cpp shim | one coarse comm-vs-compute number per run, in `results/bench.csv` |
| `cmake -S . -B build-mpip -DUSE_MPIP=ON` | mpiP | per-call-site MPI time (`file:line`), in `results/benchmark.*.mpiP` |

## Build

```sh
scripts/build_mpiP.sh                                  # builds third_party/mpiP/install/libmpiP.so
cmake -S . -B build-mpip -DUSE_MPIP=ON
cmake --build build-mpip --target benchmark -j
```

The whole program is compiled `-g` and linked `-no-pie` in this mode (set in
`CMakeLists.txt` under `USE_MPIP`) so PCs decode to source and load at fixed
addresses. The driver brackets the timed trials with `MPI_Pcontrol(1/0)` so the
report covers the algorithm, not graph loading or warmup, and sets
`MPIP="-f results"` so reports land in `results/`.

## Run

Always launch via the helper, which disables ASLR:

```sh
NP=4 scripts/run_mpiP.sh --algorithm pagerank --model rma --graph data/test_directed.mtx
```

**Why ASLR off:** mpiP's collector (rank 0) resolves every rank's addresses
against its own image. The exe is non-PIE, but shared libs (libmpich, libmpiP)
are randomized per process; without `setarch -R` the non-collector ranks' call
sites show as `[unknown]`. With it, all ranks resolve and aggregate by source
line (verified: unknown-address count drops to 0).

## Local mpiP adaptations (captured in `scripts/build_mpiP.sh`)

mpiP upstream does not build/serve this toolchain out of the box:
1. `--disable-mpi-partitioned` — MPICH 4.2.3's `MPI_Pready_list` takes a `const`
   array; mpiP's generated wrapper prototype clashes. We use no partitioned comm.
2. Fortran include — this MPICH is `--disable-fortran` (no `mpif.h`), but mpiP
   has one Fortran helper that includes it; we compile it against the system
   MPICH package's `mpif.h` (values irrelevant to C++-only use).
3. **Neighborhood-collective wrappers** — mpiP does **not** wrap
   `MPI_Neighbor_alltoall(v)`. Comm-model 3 *is* neighbor collectives, so without
   this its payload exchange would be invisible. We add the prototypes
   (`mpi.neighbor.protos.txt`) and regenerate the wrappers.

## Verified call-site resolution (single-node mechanism check)

All four models resolve their distinguishing MPI calls to exact source lines,
e.g. for PageRank:
- model 1 p2p: `pagerank_p2p.cpp` Alltoall / Isend / Irecv / Waitall / Allreduce
- model 2 rma: `pagerank_rma.cpp` Win_create / Win_fence / **Accumulate** / Win_free
- model 3 neighbor: `pagerank_neighbor.cpp` **Neighbor_alltoall** / **Neighbor_alltoallv**
- model 4 am: `pagerank_am.cpp` **Fetch_and_op** / **Put** / Win_flush_local / Win_lock_all

Per RULE 2, single-node mpiP runs validate the *mechanism* only — never model
rankings. Valid per-call-site comparisons require the multi-node RDMA cluster.
```
