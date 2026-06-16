#!/usr/bin/env python3
"""Aggregate benchmark trials into a summary, a decision matrix, and plots.

Reads the raw per-trial CSV written by the benchmark driver
(`results/bench.csv` by default) and produces, under `results/generated/`:

  summary.csv          per (algorithm, model, graph, ranks): trials + wall-time
                       min/median/mean and mean comm/compute split
  decision_matrix.md   median wall time as algorithm×graph (rows) vs model
                       (cols), with the winning model flagged per row
  plots/wall_by_model.png       grouped bars: median wall time per model
  plots/comm_compute.png        stacked bars: comm vs compute per algo/model

RULE 2 (CLAUDE.md): single-node timings are NOT valid results — on one host the
RDMA interconnect under study is absent and the four communication models
collapse together. If ANY input row has single_node=1, every artifact is hard
watermarked "MECHANISM CHECK — NOT VALID (RULE 2)". The decision matrix is only
a real result when built from multi-node (single_node=0) cluster data.

Usage:
  python3 scripts/aggregate_results.py [--csv results/bench.csv] [--out results/generated]
"""
import argparse
import os
import sys

import matplotlib

matplotlib.use("Agg")  # headless
import matplotlib.pyplot as plt
import numpy as np
import pandas as pd

WATERMARK = "MECHANISM CHECK — NOT VALID (RULE 2)"


def load(csv_path):
    if not os.path.exists(csv_path):
        sys.exit(f"no CSV at {csv_path} — run the benchmark first "
                 f"(mpirun -np N ./build/benchmark ...)")
    # Line 1 is a '#' comment banner; the real header is line 2.
    df = pd.read_csv(csv_path, comment="#")
    if df.empty:
        sys.exit(f"{csv_path} has a header but no trial rows")
    df["graph"] = df["graph"].map(os.path.basename)
    return df


def summarize(df):
    g = df.groupby(["algorithm", "model", "graph", "ranks"], as_index=False)
    s = g.agg(
        trials=("total_s", "size"),
        wall_min=("total_s", "min"),
        wall_median=("total_s", "median"),
        wall_mean=("total_s", "mean"),
        comm_mean=("comm_s", "mean"),
        compute_mean=("compute_s", "mean"),
    )
    denom = (s["comm_mean"] + s["compute_mean"]).replace(0, np.nan)
    s["comm_pct"] = (100 * s["comm_mean"] / denom).round(1)
    return s.sort_values(["algorithm", "graph", "ranks", "model"])


def stamp(fig, watermark):
    if watermark:
        fig.text(0.5, 0.5, WATERMARK, fontsize=20, color="red", alpha=0.18,
                 ha="center", va="center", rotation=20, weight="bold",
                 transform=fig.transFigure)


def plot_wall_by_model(s, out_dir, watermark):
    models = ["p2p", "rma", "neighbor", "am"]
    keys = s[["algorithm", "graph"]].drop_duplicates().values.tolist()
    labels = [f"{a}\n{g}" for a, g in keys]
    x = np.arange(len(keys))
    w = 0.2
    fig, ax = plt.subplots(figsize=(max(7, 1.6 * len(keys)), 4.5))
    for i, m in enumerate(models):
        ys = []
        for a, g in keys:
            row = s[(s.algorithm == a) & (s.graph == g) & (s.model == m)]
            ys.append(row["wall_median"].iloc[0] if not row.empty else np.nan)
        ax.bar(x + (i - 1.5) * w, ys, w, label=m)
    ax.set_xticks(x)
    ax.set_xticklabels(labels, fontsize=8)
    ax.set_ylabel("median wall time (s)")
    ax.set_yscale("log")
    ax.set_title("Median wall time per communication model"
                 + ("  [single-node: mechanism only]" if watermark else ""))
    ax.legend(title="model", ncol=4, fontsize=8)
    stamp(fig, watermark)
    fig.tight_layout()
    p = os.path.join(out_dir, "plots", "wall_by_model.png")
    fig.savefig(p, dpi=120)
    plt.close(fig)
    return p


