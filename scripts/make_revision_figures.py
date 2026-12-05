#!/usr/bin/env python3
"""Revision figures and numbers from results/revision.csv (scripts/run_revision.sh).

    python3 scripts/make_revision_figures.py

Reads   results/revision.csv          (new runs: 2x2 PageRank, governor check, serial)
        results/generated/summary.csv (original powersave sweep, 5 kept trials)
Writes  paper/figures/twobytwo.pdf    (the 2x2 design, all graphs, 6 ranks)
        paper/figures/scaling.pdf     (scaling with the serial baseline added)
        results/generated/revision_numbers.txt (every number the paper needs)

Trial handling matches scripts/aggregate_results.py: trial 0 of each
configuration is dropped, the rest are summarized by their median.
"""
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
import pandas as pd

ROOT = Path(__file__).resolve().parent.parent
FIG = ROOT / "paper" / "figures"
FIG.mkdir(parents=True, exist_ok=True)
OUTTXT = ROOT / "results" / "generated" / "revision_numbers.txt"

plt.rcParams.update({"font.size": 9, "axes.titlesize": 9, "axes.labelsize": 9,
                     "legend.fontsize": 7, "xtick.labelsize": 7,
                     "ytick.labelsize": 7, "savefig.bbox": "tight",
                     "axes.spines.top": False, "axes.spines.right": False,
                     "legend.frameon": False, "pdf.fonttype": 42})
MC = {"p2p": "#1b9e77", "neighbor": "#7570b3", "rma": "#d95f02", "am": "#e7298a",
      "rma_batched": "#e6ab02", "p2p_peredge": "#66a61e"}
GRAPHS = ["delaunay_n15", "email-Enron", "luxembourg_osm"]
MODELS4 = ["p2p", "neighbor", "rma", "am"]
CELLS = [("p2p", "aggregated, two-sided"), ("rma_batched", "aggregated, one-sided"),
         ("p2p_peredge", "per-edge, two-sided"), ("rma", "per-edge, one-sided")]


def load_revision():
    df = pd.read_csv(ROOT / "results" / "revision.csv", comment="#")
    df["graph"] = df["graph"].map(lambda p: Path(p).stem)
    df = df[df["trial"] > 0]  # same rule as aggregate_results.py
    g = df.groupby(["transport", "algorithm", "model", "graph", "ranks"])["total_s"]
    s = g.agg(wall_median="median", wall_min="min", wall_std="std",
              wall_mean="mean", trials="size").reset_index()
    s["cv_pct"] = 100 * s.wall_std / s.wall_mean
    return s


def errs(rows):
    med = rows.wall_median.values
    lo = med - np.maximum(med - rows.wall_std.values, rows.wall_min.values)
    return med, np.vstack([lo, rows.wall_std.values])


