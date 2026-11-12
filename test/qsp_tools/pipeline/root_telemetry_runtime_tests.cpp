#include "root_telemetry_test_support.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

TEST_CASE("Exceptional scheduled roots preserve measured inverse telemetry",
          "[unit][qsp][pipeline][evidence][inverse-late][root-telemetry]["
          "scheduled]") {
	auto const controls = GENERATE(false, true);
	CAPTURE(controls);
	auto runtime = qsp_pipeline_test::RuntimeOwner{};
	auto executor = hpx::run_as_hpx_thread([] {
		return qsp_tools::execution::make_scheduled_executor(
				hpx::resource::get_thread_pool("default"));
	});
	qsp_pipeline_test::check_root_failure_preserves_measured_telemetry(
			std::move(executor), controls);
}