def plot_comm_compute(s, out_dir, watermark):
    rows = s.sort_values(["algorithm", "graph", "model"])
    labels = [f"{r.algorithm}/{r.model}\n{r.graph}" for r in rows.itertuples()]
    x = np.arange(len(rows))
    fig, ax = plt.subplots(figsize=(max(8, 0.6 * len(rows)), 4.5))
    ax.bar(x, rows["comm_mean"], 0.6, label="comm", color="#d1495b")
    ax.bar(x, rows["compute_mean"], 0.6, bottom=rows["comm_mean"],
           label="compute", color="#30638e")
    ax.set_xticks(x)
    ax.set_xticklabels(labels, rotation=90, fontsize=7)
    ax.set_ylabel("mean time per run (s)")
    ax.set_title("Communication vs computation"
                 + ("  [single-node: mechanism only]" if watermark else ""))
    ax.legend()
    stamp(fig, watermark)
    fig.tight_layout()
    p = os.path.join(out_dir, "plots", "comm_compute.png")
    fig.savefig(p, dpi=120)
    plt.close(fig)
    return p


def decision_matrix_md(s, watermark, mpi):
    models = ["p2p", "rma", "neighbor", "am"]
    lines = ["# Decision matrix — winning communication model", ""]
    if watermark:
        lines += [
            "> ⚠️ **MECHANISM CHECK — NOT VALID (RULE 2).** This was built from "
            "single-node data (`single_node=1`): the RDMA interconnect under "
            "study is absent and the four models collapse together. The numbers "
            "below validate the *pipeline*, not model rankings. A real decision "
            "matrix requires multi-node cluster data.", ""]
    lines += [f"MPI: `{mpi}`  ·  cell = median wall time (s), **bold** = fastest "
              "model for that row.", "",
              "| algorithm | graph | ranks | " + " | ".join(models)
              + " | winner |",
              "|---|---|---|" + "---|" * (len(models) + 1)]
    for (a, g, r), grp in s.groupby(["algorithm", "graph", "ranks"]):
        cells, best_m, best_v = {}, None, np.inf
        for m in models:
            row = grp[grp.model == m]
            v = row["wall_median"].iloc[0] if not row.empty else np.nan
            cells[m] = v
            if not np.isnan(v) and v < best_v:
                best_v, best_m = v, m
        rendered = []
        for m in models:
            v = cells[m]
            txt = "—" if np.isnan(v) else f"{v:.2e}"
            rendered.append(f"**{txt}**" if m == best_m else txt)
        lines.append(f"| {a} | {g} | {r} | " + " | ".join(rendered)
                     + f" | {best_m or '—'} |")
    return "\n".join(lines) + "\n"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--csv", default="results/bench.csv")
    ap.add_argument("--out", default="results/generated")
    a = ap.parse_args()

    df = load(a.csv)
    watermark = bool((df["single_node"] == 1).any())
    mpi = str(df["mpi"].iloc[0])

    os.makedirs(os.path.join(a.out, "plots"), exist_ok=True)
    s = summarize(df)
    s.to_csv(os.path.join(a.out, "summary.csv"), index=False)
    with open(os.path.join(a.out, "decision_matrix.md"), "w") as f:
        f.write(decision_matrix_md(s, watermark, mpi))
    p1 = plot_wall_by_model(s, a.out, watermark)
    p2 = plot_comm_compute(s, a.out, watermark)

    print(f"rows: {len(df)} trials -> {len(s)} (algo,model,graph,ranks) groups")
    if watermark:
        print("!! single-node data: ALL artifacts watermarked NOT VALID (RULE 2)")
    for p in [os.path.join(a.out, "summary.csv"),
              os.path.join(a.out, "decision_matrix.md"), p1, p2]:
        print("  wrote", p)


if __name__ == "__main__":
    main()
