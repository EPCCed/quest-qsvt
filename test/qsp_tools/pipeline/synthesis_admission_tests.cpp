#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <utility>
#include <variant>

namespace {

using namespace qsp_pipeline_test;
using namespace qsp_tools;
using namespace qsp_tools::solvers;

// Ordinary synthesis must establish contractivity before completion: a source
// whose norm exceeds one is non-contractive, and a valid source whose gap the
// norm cap cannot establish is a resource failure.
template <PipelineRoute Route, typename Executor>
auto check_rejection(Executor executor) -> void {
	for (auto const violation : {true, false}) {
		CAPTURE(Route, violation);
		auto options = Options{};
		CHECK_FALSE(options.analysis.phase_certificate);
		CHECK_FALSE(options.analysis.phase_total_certificate);
		CHECK_FALSE(options.analysis.reflection_certificate);
		CHECK_FALSE(options.analysis.fast_diagnostic);
		auto source = violation
		                  ? Polynomial{{Scalar{1.25, 0.0}}, 0}
		                  : Polynomial{{Scalar{0.375, 0.0}, Scalar{},
		                                Scalar{0.375, 0.0}, Scalar{},
		                                Scalar{-0.375, 0.0}},
		                               0};
		if (!violation)
			options.norm.max_grid_size = 1;
		auto request = [&] {
			if constexpr (Route == PipelineRoute::phases)
				return make_polynomial_phase_request(std::move(source), options);
			else
				return make_polynomial_control_request(std::move(source), options);
		}();
		REQUIRE(request);
		auto result = run_qsp(executor, std::move(*request));
		REQUIRE_FALSE(result);
		CHECK(result.error().location().stage == PipelineStage::norm);
		CHECK(result.error().code() ==
		      (violation ? PipelineFailureCode::non_contractive_target
		                 : PipelineFailureCode::resource_limit));
		auto const* cause = std::get_if<weiss::Error>(&result.error().cause());
		REQUIRE(cause);
		CHECK(*cause == (violation ? weiss::Error::InvalidPolynomial
		                          : weiss::Error::GridLimit));
	}
}

}  // namespace

TEST_CASE("Default synthesis requires contractivity admission",
          "[unit][qsp][pipeline][synthesis-admission]") {
	auto const scheduled = GENERATE(false, true);
	CAPTURE(scheduled);
	with_executor(scheduled, [](auto executor) {
		check_rejection<PipelineRoute::phases>(executor);
		check_rejection<PipelineRoute::controls>(executor);
	});
}
