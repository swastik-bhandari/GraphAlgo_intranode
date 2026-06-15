// Minimal MPI smoke test: each rank reports its rank and the world size.
// Confirms the CMake + MPI toolchain works end-to-end before any real
// algorithm code is written.
#include <mpi.h>

#include <cstdio>

int main(int argc, char** argv) {
    MPI_Init(&argc, &argv);

    int rank = 0;
    int size = 0;
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &size);

    char name[MPI_MAX_PROCESSOR_NAME];
    int name_len = 0;
    MPI_Get_processor_name(name, &name_len);

    std::printf("Hello from rank %d of %d on %s\n", rank, size, name);

    MPI_Finalize();
    return 0;
}
