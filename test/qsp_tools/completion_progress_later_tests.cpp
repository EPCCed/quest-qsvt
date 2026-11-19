#include "completion_progress_later_test_support.hpp"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("Later completion resource rejection preserves completed progress",
          "[unit][weiss][completion][progress-later][sequenced]") {
	using namespace weiss_progress_later_test;
	auto limit = Limit::work;
	SECTION("next iteration work exceeds the remaining cap") {}
	SECTION("next iteration workspace exceeds the cap") {
		limit = Limit::workspace;
	}
	static_cast<void>(
			check_later_rejection(hpx::execution::sequenced_executor{}, limit));
}
