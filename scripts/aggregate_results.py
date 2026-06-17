#!/usr/bin/env python3
"""Aggregate intra-node benchmark trials into a summary, per-transport decision
matrices, and plots.

Reads the raw per-trial CSV from the benchmark driver (`results/bench.csv`) and
writes, under `results/generated/`:

  summary.csv            per (transport, algorithm, model, graph, ranks):
                         trials + wall min/median/mean/std + CV + comm/compute
  decision_matrix.md     per transport, median wall as algorithm×graph (rows)
                         vs model (cols) at the largest rank count, winner
                         flagged, with the runner-up gap and CV so the reader
                         can judge whether a "win" is within noise
  plots/wall_by_model_<transport>.png   grouped bars, median wall per model
  plots/transport_compare.png           sock vs ucx wall per algorithm/model
  plots/scaling.png                     wall vs ranks per model

SCOPE (CLAUDE.md): this is an INTRA-NODE study on one multicore host. Results
are real and valid FOR THAT REGIME and the measured transports; they do NOT
generalize to a multi-node RDMA cluster. Every artifact carries that scope note.
All timings are real MPI_Wtime measurements (no synthetic data).
"""
import argparse
import os
import sys

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
import pandas as pd

SCOPE = ("INTRA-NODE STUDY (one 6-core node) — valid for this node + the measured "
         "transports; does NOT generalize to multi-node RDMA clusters.")
MODELS = ["p2p", "rma", "neighbor", "am"]


def load(csv_path):
    if not os.path.exists(csv_path):
        sys.exit(f"no CSV at {csv_path} — run scripts/run_sweep.sh first")
    df = pd.read_csv(csv_path, comment="#")
    if df.empty:
        sys.exit(f"{csv_path} has no trial rows")
    df["graph"] = df["graph"].map(lambda p: os.path.splitext(os.path.basename(p))[0])
    # Drop trial 0 (first timed trial still warms caches/connections a bit).
    if "trial" in df and df["trial"].max() > 0:
        df = df[df["trial"] > 0]
    return df


def summarize(df):
    g = df.groupby(["transport", "algorithm", "model", "graph", "ranks"],
                   as_index=False)
    s = g.agg(trials=("total_s", "size"),
              wall_min=("total_s", "min"),
              wall_median=("total_s", "median"),
              wall_mean=("total_s", "mean"),
              wall_std=("total_s", "std"),
              comm_mean=("comm_s", "mean"),
              compute_mean=("compute_s", "mean"))
    s["cv_pct"] = (100 * s["wall_std"] / s["wall_mean"]).round(1)
    denom = (s["comm_mean"] + s["compute_mean"]).replace(0, np.nan)
    s["comm_pct"] = (100 * s["comm_mean"] / denom).round(1)
    return s.sort_values(["transport", "algorithm", "graph", "ranks", "model"])


def scope_footer(fig):
    fig.text(0.5, 0.005, SCOPE, ha="center", va="bottom", fontsize=7,
             color="#555", wrap=True)


def plot_wall_by_model(s, transport, out_dir):
    st = s[s.transport == transport]
    if st.empty:
        return None
    ranks = sorted(st["ranks"].unique())[-1]  # largest rank count
    st = st[st.ranks == ranks]
    keys = st[["algorithm", "graph"]].drop_duplicates().values.tolist()
    labels = [f"{a}\n{g}" for a, g in keys]
    x = np.arange(len(keys)); w = 0.2
    fig, ax = plt.subplots(figsize=(max(7, 1.7 * len(keys)), 4.6))
    for i, m in enumerate(MODELS):
        ys = [st[(st.algorithm == a) & (st.graph == g) & (st.model == m)]
              ["wall_median"].pipe(lambda z: z.iloc[0] if len(z) else np.nan)
              for a, g in keys]
        ax.bar(x + (i - 1.5) * w, ys, w, label=m)
    ax.set_xticks(x); ax.set_xticklabels(labels, fontsize=8)
    ax.set_ylabel("median wall time (s)"); ax.set_yscale("log")
    ax.set_title(f"Median wall time per model — transport={transport}, {ranks} ranks")
    ax.legend(title="model", ncol=4, fontsize=8)
    scope_footer(fig); fig.tight_layout(rect=(0, 0.03, 1, 1))
    p = os.path.join(out_dir, "plots", f"wall_by_model_{transport}.png")
    fig.savefig(p, dpi=120); plt.close(fig)
    return p


