#include "native_synthesis.hpp"
namespace test::approximation_bench {
auto profile_control(Request const& request, Scheduled const& executor) -> Row {
	return numerical<synthesis::PipelineRoute::controls, Scheduled, true>(
			request, executor);
}
}  // namespace test::approximation_bench
