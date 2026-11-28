#pragma once

#include "admission_qualification_summary.hpp"
#include "graph_observer_test_support.hpp"
#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <atomic>
#include <memory>

namespace qsp_pipeline_test::qualification {
using namespace qsp_tools;
using namespace qsp_tools::solvers;
namespace graph = qsp_tools::detail::graph_execution;
namespace pipeline = qsp_tools::solvers::detail;

struct Counts final {
	std::atomic_size_t norm{};
	std::atomic_size_t work{};
	std::atomic_size_t later{};
};
struct ObserveAdmission final {
	std::shared_ptr<Counts> counts;
	auto operator()(graph::GraphEvent event) const noexcept -> void {
		if (event.subject.stage == graph::StageId::norm) {
			if (event.kind == graph::GraphEventKind::task_start)
				counts->norm.fetch_add(1, std::memory_order_relaxed);
			if (event.kind == graph::GraphEventKind::task_finish &&
			    event.has_logical_work)
				counts->work.fetch_add(event.logical_work, std::memory_order_relaxed);
		}
		if (event.kind == graph::GraphEventKind::task_start &&
		    (event.subject.stage == graph::StageId::completion ||
		     event.subject.stage == graph::StageId::inverse_nlft ||
		     event.subject.stage == graph::StageId::reconstruction ||
		     event.subject.stage == graph::StageId::lowering))
			counts->later.fetch_add(1, std::memory_order_relaxed);
	}
};

template <PipelineRoute Route>
auto request_for(Polynomial source, Options options) {
	if constexpr (Route == PipelineRoute::phases)
		return make_polynomial_phase_request(std::move(source), options);
	else
		return make_polynomial_control_request(std::move(source), options);
}

inline auto constant(double value) -> Polynomial {
	auto coefficients =
			Eigen::VectorX<Scalar>::Constant(1, Scalar{value, 0.0}).eval();
	return Polynomial{std::move(coefficients), 0};
}

// Exact source 3(1+T2-T4)/8. Its phase lift has circle norm 51/64;
// interpreting the Chebyshev coefficients as analytic controls gives
// 3*sqrt(5)/8. Margin 3/16 separates these two global interpretations.
inline auto interpretation_source() -> Polynomial {
	return Polynomial{{Scalar{0.375, 0.0}, Scalar{}, Scalar{0.375, 0.0}, Scalar{},
	                   Scalar{-0.375, 0.0}},
	                  0};
}

template <PipelineRoute Route>
auto expected_target(bool constant_source, double value)
		-> Eigen::VectorX<Scalar> {
	if (constant_source)
		return Eigen::VectorX<Scalar>::Constant(1, Scalar{value, 0.0});
	auto result = Eigen::VectorX<Scalar>(5);
	if constexpr (Route == PipelineRoute::phases)
		result << -0.1875, 0.1875, 0.375, 0.1875, -0.1875;
	else
		result << 0.375, 0.0, 0.375, 0.0, -0.375;
	return result;
}

template <PipelineRoute Route, execution::QSPExecutor Executor>
auto check_admission(Executor executor) -> std::vector<Summary> {
	enum class Case {
		cheap,
		adaptive,
		interpretation,
		violation,
		insufficient,
		grid,
		workspace,
		work
	};
	auto summaries = std::vector<Summary>{};
	for (auto scenario :
	     {Case::cheap, Case::adaptive, Case::interpretation, Case::violation,
	      Case::insufficient, Case::grid, Case::workspace, Case::work}) {
		CAPTURE(Route, scenario);
		auto options = Options{};
		options.retention.admitted_target = true;
		options.required_contractivity_margin = 0.125;
		auto source = interpretation_source();
		auto is_constant = false;
		auto coefficient = 0.0;
		auto success =
				scenario == Case::cheap || scenario == Case::adaptive ||
				(scenario == Case::interpretation && Route == PipelineRoute::phases);
		auto code = PipelineFailureCode::resource_limit;
		auto cause = weiss::Error::WorkLimit;
		switch (scenario) {
			case Case::cheap:
				is_constant = true;
				coefficient = 0.25;
				options.required_contractivity_margin = 0.75;
				break;
			case Case::adaptive:
				break;
			case Case::interpretation:
				options.required_contractivity_margin = 0.1875;
				code = PipelineFailureCode::convergence_failure;
				cause = weiss::Error::InsufficientContractivityMargin;
				break;
			case Case::violation:
				is_constant = true;
				coefficient = 1.25;
				code = PipelineFailureCode::non_contractive_target;
				cause = weiss::Error::InvalidPolynomial;
				break;
			case Case::insufficient:
				is_constant = true;
				coefficient = 0.875;
				options.required_contractivity_margin = 0.25;
				code = PipelineFailureCode::convergence_failure;
				cause = weiss::Error::InsufficientContractivityMargin;
				break;
			case Case::grid:
				options.norm.max_grid_size = 1;
				cause = weiss::Error::GridLimit;
				break;
			case Case::workspace:
				options.norm.max_workspace_bytes = 1;
				cause = weiss::Error::WorkspaceLimit;
				break;
			case Case::work:
				options.norm.max_work = 1;
				break;
		}
		if (is_constant)
			source = constant(coefficient);
		auto expected = expected_target<Route>(is_constant, coefficient);
		auto request = request_for<Route>(source, options);
		REQUIRE(request);
		auto counts = std::make_shared<Counts>();
		// This is the public admit_qsp builder with the existing static observer;
		// admission is not replaced by a test-side numerical algorithm.
		auto result =
				pipeline::submit_qsp_observed(
						executor, pipeline::AdmissionRequest{std::move(*request)},
						graph::RootDescriptor{.domain = 7,
						                      .attempt = 0,
						                      .route = static_cast<std::uint64_t>(Route)},
						1, 1, CallbackObserver::make(ObserveAdmission{counts}))
						.get();
		CHECK(counts->norm.load() == 1);
		CHECK(counts->later.load() == 0);
		REQUIRE(result.has_value() == success);
		auto summary = Summary{.admitted = success};
		polynomial::SupNormEnclosure<Real> const* bound = nullptr;
		if (result) {
			CHECK(result->route() == Route);
			CHECK(result->polynomial().offset() == 0);
			CHECK(result->polynomial().coeffs_dense() == expected);
			CHECK(std::get<PolynomialSourceSnapshot<Real>>(result->source()).basis ==
			      polynomial::Basis::Chebyshev);
			CHECK(std::get<PolynomialSourceSnapshot<Real>>(result->source())
			          .coefficients == source.coeffs_dense());
			CHECK(result->covers_margin(options.required_contractivity_margin));
			summary.gap = result->gap_lower_bound();
			summary.admission_work = counts->work.load();
			bound = &result->norm_enclosure();
			if (scenario == Case::cheap) {
				CHECK(summary.gap == 0.75);
				CHECK(bound->work().adaptive_work_units() == 0);
			} else {
				CHECK(bound->work().adaptive_work_units() > 0);
				CHECK(bound->work().adaptive_work_units() <= options.norm.max_work);
			}
		} else {
			CHECK(result.error().location().stage == PipelineStage::norm);
			CHECK(result.error().code() == code);
			auto const* actual = std::get_if<weiss::Error>(&result.error().cause());
			REQUIRE(actual);
			CHECK(*actual == cause);
			summary.failure_code = static_cast<int>(result.error().code());
			summary.failure_cause = static_cast<int>(*actual);
			auto const& evidence = result.error().available_evidence();
			REQUIRE(evidence);
			REQUIRE(evidence->source);
			CHECK(std::get<PolynomialSourceSnapshot<Real>>(*evidence->source)
			          .coefficients == source.coeffs_dense());
			REQUIRE(evidence->normalized_target);
			CHECK(evidence->normalized_target->offset() == 0);
			CHECK(evidence->normalized_target->coeffs_dense() == expected);
			CHECK_FALSE(evidence->admitted_target);
			CHECK_FALSE(evidence->admitted_gap_lower_bound);
			CHECK_FALSE(evidence->completion);
			REQUIRE(evidence->norm_bound);
			bound = evidence->norm_bound.get();
		}
		REQUIRE(bound);
		CHECK(bound->center() == Scalar{});
		CHECK(bound->radius() == 1.0);
		summary.lower = bound->lower_bound();
		summary.upper = bound->upper_bound();
		summary.termination = static_cast<int>(bound->termination());
		summary.bound_work = bound->work().total_work_units();
		summary.adaptive_work = bound->work().adaptive_work_units();
		if (bound->resource_evidence())
			summary.resource = static_cast<int>(bound->resource_evidence()->kind());
		summaries.push_back(summary);
	}
	return summaries;
}
}  // namespace qsp_pipeline_test::qualification
