#!/usr/bin/env python3
"""Intra-node characterization analyses (CLAUDE.md RULE 2/3 scope).

Produces, from existing artifacts only (no re-timing):
  1. Structural metrics per graph: max degree, Gini of degree distribution,
     mean/median degree, vertices/edges. Degrees account for the loader's
     symmetric expansion (each stored i!=j edge -> deg[i] and deg[j]).
  2. Q3 crossover: median wall per (algo,model,graph,ranks,transport); for each
     (algo,ranks,transport) graphs ordered by a structural metric, winner per
     graph, and any change-of-winner ("crossover").
  3. Q1 ratio side: ch3:sock / ch4:ucx median-wall ratio per config (joined to
     message/byte counts later by analyze_regression.py).

All numbers are INTRA-NODE on one 6-core node; they characterize this node and
the two measured transports only and do not predict multi-node RDMA behaviour.
"""
import csv
import statistics
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DATA = ROOT / "data"
GRAPHS = ["delaunay_n15", "email-Enron", "luxembourg_osm"]


def degrees(mtx_path):
    """Return list of per-vertex (out==in, symmetric) degrees."""
    deg = {}
    with open(mtx_path) as f:
        # skip comment lines
        line = f.readline()
        while line.startswith("%"):
            line = f.readline()
        # dimension line: rows cols nnz
        # (already in `line`)
        for line in f:
            line = line.strip()
            if not line:
                continue
            parts = line.split()
            i, j = int(parts[0]), int(parts[1])
            if i == j:  # self-loop dropped by loader
                continue
            # symmetric expansion: both directions
            deg[i] = deg.get(i, 0) + 1
            deg[j] = deg.get(j, 0) + 1
    return list(deg.values())


def gini(xs):
    """Gini coefficient of a non-negative distribution."""
    xs = sorted(xs)
    n = len(xs)
    s = sum(xs)
    if s == 0 or n == 0:
        return 0.0
    cum = 0.0
    for idx, x in enumerate(xs, start=1):
        cum += idx * x
    # G = (2*sum(i*x_i)/(n*sum(x))) - (n+1)/n
    return (2.0 * cum) / (n * s) - (n + 1.0) / n


def structural_metrics():
    rows = {}
    for g in GRAPHS:
        p = DATA / f"{g}.mtx"
        if not p.exists():
            print(f"  (skip {g}: file missing)", file=sys.stderr)
            continue
        d = degrees(p)
        rows[g] = {
            "n": len(d),
            "edges_dir": sum(d),  # directed edge count after expansion
            "max_deg": max(d),
            "mean_deg": statistics.mean(d),
            "median_deg": statistics.median(d),
            "gini": gini(d),
        }
    return rows


def load_bench(csv_path):
    """median wall per (algo,model,graph,ranks,transport). graph -> short name."""
    cells = {}
    with open(csv_path) as f:
        for line in f:
            if line.startswith("#") or line.startswith("timestamp"):
                continue
            r = next(csv.reader([line]))
            (_ts, algo, model, graph, _v, _e, ranks, _mpi, transport,
             _sn, trial, total_s, *_rest) = r
            g = Path(graph).stem
            key = (algo, model, g, int(ranks), transport)
            cells.setdefault(key, []).append(float(total_s))
    return {k: statistics.median(v) for k, v in cells.items()}


