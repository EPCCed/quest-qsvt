#include "native_synthesis.hpp"
namespace test::approximation_bench {
auto profile_phase(Request const& request, Scheduled const& executor) -> Row {
	return numerical<synthesis::PipelineRoute::phases, Scheduled, true>(request,
	                                                                    executor);
}
}  // namespace test::approximation_bench
