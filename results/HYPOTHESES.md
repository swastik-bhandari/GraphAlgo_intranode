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

_(none yet — populate from single-node mechanism checks; promote to results
only after confirmation on a real multi-node RDMA cluster.)_
