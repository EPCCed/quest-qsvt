#include "native_reciprocal.hpp"
#include "native_reciprocal_dispatch.hpp"
namespace test::approximation_bench {
auto construct_reciprocal(Request const& request, Sequenced const& executor)
		-> Construction {
	return reciprocal_construction(request, executor);
}
}  // namespace test::approximation_bench
