#include "native_synthesis.hpp"
namespace test::approximation_bench {
auto run_phase(Request const& request, Sequenced const& executor) -> Row {
	return numerical<synthesis::PipelineRoute::phases>(request, executor);
}
}  // namespace test::approximation_bench
