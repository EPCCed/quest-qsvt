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

TEST_CASE("Inverse planning rejection preserves completed upstream evidence",
          "[unit][qsp][pipeline][evidence][inverse-plan]") {
	auto options = Options{};
	options.nlft.max_resident_bytes = 1U;
	options.retention = {
			.source = true, .normalized_target = true, .completion = true};
	auto request = qsp_tools::solvers::make_polynomial_phase_request(
			Polynomial{{Scalar{0.0, 0.0}, Scalar{0.25, 0.0}}, 0}, options);
	REQUIRE(request.has_value());
	auto result = qsp_tools::solvers::run_qsp(
			hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error().location() ==
	      qsp_tools::solvers::PipelineFailureLocation{
						.stage = qsp_tools::solvers::PipelineStage::inverse_nlft,
						.index = 0});
	CHECK(result.error().code() ==
	      qsp_tools::solvers::PipelineFailureCode::resource_limit);
	REQUIRE(
			std::holds_alternative<qsp_tools::nlft::Error>(result.error().cause()));
	CHECK(std::get<qsp_tools::nlft::Error>(result.error().cause()) ==
	      qsp_tools::nlft::Error::ResourceLimit);
	auto const& evidence = result.error().available_evidence();
	REQUIRE(evidence);
	REQUIRE(evidence->source);
	REQUIRE(evidence->normalized_target);
	REQUIRE(evidence->completion);
	CHECK(evidence->normalized_target->size() == 2);
	CHECK(evidence->normalized_target->at(0) == Scalar{0.125, 0.0});
	CHECK(evidence->normalized_target->at(1) == Scalar{0.125, 0.0});
	auto const* source =
			std::get_if<qsp_tools::solvers::PolynomialSourceSnapshot<Real>>(
					&*evidence->source);
	REQUIRE(source);
	CHECK(source->basis == qsp_tools::polynomial::Basis::Chebyshev);
	CHECK(source->offset == 0);
	REQUIRE(source->coefficients.size() == 2);
	CHECK(source->coefficients(0) == Scalar{});
	CHECK(source->coefficients(1) == Scalar{0.25, 0.0});
	CHECK(evidence->admitted_gap_lower_bound ==
	      evidence->completion->admission().gap_lower_bound());
	CHECK(evidence->completion->admission().gap_lower_bound() > 0.7);
	CHECK_FALSE(evidence->nlft);
	CHECK_FALSE(evidence->reflection_coefficients);
	CHECK_FALSE(evidence->fast_diagnostic);
}

