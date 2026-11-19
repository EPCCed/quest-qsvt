#include "native_synthesis.hpp"
namespace test::approximation_bench {
auto profile_phase(Request const& request, Sequenced const& executor) -> Row {
	return numerical<synthesis::PipelineRoute::phases, Sequenced, true>(request,
	                                                                    executor);
}
}  // namespace test::approximation_bench
