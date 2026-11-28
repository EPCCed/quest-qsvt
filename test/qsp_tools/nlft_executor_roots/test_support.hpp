#pragma once

#include <catch2/catch_test_macros.hpp>

#include <cfenv>
#include <complex>
#include <concepts>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <ranges>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(__SSE__)
#include <xmmintrin.h>
#endif

#include "common_callback_observer.hpp"
#include "detail/graph_execution.hpp"
#include "detail/nlft_plan.hpp"
#include "nlft.hpp"

namespace nlft_executor_root_test {

namespace graph = qsp_tools::detail::graph_execution;
namespace nlft = qsp_tools::nlft;
namespace nlft_detail = qsp_tools::nlft::details;

using Scalar = std::complex<double>;

struct ObserverState final {
	std::mutex mutex;
	std::vector<graph::GraphEvent> events;
};

using CallbackObserver = qsp_test_observer::CallbackObserver;
using RecordingObserver = CallbackObserver;

[[nodiscard]] inline auto snapshot(
		std::shared_ptr<ObserverState> const& state)
		-> std::vector<graph::GraphEvent> {
	auto lock = std::scoped_lock{state->mutex};
	return state->events;
}

[[nodiscard]] inline auto event_position(
		std::span<graph::GraphEvent const> events,
		graph::GraphEventKind kind,
		graph::NodeId subject,
		graph::SemanticNode semantic) -> std::optional<std::size_t> {
	auto const found = std::ranges::find_if(events, [&](auto const& event) {
		return event.kind == kind && event.subject == subject &&
		       event.semantic == semantic;
	});
	if (found == events.end()) {
		return std::nullopt;
	}
	return static_cast<std::size_t>(std::ranges::distance(events.begin(), found));
}

[[nodiscard]] inline auto canonical_dependencies(
		std::vector<nlft_detail::Dependency> dependencies)
		-> std::vector<nlft_detail::Dependency> {
	std::ranges::sort(dependencies, [](auto const& left, auto const& right) {
		return std::pair{left.predecessor, left.successor} <
		       std::pair{right.predecessor, right.successor};
	});
	return dependencies;
}

[[nodiscard]] inline auto input(std::size_t count) -> std::vector<Scalar> {
	auto values = std::vector<Scalar>(count);
	for (auto index = std::size_t{}; index < count; ++index) {
		auto const real = static_cast<double>((7U * index) % 19U) - 9.0;
		auto const imaginary = static_cast<double>((11U * index) % 23U) - 11.0;
		values[index] = Scalar{real * 1e-4, imaginary * 1e-4};
	}
	return values;
}

template <typename Actual, typename Expected>
auto check_polynomial_exact(Actual const& actual, Expected const& expected)
		-> void {
	REQUIRE(actual.offset() == expected.offset());
	REQUIRE(actual.size() == expected.size());
	CHECK(
			(actual.coeffs_dense().array() == expected.coeffs_dense().array()).all());
}

template <typename Actual, typename Expected>
auto check_forward_exact(Actual const& actual, Expected const& expected) -> void {
	REQUIRE(actual.has_value() == expected.has_value());
	if (!expected) {
		CHECK(actual.error() == expected.error());
		return;
	}
	check_polynomial_exact(actual->a, expected->a);
	check_polynomial_exact(actual->b, expected->b);
}

template <typename Actual, typename Expected>
auto check_inverse_exact(Actual const& actual, Expected const& expected) -> void {
	REQUIRE(actual.has_value() == expected.has_value());
	if (!expected) {
		CHECK(actual.error() == expected.error());
		return;
	}
	CHECK(actual->reflection_coefficients == expected->reflection_coefficients);
	check_polynomial_exact(actual->xi, expected->xi);
	check_polynomial_exact(actual->eta, expected->eta);
}

class FloatingEnvironmentOwner final {
 public:
	FloatingEnvironmentOwner() : valid_{std::fegetenv(&environment_) == 0} {
#if defined(__SSE__)
		mxcsr_ = _mm_getcsr();
#endif
	}
	FloatingEnvironmentOwner(FloatingEnvironmentOwner const&) = delete;
	auto operator=(FloatingEnvironmentOwner const&)
			-> FloatingEnvironmentOwner& = delete;
	~FloatingEnvironmentOwner() {
		if (valid_) {
			static_cast<void>(std::fesetenv(&environment_));
		}
#if defined(__SSE__)
		_mm_setcsr(mxcsr_);
#endif
	}

 private:
	std::fenv_t environment_{};
	bool valid_{};
#if defined(__SSE__)
	unsigned int mxcsr_{};
#endif
};

}  // namespace nlft_executor_root_test

