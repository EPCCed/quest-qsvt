#pragma once

#include <cstddef>
#include <optional>
#include <vector>

namespace qsp_pipeline_test::qualification {
struct Summary final {
	bool admitted{};
	int failure_code{-1};
	int failure_cause{-1};
	double lower{};
	double upper{};
	double gap{};
	int termination{};
	std::optional<int> resource;
	std::size_t bound_work{};
	std::size_t adaptive_work{};
	std::size_t admission_work{};
	auto operator==(Summary const&) const -> bool = default;
};

// Definitions live in executor-specific translation units, so a scheduled
// comparison does not instantiate the sequenced graph in the same compiler job.
auto phase_sequenced_summary() -> std::vector<Summary>;
auto control_sequenced_summary() -> std::vector<Summary>;
}  // namespace qsp_pipeline_test::qualification
