cmake_minimum_required(VERSION 3.16)
project(GraphAlgoHPC LANGUAGES CXX)

# --- Standard ------------------------------------------------------------
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Put all binaries directly in build/ so the documented run command works:
#   mpirun -np 4 ./build/<binary> <args>
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

# --- MPI -----------------------------------------------------------------
find_package(MPI REQUIRED COMPONENTS CXX)
message(STATUS "MPI C++ compiler : ${MPI_CXX_COMPILER}")
message(STATUS "MPI version      : ${MPI_CXX_VERSION}")

# Common include dirs shared by all targets.
include_directories(
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/graphs
  ${CMAKE_SOURCE_DIR}/serial)

# --- mpiP call-site profiling build (Phase 8) ----------------------------
# When ON, link the benchmark against LLNL mpiP (see the benchmark section).
# mpiP resolves each MPI call's PC to file:line via libbfd against the on-disk
# binary, so the WHOLE program must carry debug info (-g) and load at a fixed
# address (-no-pie) — PIE + ASLR would give every rank a different base and
# leave algorithm-library call sites unresolved. These must precede the library
# targets, hence the option lives here.
option(USE_MPIP "Profile the benchmark with LLNL mpiP (call-site MPI profiling) \
instead of the built-in PMPI comm-timer shim" OFF)
if(USE_MPIP)
  add_compile_options(-g)
  add_link_options(-no-pie)
endif()

# --- Graph layer ---------------------------------------------------------
# graphio: file parsing + serial CSR oracle & serial algorithms (no MPI).
add_library(graphio STATIC
  graphs/mtx_loader.cpp
  serial/serial_graph.cpp
  serial/serial_bfs.cpp
  serial/serial_pagerank.cpp
  serial/serial_sssp.cpp)

# graphdist: distributed graph (1D row partition); needs MPI.
add_library(graphdist STATIC graphs/distributed_graph.cpp)
target_link_libraries(graphdist PUBLIC graphio MPI::MPI_CXX)

# --- Algorithms ----------------------------------------------------------
# One comm-model variant per source file (same harness-facing signature).
#   bfs_p2p      = comm-model 1, nonblocking point-to-point baseline
#   bfs_rma      = comm-model 2, one-sided RMA
#   bfs_neighbor = comm-model 3, neighborhood collectives
#   bfs_am       = comm-model 4, RMA + active messages
#   pagerank_{p2p,rma,neighbor,am} = the same four comm-models for PageRank
#   sssp_{p2p,rma,neighbor,am}     = the same four comm-models for SSSP
add_library(algorithms STATIC
  src/bfs_p2p.cpp
  src/bfs_rma.cpp
  src/bfs_neighbor.cpp
  src/bfs_am.cpp
  src/pagerank_p2p.cpp
  src/pagerank_rma.cpp
  src/pagerank_neighbor.cpp
  src/pagerank_am.cpp
  src/pagerank_rma_batched.cpp
  src/pagerank_p2p_peredge.cpp
  src/sssp_p2p.cpp
  src/sssp_rma.cpp
  src/sssp_neighbor.cpp
  src/sssp_am.cpp)
target_link_libraries(algorithms PUBLIC graphdist)

# --- Smoke-test binary ---------------------------------------------------
# Minimal MPI program: prints rank/size. Confirms the toolchain end-to-end.
add_executable(hello_mpi src/hello_mpi.cpp)
target_link_libraries(hello_mpi PRIVATE MPI::MPI_CXX)

# --- Partition check -----------------------------------------------------
# Verifies the 1D row partition covers all vertices exactly once.
add_executable(partition_check harness/partition_check.cpp)
target_link_libraries(partition_check PRIVATE graphdist)

