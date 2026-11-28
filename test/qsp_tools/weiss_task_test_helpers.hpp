#pragma once

#include <catch2/catch_test_macros.hpp>

#include <cfenv>
#include <concepts>
#include <utility>

#if defined(__SSE__)
#include <xmmintrin.h>
#endif

#include "disc_norm_report_test_utils.hpp"

namespace weiss_task_test_helpers {

class ScopedRoundingMode final {
 public:
	explicit ScopedRoundingMode(int mode) noexcept
			: original_{std::fegetround()}, active_{std::fesetround(mode) == 0} {}
	~ScopedRoundingMode() {
		if (original_ != -1) {
			static_cast<void>(std::fesetround(original_));
		}
	}

	[[nodiscard]] auto active() const noexcept -> bool { return active_; }

 private:
	int original_;
	bool active_;
};

auto check_polynomial_exact(auto const& actual, auto const& expected) -> void {
	REQUIRE(actual.offset() == expected.offset());
	REQUIRE(actual.size() == expected.size());
	CHECK(
			(actual.coeffs_dense().array() == expected.coeffs_dense().array()).all());
}

auto check_report_exact(auto const& actual, auto const& expected) -> void {
	check_polynomial_exact(actual.factor(), expected.factor());
	CHECK(qsp_tools::test::disc_norm_report::same_report(
			actual.admission().norm_enclosure(),
			expected.admission().norm_enclosure()));
	CHECK(actual.admission().gap_lower_bound() ==
	      expected.admission().gap_lower_bound());
	CHECK(actual.residual().upper_bound() == expected.residual().upper_bound());
	CHECK(actual.termination() == expected.termination());
	CHECK(actual.resources().iterations() == expected.resources().iterations());
	CHECK(actual.resources().final_grid_size() ==
	      expected.resources().final_grid_size());
	CHECK(actual.resources().peak_grid_size() ==
	      expected.resources().peak_grid_size());
	CHECK(actual.resources().final_workspace_bytes() ==
	      expected.resources().final_workspace_bytes());
	CHECK(actual.resources().peak_workspace_bytes() ==
	      expected.resources().peak_workspace_bytes());
	CHECK(actual.resources().work() == expected.resources().work());
}

}  // namespace weiss_task_test_helpers
