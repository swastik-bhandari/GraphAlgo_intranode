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
include_directories(${CMAKE_SOURCE_DIR}/include)

# --- Smoke-test binary ---------------------------------------------------
# Minimal MPI program: prints rank/size. Confirms the toolchain end-to-end.
add_executable(hello_mpi src/hello_mpi.cpp)
target_link_libraries(hello_mpi PRIVATE MPI::MPI_CXX)
