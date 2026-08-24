// This source is compiled with one deliberately conflicting Eigen backend
// macro.  The configured header must reject the conflict itself; keeping the
// probe free of Eigen FFT includes prevents a missing optional dependency from
// satisfying the negative test for the wrong reason.
#include "config/eigen.hpp"
