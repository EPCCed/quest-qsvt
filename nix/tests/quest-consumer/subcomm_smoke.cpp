#include <quest.h>

#include <mpi.h>

#include <cmath>
#include <cstdio>

int main(int argc, char** argv) {
  if (MPI_Init(&argc, &argv) != MPI_SUCCESS) {
    return 1;
  }

  int world_rank = -1;
  int world_size = 0;
  MPI_Comm_rank(MPI_COMM_WORLD, &world_rank);
  MPI_Comm_size(MPI_COMM_WORLD, &world_size);
  MPI_Comm group = MPI_COMM_NULL;
  MPI_Comm_split(MPI_COMM_WORLD, world_rank % 2, world_rank, &group);

  int group_rank = -1;
  int group_size = 0;
  MPI_Comm_rank(group, &group_rank);
  MPI_Comm_size(group, &group_size);
  bool local_ok = world_size == 4 && group_size == 2 &&
                  group_rank == world_rank / 2;

  if (world_rank % 2 == 0) {
    initCustomMpiCommQuESTEnv(group, 0, 0);
    const auto env = getQuESTEnv();
    local_ok &= env.isDistributed && env.isMpiUserOwned &&
                !env.isGpuAccelerated && env.rank == group_rank &&
                env.numNodes == 2;

    auto qureg = createCustomQureg(2, 0, 1, 0, 0);
    local_ok &= qureg.isDistributed && !qureg.isGpuAccelerated &&
                qureg.rank == group_rank && qureg.numNodes == 2 &&
                qureg.numAmpsPerNode == 2;
    initZeroState(qureg);
    applyHadamard(qureg, 0);
    applyControlledPauliX(qureg, 0, 1);

    const double half = 1.0 / std::sqrt(2.0);
    const double tolerance = 2e-12;
    for (int i = 0; i < 4; ++i) {
      const auto amp = getQuregAmp(qureg, i);
      const double expected = (i == 0 || i == 3) ? half : 0.0;
      local_ok &= std::abs(amp.real() - expected) <= tolerance &&
                  std::abs(amp.imag()) <= tolerance;
    }
    destroyQureg(qureg);
    finalizeQuESTEnv();
  } else {
    int rank_sum = 0;
    MPI_Allreduce(&world_rank, &rank_sum, 1, MPI_INT, MPI_SUM, group);
    local_ok &= rank_sum == 4;
  }

  int mpi_finalized = 1;
  MPI_Finalized(&mpi_finalized);
  local_ok &= mpi_finalized == 0;

  const int local_failure = local_ok ? 0 : 1;
  int any_failure = 1;
  MPI_Allreduce(&local_failure, &any_failure, 1, MPI_INT, MPI_MAX,
                MPI_COMM_WORLD);
  MPI_Comm_free(&group);
  MPI_Finalize();

  if (world_rank == 0 && any_failure) {
    std::fputs("QuEST four-rank subcommunicator smoke failed\n", stderr);
  }
  return any_failure;
}
