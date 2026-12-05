#!/usr/bin/env bash
#
# NCCI 2026 revision experiments. Run on the SAME laptop as the original sweep.
#
#   1. sudo cpupower frequency-set -g performance      (once, before running)
#   2. scripts/run_revision.sh                          (~45-70 min)
#   3. send results/revision.csv and results/revision_meta.txt back
#
# What it measures (all written to results/revision.csv, same columns as
# results/bench.csv):
#   A. 2x2 design, PageRank: {p2p, p2p_peredge, rma_batched, rma}
#      x 3 graphs x ranks {2,4,6} x both transports.            (reviewer pt 3)
#      p2p and rma are re-measured here under the performance governor, so
#      comparing them with the original powersave sweep is the governor check.
#                                                                (reviewer pt 1)
#   B. Fig. 1 configuration (PageRank, email-Enron, 6 ranks) for neighbor and am
#      under the performance governor, completing the governor check.
#   C. Serial baselines: serial BFS / PageRank / SSSP on the 3 graphs (1 core).
#                                                                (reviewer pt 2)
#
# Trials: WARMUP=1 untimed + TRIALS=6 timed, of which the aggregator drops the
# first timed trial, exactly as in the original sweep.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; cd "$ROOT"

TRIALS="${TRIALS:-6}"; WARMUP="${WARMUP:-1}"
RANKS="${RANKS:-2 4 6}"
GRAPHS="${GRAPHS:-delaunay_n15 email-Enron luxembourg_osm}"
OUT="${OUT:-results/revision.csv}"

declare -A T=( [sock]="build|mpirun" [ucx]="build-ucx|mpirun.mpich" )

gov="$(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor 2>/dev/null || echo n/a)"
if [ "$gov" != "performance" ]; then
  echo "WARNING: CPU governor is '$gov', not 'performance'."
  echo "         Run:  sudo cpupower frequency-set -g performance"
  echo "         (Ctrl-C now to fix it, or wait 10 s to continue anyway.)"
  sleep 10
fi

# --- rebuild both transports so the new variants + serial_bench exist ----
for lbl in sock ucx; do
  IFS='|' read -r bdir launch <<<"${T[$lbl]}"
  [ -d "$bdir" ] || { echo "missing build dir $bdir (see SESSION_NOTES.md)" >&2; exit 1; }
  cmake --build "$bdir" -j >/dev/null
done
# correctness first: the new variants must match the serial oracle
(cd build-ucx && ctest -R 'pagerank_(rma_batched|p2p_peredge)' --output-on-failure)

mkdir -p results
{
  echo "# revision_meta (generated $(date -Iseconds))"
  echo "host: $(hostname)"
  echo "cpu: $(lscpu | awk -F: '/Model name/{gsub(/^ +/,"",$2);print $2;exit}')"
  echo "governor: $gov"
  for c in 0 1 2 3 4 5; do
    printf "cpu%s_max_MHz: %s\n" "$c" "$(cat /sys/devices/system/cpu/cpu$c/cpufreq/scaling_max_freq 2>/dev/null || echo n/a)"
  done
  echo "trials: $TRIALS  warmup: $WARMUP  ranks: $RANKS"
  echo "graphs: $GRAPHS"
} > results/revision_meta.txt
cat results/revision_meta.txt; echo

rm -f "$OUT"
run() {  # lbl algo model np graph
  IFS='|' read -r bdir launch <<<"${T[$1]}"
  local bind=""; [ "$1" = ucx ] && bind="--bind-to core"
  echo ">> $1  $2/$3  np=$4  $5"
  $launch $bind -np "$4" "$bdir/benchmark" --algorithm "$2" --model "$3" \
    --graph "data/$5.mtx" --warmup "$WARMUP" --trials "$TRIALS" --out "$OUT" \
    >/dev/null 2>&1 || echo "   FAILED"
}

# A. 2x2 design (PageRank)
for lbl in ucx sock; do
  for graph in $GRAPHS; do
    for np in $RANKS; do
      for model in p2p rma_batched p2p_peredge rma; do
        run "$lbl" pagerank "$model" "$np" "$graph"
      done
    done
  done
done

# B. Fig. 1 configuration, remaining models, performance governor
for lbl in ucx sock; do
  for model in neighbor am; do run "$lbl" pagerank "$model" 6 email-Enron; done
done

# C. serial baselines
for graph in $GRAPHS; do
  for algo in bfs pagerank sssp; do
    echo ">> serial  $algo  $graph"
    build/serial_bench --algorithm "$algo" --graph "data/$graph.mtx" \
      --warmup "$WARMUP" --trials "$TRIALS" --out "$OUT" >/dev/null
  done
done

echo; echo "done -> $OUT  (send this file and results/revision_meta.txt)"
