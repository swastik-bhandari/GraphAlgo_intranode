#!/usr/bin/env bash
#
# Run a full algorithm x comm-model sweep into results/bench.csv, then aggregate.
# Single-node by default => the output is a MECHANISM CHECK, NOT valid results
# (CLAUDE.md RULE 2); the aggregator watermarks it accordingly.
#
# Usage:  NP=4 TRIALS=5 scripts/run_sweep.sh
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
BIN=build/benchmark
NP="${NP:-4}"
TRIALS="${TRIALS:-5}"
WARMUP="${WARMUP:-2}"
OUT="${OUT:-results/bench.csv}"

[ -x "$BIN" ] || { echo "build first: cmake -S . -B build && cmake --build build -j" >&2; exit 1; }
rm -f "$OUT"

# graph per algorithm: directed (with dangling vertex) for PageRank, symmetric
# otherwise. Extend here as more algorithms land.
for algo in bfs pagerank sssp; do
  graph=$([ "$algo" = pagerank ] && echo data/test_directed.mtx || echo data/test_small.mtx)
  for model in p2p rma neighbor am; do
    echo ">> $algo / $model"
    mpirun -np "$NP" "$BIN" --algorithm "$algo" --model "$model" \
      --graph "$graph" --warmup "$WARMUP" --trials "$TRIALS" --out "$OUT" \
      >/dev/null 2>&1
  done
done

echo "raw trials -> $OUT"
python3 scripts/aggregate_results.py --csv "$OUT"
