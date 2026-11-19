#pragma once

#include <qsp_solver.hpp>

#include <fmt/format.h>

#include <complex>
#include <cstdio>
#include <memory>
#include <utility>
#include <variant>

namespace qsp_admission_consumer::control_detail {
using namespace qsp_tools;
using namespace qsp_tools::solvers;
using Scalar = std::complex<double>;

auto check(execution::QSPExecutor auto executor) -> bool {
	auto request = make_polynomial_control_request(
			polynomial::Laurent<Scalar>{{Scalar{0.125, 0.0}, Scalar{0.125, 0.0}}, 0});
	if (!request)
		return false;
	auto admitted = admit_qsp(executor, std::move(*request));
	if (!admitted || admitted->route() != PipelineRoute::controls ||
	    admitted->gap_lower_bound() != 0.75)
		return false;

	auto numerical_request = make_admitted_control_request(*admitted);
	if (!numerical_request)
		return false;
	auto numerical_result = run_qsp(executor, std::move(*numerical_request));
	if (!numerical_result || !numerical_result->numerical ||
	    numerical_result->execution_failure ||
	    numerical_result->numerical->controls.gates.size() != 2 ||
	    numerical_result->analysis.reflection_certificate ||
	    numerical_result->analysis.fast_diagnostic)
		return false;
	auto numerical = numerical_result->numerical;
	auto unrequested = require_certified(std::move(*numerical_result));
	if (unrequested ||
	    unrequested.error().reason !=
	        CertifiedAcceptanceFailure::analysis_unrequested ||
	    unrequested.error().result.numerical != numerical)
		return false;

	auto options = PipelineOptions<double>{};
	options.analysis.reflection_certificate = true;
	auto selected_request = make_admitted_control_request(*admitted, options);
	if (!selected_request)
		return false;
	auto selected = run_qsp(executor, std::move(*selected_request));
	if (!selected || !selected->numerical || selected->execution_failure ||
	    !selected->analysis.reflection_certificate ||
	    !selected->analysis.reflection_certificate->has_value() ||
	    selected->analysis.reflection_certificate->value().numerical() !=
	        selected->numerical ||
	    selected->analysis.fast_diagnostic)
		return false;
	numerical = selected->numerical;
	auto accepted = require_certified(
			std::move(*selected),
			ReflectionRequirements<double>{.max_response_error = 1e-8});
	if (!accepted || accepted->result.numerical != numerical)
		return false;

	options.analysis.direct_certificate.max_work = 1;
	auto capped_request = make_admitted_control_request(*admitted, options);
	if (!capped_request)
		return false;
	auto capped = run_qsp(executor, std::move(*capped_request));
	if (!capped || !capped->numerical || capped->execution_failure ||
	    !capped->analysis.reflection_certificate ||
	    capped->analysis.reflection_certificate->has_value())
		return false;
	auto const* failure = std::get_if<direct_certificate::Failure>(
			&capped->analysis.reflection_certificate->error().cause);
	if (!failure || *failure != direct_certificate::Failure::WorkLimit)
		return false;
	numerical = capped->numerical;
	auto rejected = require_certified(std::move(*capped));
	if (rejected ||
	    rejected.error().reason !=
	        CertifiedAcceptanceFailure::analysis_unavailable ||
	    rejected.error().result.numerical != numerical ||
	    numerical->controls.gates.size() != 2)
		return false;

	options = {};
	options.required_contractivity_margin = 0.75;
	options.retention.admitted_target = true;
	options.completion.max_grid_size = 1;
	auto retained =
			[&]() -> std::shared_ptr<AdmittedSynthesisTarget<double> const> {
		auto reuse = make_admitted_control_request(*admitted, options);
		if (!reuse)
			return {};
		auto result = run_qsp(executor, std::move(*reuse));
		if (result || result.error().location().stage != PipelineStage::completion)
			return {};
		auto const* cause =
				std::get_if<PipelineCompletionFailure<double>>(&result.error().cause());
		auto const& evidence = result.error().available_evidence();
		if (!cause || cause->cause != weiss::Error::GridLimit || !evidence ||
		    !evidence->source || !evidence->normalized_target ||
		    !evidence->norm_bound || !evidence->admitted_target ||
		    evidence->completion ||
		    evidence->normalized_target.get() != &admitted->polynomial()) {
			fmt::print(
					stderr,
					"Control completion rejection: typed cause={}, grid "
					"limit={}, source={}, target={}, bound={}, admitted={}, "
					"completion={}, target association={}\n",
					cause != nullptr, cause && cause->cause == weiss::Error::GridLimit,
					evidence && evidence->source, evidence && evidence->normalized_target,
					evidence && evidence->norm_bound,
					evidence && evidence->admitted_target,
					evidence && evidence->completion,
					evidence &&
							evidence->normalized_target.get() == &admitted->polynomial());
			return {};
		}
		return evidence->admitted_target;
	}();
	if (!retained || &retained->polynomial() != &admitted->polynomial())
		return false;
	auto reuse = make_admitted_control_request(*retained, options);
	if (!reuse || &reuse->target().polynomial() != &retained->polynomial())
		return false;
	options.required_contractivity_margin = 0.875;
	auto uncovered = make_admitted_control_request(*retained, options);
	return !uncovered &&
	       uncovered.error().code() == PipelineFailureCode::convergence_failure &&
	       retained->gap_lower_bound() == 0.75;
}
}  // namespace qsp_admission_consumer::control_detail
