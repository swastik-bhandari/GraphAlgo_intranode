# Intra-node decision matrix — winning communication model

> **Scope.** INTRA-NODE STUDY (one 6-core node) — valid for this node + the measured transports; does NOT generalize to multi-node RDMA clusters.

```
# run_meta — context for results/bench.csv  (generated 2026-06-17T10:24:23+05:45)
host: swastik-Nitro-AN515-47
cpu: AMD Ryzen 5 7535HS with Radeon Graphics
physical_cores: 12 (12 threads w/ SMT)
governor: powersave
cur_MHz: 2395.437
ram: 14Gi
binding: --bind-to core (ucx) ; ranks: 2 4 6
trials: 6  warmup: 1
transports:
  sock: 4.2.3 ch3 
  ucx:  4.3.2 ch4 
graphs: delaunay_n15 email-Enron luxembourg_osm
```

cell = median wall time (s); **bold** = fastest model in that row. `gap` = how much slower the row's runner-up is; `CV` = coefficient of variation of the winner (run-to-run noise). A win inside the CV is **not** meaningful — report it as a tie.

## transport = ch3:sock  (6 ranks)

| algorithm | graph | p2p | rma | neighbor | am | winner | gap | win CV |
|---|---|---|---|---|---|---|---|---|
| bfs | delaunay_n15 | **1.87e-02** | 3.44e-01 | 2.02e-02 | 1.50e+00 | p2p | 1.08x | 3% |
| bfs | email-Enron | **3.63e-03** | 8.58e-01 | 5.37e-03 | 3.27e+00 | p2p | 1.48x | 3% |
| bfs | luxembourg_osm | **1.92e-01** | 4.06e-01 | 2.35e-01 | 6.41e-01 | p2p | 1.22x | 2% |
| pagerank | delaunay_n15 | **4.49e-02** | 9.77e+00 | 9.91e-02 | 6.87e+01 | p2p | 2.21x | 3% |
| pagerank | email-Enron | **1.29e-01** | 2.47e+01 | 2.63e-01 | 1.79e+02 | p2p | 2.04x | 2% |
| pagerank | luxembourg_osm | 3.74e-02 | 1.34e+00 | **2.83e-02** | 8.16e+00 | neighbor | 1.32x | 14% |
| sssp | delaunay_n15 | 4.52e-02 | 2.85e+00 | **3.59e-02** | 2.05e+01 | neighbor | 1.26x | 6% |
| sssp | email-Enron | **9.45e-03** | 1.02e+00 | 1.14e-02 | 7.68e+00 | p2p | 1.21x | 3% |
| sssp | luxembourg_osm | **2.18e-01** | 5.91e-01 | 2.48e-01 | 1.39e+00 | p2p | 1.14x | 2% |

## transport = ch4:ucx  (6 ranks)

| algorithm | graph | p2p | rma | neighbor | am | winner | gap | win CV |
|---|---|---|---|---|---|---|---|---|
| bfs | delaunay_n15 | **1.62e-03** | 2.54e-02 | 3.23e-03 | 2.00e-01 | p2p | 2.00x | 4% |
| bfs | email-Enron | **1.83e-03** | 9.61e-02 | 4.07e-03 | 5.45e-01 | p2p | 2.22x | 2% |
| bfs | luxembourg_osm | **8.58e-03** | 4.45e-02 | 1.24e-02 | 4.83e-02 | p2p | 1.45x | 3% |
| pagerank | delaunay_n15 | **2.54e-02** | 1.87e+00 | 7.08e-02 | 6.03e+00 | p2p | 2.79x | 2% |
| pagerank | email-Enron | 1.03e-01 | 4.64e+00 | **8.78e-02** | 1.46e+01 | neighbor | 1.17x | 4% |
| pagerank | luxembourg_osm | **2.15e-02** | 3.47e-01 | 3.01e-02 | 1.02e+00 | p2p | 1.40x | 17% |
| sssp | delaunay_n15 | **1.37e-02** | 6.35e-01 | 1.98e-02 | 1.66e+00 | p2p | 1.44x | 1% |
| sssp | email-Enron | **4.79e-03** | 2.94e-01 | 7.94e-03 | 6.89e-01 | p2p | 1.66x | 9% |
| sssp | luxembourg_osm | **1.36e-02** | 5.60e-02 | 2.26e-02 | 1.38e-01 | p2p | 1.66x | 4% |

