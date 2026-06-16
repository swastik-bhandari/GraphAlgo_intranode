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

# --- Graph layer ---------------------------------------------------------
# graphio: file parsing + serial CSR oracle & serial algorithms (no MPI).
add_library(graphio STATIC
  graphs/mtx_loader.cpp
  serial/serial_graph.cpp
  serial/serial_bfs.cpp
  serial/serial_pagerank.cpp)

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
add_library(algorithms STATIC
  src/bfs_p2p.cpp
  src/bfs_rma.cpp
  src/bfs_neighbor.cpp
  src/bfs_am.cpp
  src/pagerank_p2p.cpp
  src/pagerank_rma.cpp
  src/pagerank_neighbor.cpp
  src/pagerank_am.cpp)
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
# computation time. comm_profiler.cpp is compiled INTO the executable so its
# PMPI wrappers (strong MPI_* symbols) override the library's at link time.
# NOTE: this coarse PMPI shim and IPMPI (Phase 8) both use PMPI, so only one may
# be linked per build; the benchmark uses the shim until IPMPI is integrated.
add_executable(benchmark harness/benchmark.cpp harness/comm_profiler.cpp)
target_include_directories(benchmark PRIVATE ${CMAKE_SOURCE_DIR}/harness)
target_link_libraries(benchmark PRIVATE algorithms)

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
foreach(variant p2p rma neighbor am)
  add_test(NAME pagerank_${variant}_matches_serial
    COMMAND ${MPIEXEC_EXECUTABLE} -np 4
            $<TARGET_FILE:test_pagerank> --graph ${TEST_GRAPH_PR}
            --variant ${variant})
endforeach()

add_test(NAME partition_coverage
  COMMAND ${MPIEXEC_EXECUTABLE} -np 4
          $<TARGET_FILE:partition_check> --graph ${TEST_GRAPH})
