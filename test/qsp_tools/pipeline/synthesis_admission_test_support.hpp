#pragma once

#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

namespace qsp_pipeline_test::synthesis_admission {

template <qsp_tools::solvers::PipelineRoute Route, typename Executor>
auto check_rejection(Executor executor) -> void {
	using namespace qsp_tools;
	using namespace qsp_tools::solvers;
	for (auto const violation : {true, false}) {
		CAPTURE(Route, violation);
		auto options = Options{};
		options.retention.max_bytes = 0;
		CHECK_FALSE(options.analysis.phase_certificate);
		CHECK_FALSE(options.analysis.phase_total_certificate);
		CHECK_FALSE(options.analysis.reflection_certificate);
		CHECK_FALSE(options.analysis.fast_diagnostic);
		// The nonconstant source has a coefficient bound above one, so the
		// one-point cap cannot establish its otherwise valid contraction gap.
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
		// Exercise ordinary numerical synthesis, not the admission-only endpoint.
		auto result = run_qsp(executor, std::move(*request));
		REQUIRE_FALSE(result);
		CHECK(result.error().location().stage == PipelineStage::norm);
		CHECK(result.error().location().index == 1);
		CHECK(result.error().code() ==
		      (violation ? PipelineFailureCode::non_contractive_target
		                 : PipelineFailureCode::resource_limit));
		auto const* cause = std::get_if<weiss::Error>(&result.error().cause());
		REQUIRE(cause);
		CHECK(*cause == (violation ? weiss::Error::InvalidPolynomial
		                          : weiss::Error::GridLimit));
	}
}

}  // namespace qsp_pipeline_test::synthesis_admission
