// Coarse communication-time profiler via the MPI PMPI interface.
//
// Each wrapper below replaces the corresponding MPI_* symbol at link time and
// forwards to PMPI_*, accumulating the elapsed wall time into bench::comm_seconds
// while bench::enabled is true. This lets the harness separate communication
// from computation WITHOUT instrumenting any algorithm source: the variants keep
// calling MPI_* as written, and the linker routes those calls here.
//
// Scope: this is a single total-comm bucket. Phase 8 (IPMPI) provides the
// per-call-site breakdown; it is a different PMPI tool, so only ONE of the two
// can be linked into a given executable. The benchmark target links this shim;
// an IPMPI-profiled build would link IPMPI instead and feed the same global.
//
// Only the data-movement + synchronization calls actually used by the BFS and
// PageRank variants are wrapped (plus the few collectives the harness itself
// uses inside the timed region). Anything not wrapped simply isn't counted.
#include <mpi.h>

#include "benchmark.hpp"

namespace gah::bench {
double comm_seconds = 0.0;
bool enabled = false;
}  // namespace gah::bench

namespace {
// Add elapsed time to the comm bucket only while the timer is enabled.
inline void account(double t0) {
    if (gah::bench::enabled) gah::bench::comm_seconds += PMPI_Wtime() - t0;
}
}  // namespace

extern "C" {

// --- Point-to-point + completion (model 1) -------------------------------
int MPI_Isend(const void* buf, int n, MPI_Datatype dt, int dest, int tag,
              MPI_Comm comm, MPI_Request* req) {
    double t0 = PMPI_Wtime();
    int rc = PMPI_Isend(buf, n, dt, dest, tag, comm, req);
    account(t0);
    return rc;
}
int MPI_Irecv(void* buf, int n, MPI_Datatype dt, int src, int tag,
              MPI_Comm comm, MPI_Request* req) {
    double t0 = PMPI_Wtime();
    int rc = PMPI_Irecv(buf, n, dt, src, tag, comm, req);
    account(t0);
    return rc;
}
int MPI_Waitall(int count, MPI_Request* reqs, MPI_Status* stats) {
    double t0 = PMPI_Wtime();
    int rc = PMPI_Waitall(count, reqs, stats);
    account(t0);
    return rc;
}

// --- Collectives (sizing, termination, neighbor exchange) ----------------
int MPI_Alltoall(const void* s, int sn, MPI_Datatype sdt, void* r, int rn,
                 MPI_Datatype rdt, MPI_Comm comm) {
    double t0 = PMPI_Wtime();
    int rc = PMPI_Alltoall(s, sn, sdt, r, rn, rdt, comm);
    account(t0);
    return rc;
}
int MPI_Allreduce(const void* s, void* r, int n, MPI_Datatype dt, MPI_Op op,
                  MPI_Comm comm) {
    double t0 = PMPI_Wtime();
    int rc = PMPI_Allreduce(s, r, n, dt, op, comm);
    account(t0);
    return rc;
}
int MPI_Barrier(MPI_Comm comm) {
    double t0 = PMPI_Wtime();
    int rc = PMPI_Barrier(comm);
    account(t0);
    return rc;
}
int MPI_Neighbor_alltoall(const void* s, int sn, MPI_Datatype sdt, void* r,
                          int rn, MPI_Datatype rdt, MPI_Comm comm) {
    double t0 = PMPI_Wtime();
    int rc = PMPI_Neighbor_alltoall(s, sn, sdt, r, rn, rdt, comm);
    account(t0);
    return rc;
}
int MPI_Neighbor_alltoallv(const void* s, const int* sc, const int* sd,
                           MPI_Datatype sdt, void* r, const int* rc_,
                           const int* rd, MPI_Datatype rdt, MPI_Comm comm) {
    double t0 = PMPI_Wtime();
    int rc = PMPI_Neighbor_alltoallv(s, sc, sd, sdt, r, rc_, rd, rdt, comm);
    account(t0);
    return rc;
}

// --- One-sided RMA (models 2 & 4) ----------------------------------------
int MPI_Win_fence(int assert_, MPI_Win win) {
    double t0 = PMPI_Wtime();
    int rc = PMPI_Win_fence(assert_, win);
    account(t0);
    return rc;
}
int MPI_Accumulate(const void* o, int on, MPI_Datatype odt, int tr,
                   MPI_Aint disp, int tn, MPI_Datatype tdt, MPI_Op op,
                   MPI_Win win) {
    double t0 = PMPI_Wtime();
    int rc = PMPI_Accumulate(o, on, odt, tr, disp, tn, tdt, op, win);
    account(t0);
    return rc;
}
int MPI_Put(const void* o, int on, MPI_Datatype odt, int tr, MPI_Aint disp,
            int tn, MPI_Datatype tdt, MPI_Win win) {
    double t0 = PMPI_Wtime();
    int rc = PMPI_Put(o, on, odt, tr, disp, tn, tdt, win);
    account(t0);
    return rc;
}
int MPI_Get(void* o, int on, MPI_Datatype odt, int tr, MPI_Aint disp, int tn,
            MPI_Datatype tdt, MPI_Win win) {
    double t0 = PMPI_Wtime();
    int rc = PMPI_Get(o, on, odt, tr, disp, tn, tdt, win);
    account(t0);
    return rc;
}
int MPI_Fetch_and_op(const void* o, void* res, MPI_Datatype dt, int tr,
                     MPI_Aint disp, MPI_Op op, MPI_Win win) {
    double t0 = PMPI_Wtime();
    int rc = PMPI_Fetch_and_op(o, res, dt, tr, disp, op, win);
    account(t0);
    return rc;
}
int MPI_Win_flush_all(MPI_Win win) {
    double t0 = PMPI_Wtime();
    int rc = PMPI_Win_flush_all(win);
    account(t0);
    return rc;
}
int MPI_Win_flush_local(int rank, MPI_Win win) {
    double t0 = PMPI_Wtime();
    int rc = PMPI_Win_flush_local(rank, win);
    account(t0);
    return rc;
}
int MPI_Win_sync(MPI_Win win) {
    double t0 = PMPI_Wtime();
    int rc = PMPI_Win_sync(win);
    account(t0);
    return rc;
}

}  // extern "C"
