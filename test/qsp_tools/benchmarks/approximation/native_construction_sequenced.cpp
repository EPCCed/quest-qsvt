#include "native_construction.hpp"
#include "native_filter_dispatch.hpp"
namespace test::approximation_bench {
auto construct(Request const& request, Sequenced const& executor)
		-> Construction {
	if (request.method == "lin_tong_isolated" || request.method == "rule_gaussian_sign")
		return construct_filter(request, executor);
	return construction(request, executor);
}
}  // namespace test::approximation_bench