# --- Benchmark driver ----------------------------------------------------
# Config-driven: runs any algorithm x comm-model, separating communication from
# computation time.
#
# Two mutually exclusive profiling backends (both are PMPI tools, so only one
# can intercept MPI per build):
#   USE_MPIP=OFF (default): compile harness/comm_profiler.cpp INTO the exe; its
#     PMPI wrappers override MPI_* at link time and give a coarse comm/compute
#     split (Phase 7).
#   USE_MPIP=ON: link LLNL mpiP for CALL-SITE-RESOLVED MPI profiling (Phase 8).
#     mpiP writes a per-call-site report at MPI_Finalize. The whole program is
#     built -g / -no-pie (set above) so PCs decode to file:line. The driver
#     brackets the timed region with MPI_Pcontrol so the report covers the
#     algorithm only.
if(USE_MPIP)
  set(MPIP_ROOT "${CMAKE_SOURCE_DIR}/third_party/mpiP/install"
      CACHE PATH "mpiP install prefix")
  find_library(MPIP_LIB mpiP HINTS ${MPIP_ROOT}/lib REQUIRED)
  find_library(BFD_LIB bfd REQUIRED)       # mpiP: address -> source lookup
  find_library(UNWIND_LIB unwind REQUIRED) # mpiP: stack unwinding
  add_executable(benchmark harness/benchmark.cpp)
  target_compile_definitions(benchmark PRIVATE USE_MPIP=1)
  # mpiP must precede the MPI library on the link line and must survive
  # --as-needed (the exe references it only via PMPI weak-symbol overrides);
  # -rdynamic exports symbols so call sites in the exe resolve.
  target_link_options(benchmark PRIVATE -Wl,--no-as-needed -rdynamic)
  target_link_libraries(benchmark PRIVATE ${MPIP_LIB} ${BFD_LIB} ${UNWIND_LIB}
                        algorithms)
  message(STATUS "benchmark: mpiP call-site profiling ENABLED (${MPIP_LIB})")
else()
  add_executable(benchmark harness/benchmark.cpp harness/comm_profiler.cpp)
  target_link_libraries(benchmark PRIVATE algorithms)
endif()
target_include_directories(benchmark PRIVATE ${CMAKE_SOURCE_DIR}/harness)

# Serial baseline timer (revision): times the serial oracles, no MPI.
add_executable(serial_bench harness/serial_bench.cpp)
target_link_libraries(serial_bench PRIVATE graphio)

# --- Tests (correctness only; run via ctest) -----------------------------
enable_testing()
set(TEST_GRAPH ${CMAKE_SOURCE_DIR}/data/test_small.mtx)
# PageRank uses a DIRECTED graph (with a dangling vertex) to exercise
# out-degree handling + dangling-mass redistribution.
set(TEST_GRAPH_PR ${CMAKE_SOURCE_DIR}/data/test_directed.mtx)

add_executable(test_bfs tests/test_bfs.cpp)
target_link_libraries(test_bfs PRIVATE algorithms)

add_executable(test_pagerank tests/test_pagerank.cpp)
target_link_libraries(test_pagerank PRIVATE algorithms)

add_executable(test_sssp tests/test_sssp.cpp)
target_link_libraries(test_sssp PRIVATE algorithms)

# Correctness tests run multi-rank locally; valid for correctness, NOT timing
# (CLAUDE.md RULE 2). MPICH/Hydra oversubscribes cores by default.
find_program(MPIEXEC_EXECUTABLE NAMES mpirun mpiexec REQUIRED)

# One correctness test per BFS comm-model; each asserts == serial reference.
foreach(variant p2p rma neighbor am)
  add_test(NAME bfs_${variant}_matches_serial
    COMMAND ${MPIEXEC_EXECUTABLE} -np 4
            $<TARGET_FILE:test_bfs> --graph ${TEST_GRAPH} --variant ${variant})
endforeach()

# One correctness test per PageRank comm-model; each asserts == serial reference
# (within tolerance, after fixed iterations).
foreach(variant p2p rma neighbor am rma_batched p2p_peredge)
  add_test(NAME pagerank_${variant}_matches_serial
    COMMAND ${MPIEXEC_EXECUTABLE} -np 4
            $<TARGET_FILE:test_pagerank> --graph ${TEST_GRAPH_PR}
            --variant ${variant})
endforeach()

# One correctness test per SSSP comm-model; each asserts == serial reference
# (exact, integer weights from edge_weight(u,v)) on the symmetric test graph.
foreach(variant p2p rma neighbor am)
  add_test(NAME sssp_${variant}_matches_serial
    COMMAND ${MPIEXEC_EXECUTABLE} -np 4
            $<TARGET_FILE:test_sssp> --graph ${TEST_GRAPH} --variant ${variant})
endforeach()

add_test(NAME partition_coverage
  COMMAND ${MPIEXEC_EXECUTABLE} -np 4
          $<TARGET_FILE:partition_check> --graph ${TEST_GRAPH})