namespace qsp_tools::nlft::details::nlft_graph_implementation {

using NlftObsSeqExec = hpx::execution::sequenced_executor;
using NlftObsSchedExec = graph::ScheduledExecutor;
using NlftObs = nlft_executor_root_test::CallbackObserver;
using NlftObsScalar = nlft_executor_root_test::Scalar;

#ifndef QUEST_QSVT_TEST_DEFINING_NLFT_OBS_SUBTREE_FWD
extern template auto submit_forward_subtree<
		NlftObsSeqExec,
		NlftObs,
		NlftObsScalar>(
		graph::GraphContext<NlftObsSeqExec, NlftObs> const&,
		std::shared_ptr<NlftWorkspace<NlftObsScalar>> const&,
		PlanNodeIndex const&,
		std::shared_ptr<ForwardCoefficientSource<NlftObsScalar> const> const&,
		std::size_t,
		std::size_t,
		PlanNodePlacement const&,
		std::optional<int>)
		-> graph::IndexedNodeTask<
				ResidentValue<NlftObsScalar, ScatteringPair<NlftObsScalar>>,
				Error>;
extern template auto submit_forward_subtree<
		NlftObsSchedExec,
		NlftObs,
		NlftObsScalar>(
		graph::GraphContext<NlftObsSchedExec, NlftObs> const&,
		std::shared_ptr<NlftWorkspace<NlftObsScalar>> const&,
		PlanNodeIndex const&,
		std::shared_ptr<ForwardCoefficientSource<NlftObsScalar> const> const&,
		std::size_t,
		std::size_t,
		PlanNodePlacement const&,
		std::optional<int>)
		-> graph::IndexedNodeTask<
				ResidentValue<NlftObsScalar, ScatteringPair<NlftObsScalar>>,
				Error>;
#endif

#ifndef QUEST_QSVT_TEST_DEFINING_NLFT_OBS_SUBTREE_INV
extern template auto submit_inverse_subtree<
		NlftObsSeqExec,
		NlftObs,
		NlftObsScalar>(
		graph::GraphContext<NlftObsSeqExec, NlftObs> const&,
		std::shared_ptr<NlftWorkspace<NlftObsScalar>> const&,
		std::shared_ptr<PlanNodeIndex const> const&,
		std::shared_ptr<std::vector<NlftObsScalar>> const&,
		InverseProblem<NlftObsScalar>,
		std::size_t,
		bool,
		graph::SemanticNode,
		PlanNodePlacement const&)
		-> graph::IndexedNodeTask<ResidentInverseAuxiliary<NlftObsScalar>, Error>;
extern template auto submit_inverse_subtree<
		NlftObsSchedExec,
		NlftObs,
		NlftObsScalar>(
		graph::GraphContext<NlftObsSchedExec, NlftObs> const&,
		std::shared_ptr<NlftWorkspace<NlftObsScalar>> const&,
		std::shared_ptr<PlanNodeIndex const> const&,
		std::shared_ptr<std::vector<NlftObsScalar>> const&,
		InverseProblem<NlftObsScalar>,
		std::size_t,
		bool,
		graph::SemanticNode,
		PlanNodePlacement const&)
		-> graph::IndexedNodeTask<ResidentInverseAuxiliary<NlftObsScalar>, Error>;
#endif

#ifndef QUEST_QSVT_TEST_DEFINING_NLFT_OBS_GRAPH_FWD
extern template auto submit_forward_graph<
		NlftObsSeqExec,
		NlftObs,
		NlftObsScalar>(
		graph::GraphContext<NlftObsSeqExec, NlftObs> const&,
		NlftPlan,
		std::shared_ptr<std::vector<NlftObsScalar> const>,
		std::size_t,
		int,
		PlanNodePlacement)
		-> std::expected<ForwardGraphSubmission<NlftObsScalar>, Error>;
extern template auto submit_forward_graph<
		NlftObsSeqExec,
		NlftObs,
		NlftObsScalar>(
		graph::GraphContext<NlftObsSeqExec, NlftObs> const&,
		NlftPlan,
		std::shared_ptr<std::vector<NlftObsScalar> const>,
		std::size_t,
		int) -> std::expected<ForwardGraphSubmission<NlftObsScalar>, Error>;
extern template auto submit_forward_graph<
		NlftObsSeqExec,
		NlftObs,
		NlftObsScalar>(
		graph::GraphContext<NlftObsSeqExec, NlftObs> const&,
		NlftPlan,
		std::vector<NlftObsScalar>,
		int,
		PlanNodePlacement)
		-> std::expected<ForwardGraphSubmission<NlftObsScalar>, Error>;
extern template auto submit_forward_graph<
		NlftObsSeqExec,
		NlftObs,
		NlftObsScalar>(
		graph::GraphContext<NlftObsSeqExec, NlftObs> const&,
		NlftPlan,
		std::vector<NlftObsScalar>,
		int) -> std::expected<ForwardGraphSubmission<NlftObsScalar>, Error>;

extern template auto submit_forward_graph<
		NlftObsSchedExec,
		NlftObs,
		NlftObsScalar>(
		graph::GraphContext<NlftObsSchedExec, NlftObs> const&,
		NlftPlan,
		std::shared_ptr<std::vector<NlftObsScalar> const>,
		std::size_t,
		int,
		PlanNodePlacement)
		-> std::expected<ForwardGraphSubmission<NlftObsScalar>, Error>;
extern template auto submit_forward_graph<
		NlftObsSchedExec,
		NlftObs,
		NlftObsScalar>(
		graph::GraphContext<NlftObsSchedExec, NlftObs> const&,
		NlftPlan,
		std::shared_ptr<std::vector<NlftObsScalar> const>,
		std::size_t,
		int) -> std::expected<ForwardGraphSubmission<NlftObsScalar>, Error>;
extern template auto submit_forward_graph<
		NlftObsSchedExec,
		NlftObs,
		NlftObsScalar>(
		graph::GraphContext<NlftObsSchedExec, NlftObs> const&,
		NlftPlan,
		std::vector<NlftObsScalar>,
		int,
		PlanNodePlacement)
		-> std::expected<ForwardGraphSubmission<NlftObsScalar>, Error>;
extern template auto submit_forward_graph<
		NlftObsSchedExec,
		NlftObs,
		NlftObsScalar>(
		graph::GraphContext<NlftObsSchedExec, NlftObs> const&,
		NlftPlan,
		std::vector<NlftObsScalar>,
		int) -> std::expected<ForwardGraphSubmission<NlftObsScalar>, Error>;
#endif

#ifndef QUEST_QSVT_TEST_DEFINING_NLFT_OBS_GRAPH_INV
extern template auto submit_inverse_graph<
		NlftObsSeqExec,
		NlftObs,
		NlftObsScalar>(
		graph::GraphContext<NlftObsSeqExec, NlftObs> const&,
		NlftPlan,
		InverseProblem<NlftObsScalar>,
		bool,
		PlanNodePlacement)
		-> std::expected<InverseGraphSubmission<NlftObsScalar>, Error>;
extern template auto submit_inverse_graph<
		NlftObsSeqExec,
		NlftObs,
		NlftObsScalar>(
		graph::GraphContext<NlftObsSeqExec, NlftObs> const&,
		NlftPlan,
		InverseProblem<NlftObsScalar>,
		bool) -> std::expected<InverseGraphSubmission<NlftObsScalar>, Error>;
extern template auto submit_inverse_graph<
		NlftObsSeqExec,
		NlftObs,
		NlftObsScalar>(
		graph::GraphContext<NlftObsSeqExec, NlftObs> const&,
		NlftPlan,
		Laurent<NlftObsScalar>,
		Laurent<NlftObsScalar>,
		bool,
		PlanNodePlacement)
		-> std::expected<InverseGraphSubmission<NlftObsScalar>, Error>;
extern template auto submit_inverse_graph<
		NlftObsSeqExec,
		NlftObs,
		NlftObsScalar>(
		graph::GraphContext<NlftObsSeqExec, NlftObs> const&,
		NlftPlan,
		Laurent<NlftObsScalar>,
		Laurent<NlftObsScalar>,
		bool) -> std::expected<InverseGraphSubmission<NlftObsScalar>, Error>;

extern template auto submit_inverse_graph<
		NlftObsSchedExec,
		NlftObs,
		NlftObsScalar>(
		graph::GraphContext<NlftObsSchedExec, NlftObs> const&,
		NlftPlan,
		InverseProblem<NlftObsScalar>,
		bool,
		PlanNodePlacement)
		-> std::expected<InverseGraphSubmission<NlftObsScalar>, Error>;
extern template auto submit_inverse_graph<
		NlftObsSchedExec,
		NlftObs,
		NlftObsScalar>(
		graph::GraphContext<NlftObsSchedExec, NlftObs> const&,
		NlftPlan,
		InverseProblem<NlftObsScalar>,
		bool) -> std::expected<InverseGraphSubmission<NlftObsScalar>, Error>;
extern template auto submit_inverse_graph<
		NlftObsSchedExec,
		NlftObs,
		NlftObsScalar>(
		graph::GraphContext<NlftObsSchedExec, NlftObs> const&,
		NlftPlan,
		Laurent<NlftObsScalar>,
		Laurent<NlftObsScalar>,
		bool,
		PlanNodePlacement)
		-> std::expected<InverseGraphSubmission<NlftObsScalar>, Error>;
extern template auto submit_inverse_graph<
		NlftObsSchedExec,
		NlftObs,
		NlftObsScalar>(
		graph::GraphContext<NlftObsSchedExec, NlftObs> const&,
		NlftPlan,
		Laurent<NlftObsScalar>,
		Laurent<NlftObsScalar>,
		bool) -> std::expected<InverseGraphSubmission<NlftObsScalar>, Error>;
#endif

}  // namespace qsp_tools::nlft::details::nlft_graph_implementation
