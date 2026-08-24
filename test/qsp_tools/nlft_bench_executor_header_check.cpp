#include "nlft_bench_executor.hpp"

namespace {
[[maybe_unused]] auto header_compiles() -> void {
	auto const evidence = test::nlft_bench::ExecutorEvidence{};
	(void)test::nlft_bench::validate_executor(
			evidence, test::nlft_bench::ExecutorCapabilities{});
}
}  // namespace
