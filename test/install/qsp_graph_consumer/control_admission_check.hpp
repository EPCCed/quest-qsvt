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
	auto options = PipelineOptions<double>{};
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
		auto const* cause = std::get_if<weiss::Error>(&result.error().cause());
		auto const& evidence = result.error().available_evidence();
		if (!cause || *cause != weiss::Error::GridLimit || !evidence ||
		    !evidence->source || !evidence->normalized_target ||
		    !evidence->norm_bound || !evidence->admitted_target ||
		    evidence->completion ||
		    evidence->normalized_target.get() != &admitted->polynomial()) {
			auto const* completion =
					std::get_if<PipelineCompletionFailure<double>>(&result.error().cause());
			fmt::print(stderr,
			           "Control completion rejection: legacy cause={}, typed grid "
			           "limit={}, source={}, target={}, bound={}, admitted={}, "
			           "completion={}, target association={}\n",
			           cause != nullptr,
			           completion && completion->cause == weiss::Error::GridLimit,
			           evidence && evidence->source,
			           evidence && evidence->normalized_target,
			           evidence && evidence->norm_bound,
			           evidence && evidence->admitted_target,
			           evidence && evidence->completion,
			           evidence && evidence->normalized_target.get() ==
			                           &admitted->polynomial());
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
