#include "native_construction.hpp"
#include "native_constrained_dispatch.hpp"
namespace test::approximation_bench {
auto construct(Request const& request, Sequenced const& executor)
		-> Construction {
	if (request.method == "constrained_lp" || request.method == "constrained_exchange")
		return construct_constrained(request, executor);
	return construction(request, executor);
}
}  // namespace test::approximation_bench
