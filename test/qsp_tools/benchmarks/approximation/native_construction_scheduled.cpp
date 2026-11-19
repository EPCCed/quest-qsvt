#include "native_construction.hpp"
namespace test::approximation_bench {
auto construct(Request const& request, Scheduled const& executor)
		-> Construction {
	return construction(request, executor);
}
}  // namespace test::approximation_bench