def main():
    bench_csv = ROOT / "results" / "bench.csv"
    out_dir = ROOT / "results" / "generated"
    out_dir.mkdir(parents=True, exist_ok=True)

    # --- 1. structural metrics ------------------------------------------
    struct = structural_metrics()
    print("\n=== Structural metrics (symmetric-expanded degrees) ===")
    print(f"{'graph':16} {'n':>8} {'edges_dir':>10} {'max_deg':>8} "
          f"{'mean_deg':>8} {'med_deg':>7} {'gini':>6}")
    for g, m in struct.items():
        print(f"{g:16} {m['n']:>8} {m['edges_dir']:>10} {m['max_deg']:>8} "
              f"{m['mean_deg']:>8.2f} {m['median_deg']:>7.0f} {m['gini']:>6.3f}")

    with open(out_dir / "graph_structure.csv", "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["graph", "n", "edges_dir", "max_deg", "mean_deg",
                    "median_deg", "gini"])
        for g, m in struct.items():
            w.writerow([g, m["n"], m["edges_dir"], m["max_deg"],
                        f"{m['mean_deg']:.4f}", m["median_deg"],
                        f"{m['gini']:.6f}"])

    if not bench_csv.exists():
        print("no bench.csv; skipping crossover/ratio", file=sys.stderr)
        return
    cells = load_bench(bench_csv)

    # --- 2. Q3 crossover ------------------------------------------------
    models = ["p2p", "rma", "neighbor", "am"]
    algos = sorted({k[0] for k in cells})
    ranks_set = sorted({k[3] for k in cells})
    transports = sorted({k[4] for k in cells})

    for metric in ("max_deg", "gini"):
        order = sorted(struct, key=lambda g: struct[g][metric])
        print(f"\n=== Q3 crossover — graphs ordered by {metric} "
              f"({' < '.join(order)}) ===")
        for algo in algos:
            for transport in transports:
                for ranks in ranks_set:
                    line = []
                    winners = []
                    for g in order:
                        vals = {m: cells.get((algo, m, g, ranks, transport))
                                for m in models}
                        present = {m: v for m, v in vals.items() if v is not None}
                        if not present:
                            continue
                        win = min(present, key=present.get)
                        winners.append(win)
                        line.append(f"{g.split('_')[0][:5]}:{win}")
                    if not winners:
                        continue
                    crossed = len(set(winners)) > 1
                    flag = "  <== CROSSOVER" if crossed else ""
                    print(f"  {algo:8} {transport:9} np={ranks}: "
                          f"{' -> '.join(line)}{flag}")

    # Detailed winner table incl. full 4-model medians, p2p-vs-neighbor margin
    print("\n=== p2p vs neighbor margin (the realistic crossover pair) ===")
    print(f"{'algo':8} {'transport':9} {'np':>2} {'graph':14} "
          f"{'p2p':>10} {'neigh':>10} {'ratio n/p':>9} winner")
    for algo in algos:
        for transport in transports:
            for ranks in ranks_set:
                for g in sorted(struct, key=lambda x: struct[x]["gini"]):
                    p = cells.get((algo, "p2p", g, ranks, transport))
                    n = cells.get((algo, "neighbor", g, ranks, transport))
                    if p is None or n is None:
                        continue
                    ratio = n / p
                    win = "p2p" if p < n else "neighbor"
                    print(f"{algo:8} {transport:9} {ranks:>2} {g:14} "
                          f"{p:>10.3e} {n:>10.3e} {ratio:>9.2f} {win}")

    # --- 3. Q1 ratio side ----------------------------------------------
    print("\n=== Q1: sock/ucx wall ratio per config (loopback penalty) ===")
    ratio_rows = []
    configs = sorted({(k[0], k[1], k[2], k[3]) for k in cells})
    for (algo, model, g, ranks) in configs:
        sock = cells.get((algo, model, g, ranks, "ch3:sock"))
        ucx = cells.get((algo, model, g, ranks, "ch4:ucx"))
        if sock is None or ucx is None or ucx == 0:
            continue
        ratio_rows.append((algo, model, g, ranks, sock, ucx, sock / ucx))
    ratio_rows.sort(key=lambda r: r[6], reverse=True)
    with open(out_dir / "sock_ucx_ratio.csv", "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["algo", "model", "graph", "ranks", "sock_s", "ucx_s",
                    "sock_over_ucx"])
        for row in ratio_rows:
            w.writerow([row[0], row[1], row[2], row[3],
                        f"{row[4]:.6e}", f"{row[5]:.6e}", f"{row[6]:.4f}"])
    print(f"  wrote {out_dir/'sock_ucx_ratio.csv'} "
          f"({len(ratio_rows)} configs)")
    print(f"  ratio range: {min(r[6] for r in ratio_rows):.2f} .. "
          f"{max(r[6] for r in ratio_rows):.2f}")
    print("  top 5 loopback penalties:")
    for row in ratio_rows[:5]:
        print(f"    {row[0]:8} {row[1]:8} {row[2]:14} np={row[3]} "
              f"-> {row[6]:.1f}x")


if __name__ == "__main__":
    main()
