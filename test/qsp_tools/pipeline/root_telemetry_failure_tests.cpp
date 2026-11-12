#include "root_telemetry_test_support.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

TEST_CASE("Exceptional pipeline roots preserve measured inverse telemetry",
          "[unit][qsp][pipeline][evidence][inverse-late][root-telemetry]") {
	auto const controls = GENERATE(false, true);
	CAPTURE(controls);
	qsp_pipeline_test::check_root_failure_preserves_measured_telemetry(
			hpx::execution::sequenced_executor{}, controls);
}
