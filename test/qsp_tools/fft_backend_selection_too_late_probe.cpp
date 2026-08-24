// This probe deliberately bypasses qsvt_config's exported compile definition.
// Once Eigen has selected its default implementation, project configuration
// must reject an attempt to choose the backend in a header included too late.
#include <unsupported/Eigen/FFT>

#include "config/eigen.hpp"
