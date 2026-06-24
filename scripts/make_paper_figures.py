#!/usr/bin/env python3
"""Generate the paper's figures (vector PDF) from results/bench.csv and the
verified mpiP call-site percentages. All series are pulled from the real data so
the figures match the numbers cited in paper/intra_node_mpi.tex.

Outputs paper/figures/{models,callsite,transport,crossover}.pdf
"""
import csv
import statistics
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np

ROOT = Path(__file__).resolve().parent.parent
FIGDIR = ROOT / "paper" / "figures"
FIGDIR.mkdir(parents=True, exist_ok=True)

plt.rcParams.update({
    "font.size": 9,
    "axes.titlesize": 9,
    "axes.labelsize": 9,
    "legend.fontsize": 8,
    "xtick.labelsize": 8,
    "ytick.labelsize": 8,
    "figure.dpi": 150,
    "savefig.bbox": "tight",
})

MODELS = ["p2p", "neighbor", "rma", "am"]
MCOLOR = {"p2p": "#1b9e77", "neighbor": "#7570b3",
          "rma": "#d95f02", "am": "#e7298a"}


def load():
    rows = []
    with open(ROOT / "results" / "bench.csv") as f:
        for line in f:
            if line.startswith("#") or line.startswith("timestamp"):
                continue
            rows.append(next(csv.reader([line])))
    return rows


def median_wall(rows, algo, graph, ranks, model, transport):
    vals = [float(r[11]) for r in rows
            if r[1] == algo and Path(r[3]).stem == graph
            and int(r[6]) == ranks and r[2] == model and r[8] == transport]
    return statistics.median(vals) if vals else None


# ----------------------------------------------------------------------
def fig_models(rows):
    """Headline: PageRank/email-Enron/np6, 4 models x 2 transports, log y."""
    transports = [("ch3:sock", "TCP loopback (ch3:sock)"),
                  ("ch4:ucx", "UCX shmem (ch4:ucx)")]
    x = np.arange(len(MODELS))
    w = 0.38
    fig, ax = plt.subplots(figsize=(3.3, 2.5))
    for i, (t, lbl) in enumerate(transports):
        ys = [median_wall(rows, "pagerank", "email-Enron", 6, m, t)
              for m in MODELS]
        bars = ax.bar(x + (i - 0.5) * w, ys, w, label=lbl,
                      color=("#444444" if i == 0 else "#bbbbbb"),
                      edgecolor="black", linewidth=0.4)
        for b, y in zip(bars, ys):
            ax.text(b.get_x() + b.get_width() / 2, y * 1.15,
                    f"{y:.3g}", ha="center", va="bottom", fontsize=6.5)
    ax.set_yscale("log")
    ax.set_xticks(x)
    ax.set_xticklabels(MODELS)
    ax.set_ylabel("median wall time (s)")
    ax.set_ylim(top=1e3)
    ax.set_title("PageRank, email-Enron, 6 ranks")
    ax.legend(frameon=False, loc="upper left")
    ax.grid(axis="y", ls=":", lw=0.4, alpha=0.6)
    fig.savefig(FIGDIR / "models.pdf")
    plt.close(fig)


def fig_callsite():
    """mpiP %MPI-time breakdown for am PageRank/email-Enron (4 ranks, ucx).
    Verified from results/benchmark.4.102677.1.mpiP."""
    items = [
        ("Barrier (per-level drain)", 41.97),
        ("Win_flush_local", 18.29 + 14.43),
        ("Fetch_and_op", 12.18),
        ("Put", 11.92),
        ("other", 100 - (41.97 + 18.29 + 14.43 + 12.18 + 11.92)),
    ]
    labels = [a for a, _ in items][::-1]
    vals = [b for _, b in items][::-1]
    colors = ["#cccccc", "#e7298a", "#d95f02", "#fb9a99", "#7b3294"][::-1]
    fig, ax = plt.subplots(figsize=(3.3, 2.3))
    y = np.arange(len(labels))
    ax.barh(y, vals, color=colors, edgecolor="black", linewidth=0.4)
    for yi, v in zip(y, vals):
        ax.text(v + 1, yi, f"{v:.1f}%", va="center", fontsize=7)
    ax.set_yticks(y)
    ax.set_yticklabels(labels)
    ax.set_xlabel("share of MPI time (%)")
    ax.set_xlim(0, 50)
    ax.set_title("am PageRank call-site cost\n(email-Enron, 4 ranks, UCX)")
    ax.grid(axis="x", ls=":", lw=0.4, alpha=0.6)
    fig.savefig(FIGDIR / "callsite.pdf")
    plt.close(fig)