TEST_CASE(
		"Generalized inverse planning rejection owns the exact requested evidence",
		"[unit][qsp][pipeline][evidence][inverse-plan][controls]") {
	auto failure = [] {
		auto options = Options{};
		options.nlft.max_resident_bytes = 1U;
		options.retention = {
				.source = true, .normalized_target = true, .completion = true};
		auto request = qsp_tools::solvers::make_polynomial_control_request(
				Polynomial{{Scalar{0.125, 0.0}, Scalar{0.0625, 0.0}}, 0}, options);
		REQUIRE(request.has_value());
		auto result = qsp_tools::solvers::run_qsp(
				hpx::execution::sequenced_executor{}, std::move(*request));
		REQUIRE_FALSE(result.has_value());
		return std::move(result.error());
	}();
	CHECK(failure.location() ==
	      qsp_tools::solvers::PipelineFailureLocation{
						.stage = qsp_tools::solvers::PipelineStage::inverse_nlft,
						.index = 0});
	CHECK(failure.code() ==
	      qsp_tools::solvers::PipelineFailureCode::resource_limit);
	REQUIRE(std::holds_alternative<qsp_tools::nlft::Error>(failure.cause()));
	CHECK(std::get<qsp_tools::nlft::Error>(failure.cause()) ==
	      qsp_tools::nlft::Error::ResourceLimit);
	auto const& evidence = failure.available_evidence();
	REQUIRE(evidence);
	REQUIRE(evidence->source);
	REQUIRE(evidence->normalized_target);
	REQUIRE(evidence->completion);
	auto const* source =
			std::get_if<qsp_tools::solvers::PolynomialSourceSnapshot<Real>>(
					&*evidence->source);
	REQUIRE(source);
	CHECK(source->basis == qsp_tools::polynomial::Basis::Chebyshev);
	CHECK(source->offset == 0);
	REQUIRE(source->coefficients.size() == 2);
	CHECK(source->coefficients(0) == Scalar{0.125, 0.0});
	CHECK(source->coefficients(1) == Scalar{0.0625, 0.0});
	CHECK(evidence->normalized_target->offset() == 0);
	REQUIRE(evidence->normalized_target->size() == 2);
	CHECK(evidence->normalized_target->at(0) == Scalar{0.125, 0.0});
	CHECK(evidence->normalized_target->at(1) == Scalar{0.0625, 0.0});
	CHECK(evidence->admitted_gap_lower_bound ==
	      evidence->completion->admission().gap_lower_bound());
	REQUIRE(evidence->admitted_gap_lower_bound);
	CHECK(*evidence->admitted_gap_lower_bound > 0.8);
	CHECK(evidence->completion->residual().upper_bound() <= 2e-12);
	CHECK_FALSE(evidence->nlft);
	CHECK_FALSE(evidence->reflection_coefficients);
	CHECK_FALSE(evidence->direct_certificate);
	CHECK_FALSE(evidence->fast_diagnostic);
}

TEST_CASE(
		"Inverse planning retains essential typed failure without extensive "
		"evidence",
		"[unit][qsp][pipeline][evidence][inverse-plan][retention]") {
	auto options = Options{};
	options.nlft.max_resident_bytes = 1U;
	auto request = qsp_tools::solvers::make_polynomial_phase_request(
			Polynomial{{Scalar{}, Scalar{0.25, 0.0}}, 0}, options);
	REQUIRE(request.has_value());
	auto result = qsp_tools::solvers::run_qsp(
			hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error().location() ==
	      qsp_tools::solvers::PipelineFailureLocation{
						.stage = qsp_tools::solvers::PipelineStage::inverse_nlft,
						.index = 0});
	CHECK(result.error().code() ==
	      qsp_tools::solvers::PipelineFailureCode::resource_limit);
	REQUIRE(
			std::holds_alternative<qsp_tools::nlft::Error>(result.error().cause()));
	CHECK(std::get<qsp_tools::nlft::Error>(result.error().cause()) ==
	      qsp_tools::nlft::Error::ResourceLimit);
	CHECK_FALSE(result.error().available_evidence());
}

