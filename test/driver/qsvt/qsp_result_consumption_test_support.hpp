#pragma once

#include <cli_driver.hpp>

#include <catch2/catch_test_macros.hpp>

namespace qsp_result_consumption_test {
namespace driver = qsvt::cli_driver;
namespace solvers = driver::qsp_solvers;

template <solvers::PipelineRoute Route>
auto check() -> void {
	auto options = solvers::PipelineOptions<double>{};
	options.analysis.direct_certificate.max_work = 1;
	if constexpr (Route == solvers::PipelineRoute::phases)
		options.analysis.phase_certificate = true;
	else
		options.analysis.reflection_certificate = true;
	auto request = [&] {
		auto polynomial = driver::PolyChebyshev{{driver::ComplexScalar{0.25, 0.0}},
		                                      0};
		if constexpr (Route == solvers::PipelineRoute::phases)
			return solvers::make_polynomial_phase_request(std::move(polynomial),
			                                              options);
		else
			return solvers::make_polynomial_control_request(std::move(polynomial),
			                                                options);
	}();
	REQUIRE(request);
	auto result = solvers::run_qsp(qsp_tools::execution::SequencedExecutor{},
	                              std::move(*request));
	REQUIRE(result);
	REQUIRE(result->numerical);
	CHECK_FALSE(result->execution_failure);
	auto const& analysis = [&]() -> auto const& {
		if constexpr (Route == solvers::PipelineRoute::phases)
			return result->analysis.phase_certificate;
		else
			return result->analysis.reflection_certificate;
	}();
	REQUIRE(analysis);
	REQUIRE_FALSE(analysis->has_value());
	auto const original = result->numerical;
	// Optional analysis does not prevent consuming completed numerical output.
	auto allowed = driver::qsp_numerical_output(*result);
	REQUIRE(allowed);
	CHECK(*allowed == original);
	// The public aggregate models a completed value with an independent
	// post-numerical execution failure; no invented QSP executor is needed.
	result->execution_failure = solvers::PipelineExecutionFailure{
			{solvers::PipelineStage::report, 7},
			solvers::PipelineFailureCode::resource_limit,
			solvers::PipelineInfrastructureFailure{
					.kind =
							solvers::PipelineInfrastructureFailureKind::allocation_failure,
					.requested = 64,
					.available = 32}};
	auto rejected = driver::qsp_numerical_output(*result);
	REQUIRE_FALSE(rejected);
	CHECK(rejected.error().find("report:7") != std::string::npos);
	CHECK(rejected.error().find("solver resource limit") != std::string::npos);
	CHECK(rejected.error().find("allocation_failure") != std::string::npos);
	CHECK(rejected.error().find("requested=64") != std::string::npos);
	CHECK(rejected.error().find("available=32") != std::string::npos);
	CHECK(result->numerical == original);
	CHECK_FALSE(analysis->has_value());
	CHECK(result->execution_failure->location.index == 7);
}
}  // namespace qsp_result_consumption_test
