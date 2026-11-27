#include "native_filter.hpp"
#include "native_filter_dispatch.hpp"
namespace test::approximation_bench {
auto construct_filter(Request const& request, Scheduled const& executor)
		-> Construction {
	return filter_construction(request, executor);
}
}  // namespace test::approximation_bench
