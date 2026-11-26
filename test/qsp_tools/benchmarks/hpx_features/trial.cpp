#include "trial.hpp"
#include "weiss.hpp"
#if defined(HPX_FEATURE_TRIAL_FAULT_PROBE)
#include "trial_fault_probe.hpp"
#endif

#include <hpx/algorithm.hpp>
#include <hpx/execution.hpp>
#include <hpx/execution/algorithms/bulk.hpp>
#include <hpx/execution/algorithms/make_future.hpp>
#include <hpx/execution/executors/task_size_chunk_size.hpp>

#include <chrono>
#include <cfenv>
#if defined(__SSE__)
#include <xmmintrin.h>
#endif
#include <cmath>
#include <memory>
#include <numeric>
#include <utility>
#include <variant>

namespace hpx_feature_trial {
namespace {
namespace ex = hpx::execution::experimental;
using Context = graph::GraphContext<graph::ScheduledExecutor>;
using BlockResult = std::expected<std::monostate, Failure>;
using IndexedResult = graph::NodeResult<std::monostate, Failure>;
constexpr auto stage = graph::StageId::completion;
constexpr auto join_node = graph::NodeId{stage, 1081};

struct State final {
#if defined(HPX_FEATURE_TRIAL_FAULT_PROBE)
	// Declared first so the sentinel is destroyed after every owned buffer.
	std::shared_ptr<void> ownership_probe;
#endif
	Context context;
	Values input;
	Values output;
	std::vector<graph::BlockSpec> blocks;
	std::vector<qsp_tools::weiss::details::indexed_task_status> statuses;
	std::vector<IndexedResult> outcomes;
	std::vector<BlockObservation> observations;
};

// Pinned bulk operations and make_future receivers can publish readiness before
// destroying their callables. Keep the graph activity alive with every callable
// copy, including queued work; destroy the state reference before releasing the
// activity lease.
struct OperationOwnership final {
	graph::implementation::GraphActivityCounter::Lease activity;
	std::shared_ptr<State> state;
};

struct FloatingObservation final {
	int rounding;
	int flags;
#if defined(__SSE__)
	unsigned int mxcsr;
#endif
	auto operator==(FloatingObservation const&) const -> bool = default;
};
auto observe_environment() noexcept -> FloatingObservation {
	return {std::fegetround(), std::fetestexcept(FE_ALL_EXCEPT),
#if defined(__SSE__)
	        _mm_getcsr(),
#endif
	};
}
auto timestamp() noexcept -> std::uint64_t {
	return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
			std::chrono::steady_clock::now().time_since_epoch()).count());
}

// Same arithmetic, finite checks and status storage as Weiss completion
// exponentials. Partitioning is also shared with the shipping kernel.
template <bool Observe>
auto evaluate(State& state, graph::BlockSpec block) -> BlockResult {
	auto observation = static_cast<BlockObservation*>(nullptr);
	if constexpr (Observe) {
		auto const found = std::ranges::lower_bound(state.blocks, block.begin, {},
		                                          &graph::BlockSpec::begin);
		observation = &state.observations[static_cast<std::size_t>(found - state.blocks.begin())];
		observation->thread_id = reinterpret_cast<std::uintptr_t>(hpx::threads::get_self_id().get());
		observation->observed_rounding = std::fegetround();
		observation->begin_ns = timestamp();
	}
	for (auto index = block.begin; index < block.end; ++index) {
		auto const value = std::exp(state.input[index]);
		if (!std::isfinite(value.real()) || !std::isfinite(value.imag())) {
			state.statuses[index] = std::unexpected(
					qsp_tools::weiss::Error::NumericalInstability);
			continue;
		}
		state.output[index] = value;
		state.statuses[index] = {};
	}
	if constexpr (Observe) observation->end_ns = timestamp();
	return std::monostate{};
}

template <bool Observe>
auto scoped_evaluate(State& state, std::size_t index) -> IndexedResult {
#if defined(HPX_FEATURE_TRIAL_FAULT_PROBE)
	auto body_probe = fault_probe::BodyScope{};
#endif
	auto const node = graph::NodeId{stage, 825 + index};
	auto worker = std::optional<FloatingObservation>{};
	if constexpr (Observe) worker = observe_environment();
	auto record_restoration = [&] {
		if constexpr (Observe) {
			state.observations[index].worker_environment_restored =
					observe_environment() == *worker;
		}
	};
	auto environment = graph::implementation::FloatingEnvironmentScope{
			state.context.environment()};
	if (!environment.ready()) {
		return std::unexpected(graph::IndexedFailure<Failure>{
				node, *environment.failure()});
	}
	try {
		auto body = evaluate<Observe>(state, state.blocks[index]);
		auto const restored = environment.restore();
		record_restoration();
		if (!body) {
			return std::unexpected(
					graph::IndexedFailure<Failure>{node, body.error()});
		}
		if (!restored) {
			return std::unexpected(graph::IndexedFailure<Failure>{
					node, graph::implementation::restore_failure(environment)});
		}
		return std::monostate{};
	} catch (...) {
		auto failure = graph::implementation::classify_current_exception();
		if (!environment.restore()) {
			failure = graph::implementation::restore_failure(environment);
		}
		record_restoration();
		return std::unexpected(graph::IndexedFailure<Failure>{node, failure});
	}
}

