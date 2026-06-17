#!/usr/bin/env bash
#
# Build LLNL mpiP for Phase-8 call-site-resolved MPI profiling.
#
# mpiP upstream does not build cleanly against this project's toolchain
# (MPICH 4.2.3 configured --disable-fortran, Ubuntu multiarch headers) and is
# missing neighborhood-collective support that comm-model 3 needs. This script
# captures the three local adaptations so the profiler is reproducible:
#
#   1. --disable-mpi-partitioned : MPICH 4.2.3 made the MPI_Pready_list array
#      const; mpiP's generated wrapper has a non-const prototype -> clash. We
#      use no partitioned comm, so disable that wrapper group.
#   2. Fortran include : this MPICH lacks mpif.h (fortran disabled), but mpiP
#      has one tiny Fortran helper (fortran_vars.f) that includes it. Compile it
#      against the system MPICH package's mpif.h (values are irrelevant to our
#      C++-only use; it just needs to compile + link).
#   3. neighborhood-collective wrappers : mpiP does not wrap MPI_Neighbor_*; add
#      prototypes and regenerate so comm-model 3's payload exchange is profiled.
#
# Result: third_party/mpiP/install/lib/libmpiP.so, used by `cmake -DUSE_MPIP=ON`.
set -euo pipefail

# Which MPI to build mpiP against (the transport is the study variable):
#   default  -> ch3:sock  (mpicc/mpicxx, /usr/local/mpich)         third_party/mpiP
#   ucx      -> ch4:ucx   (mpicc.mpich/mpicxx.mpich, system 4.3.2) third_party/mpiP-ucx
# Override with:  MPICC=mpicc.mpich MPICXX=mpicxx.mpich MPIP_DEST=.../mpiP-ucx scripts/build_mpiP.sh
MPICC="${MPICC:-mpicc}"
MPICXX="${MPICXX:-mpicxx}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DEST="${MPIP_DEST:-$ROOT/third_party/mpiP}"
PREFIX="$DEST/install"
echo "Building mpiP with CC=$MPICC CXX=$MPICXX -> $DEST"

# Locate build inputs on this host.
UNWIND_INC="$(pkg-config --cflags libunwind 2>/dev/null || echo '-I/usr/include/x86_64-linux-gnu')"
MPIF="$(find /usr -name mpif.h 2>/dev/null | grep -E 'mpich|openmpi' | head -1 || true)"
if [ -z "$MPIF" ]; then
  echo "ERROR: no mpif.h found. Install a Fortran-enabled MPI package (e.g. libmpich-dev)" >&2
  exit 1
fi
MPIF_DIR="$(dirname "$MPIF")"
echo "Using libunwind include: $UNWIND_INC"
echo "Using mpif.h from       : $MPIF_DIR"

rm -rf "$DEST"
git clone --depth 1 https://github.com/LLNL/mpiP.git "$DEST"
cd "$DEST"

./configure CC="$MPICC" CXX="$MPICXX" F77=gfortran FC=gfortran \
  CPPFLAGS="$UNWIND_INC" \
  --disable-mpi-partitioned \
  --prefix="$PREFIX"

# (2) Inject the system mpif.h include into mpiP's Fortran (.f) compile rule.
sed -i "s#\${FC} \${CFLAGS} -c#\${FC} \${CFLAGS} -I$MPIF_DIR -c#" Rules.mak

# (3) Add neighborhood-collective prototypes, then force wrapper regeneration.
cat > mpi.neighbor.protos.txt <<'EOF'
int MPI_Neighbor_alltoall ( mpip_const_void_t *sendbuf, int sendcount, MPI_Datatype sendtype, void *recvbuf, int recvcount, MPI_Datatype recvtype, MPI_Comm comm )

int MPI_Neighbor_alltoallv ( mpip_const_void_t *sendbuf, mpip_const_int_t *sendcounts, mpip_const_int_t *sdispls, MPI_Datatype sendtype, void *recvbuf, mpip_const_int_t *recvcounts, mpip_const_int_t *rdispls, MPI_Datatype recvtype, MPI_Comm comm )
EOF
cat mpi.neighbor.protos.txt >> mpi.protos.txt
rm -f mpiP-wrappers.c symbols.h lookup.c mpiPi_def.h

make -j"$(nproc)"
make install
# `make install` can miss the freshly relinked .so on some targets; force it.
cp -f libmpiP.so "$PREFIX/lib/libmpiP.so"

echo
echo "mpiP installed: $PREFIX/lib/libmpiP.so"
echo "Build the profiled benchmark with:  cmake -S . -B build-mpip -DUSE_MPIP=ON && cmake --build build-mpip --target benchmark -j"
