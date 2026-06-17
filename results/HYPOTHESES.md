# Hypotheses log

Per CLAUDE.md **RULE 2**, single-node and oversubscribed runs are *not* valid
performance results: on one node MPI uses shared-memory transport, which
collapses the differences between the four communication models — the exact
thing this study measures. Anything interesting observed in such a run belongs
here as a **hypothesis to test on the real cluster**, never as a result.

Valid timing requires a real multi-node cluster with an RDMA / low-latency
interconnect (InfiniBand / EFA class). Cloud TCP/Ethernet distorts model
rankings; note the interconnect with every recorded result.

Always record with each observation: MPI implementation + version, node/rank
layout, interconnect, graph, algorithm, communication model.

---

## How to use this file
When the harness (single-node) shows a pattern worth investigating, add an entry:

```
### H-NNN  <short title>
- Observed: <what, on what config — algorithm, model, graph, ranks, MPI impl>
- Why it might be an artifact: <shmem transport / oversubscription / cache / noise>
- Cluster test to confirm/refute: <node layout, interconnect, what to measure>
- Status: open | confirmed | refuted (on <cluster>, <date>)
```

---

## Open hypotheses

> Update (2026-06-17): the full intra-node sweep is in `results/FINDINGS.md`.
> H-001 and H-002 below were the original single-node guesses; both are now
> **confirmed intra-node, with a call-site mechanism** — what remains open is
> whether they survive on a multi-node RDMA cluster.

### H-003  A *batched* RMA variant would close most of the rma/am gap
- Basis: mpiP shows am/rma lose because they issue one tiny op per remote edge
  (am: 5.8M Fetch_and_op+Put+flush; rma: one Accumulate per edge). A variant that
  aggregates contributions per target rank locally, then issues ONE Accumulate of
  a contiguous vector per neighbor (RMA analogue of what p2p/neighbor already do),
  should be far closer to p2p — testing whether the loss is intrinsic to one-sided
  or just to the naive per-edge formulation.
- Test: implement `*_rma_batched`; compare on the same intra-node grid; then cluster.
- Status: open (worthwhile future variant; the current rma/am fairly represent the
  *straightforward* one-sided implementation).

### H-001  RMA + active-messages (model 4) is consistently the slowest on a single node
- Observed: across BFS, PageRank, and SSSP (4 ranks, MPICH 4.2.3 ch3:sock, one
  host, via `scripts/run_sweep.sh`), `am` has the highest median wall time of
  the four models — ~3x the `p2p`/`neighbor` baseline (e.g. SSSP: am 2.7e-3 s vs
  p2p 5.2e-4 s). `p2p` shows ~99% comm; the RMA-based models (`rma`, `am`) show
  more compute-side time and `am` the most total.
- Why it might be an artifact: model 4 does per-message `Fetch_and_op` + `Put` +
  `flush_local` and two `Barrier`s per round/iteration. With no network latency
  to amortize (single host = loopback/shared mem), that fixed per-message and
  per-round synchronization overhead dominates — exactly the regime RULE 2 warns
  is unrepresentative. On RDMA the one-sided ops should overlap and the ranking
  may invert or compress.
- Cluster test to confirm/refute: same sweep on ≥2 nodes over InfiniBand/EFA;
  compare am-vs-p2p wall AND the mpiP per-call-site breakdown (is the cost in
  `Fetch_and_op`/`Put` or in the `Barrier`s?). Vary ranks/node to separate
  intra- vs inter-node effects.
- Status: open (single-node only).

### H-002  Winning model is algorithm-dependent even on a single node
- Observed: same sweep — `p2p` wins BFS and SSSP, but `neighbor` wins PageRank
  (neighbor 5.1e-3 s vs p2p 6.0e-3 s on the directed graph). Suggestive that the
  per-iteration dense-ish exchange of PageRank favors the static neighbor
  topology while the sparse frontier of BFS/SSSP favors plain p2p.
- Why it might be an artifact: tiny graphs (6–8 vertices), single node; the
  decision matrix here is watermarked NOT VALID.
- Cluster test to confirm/refute: real graphs (SuiteSparse / Graph500) at scale
  on the cluster; check whether the algorithm×model winner pattern persists.
- Status: open (single-node only).
