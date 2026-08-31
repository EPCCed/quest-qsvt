#include "test_support.hpp"

#include <hpx/modules/executors.hpp>

#include <catch2/catch_test_macros.hpp>

#include <utility>
#include <variant>

namespace {

using qsp_pipeline_test::CertifiedConstant;
using qsp_pipeline_test::Options;
using qsp_pipeline_test::Polynomial;
using qsp_pipeline_test::Real;
using qsp_pipeline_test::Scalar;

TEST_CASE("Unified function-to-phase graph retains atomic certified evidence",
					"[unit][qsp][pipeline][function][evidence]") {
	auto request = qsp_tools::solvers::make_function_phase_request<Real>(
			CertifiedConstant{}, 0,
			qsp_tools::critical_point::interval_t<Real>{-1.0, 1.0}, Options{});
	REQUIRE(request.has_value());

	auto result = qsp_tools::solvers::run_qsp(
			hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE(result.has_value());

	auto const* source =
			std::get_if<qsp_tools::solvers::FunctionSourceEvidence<Real>>(
					&result->source());
	REQUIRE(source != nullptr);
	CHECK(source->approximation.termination() ==
	      qsp_tools::remez::RemezTermination::Certified);
	CHECK(source->domain_map().domain().lower_unchecked() == -1.0);
	CHECK(source->domain_map().domain().upper_unchecked() == 1.0);

	auto const* outcome =
			std::get_if<qsp_tools::solvers::PhasePipelineOutcome<Real>>(
					&result->outcome());
	REQUIRE(outcome != nullptr);
	CHECK(outcome->phases.values().size() == 1U);
	REQUIRE(result->reflection().reflection_coefficients != nullptr);
	CHECK(result->reflection().reflection_coefficients->size() == 1U);
	CHECK(result->reflection()
	          .direct_certificate.reconstruction_upper_bound()
	          .has_value());
	CHECK(result->reflection().direct_certificate.response_upper_bound() <=
	      result->options().gamma_response_tolerance);
	CHECK(result->reflection().nlft.final_resident_coefficients_bytes == 0U);
	CHECK(result->reflection().nlft.final_leased_physical_bytes == 0U);
	CHECK(result->reflection().nlft.final_active_coefficient_leases == 0U);
	CHECK(result->reflection().nlft.final_active_leases == 0U);
	REQUIRE(result->reflection().fast_diagnostic.has_value());
	REQUIRE(result->reflection().fast_diagnostic->has_value());
	CHECK(result->reflection().fast_diagnostic->value().response_l1_upper_bound <=
	      result->options().gamma_response_tolerance);
	CHECK(outcome->evidence.exported_phase_certificate.response_upper_bound() <=
	      result->options().phase_response_tolerance);
	CHECK(result->outward_total_upper_bound().has_value());
}

TEST_CASE("Fast reconstruction diagnostics are an explicit optional branch",
					"[unit][qsp][pipeline][diagnostic]") {
	auto options = Options{};
	options.collect_fast_diagnostic = false;
	auto request = qsp_tools::solvers::make_polynomial_phase_request(
			Polynomial{{Scalar{0.25, 0.0}}, 0}, options);
	REQUIRE(request.has_value());

	auto result = qsp_tools::solvers::run_qsp(
			hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE(result.has_value());
	CHECK_FALSE(result->reflection().fast_diagnostic.has_value());
}

TEST_CASE("Unified control route is explicit about pre-lowering evidence scope",
					"[unit][qsp][pipeline][controls][evidence]") {
	auto request = qsp_tools::solvers::make_polynomial_control_request(
			Polynomial{{Scalar{0.25, 0.0}}, 0}, Options{});
	REQUIRE(request.has_value());

	auto result = qsp_tools::solvers::run_qsp(
			hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE(result.has_value());
	auto const* outcome =
			std::get_if<qsp_tools::solvers::ControlPipelineOutcome<Real>>(
					&result->outcome());
	REQUIRE(outcome != nullptr);
	CHECK(outcome->controls.gates.size() == 1U);
	CHECK_FALSE(result->outward_total_upper_bound().has_value());
}

TEST_CASE("Direct-certificate caps remain independent pipeline policies",
					"[unit][qsp][pipeline][resources][direct-certificate]") {
	auto options = Options{};
	options.direct_certificate.max_work = 1U;
	auto request = qsp_tools::solvers::make_polynomial_phase_request(
			Polynomial{{Scalar{0.0, 0.0}, Scalar{0.25, 0.0}}, 0}, options);
	REQUIRE(request.has_value());

	auto result = qsp_tools::solvers::run_qsp(
			hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error().code() ==
	      qsp_tools::solvers::PipelineFailureCode::resource_limit);
	CHECK(std::holds_alternative<qsp_tools::solvers::direct_certificate::Failure>(
			result.error().cause()));
	CHECK(std::get<qsp_tools::solvers::direct_certificate::Failure>(
						result.error().cause()) ==
	      qsp_tools::solvers::direct_certificate::Failure::WorkLimit);
}

TEST_CASE("Direct-certificate internal failures do not blame admitted sources",
					"[unit][qsp][pipeline][failure-mapping]") {
	auto const non_finite = qsp_tools::solvers::detail::map_direct_failure<Real>(
			qsp_tools::solvers::direct_certificate::Failure::InvalidInput);
	auto const support = qsp_tools::solvers::detail::map_direct_failure<Real>(
			qsp_tools::solvers::direct_certificate::Failure::SupportRange);

	CHECK(non_finite.code ==
	      qsp_tools::solvers::PipelineFailureCode::numerical_failure);
	CHECK(support.code ==
	      qsp_tools::solvers::PipelineFailureCode::executor_failure);
}

}  // namespace