auto fold(State& state) -> Result {
	for (auto const& outcome : state.outcomes) {
		if (!outcome) {
			if (auto const* body = outcome.error().body_error()) {
				return std::unexpected(*body);
			}
			return std::unexpected(Failure{
					FailureKind::infrastructure, outcome.error().node.index});
		}
	}
	auto const failed = std::ranges::find_if(state.statuses,
	                                       [](auto const& status) { return !status; });
	if (failed != state.statuses.end()) {
		return std::unexpected(Failure{FailureKind::nonfinite,
				static_cast<std::size_t>(failed - state.statuses.begin())});
	}
	return std::move(state.output);
}

// Neither error nor stopped can reach HPX make_future. In particular, the
// pinned make_future receiver terminates on set_stopped. Stopped is a private
// experiment outcome, not a new public QSP cancellation contract.
template <typename Sender>
auto normalized_future(Sender&& sender) -> hpx::future<Result> {
	auto normalized = ex::upon_stopped(
			ex::upon_error(std::forward<Sender>(sender), [](auto&&) noexcept -> Result {
				return std::unexpected(Failure{FailureKind::infrastructure, 0});
			}),
			[]() noexcept -> Result {
				return std::unexpected(Failure{FailureKind::stopped, 0});
			});
	return ex::make_future(std::move(normalized));
}

template <Mode mode, bool Observe = false>
auto run_impl(graph::ScheduledExecutor const& executor, Values input,
              std::vector<BlockObservation>* observations = nullptr) -> Result {
	auto context = graph::make_graph_context(executor, graph::GraphDescriptor{});
	if (!context) {
		return std::unexpected(Failure{FailureKind::infrastructure, 0});
	}
	auto const count = input.size();
	auto state = std::make_shared<State>(State{
#if defined(HPX_FEATURE_TRIAL_FAULT_PROBE)
			.ownership_probe = fault_probe::take_ownership(),
#endif
			.context = *context,
			.input = std::move(input),
			.output = Values(count),
			.blocks = qsp_tools::weiss::details::pointwise_blocks(count),
			.statuses = std::vector<qsp_tools::weiss::details::indexed_task_status>(count),
			.outcomes = {},
			.observations = {},
	});
	state->outcomes.resize(state->blocks.size());
	if constexpr (Observe) {
		state->observations.reserve(state->blocks.size());
		std::ranges::transform(state->blocks, std::back_inserter(state->observations),
		                       [](auto block) { return BlockObservation{.block = block}; });
	}
	auto execute = [&]() -> Result {
		if constexpr (mode == Mode::individual) {
			auto future = graph::submit_block_specs(
					*context, stage, 825, graph::SemanticNode::weiss_pointwise,
					join_node, graph::SemanticNode::weiss_pointwise_join,
					graph::BlockSpec{0, count}, state->blocks,
					[](graph::BlockSpec) { return std::size_t{}; },
					[state](graph::BlockSpec block) { return evaluate<Observe>(*state, block); });
			auto joined = future.get();
			if (!joined) {
				return std::unexpected(Failure{
						FailureKind::infrastructure, joined.error().node.index});
			}
			return fold(*state);
		} else {
			auto activity = context->begin_activity();
			auto indices = std::vector<std::size_t>(state->blocks.size());
			std::iota(indices.begin(), indices.end(), std::size_t{});
			auto body = [state](std::size_t index) {
				state->outcomes[index] = scoped_evaluate<Observe>(*state, index);
			};
			if constexpr (mode == Mode::bulk) {
				// Value-returning bulk retains the existing indexed join. The void
				// aggregate fast path is a different experiment and is not measured.
				auto ownership = std::make_shared<OperationOwnership>(
						OperationOwnership{context->begin_activity(), state});
				auto futures = executor.bulk_async_execute(
						[ownership = std::move(ownership)](std::size_t index) {
							return scoped_evaluate<Observe>(*ownership->state, index);
						}, indices);
#if defined(HPX_FEATURE_TRIAL_FAULT_PROBE)
				fault_probe::after_bulk_launch();
#endif
				auto tasks = std::vector<graph::IndexedNodeTask<std::monostate, Failure>>{};
				tasks.reserve(futures.size());
				for (auto index = std::size_t{}; index < futures.size(); ++index) {
					tasks.emplace_back(graph::NodeId{stage, 825 + index},
					                   std::move(futures[index]));
				}
				auto joined = graph::join_indexed(*context, join_node,
						graph::SemanticNode::weiss_pointwise_join, std::move(tasks)).get();
				if (!joined) {
					return std::unexpected(Failure{
							FailureKind::infrastructure, joined.error().node.index});
				}
			} else if constexpr (mode == Mode::chunk_default) {
				hpx::for_each(hpx::execution::par(hpx::execution::task).on(executor),
				              indices.begin(), indices.end(), body).get();
			} else if constexpr (mode == Mode::chunk_sized) {
				auto const parameter = ex::task_size_chunk_size{
						hpx::chrono::steady_duration{std::chrono::nanoseconds{2500}}, 8};
				hpx::for_each(hpx::execution::par(hpx::execution::task)
				                  .on(executor).with(parameter),
				              indices.begin(), indices.end(), hpx::medium_task(body)).get();
			} else {
				auto ownership = std::make_shared<OperationOwnership>(
						OperationOwnership{context->begin_activity(), state});
				auto sender_body = [ownership](std::size_t index) {
					ownership->state->outcomes[index] =
							scoped_evaluate<Observe>(*ownership->state, index);
				};
				auto sender = ex::then(
						ex::bulk(ex::schedule(executor.sched()), indices.size(),
						         std::move(sender_body)),
						[ownership = std::move(ownership)] { return fold(*ownership->state); });
				auto future = normalized_future(std::move(sender));
#if defined(HPX_FEATURE_TRIAL_FAULT_PROBE)
				fault_probe::after_sender_launch(future);
#endif
				return future.get();
			}
			return fold(*state);
		}
	};
	auto result = Result{};
	try {
		result = execute();
	} catch (...) {
		// The launch temporary has unwound here. A retained operation owns
		// the activity until its accepted work and captures are destroyed, even
		// when later reserve/join bookkeeping or submission throws.
		context->when_idle().get();
		state.reset();
		throw;
	}
	// This is a synchronous supplementary boundary, not integration with the
	// public asynchronous root's failure/publication protocol.
#if defined(HPX_FEATURE_TRIAL_FAULT_PROBE)
	if constexpr (mode == Mode::sender) {
		fault_probe::before_sender_drain(context->when_idle());
	}
#endif
	context->when_idle().get();
	if constexpr (Observe) *observations = std::move(state->observations);
	state.reset();
	context->finish(join_node, result ? graph::GraphEventOutcome::success
	                                : graph::GraphEventOutcome::body_failure);
	return result;
}
}  // namespace