def plot_transport_compare(s, out_dir):
    transports = sorted(s["transport"].unique())
    if len(transports) < 2:
        return None
    ranks = sorted(s["ranks"].unique())[-1]
    sr = s[s.ranks == ranks]
    combos = sr[["algorithm", "model", "graph"]].drop_duplicates().values.tolist()
    combos.sort()
    labels = [f"{a}/{m}\n{g}" for a, m, g in combos]
    x = np.arange(len(combos)); w = 0.8 / len(transports)
    fig, ax = plt.subplots(figsize=(max(9, 0.5 * len(combos)), 4.8))
    for i, t in enumerate(transports):
        ys = [sr[(sr.transport == t) & (sr.algorithm == a) & (sr.model == m) &
                 (sr.graph == g)]["wall_median"]
              .pipe(lambda z: z.iloc[0] if len(z) else np.nan)
              for a, m, g in combos]
        ax.bar(x + (i - (len(transports) - 1) / 2) * w, ys, w, label=t)
    ax.set_xticks(x); ax.set_xticklabels(labels, rotation=90, fontsize=6)
    ax.set_ylabel("median wall time (s)"); ax.set_yscale("log")
    ax.set_title(f"Transport comparison — {ranks} ranks")
    ax.legend(title="transport")
    scope_footer(fig); fig.tight_layout(rect=(0, 0.03, 1, 1))
    p = os.path.join(out_dir, "plots", "transport_compare.png")
    fig.savefig(p, dpi=120); plt.close(fig)
    return p


def plot_scaling(s, out_dir):
    # One panel per transport: median wall vs ranks, averaged over graphs, per model.
    transports = sorted(s["transport"].unique())
    fig, axes = plt.subplots(1, len(transports),
                             figsize=(5 * len(transports), 4.2), squeeze=False)
    for ax, t in zip(axes[0], transports):
        st = s[s.transport == t]
        for m in MODELS:
            grp = (st[st.model == m].groupby("ranks")["wall_median"].mean()
                   .sort_index())
            if not grp.empty:
                ax.plot(grp.index, grp.values, marker="o", label=m)
        ax.set_xlabel("ranks"); ax.set_ylabel("median wall (s, mean over graphs)")
        ax.set_yscale("log"); ax.set_title(f"Scaling — {t}"); ax.legend(fontsize=8)
    scope_footer(fig); fig.tight_layout(rect=(0, 0.04, 1, 1))
    p = os.path.join(out_dir, "plots", "scaling.png")
    fig.savefig(p, dpi=120); plt.close(fig)
    return p


def decision_matrix_md(s, meta):
    lines = ["# Intra-node decision matrix — winning communication model", "",
             f"> **Scope.** {SCOPE}", ""]
    if meta:
        lines += ["```", meta.strip(), "```", ""]
    lines += ["cell = median wall time (s); **bold** = fastest model in that row. "
              "`gap` = how much slower the row's runner-up is; `CV` = coefficient "
              "of variation of the winner (run-to-run noise). A win inside the CV "
              "is **not** meaningful — report it as a tie.", ""]
    for transport in sorted(s["transport"].unique()):
        st = s[s.transport == transport]
        ranks = sorted(st["ranks"].unique())[-1]
        st = st[st.ranks == ranks]
        lines += [f"## transport = {transport}  ({ranks} ranks)", "",
                  "| algorithm | graph | " + " | ".join(MODELS)
                  + " | winner | gap | win CV |",
                  "|---|---|" + "---|" * (len(MODELS) + 3)]
        for (a, g), grp in st.groupby(["algorithm", "graph"]):
            vals = {m: grp[grp.model == m]["wall_median"].pipe(
                lambda z: z.iloc[0] if len(z) else np.nan) for m in MODELS}
            order = sorted([(v, m) for m, v in vals.items() if not np.isnan(v)])
            best_m = order[0][1] if order else None
            gap = (f"{order[1][0] / order[0][0]:.2f}x"
                   if len(order) > 1 and order[0][0] > 0 else "—")
            cv = grp[grp.model == best_m]["cv_pct"]
            cv = f"{cv.iloc[0]:.0f}%" if len(cv) else "—"
            cells = [(f"**{vals[m]:.2e}**" if m == best_m else
                      (f"{vals[m]:.2e}" if not np.isnan(vals[m]) else "—"))
                     for m in MODELS]
            lines.append(f"| {a} | {g} | " + " | ".join(cells)
                         + f" | {best_m or '—'} | {gap} | {cv} |")
        lines.append("")
    return "\n".join(lines) + "\n"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--csv", default="results/bench.csv")
    ap.add_argument("--out", default="results/generated")
    a = ap.parse_args()

    df = load(a.csv)
    plots_dir = os.path.join(a.out, "plots")
    os.makedirs(plots_dir, exist_ok=True)
    for old in os.listdir(plots_dir):  # clear stale plots from prior schemas
        if old.endswith(".png"):
            os.remove(os.path.join(plots_dir, old))
    s = summarize(df)
    s.to_csv(os.path.join(a.out, "summary.csv"), index=False)

    meta = ""
    mpath = "results/run_meta.txt"
    if os.path.exists(mpath):
        meta = open(mpath).read()
    with open(os.path.join(a.out, "decision_matrix.md"), "w") as f:
        f.write(decision_matrix_md(s, meta))

    outs = [os.path.join(a.out, "summary.csv"),
            os.path.join(a.out, "decision_matrix.md")]
    for t in sorted(s["transport"].unique()):
        p = plot_wall_by_model(s, t, a.out)
        if p:
            outs.append(p)
    for p in (plot_transport_compare(s, a.out), plot_scaling(s, a.out)):
        if p:
            outs.append(p)

    print(f"{len(df)} trials -> {len(s)} groups across "
          f"transports={sorted(s['transport'].unique())}")
    for p in outs:
        print("  wrote", p)


if __name__ == "__main__":
    main()