TEST_CASE(
		"Retention caps admit exact boundaries and preserve earlier committed "
		"artifacts",
		"[unit][qsp][pipeline][evidence][retention][resources]") {
	using namespace qsp_tools::solvers;
	auto options = Options{};
	options.nlft.max_resident_bytes = 1U;
	options.retention = {.source = true,
	                     .normalized_target = true,
	                     .completion = true,
	                     .max_bytes = 0};
	auto run = [&] {
		auto request = make_polynomial_phase_request(
				Polynomial{{Scalar{}, Scalar{0.25, 0.0}}, 0}, options);
		REQUIRE(request.has_value());
		return run_qsp(hpx::execution::sequenced_executor{}, std::move(*request));
	};
	for (auto const stage :
	     {PipelineStage::materialization, PipelineStage::preparation,
	      PipelineStage::completion}) {
		auto result = run();
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error().location().stage == stage);
		CHECK(result.error().code() == PipelineFailureCode::resource_limit);
		auto const* cause =
				std::get_if<PipelineInfrastructureFailure>(&result.error().cause());
		REQUIRE(cause);
		CHECK(cause->kind == PipelineInfrastructureFailureKind::retention_limit);
		CHECK(cause->available == options.retention.max_bytes);
		REQUIRE(cause->requested > cause->available);
		auto const& evidence = result.error().available_evidence();
		if (stage == PipelineStage::materialization) {
			CHECK_FALSE(evidence);
		} else {
			REQUIRE(evidence);
			REQUIRE(evidence->source);
			CHECK(static_cast<bool>(evidence->normalized_target) ==
			      (stage == PipelineStage::completion));
			// The scalar gap is sealed by mandatory admission before completion
			// ownership is reserved; earlier preparation failure has no gap.
			if (stage == PipelineStage::completion) {
				CHECK(evidence->admitted_gap_lower_bound == 0.75);
			} else {
				CHECK_FALSE(evidence->admitted_gap_lower_bound);
			}
			CHECK_FALSE(evidence->norm_bound);
			CHECK_FALSE(evidence->admitted_target);
			CHECK_FALSE(evidence->completion);
			CHECK_FALSE(evidence->nlft);
		}
		// One below the reported charge must reject this same producer.
		auto const exact = cause->requested;
		options.retention.max_bytes = exact - 1U;
		auto below = run();
		REQUIRE_FALSE(below.has_value());
		CHECK(below.error().location().stage == stage);
		auto const* below_cause =
				std::get_if<PipelineInfrastructureFailure>(&below.error().cause());
		REQUIRE(below_cause);
		CHECK(below_cause->kind ==
		      PipelineInfrastructureFailureKind::retention_limit);
		CHECK(below_cause->requested == exact);
		// The exact charge admits this producer, reaching the next boundary.
		options.retention.max_bytes = exact;
	}
	auto result = run();
	REQUIRE_FALSE(result.has_value());
	CHECK(result.error().location().stage == PipelineStage::inverse_nlft);
	REQUIRE(result.error().available_evidence());
	CHECK(result.error().available_evidence()->completion != nullptr);
}

