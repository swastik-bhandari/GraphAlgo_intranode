# NCCI 2026 revision: what to run

These files add the experiments the reviewer asked for. Copy them over your
GraphAlgo_intranode checkout (same paths). Nothing that produced the original
results is changed, apart from the registrations listed below.

## New and changed files

| File | What it is |
|---|---|
| `src/pagerank_rma_batched.cpp` | new: batched one-sided PageRank (one `MPI_Put` per destination per iteration) |
| `src/pagerank_p2p_peredge.cpp` | new: per-edge two-sided PageRank (one `Isend`/`Irecv` per remote edge) |
| `harness/serial_bench.cpp` | new: times the serial oracles (1 core, no MPI) |
| `scripts/run_revision.sh` | new: runs everything below, writes `results/revision.csv` |
| `scripts/make_revision_figures.py` | new: 2x2 figure, scaling figure with serial line, all numbers for the paper |
| `include/distributed_pagerank.hpp` | 2 new declarations |
| `harness/benchmark.cpp` | `--model rma_batched` and `--model p2p_peredge` |
| `tests/test_pagerank.cpp` | the 2 new variants are selectable |
| `CMakeLists.txt` | builds the 2 new sources and `serial_bench`; adds 2 correctness tests |

The two new variants passed the serial-oracle check at 1, 2, 3, 4 and 6 ranks
on `data/test_directed.mtx` and on a 20,000-vertex random directed graph (built
and tested here against Open MPI, because the MPICH in that sandbox could not
launch more than one rank). Your own `ctest` run in step 2 checks them again on
your MPICH builds.

## Steps (about 1 hour, mostly waiting)

```bash
cd GraphAlgo_intranode
# 1. performance governor (needs sudo)
sudo cpupower frequency-set -g performance
# 2. rebuild both MPICH builds and check the new variants
cmake --build build -j && cmake --build build-ucx -j
(cd build-ucx && ctest -R pagerank)
# 3. run the revision experiments (rebuilds again, runs ctest, then ~45-70 min)
scripts/run_revision.sh
# 4. optional: make the figures yourself
python3 scripts/make_revision_figures.py
```

Then send back **`results/revision.csv`** and **`results/revision_meta.txt`**.
Those two files are all that is needed to fill every red `[ ]` in the paper.

If `cmake --build build` complains that `serial_bench` or the new sources are
unknown, re-run the configure step once: `cmake -S . -B build` (and the same
for `build-ucx` with its `-DMPI_*` options from SESSION_NOTES.md).

Restore the governor afterwards if you like: `sudo cpupower frequency-set -g powersave`.