auto run(Mode mode, graph::ScheduledExecutor const& executor, Values input)
		-> Result {
	switch (mode) {
		case Mode::individual: return run_impl<Mode::individual>(executor, std::move(input));
		case Mode::bulk: return run_impl<Mode::bulk>(executor, std::move(input));
		case Mode::chunk_default: return run_impl<Mode::chunk_default>(executor, std::move(input));
		case Mode::chunk_sized: return run_impl<Mode::chunk_sized>(executor, std::move(input));
		case Mode::sender: return run_impl<Mode::sender>(executor, std::move(input));
	}
	return std::unexpected(Failure{FailureKind::infrastructure, 0});
}
auto profile(Mode mode, graph::ScheduledExecutor const& executor, Values input)
		-> Profile {
	auto observed = Profile{};
	auto invoke = [&]<Mode selected>() {
		observed.result = run_impl<selected, true>(executor, std::move(input), &observed.blocks);
	};
	switch (mode) {
		case Mode::individual: invoke.template operator()<Mode::individual>(); break;
		case Mode::bulk: invoke.template operator()<Mode::bulk>(); break;
		case Mode::chunk_default: invoke.template operator()<Mode::chunk_default>(); break;
		case Mode::chunk_sized: invoke.template operator()<Mode::chunk_sized>(); break;
		case Mode::sender: invoke.template operator()<Mode::sender>(); break;
	}
	return observed;
}

auto terminal_outcome(Terminal terminal) -> Result {
	switch (terminal) {
		case Terminal::value:
			return normalized_future(ex::just(Result{Values{{1, 0}}})).get();
		case Terminal::error:
			return normalized_future(ex::just_error(
					std::make_exception_ptr(std::runtime_error{"feature trial"}))).get();
		case Terminal::stopped:
			return normalized_future(ex::just_stopped()).get();
	}
	return std::unexpected(Failure{FailureKind::infrastructure, 0});
}
}  // namespace hpx_feature_trial
