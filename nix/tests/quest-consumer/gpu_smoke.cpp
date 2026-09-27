#include <quest.h>

#include <cmath>
#include <cstdio>

int main() {
  initCustomQuESTEnv(0, 1, 0);
  const auto env = getQuESTEnv();
  const bool env_ok = !env.isDistributed && env.isGpuAccelerated &&
                      env.isCuQuantumEnabled && env.rank == 0 &&
                      env.numNodes == 1;

  auto qureg = createCustomQureg(2, 0, 0, 1, 0);
  const bool qureg_ok = !qureg.isDistributed && qureg.isGpuAccelerated;
  initZeroState(qureg);
  applyHadamard(qureg, 0);
  applyControlledPauliX(qureg, 0, 1);

  const double half = 1.0 / std::sqrt(2.0);
  const double tolerance = 2e-12;
  bool amplitudes_ok = true;
  for (int i = 0; i < 4; ++i) {
    const auto amp = getQuregAmp(qureg, i);
    const double expected = (i == 0 || i == 3) ? half : 0.0;
    amplitudes_ok &= std::abs(amp.real() - expected) <= tolerance &&
                     std::abs(amp.imag()) <= tolerance;
  }

  destroyQureg(qureg);
  finalizeQuESTEnv();
  if (!env_ok || !qureg_ok || !amplitudes_ok) {
    std::fputs("GPU/cuQuantum QuEST Bell-state smoke failed\n", stderr);
    return 1;
  }
  return 0;
}
