#include "native_construction.hpp"
#include "native_interpolation_dispatch.hpp"
namespace test::approximation_bench {
auto construct(Request const& request, Sequenced const& executor)
		-> Construction {
	if (request.method == "interpolation_extrema_fft" || request.method == "interpolation_roots_fft")
		return construct_interpolation(request, executor);
	return construction(request, executor);
}
}  // namespace test::approximation_bench
