# CMake generated Testfile for 
# Source directory: /home/swastik/GraphAlgo_HPC
# Build directory: /home/swastik/GraphAlgo_HPC/build-ucx-mpip
# 
# This file includes the relevant testing commands required for 
# testing this directory and lists subdirectories to be tested as well.
add_test(bfs_p2p_matches_serial "/usr/local/mpich/bin/mpiexec" "-np" "4" "/home/swastik/GraphAlgo_HPC/build-ucx-mpip/test_bfs" "--graph" "/home/swastik/GraphAlgo_HPC/data/test_small.mtx" "--variant" "p2p")
set_tests_properties(bfs_p2p_matches_serial PROPERTIES  _BACKTRACE_TRIPLES "/home/swastik/GraphAlgo_HPC/CMakeLists.txt;145;add_test;/home/swastik/GraphAlgo_HPC/CMakeLists.txt;0;")
add_test(bfs_rma_matches_serial "/usr/local/mpich/bin/mpiexec" "-np" "4" "/home/swastik/GraphAlgo_HPC/build-ucx-mpip/test_bfs" "--graph" "/home/swastik/GraphAlgo_HPC/data/test_small.mtx" "--variant" "rma")
set_tests_properties(bfs_rma_matches_serial PROPERTIES  _BACKTRACE_TRIPLES "/home/swastik/GraphAlgo_HPC/CMakeLists.txt;145;add_test;/home/swastik/GraphAlgo_HPC/CMakeLists.txt;0;")
add_test(bfs_neighbor_matches_serial "/usr/local/mpich/bin/mpiexec" "-np" "4" "/home/swastik/GraphAlgo_HPC/build-ucx-mpip/test_bfs" "--graph" "/home/swastik/GraphAlgo_HPC/data/test_small.mtx" "--variant" "neighbor")
set_tests_properties(bfs_neighbor_matches_serial PROPERTIES  _BACKTRACE_TRIPLES "/home/swastik/GraphAlgo_HPC/CMakeLists.txt;145;add_test;/home/swastik/GraphAlgo_HPC/CMakeLists.txt;0;")
add_test(bfs_am_matches_serial "/usr/local/mpich/bin/mpiexec" "-np" "4" "/home/swastik/GraphAlgo_HPC/build-ucx-mpip/test_bfs" "--graph" "/home/swastik/GraphAlgo_HPC/data/test_small.mtx" "--variant" "am")
set_tests_properties(bfs_am_matches_serial PROPERTIES  _BACKTRACE_TRIPLES "/home/swastik/GraphAlgo_HPC/CMakeLists.txt;145;add_test;/home/swastik/GraphAlgo_HPC/CMakeLists.txt;0;")
add_test(pagerank_p2p_matches_serial "/usr/local/mpich/bin/mpiexec" "-np" "4" "/home/swastik/GraphAlgo_HPC/build-ucx-mpip/test_pagerank" "--graph" "/home/swastik/GraphAlgo_HPC/data/test_directed.mtx" "--variant" "p2p")
set_tests_properties(pagerank_p2p_matches_serial PROPERTIES  _BACKTRACE_TRIPLES "/home/swastik/GraphAlgo_HPC/CMakeLists.txt;153;add_test;/home/swastik/GraphAlgo_HPC/CMakeLists.txt;0;")
add_test(pagerank_rma_matches_serial "/usr/local/mpich/bin/mpiexec" "-np" "4" "/home/swastik/GraphAlgo_HPC/build-ucx-mpip/test_pagerank" "--graph" "/home/swastik/GraphAlgo_HPC/data/test_directed.mtx" "--variant" "rma")
set_tests_properties(pagerank_rma_matches_serial PROPERTIES  _BACKTRACE_TRIPLES "/home/swastik/GraphAlgo_HPC/CMakeLists.txt;153;add_test;/home/swastik/GraphAlgo_HPC/CMakeLists.txt;0;")
add_test(pagerank_neighbor_matches_serial "/usr/local/mpich/bin/mpiexec" "-np" "4" "/home/swastik/GraphAlgo_HPC/build-ucx-mpip/test_pagerank" "--graph" "/home/swastik/GraphAlgo_HPC/data/test_directed.mtx" "--variant" "neighbor")
set_tests_properties(pagerank_neighbor_matches_serial PROPERTIES  _BACKTRACE_TRIPLES "/home/swastik/GraphAlgo_HPC/CMakeLists.txt;153;add_test;/home/swastik/GraphAlgo_HPC/CMakeLists.txt;0;")
add_test(pagerank_am_matches_serial "/usr/local/mpich/bin/mpiexec" "-np" "4" "/home/swastik/GraphAlgo_HPC/build-ucx-mpip/test_pagerank" "--graph" "/home/swastik/GraphAlgo_HPC/data/test_directed.mtx" "--variant" "am")
set_tests_properties(pagerank_am_matches_serial PROPERTIES  _BACKTRACE_TRIPLES "/home/swastik/GraphAlgo_HPC/CMakeLists.txt;153;add_test;/home/swastik/GraphAlgo_HPC/CMakeLists.txt;0;")
add_test(sssp_p2p_matches_serial "/usr/local/mpich/bin/mpiexec" "-np" "4" "/home/swastik/GraphAlgo_HPC/build-ucx-mpip/test_sssp" "--graph" "/home/swastik/GraphAlgo_HPC/data/test_small.mtx" "--variant" "p2p")
set_tests_properties(sssp_p2p_matches_serial PROPERTIES  _BACKTRACE_TRIPLES "/home/swastik/GraphAlgo_HPC/CMakeLists.txt;162;add_test;/home/swastik/GraphAlgo_HPC/CMakeLists.txt;0;")
add_test(sssp_rma_matches_serial "/usr/local/mpich/bin/mpiexec" "-np" "4" "/home/swastik/GraphAlgo_HPC/build-ucx-mpip/test_sssp" "--graph" "/home/swastik/GraphAlgo_HPC/data/test_small.mtx" "--variant" "rma")
set_tests_properties(sssp_rma_matches_serial PROPERTIES  _BACKTRACE_TRIPLES "/home/swastik/GraphAlgo_HPC/CMakeLists.txt;162;add_test;/home/swastik/GraphAlgo_HPC/CMakeLists.txt;0;")
add_test(sssp_neighbor_matches_serial "/usr/local/mpich/bin/mpiexec" "-np" "4" "/home/swastik/GraphAlgo_HPC/build-ucx-mpip/test_sssp" "--graph" "/home/swastik/GraphAlgo_HPC/data/test_small.mtx" "--variant" "neighbor")
set_tests_properties(sssp_neighbor_matches_serial PROPERTIES  _BACKTRACE_TRIPLES "/home/swastik/GraphAlgo_HPC/CMakeLists.txt;162;add_test;/home/swastik/GraphAlgo_HPC/CMakeLists.txt;0;")
add_test(sssp_am_matches_serial "/usr/local/mpich/bin/mpiexec" "-np" "4" "/home/swastik/GraphAlgo_HPC/build-ucx-mpip/test_sssp" "--graph" "/home/swastik/GraphAlgo_HPC/data/test_small.mtx" "--variant" "am")
set_tests_properties(sssp_am_matches_serial PROPERTIES  _BACKTRACE_TRIPLES "/home/swastik/GraphAlgo_HPC/CMakeLists.txt;162;add_test;/home/swastik/GraphAlgo_HPC/CMakeLists.txt;0;")
add_test(partition_coverage "/usr/local/mpich/bin/mpiexec" "-np" "4" "/home/swastik/GraphAlgo_HPC/build-ucx-mpip/partition_check" "--graph" "/home/swastik/GraphAlgo_HPC/data/test_small.mtx")
set_tests_properties(partition_coverage PROPERTIES  _BACKTRACE_TRIPLES "/home/swastik/GraphAlgo_HPC/CMakeLists.txt;167;add_test;/home/swastik/GraphAlgo_HPC/CMakeLists.txt;0;")