def main():
    new = load_revision()
    old = pd.read_csv(ROOT / "results" / "generated" / "summary.csv")
    out = []
    say = out.append

    # ---- governor check: same configurations, powersave vs performance ----
    say("== governor check (median, performance / powersave) ==")
    m = new[new.transport != "none"].merge(
        old, on=["transport", "algorithm", "model", "graph", "ranks"],
        suffixes=("_perf", "_save"))
    m["ratio"] = m.wall_median_perf / m.wall_median_save
    for r in m.sort_values(["transport", "model", "graph", "ranks"]).itertuples():
        say(f"{r.transport:9s} {r.algorithm:8s} {r.model:9s} {r.graph:15s} P={r.ranks} "
            f"perf={r.wall_median_perf:.4g}s save={r.wall_median_save:.4g}s ratio={r.ratio:.2f}")
    say(f"ratio perf/save: median {m.ratio.median():.2f}, min {m.ratio.min():.2f}, "
        f"max {m.ratio.max():.2f}, n={len(m)}")
    for (t, g, P), grp in m.groupby(["transport", "graph", "ranks"]):
        if set(MODELS4) <= set(grp.model):
            o1 = grp.sort_values("wall_median_save").model.tolist()
            o2 = grp.sort_values("wall_median_perf").model.tolist()
            say(f"ranking {t} {g} P={P}: powersave {o1} | performance {o2} "
                f"{'SAME' if o1 == o2 else 'CHANGED'}")
    rk = m[m.model.isin(["p2p", "rma"])].pivot_table(
        index=["transport", "graph", "ranks"], columns="model",
        values=["wall_median_perf", "wall_median_save"])
    flips = ((rk[("wall_median_perf", "p2p")] < rk[("wall_median_perf", "rma")]) !=
             (rk[("wall_median_save", "p2p")] < rk[("wall_median_save", "rma")])).sum()
    say(f"p2p-vs-rma order flips between governors: {flips} of {len(rk)}")

    # ---- 2x2 design ----
    say("\n== 2x2 design: PageRank median wall (s), performance governor ==")
    pr = new[(new.algorithm == "pagerank")]
    for t in ["ch4:ucx", "ch3:sock"]:
        for g in GRAPHS:
            for P in (2, 4, 6):
                c = pr[(pr.transport == t) & (pr.graph == g) & (pr.ranks == P)] \
                    .set_index("model").wall_median
                if not all(k in c for k, _ in CELLS):
                    continue
                say(f"{t:9s} {g:15s} P={P}  p2p={c.p2p:.4g}  rma_batched={c.rma_batched:.4g} "
                    f"({c.rma_batched / c.p2p:.2f}x p2p)  p2p_peredge={c.p2p_peredge:.4g} "
                    f"({c.p2p_peredge / c.p2p:.1f}x p2p)  rma={c.rma:.4g} ({c.rma / c.p2p:.1f}x p2p)")

    # Methods: twobytwo.pdf
    # 1. Revision runs (performance governor), PageRank, 6 ranks, both MPI stacks.
    # 2. Median of the kept trials (first timed trial dropped) per configuration.
    # 3. Error bars: +/-1 SD across kept trials, lower end floored at the fastest trial.
    fig, axs = plt.subplots(1, 2, figsize=(7.2, 2.6), sharey=True)
    for ax, t in zip(axs, ["ch4:ucx", "ch3:sock"]):
        x = np.arange(len(GRAPHS))
        for i, (mdl, lbl) in enumerate(CELLS):
            rows = pr[(pr.transport == t) & (pr.ranks == 6) & (pr.model == mdl)] \
                .set_index("graph").reindex(GRAPHS)
            if rows.wall_median.isna().all():
                continue
            med, e = errs(rows)
            ax.errorbar(x + (i - 1.5) * 0.15, med, yerr=e, fmt="o", ms=5,
                        capsize=1.5, elinewidth=0.6, color=MC[mdl],
                        label=f"{mdl} ({lbl})")
        ax.set_yscale("log")
        ax.set_xticks(x)
        ax.set_xlim(-0.5, len(GRAPHS) - 0.5)
        ax.set_xticklabels([g.split("_")[0] for g in GRAPHS])
        ax.set_title(f"PageRank, 6 ranks, {t}", loc="left")
    axs[0].set_ylabel("median wall time (s)")
    h, l = axs[0].get_legend_handles_labels()
    fig.legend(h, l, loc="lower center", ncol=2, bbox_to_anchor=(0.5, -0.16))
    fig.savefig(FIG / "twobytwo.pdf")
    plt.close(fig)

    # ---- serial baselines and scaling ----
    say("\n== serial baselines (median s) and best distributed model ==")
    ser = new[new.model == "serial"].set_index(["algorithm", "graph"]).wall_median
    faster = 0
    total = 0
    for a in ["bfs", "pagerank", "sssp"]:
        for g in GRAPHS:
            if (a, g) not in ser:
                continue
            s0 = ser[(a, g)]
            say(f"serial {a:8s} {g:15s} {s0 * 1e3:.2f} ms")
            for P in (2, 4, 6):
                best = old[(old.transport == "ch4:ucx") & (old.algorithm == a) &
                           (old.graph == g) & (old.ranks == P) &
                           old.model.isin(["p2p", "neighbor"])].wall_median.min()
                total += 1
                faster += best < s0
                say(f"    ucx P={P}: best aggregating {best * 1e3:.2f} ms = "
                    f"{s0 / best:.2f}x serial speed")
    say(f"aggregating faster than serial in {faster} of {total} (algorithm, graph, ranks)")

    # Methods: scaling.pdf
    # 1. Original sweep (5 kept trials), email-Enron, ch4:ucx, ranks 2/4/6, four models.
    # 2. Points: median wall time; error bars +/-1 SD, lower end floored at fastest trial.
    # 3. Dashed black line: median serial-oracle time on one core (revision runs).
    fig, axs = plt.subplots(1, 3, figsize=(7.2, 2.3), sharey=True)
    for ax, (a, nm) in zip(axs, [("bfs", "BFS"), ("pagerank", "PageRank"), ("sssp", "SSSP")]):
        for mdl in MODELS4:
            rows = old[(old.transport == "ch4:ucx") & (old.algorithm == a) &
                       (old.graph == "email-Enron") & (old.model == mdl)] \
                .set_index("ranks").reindex([2, 4, 6])
            med, e = errs(rows)
            ax.errorbar([2, 4, 6], med, yerr=e, marker="o", ms=3.5, lw=1.2, capsize=1.5,
                        elinewidth=0.6, color=MC[mdl], label=mdl)
        if (a, "email-Enron") in ser:
            ax.axhline(ser[(a, "email-Enron")], color="black", ls="--", lw=0.9,
                       label="serial (1 core)")
        ax.set_yscale("log")
        ax.set_xticks([2, 4, 6])
        ax.set_xlim(1.5, 6.5)
        ax.set_title(nm, loc="left")
        ax.set_xlabel("MPI ranks")
    axs[0].set_ylabel("median wall time (s)")
    axs[2].legend(loc="upper right", ncol=2)
    fig.savefig(FIG / "scaling.pdf")
    plt.close(fig)

    OUTTXT.parent.mkdir(parents=True, exist_ok=True)
    OUTTXT.write_text("\n".join(out) + "\n")
    print("\n".join(out))
    print(f"\nwrote {FIG / 'twobytwo.pdf'}, {FIG / 'scaling.pdf'}, {OUTTXT}")


if __name__ == "__main__":
    main()
