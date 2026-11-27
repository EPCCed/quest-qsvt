#include "native_interpolation.hpp"
namespace test::approximation_bench {
auto construct_interpolation(Request const& request, Sequenced const& executor)
		-> Construction {
	return interpolation_construction(request, executor);
}
}  // namespace test::approximation_bench
