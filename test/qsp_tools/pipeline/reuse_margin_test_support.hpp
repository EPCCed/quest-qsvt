#pragma once

#include "graph_observer_test_support.hpp"
#include "test_support.hpp"

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <cmath>
#include <memory>

namespace qsp_pipeline_test::reuse_margin {
using namespace qsp_tools;
using namespace qsp_tools::solvers;
namespace graph = qsp_tools::detail::graph_execution;
namespace pipeline = qsp_tools::solvers::detail;

struct Counts final {
	std::atomic_size_t norm{};
	std::atomic_size_t analysis{};
};
struct ObserveReuse final {
	std::shared_ptr<Counts> counts;
	auto operator()(graph::GraphEvent event) const noexcept -> void {
		if (event.kind != graph::GraphEventKind::task_start)
			return;
		if (event.subject.stage == graph::StageId::norm)
			counts->norm.fetch_add(1, std::memory_order_relaxed);
		if (event.subject.stage == graph::StageId::reconstruction ||
		    event.subject.stage == graph::StageId::lowering)
			counts->analysis.fetch_add(1, std::memory_order_relaxed);
	}
};

template <PipelineRoute Route>
auto make_reuse(AdmittedSynthesisTarget<Real> const& target, Options options) {
	if constexpr (Route == PipelineRoute::phases)
		return make_admitted_phase_request(target, options);
	else
		return make_admitted_control_request(target, options);
}

template <PipelineRoute Route, execution::QSPExecutor Executor>
auto check_margins(Executor executor) -> void {
	for (auto coefficient : {0.25, 0x1.0000000000001p-2}) {
		CAPTURE(Route, coefficient);
		auto options = Options{};
		options.required_contractivity_margin = 0.5;
		options.completion_tolerance = 0.875;
		auto source = Polynomial{{Scalar{}, Scalar{coefficient, 0.0}}, 0};
		auto request = [&] {
			if constexpr (Route == PipelineRoute::phases)
				return make_polynomial_phase_request(source, options);
			else
				return make_polynomial_control_request(source, options);
		}();
		REQUIRE(request);
		auto admitted = admit_qsp(executor, std::move(*request));
		REQUIRE(admitted);
		REQUIRE(admitted->route() == Route);
		CHECK(admitted->norm_enclosure().work().adaptive_work_units() == 0);
		auto moved = std::move(*admitted);
		CHECK(&moved.polynomial() == &admitted->polynomial());
		CHECK(&moved.source() == &admitted->source());
		auto const* coefficients = moved.polynomial().coeffs_dense().data();
		auto const gap = moved.gap_lower_bound();
		if (coefficient == 0.25)
			CHECK(gap == 0.75);
		else
			CHECK(gap < 0.75);
		for (auto margin : {0.5, gap}) {
			CAPTURE(margin);
			options.required_contractivity_margin = margin;
			options.retention.admitted_target = true;
			options.completion.max_grid_size = 1;
			auto reused = make_reuse<Route>(moved, options);
			REQUIRE(reused);
			CHECK(&reused->target().polynomial() == &moved.polynomial());
			auto counts = std::make_shared<Counts>();
			auto result =
					pipeline::submit_qsp_observed(
							executor, std::move(*reused),
							graph::RootDescriptor{.domain = 7,
							                      .attempt = 0,
							                      .route = static_cast<std::uint64_t>(Route)},
							1, 1, CallbackObserver::make(ObserveReuse{counts}))
							.get();
			REQUIRE_FALSE(result);
			CHECK(result.error().location().stage == PipelineStage::completion);
			CHECK(result.error().code() == PipelineFailureCode::resource_limit);
			auto const* cause =
					std::get_if<PipelineCompletionFailure<Real>>(&result.error().cause());
			REQUIRE(cause);
			CHECK(cause->cause == weiss::Error::GridLimit);
			CHECK(counts->norm.load() == 0);
			CHECK(counts->analysis.load() == 0);
			auto const& evidence = result.error().available_evidence();
			REQUIRE(evidence);
			REQUIRE(evidence->admitted_target);
			REQUIRE(evidence->norm_bound);
			CHECK(evidence->normalized_target.get() == &moved.polynomial());
			CHECK(evidence->source.get() == &moved.source());
			CHECK(evidence->admitted_gap_lower_bound == gap);
			CHECK(evidence->admitted_target->gap_lower_bound() == gap);
			CHECK_FALSE(evidence->completion);
		}
		options.required_contractivity_margin =
				coefficient == 0.25 ? std::nextafter(0.75, 1.0) : 0.75;
		auto uncovered = make_reuse<Route>(moved, options);
		REQUIRE_FALSE(uncovered);
		CHECK(uncovered.error().location().stage == PipelineStage::norm);
		CHECK(uncovered.error().code() == PipelineFailureCode::convergence_failure);
		CHECK(std::get<weiss::Error>(uncovered.error().cause()) ==
		      weiss::Error::InsufficientContractivityMargin);
		CHECK(moved.gap_lower_bound() == gap);
		CHECK(moved.polynomial().coeffs_dense().data() == coefficients);
		CHECK_FALSE(moved.covers_margin(options.required_contractivity_margin));
		options.required_contractivity_margin = 0.5;
		constexpr auto other = Route == PipelineRoute::phases
		                           ? PipelineRoute::controls
		                           : PipelineRoute::phases;
		auto wrong_route = make_reuse<other>(moved, options);
		REQUIRE_FALSE(wrong_route);
		CHECK(wrong_route.error().code() ==
		      PipelineFailureCode::invalid_configuration);
	}
}
}  // namespace qsp_pipeline_test::reuse_margin
