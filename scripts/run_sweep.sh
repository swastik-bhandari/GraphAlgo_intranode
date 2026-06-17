#!/usr/bin/env bash
#
# Intra-node study sweep: transport × algorithm × comm-model × ranks × graph.
# Writes raw per-trial rows to results/bench.csv and a sidecar results/run_meta.txt
# recording the machine state needed to interpret the numbers honestly.
#
# SCOPE (CLAUDE.md): single-node on this 6-core machine. Results are valid for
# the INTRA-NODE regime and the two transports below; they do NOT generalize to
# a multi-node RDMA cluster. The aggregator labels everything accordingly.
#
# Usage:  TRIALS=12 WARMUP=3 scripts/run_sweep.sh
#         RANKS="2 4 6"  GRAPHS="delaunay_n15 email-Enron"  scripts/run_sweep.sh
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"; cd "$ROOT"

TRIALS="${TRIALS:-12}"; WARMUP="${WARMUP:-3}"
RANKS="${RANKS:-2 4 6}"
GRAPHS="${GRAPHS:-delaunay_n15 email-Enron luxembourg_osm}"
ALGOS="${ALGOS:-bfs pagerank sssp}"
MODELS="${MODELS:-p2p rma neighbor am}"
OUT="${OUT:-results/bench.csv}"

# transport label -> "builddir|launcher". Both must exist (see SESSION_NOTES.md).
declare -A T=(
  [sock]="build|mpirun"
  [ucx]="build-ucx|mpirun.mpich"
)

for lbl in "${!T[@]}"; do
  IFS='|' read -r bdir launch <<<"${T[$lbl]}"
  [ -x "$bdir/benchmark" ] || { echo "missing $bdir/benchmark (build it first)" >&2; exit 1; }
done

# --- sidecar metadata (interpretation context) ---------------------------
mkdir -p results
{
  echo "# run_meta — context for results/bench.csv  (generated $(date -Iseconds))"
  echo "host: $(hostname)"
  echo "cpu: $(lscpu | awk -F: '/Model name/{gsub(/^ +/,"",$2);print $2;exit}')"
  echo "physical_cores: $(lscpu -p=CORE | grep -vc '^#' | head -1) ($(nproc) threads w/ SMT)"
  echo "governor: $(cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor 2>/dev/null || echo n/a)"
  echo "cur_MHz: $(awk -F: '/MHz/{gsub(/^ +/,"",$2);print $2;exit}' /proc/cpuinfo 2>/dev/null || echo n/a)"
  echo "ram: $(free -h | awk '/Mem:/{print $2}')"
  echo "binding: --bind-to core (ucx) ; ranks: $RANKS"
  echo "trials: $TRIALS  warmup: $WARMUP"
  echo "transports:"
  echo "  sock: $(mpichversion 2>/dev/null | awk -F: '/Version|Device/{gsub(/^ +/,"",$2);printf "%s ",$2}')"
  echo "  ucx:  $(mpicc.mpich -show >/dev/null 2>&1 && /usr/bin/mpichversion 2>/dev/null | awk -F: '/Version|Device/{gsub(/^ +/,"",$2);printf "%s ",$2}')"
  echo "graphs: $GRAPHS"
} > results/run_meta.txt
cat results/run_meta.txt; echo

rm -f "$OUT"
total=0
for lbl in sock ucx; do
  IFS='|' read -r bdir launch <<<"${T[$lbl]}"
  bind=""; [ "$lbl" = ucx ] && bind="--bind-to core"
  for graph in $GRAPHS; do
    for np in $RANKS; do
      for algo in $ALGOS; do
        for model in $MODELS; do
          echo ">> $lbl  $algo/$model  np=$np  $graph"
          $launch $bind -np "$np" "$bdir/benchmark" \
            --algorithm "$algo" --model "$model" --graph "data/$graph.mtx" \
            --warmup "$WARMUP" --trials "$TRIALS" --out "$OUT" >/dev/null 2>&1 \
            && total=$((total+1)) || echo "   FAILED (skipped)"
        done
      done
    done
  done
done

echo; echo "completed $total benchmark invocations -> $OUT"
python3 scripts/aggregate_results.py --csv "$OUT" || true
