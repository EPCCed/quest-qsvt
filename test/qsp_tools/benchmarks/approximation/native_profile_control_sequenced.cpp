#include "native_synthesis.hpp"
namespace test::approximation_bench {
auto profile_control(Request const& request, Sequenced const& executor) -> Row {
	return numerical<synthesis::PipelineRoute::controls, Sequenced, true>(
			request, executor);
}
}  // namespace test::approximation_bench
