#include "native_constrained.hpp"
#include "native_constrained_dispatch.hpp"

namespace test::approximation_bench {
auto construct_constrained(Request const& request, Sequenced const& executor)
    -> Construction {
	return constrained_construction(request, executor);
}
}  // namespace test::approximation_bench
