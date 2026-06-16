#pragma once

#include <string>

// Benchmark-harness support shared between the driver and the comm-time PMPI
// shim. See harness/comm_profiler.cpp for how the comm timer is populated.
namespace gah::bench {

// --- Coarse communication timer ------------------------------------------
// `comm_seconds` accumulates wall time spent inside intercepted MPI calls
// (data movement + synchronization), but ONLY while `enabled` is true. The
// driver enables it strictly around the measured algorithm call so graph
// loading / result gathering are not counted. This is a SINGLE bucket (total
// comm time); Phase 8 (IPMPI) upgrades it to per-call-site resolution feeding
// the same CSV columns — it does not change the driver's output format.
extern double comm_seconds;
extern bool enabled;

inline void comm_timer_reset() { comm_seconds = 0.0; }
inline void comm_timer_start() { comm_seconds = 0.0; enabled = true; }
inline void comm_timer_stop() { enabled = false; }

// --- Config -------------------------------------------------------------
// One benchmark run's parameters. Parsed from a key=value config file with
// optional --key value CLI overrides (CLI wins).
struct Config {
    std::string algorithm = "bfs";       // bfs | pagerank | sssp
    std::string model = "p2p";           // p2p | rma | neighbor | am
    std::string graph = "data/test_small.mtx";
    std::string out = "results/bench.csv";  // CSV appended to (created if new)

    // Algorithm parameters (only the relevant ones are used per algorithm).
    long long source = 0;     // bfs: start vertex
    int iters = 50;           // pagerank: fixed iteration count
    double damping = 0.85;    // pagerank: damping factor

    // Measurement.
    int warmup = 1;   // untimed warmup runs (caches, lazy MPI setup)
    int trials = 5;   // timed trials recorded to the CSV
};

}  // namespace gah::bench
