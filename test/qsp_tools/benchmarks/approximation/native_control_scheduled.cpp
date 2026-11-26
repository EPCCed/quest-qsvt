#include "native_synthesis.hpp"
namespace test::approximation_bench {
auto run_control(Request const& request, Scheduled const& executor) -> Row {
	return numerical<synthesis::PipelineRoute::controls>(request, executor);
}
}  // namespace test::approximation_bench
