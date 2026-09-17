#include "fft_backend_test_prelude.hpp"

#include "weiss.hpp"

#include "fft_backend_test_support.hpp"

static_assert(
		test::support::fft_backend::selected_for_all_v<float, double, long double>);