TEST_CASE("Retention selection keeps unrequested upstream artifacts absent",
          "[unit][qsp][pipeline][evidence][retention]") {
	auto options = Options{};
	options.nlft.max_resident_bytes = 1U;
	options.retention.normalized_target = true;
	auto request = qsp_tools::solvers::make_polynomial_phase_request(
			Polynomial{{Scalar{}, Scalar{0.25, 0.0}}, 0}, options);
	REQUIRE(request.has_value());
	auto result = qsp_tools::solvers::run_qsp(
			hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE_FALSE(result.has_value());
	auto const& evidence = result.error().available_evidence();
	REQUIRE(evidence);
	CHECK_FALSE(evidence->source);
	CHECK(evidence->normalized_target != nullptr);
	CHECK(evidence->admitted_gap_lower_bound == 0.75);
	CHECK_FALSE(evidence->norm_bound);
	CHECK_FALSE(evidence->admitted_target);
	CHECK_FALSE(evidence->completion);
	CHECK_FALSE(evidence->nlft);
}

TEST_CASE(
		"Function-to-phase synthesis retains explicitly selected scoped evidence",
		"[unit][qsp][pipeline][function][evidence]") {
	auto options = Options{};
	options.retention.source = true;
	options.analysis.phase_certificate = true;
	options.analysis.reflection_certificate = true;
	options.analysis.phase_total_certificate = true;
	options.analysis.fast_diagnostic = true;
	auto request = qsp_tools::solvers::make_function_phase_request<Real>(
			CertifiedConstant{}, 0,
			qsp_tools::critical_point::interval_t<Real>{-1.0, 1.0}, options);
	REQUIRE(request);
	auto result = qsp_tools::solvers::run_qsp(
			hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE(result);
	REQUIRE(result->retained);
	REQUIRE(result->retained->source);
	auto const* source =
			std::get_if<qsp_tools::solvers::FunctionSourceEvidence<Real>>(
					result->retained->source.get());
	REQUIRE(source);
	CHECK(source->approximation.termination() ==
	      qsp_tools::remez::RemezTermination::Certified);
	CHECK(source->domain_map().domain().lower_unchecked() == -1.0);
	CHECK(source->domain_map().domain().upper_unchecked() == 1.0);
	REQUIRE(result->numerical);
	CHECK(result->numerical->phases.values().size() == 1U);
	REQUIRE(result->analysis.reflection_certificate);
	REQUIRE(result->analysis.reflection_certificate->has_value());
	auto const& reflection = result->analysis.reflection_certificate->value();
	CHECK(reflection.reflection_coefficients().size() == 1U);
	CHECK(reflection.report().reconstruction_upper_bound());
	CHECK(reflection.report().response_upper_bound() <= 1e-11);
	auto const& inverse = result->numerical->facts.inverse;
	REQUIRE(inverse.final_telemetry);
	CHECK(inverse.final_telemetry->resident_coefficients_bytes == 0U);
	CHECK(inverse.final_telemetry->leased_physical_bytes == 0U);
	CHECK(inverse.final_telemetry->active_coefficient_leases == 0U);
	CHECK(inverse.final_telemetry->active_leases == 0U);
	REQUIRE(result->analysis.fast_diagnostic);
	REQUIRE(result->analysis.fast_diagnostic->has_value());
	CHECK(result->analysis.fast_diagnostic->value().response_l1_upper_bound <=
	      1e-11);
	REQUIRE(result->analysis.phase_certificate);
	REQUIRE(result->analysis.phase_certificate->has_value());
	CHECK(result->analysis.phase_certificate->value()
	          .report()
	          .response_upper_bound() <= 1e-11);
	REQUIRE(result->analysis.total_certificate);
	CHECK(result->analysis.total_certificate->has_value());
}

TEST_CASE("Fast reconstruction diagnostics are an explicit optional branch",
          "[unit][qsp][pipeline][diagnostic]") {
	auto options = Options{};
	auto request = qsp_tools::solvers::make_polynomial_phase_request(
			Polynomial{{Scalar{0.25, 0.0}}, 0}, options);
	REQUIRE(request.has_value());

	auto result = qsp_tools::solvers::run_qsp(
			hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE(result.has_value());
	CHECK_FALSE(result->analysis.fast_diagnostic.has_value());
}

TEST_CASE("Unified control route is explicit about pre-lowering evidence scope",
          "[unit][qsp][pipeline][controls][evidence]") {
	auto request = qsp_tools::solvers::make_polynomial_control_request(
			Polynomial{{Scalar{0.25, 0.0}}, 0}, Options{});
	REQUIRE(request.has_value());

	auto result = qsp_tools::solvers::run_qsp(
			hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE(result.has_value());
	auto const* outcome = result->numerical.get();
	REQUIRE(outcome != nullptr);
	CHECK(outcome->controls.gates.size() == 1U);
	CHECK_FALSE(result->analysis.reflection_certificate);
}

TEST_CASE("Direct-certificate caps remain independent pipeline policies",
          "[unit][qsp][pipeline][resources][direct-certificate]") {
	auto options = Options{};
	options.analysis.phase_certificate = true;
	options.analysis.direct_certificate.max_work = 1U;
	auto request = qsp_tools::solvers::make_polynomial_phase_request(
			Polynomial{{Scalar{0.0, 0.0}, Scalar{0.25, 0.0}}, 0}, options);
	REQUIRE(request.has_value());

	auto result = qsp_tools::solvers::run_qsp(
			hpx::execution::sequenced_executor{}, std::move(*request));
	REQUIRE(result);
	REQUIRE(result->numerical);
	CHECK(result->numerical->phases.values().size() == 2U);
	REQUIRE(result->analysis.phase_certificate);
	REQUIRE_FALSE(result->analysis.phase_certificate->has_value());
	auto const& failure = result->analysis.phase_certificate->error();
	CHECK(failure.code ==
	      qsp_tools::solvers::PipelineFailureCode::resource_limit);
	REQUIRE(
			std::holds_alternative<qsp_tools::solvers::direct_certificate::Failure>(
					failure.cause));
	CHECK(std::get<qsp_tools::solvers::direct_certificate::Failure>(
						failure.cause) ==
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
