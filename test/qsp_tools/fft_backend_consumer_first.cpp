#include "fft_backend_test_prelude.hpp"

#include <unsupported/Eigen/FFT>

#include "config/eigen.hpp"
#include "fft_backend_test_support.hpp"

static_assert(
		test::support::fft_backend::selected_for_all_v<float, double, long double>);
