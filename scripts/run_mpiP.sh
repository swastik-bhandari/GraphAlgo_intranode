#!/usr/bin/env bash
#
# Run the mpiP-profiled benchmark with ASLR disabled.
#
# mpiP's collector (rank 0) resolves every rank's call-site addresses against
# its OWN process image. The benchmark exe is non-PIE (fixed addresses, shared
# across ranks), but shared libraries (libmpich, libmpiP) are ASLR-randomized
# per process, so without this the non-collector ranks' call sites land at
# addresses the collector can't resolve and show up as [unknown]. `setarch -R`
# disables ASLR so all ranks share identical mappings and every call site
# resolves to file:line and aggregates across ranks.
#
# Usage:  NP=4 scripts/run_mpiP.sh --algorithm pagerank --model rma --graph data/test_directed.mtx
# All arguments are forwarded to ./build-mpip/benchmark. The mpiP report is
# written to results/benchmark.<n>.<pid>.<x>.mpiP at MPI_Finalize.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
NP="${NP:-4}"
BIN="$ROOT/build-mpip/benchmark"
[ -x "$BIN" ] || { echo "missing $BIN — build with: cmake -S . -B build-mpip -DUSE_MPIP=ON && cmake --build build-mpip -j" >&2; exit 1; }
exec setarch "$(uname -m)" -R mpirun -np "$NP" "$BIN" "$@"
