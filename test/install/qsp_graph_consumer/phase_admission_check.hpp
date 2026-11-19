#pragma once

#include <qsp_solver.hpp>

#include <complex>
#include <type_traits>
#include <utility>
#include <variant>

namespace qsp_admission_consumer::phase_detail {
using namespace qsp_tools;
using namespace qsp_tools::solvers;
using Scalar = std::complex<double>;
static_assert(!std::is_copy_assignable_v<AdmittedSynthesisTarget<double>>);
static_assert(!std::is_move_assignable_v<AdmittedSynthesisTarget<double>>);

auto check(execution::QSPExecutor auto executor) -> bool {
	auto options = PipelineOptions<double>{};
	options.required_contractivity_margin = 0.5;
	auto request = make_polynomial_phase_request(
			polynomial::Chebyshev<Scalar>{{Scalar{}, Scalar{0.5, 0.0}}, 0}, options);
	if (!request)
		return false;
	auto admitted = admit_qsp(executor, std::move(*request));
	if (!admitted || admitted->route() != PipelineRoute::phases ||
	    !admitted->covers_margin(0.5) || admitted->gap_lower_bound() != 0.5 ||
	    admitted->norm_enclosure().work().adaptive_work_units() != 0 ||
	    admitted->norm_enclosure().center() != Scalar{} ||
	    admitted->norm_enclosure().radius() != 1.0)
		return false;
	auto shared = *admitted;
	auto reuse = make_admitted_phase_request(shared, options);
	if (!reuse || &reuse->target().polynomial() != &admitted->polynomial())
		return false;
	auto result = run_qsp(executor, std::move(*reuse));
	if (!result || !result->numerical || result->execution_failure ||
	    result->numerical->phases.values().size() != 2 ||
	    result->numerical->facts.admitted_gap_lower_bound !=
	        shared.gap_lower_bound() ||
	    result->analysis.phase_certificate ||
	    result->analysis.total_certificate ||
	    result->analysis.reflection_certificate ||
	    result->analysis.fast_diagnostic)
		return false;
	auto numerical = result->numerical;
	auto unrequested = require_certified(std::move(*result));
	if (unrequested ||
	    unrequested.error().reason !=
	        CertifiedAcceptanceFailure::analysis_unrequested ||
	    unrequested.error().result.numerical != numerical)
		return false;

	options.analysis.phase_certificate = true;
	auto selected_request = make_admitted_phase_request(shared, options);
	if (!selected_request)
		return false;
	auto selected = run_qsp(executor, std::move(*selected_request));
	if (!selected || !selected->numerical || selected->execution_failure ||
	    !selected->analysis.phase_certificate ||
	    !selected->analysis.phase_certificate->has_value() ||
	    selected->analysis.phase_certificate->value().numerical() !=
	        selected->numerical ||
	    selected->analysis.total_certificate ||
	    selected->analysis.reflection_certificate ||
	    selected->analysis.fast_diagnostic)
		return false;
	numerical = selected->numerical;
	auto accepted =
			require_certified(std::move(*selected),
	                      PhaseRequirements<double>{.max_response_error = 1e-8});
	if (!accepted || accepted->result.numerical != numerical)
		return false;

	options.analysis.direct_certificate.max_work = 1;
	auto capped_request = make_admitted_phase_request(shared, options);
	if (!capped_request)
		return false;
	auto capped = run_qsp(std::move(executor), std::move(*capped_request));
	if (!capped || !capped->numerical || capped->execution_failure ||
	    !capped->analysis.phase_certificate ||
	    capped->analysis.phase_certificate->has_value())
		return false;
	auto const* failure = std::get_if<direct_certificate::Failure>(
			&capped->analysis.phase_certificate->error().cause);
	if (!failure || *failure != direct_certificate::Failure::WorkLimit)
		return false;
	numerical = capped->numerical;
	auto rejected = require_certified(std::move(*capped));
	return !rejected &&
	       rejected.error().reason ==
	           CertifiedAcceptanceFailure::analysis_unavailable &&
	       rejected.error().result.numerical == numerical &&
	       numerical->phases.values().size() == 2;
}
}  // namespace qsp_admission_consumer::phase_detail