def fig_transport(rows):
    """Histogram of ch3:sock / ch4:ucx wall ratio over 108 matched configs."""
    ratios = []
    algos = sorted({r[1] for r in rows})
    graphs = sorted({Path(r[3]).stem for r in rows})
    ranks = sorted({int(r[6]) for r in rows})
    for a in algos:
        for g in graphs:
            for rk in ranks:
                for m in MODELS:
                    s = median_wall(rows, a, g, rk, m, "ch3:sock")
                    u = median_wall(rows, a, g, rk, m, "ch4:ucx")
                    if s and u:
                        ratios.append(s / u)
    med = statistics.median(ratios)
    fig, ax = plt.subplots(figsize=(3.3, 2.4))
    bins = np.logspace(np.log10(min(ratios)), np.log10(max(ratios)), 18)
    ax.hist(ratios, bins=bins, color="#888888", edgecolor="black", linewidth=0.4)
    ax.axvline(1.0, color="black", ls="--", lw=0.8)
    ax.axvline(med, color="#d95f02", ls="-", lw=1.2,
               label=f"median {med:.1f}x")
    ax.set_xscale("log")
    ax.set_xlabel("loopback penalty: sock / ucx wall ratio")
    ax.set_ylabel("# configs")
    ax.set_title(f"Transport penalty over {len(ratios)} configs")
    ax.legend(frameon=False)
    ax.grid(axis="y", ls=":", lw=0.4, alpha=0.6)
    fig.savefig(FIGDIR / "transport.pdf")
    plt.close(fig)


def fig_crossover(rows):
    """All 4 models vs graphs ordered by Gini, PageRank/sock/np6 (log y).
    Inset focus on the p2p-vs-neighbor crossover."""
    # graphs ordered by Gini (low -> high)
    order = ["luxembourg_osm", "delaunay_n15", "email-Enron"]
    gini = {"luxembourg_osm": 0.069, "delaunay_n15": 0.123, "email-Enron": 0.730}
    xlabels = [f"{g.split('_')[0]}\nGini={gini[g]:.2f}" for g in order]
    x = np.arange(len(order))
    fig, ax = plt.subplots(figsize=(3.3, 2.6))
    for m in MODELS:
        ys = [median_wall(rows, "pagerank", g, 6, m, "ch3:sock") for g in order]
        ax.plot(x, ys, marker="o", ms=4, lw=1.3, color=MCOLOR[m], label=m)
    ax.set_yscale("log")
    ax.set_xticks(x)
    ax.set_xticklabels(xlabels)
    ax.set_ylabel("median wall time (s)")
    ax.set_title("PageRank, 6 ranks, ch3:sock")
    ax.legend(frameon=False, ncol=2, loc="upper left")
    ax.grid(axis="y", ls=":", lw=0.4, alpha=0.6)
    # annotate the only crossover (neighbor wins at lowest Gini)
    ax.annotate("neighbor wins\n(low irregularity)",
                xy=(0, median_wall(rows, "pagerank", "luxembourg_osm", 6,
                                   "neighbor", "ch3:sock")),
                xytext=(0.45, 0.25), fontsize=6.5,
                arrowprops=dict(arrowstyle="->", lw=0.6))
    fig.savefig(FIGDIR / "crossover.pdf")
    plt.close(fig)


def main():
    rows = load()
    fig_models(rows)
    fig_callsite()
    fig_transport(rows)
    fig_crossover(rows)
    print("wrote figures to", FIGDIR)
    for p in sorted(FIGDIR.glob("*.pdf")):
        print("  ", p.name)


if __name__ == "__main__":
    main()
