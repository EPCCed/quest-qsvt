#include "test_support.hpp"

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/async_local.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>

#include <barrier>
#include <cfenv>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <iterator>
#include <memory>
#include <mutex>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace graph = qsp_tools::detail::graph_execution;
namespace nlft = qsp_tools::nlft;
namespace nlft_detail = qsp_tools::nlft::details;
namespace nlft_graph = qsp_tools::nlft::details::nlft_graph_implementation;

namespace {

using nlft_executor_root_test::FloatingEnvironmentOwner;
using nlft_executor_root_test::ObserverState;
using nlft_executor_root_test::RecordingObserver;
using nlft_executor_root_test::Scalar;
using nlft_executor_root_test::canonical_dependencies;
using nlft_executor_root_test::check_forward_exact;
using nlft_executor_root_test::check_inverse_exact;
using nlft_executor_root_test::input;
using nlft_executor_root_test::snapshot;

class RuntimeOwner final {
 public:
	explicit RuntimeOwner(std::size_t workers) {
		auto parameters = hpx::init_params{};
		parameters.mode = hpx::runtime_mode::local;
		parameters.cfg = {"hpx.os_threads=" + std::to_string(workers),
		                  "hpx.scheduler=local-priority-fifo"};
#if !defined(__APPLE__)
		parameters.cfg.emplace_back("hpx.use_process_mask!=1");
#endif
		started_ = runtime_.start(0, nullptr, parameters);
	}

	RuntimeOwner(RuntimeOwner const&) = delete;
	auto operator=(RuntimeOwner const&) -> RuntimeOwner& = delete;
	~RuntimeOwner() {
		if (started_) {
			static_cast<void>(runtime_.stop());
		}
	}

	[[nodiscard]] auto started() const noexcept -> bool { return started_; }

 private:
	hpx::manage_runtime runtime_;
	bool started_{};
};

struct FenvObservation final {
	int rounding{};
	int flags{};
#if defined(__SSE__)
	unsigned int mxcsr{};
#endif
	auto operator==(FenvObservation const&) const -> bool = default;
};

[[nodiscard]] auto observe_fenv() noexcept -> FenvObservation {
	return {
			.rounding = std::fegetround(),
			.flags = std::fetestexcept(FE_ALL_EXCEPT),
#if defined(__SSE__)
			.mxcsr = _mm_getcsr(),
#endif
	};
}

struct FenvEventRecord final {
	graph::GraphEvent event;
	FenvObservation environment;
};

struct FenvEventState final {
	std::mutex mutex;
	std::vector<FenvEventRecord> records;
};

[[nodiscard]] auto make_fenv_recording_observer(
		std::shared_ptr<FenvEventState> state)
		-> nlft_executor_root_test::CallbackObserver {
	return nlft_executor_root_test::CallbackObserver::make(
			[state = std::move(state)](graph::GraphEvent event) {
				auto const environment = observe_fenv();
				auto lock = std::scoped_lock{state->mutex};
				state->records.push_back({event, environment});
			});
}

[[nodiscard]] auto snapshot(std::shared_ptr<FenvEventState> const& state)
		-> std::vector<FenvEventRecord> {
	auto lock = std::scoped_lock{state->mutex};
	return state->records;
}

[[nodiscard]] auto scheduled_worker_count() noexcept -> std::size_t {
	auto const* configured = std::getenv("QUEST_QSVT_NLFT_TEST_WORKERS");
	if (configured == nullptr) {
		return 1;
	}
	auto const value = std::string_view{configured};
	if (value == "1") {
		return 1;
	}
	if (value == "2") {
		return 2;
	}
	if (value == "4") {
		return 4;
	}
	return 0;
}

[[nodiscard]] auto initialize_worker_fenv(graph::ScheduledExecutor executor,
                                          std::size_t workers)
		-> std::vector<FenvObservation> {
	auto rendezvous =
			std::make_shared<std::barrier<>>(static_cast<std::ptrdiff_t>(workers));
	auto futures = std::vector<hpx::future<FenvObservation>>{};
	futures.reserve(workers);
	for (auto worker = std::size_t{}; worker < workers; ++worker) {
		static_cast<void>(worker);
		futures.push_back(hpx::async(executor, [rendezvous] {
			static_cast<void>(std::feclearexcept(FE_ALL_EXCEPT));
			static_cast<void>(std::fesetround(FE_UPWARD));
			static_cast<void>(std::feraiseexcept(FE_ALL_EXCEPT));
#if defined(__SSE__)
			constexpr auto flush_to_zero = 1U << 15U;
			constexpr auto sticky_status_flags = (1U << 6U) - 1U;
			_mm_setcsr(_mm_getcsr() | flush_to_zero | sticky_status_flags);
#endif
			auto const observed = observe_fenv();
			rendezvous->arrive_and_wait();
			return observed;
		}));
	}
	auto result = std::vector<FenvObservation>{};
	result.reserve(workers);
	std::ranges::transform(futures, std::back_inserter(result),
	                       [](auto& future) { return future.get(); });
	return result;
}

[[nodiscard]] auto observe_worker_fenv(graph::ScheduledExecutor executor,
                                       std::size_t workers)
		-> std::vector<FenvObservation> {
	auto rendezvous =
			std::make_shared<std::barrier<>>(static_cast<std::ptrdiff_t>(workers));
	auto futures = std::vector<hpx::future<FenvObservation>>{};
	futures.reserve(workers);
	for (auto worker = std::size_t{}; worker < workers; ++worker) {
		static_cast<void>(worker);
		futures.push_back(hpx::async(executor, [rendezvous] {
			auto const observed = observe_fenv();
			rendezvous->arrive_and_wait();
			return observed;
		}));
	}
	auto result = std::vector<FenvObservation>{};
	result.reserve(workers);
	std::ranges::transform(futures, std::back_inserter(result),
	                       [](auto& future) { return future.get(); });
	return result;
}

}  // namespace

TEST_CASE("Gamma root readiness releases singleton coefficient ownership",
          "[unit][nlft][graph][scheduled][scheduled-parity][gamma-readiness]") {
	REQUIRE(hpx::get_runtime_ptr() == nullptr);
	auto const workers = scheduled_worker_count();
	REQUIRE((workers == 1 || workers == 2 || workers == 4));
	auto runtime = RuntimeOwner{workers};
	REQUIRE(runtime.started());
	auto executor = hpx::run_as_hpx_thread([] {
		auto& pool = hpx::resource::get_thread_pool("default");
		return graph::make_scheduled_executor(pool);
	});

	constexpr auto count = std::size_t{1};
	auto const expected = input(count);
	auto const forward = nlft::forward_transform(expected);
	REQUIRE(forward.has_value());
	auto plan = nlft_detail::make_gamma_plan(
			count, forward->a.offset(), forward->b.offset(), sizeof(Scalar));
	REQUIRE(plan.has_value());

	// Bind the root and its readiness observation before the leaf can finish.
	// Waiting rather than getting also lets promise destruction open the gate
	// during assertion unwinding, before the runtime owner stops its workers.
	auto allow_start = hpx::promise<void>{};
	auto context = graph::make_graph_context(
			executor,
			graph::RootDescriptor{.domain = 0x47524cU, .instance = count},
			workers, workers,
			graph::GraphOptions{.transient_workspace_capacity = 0},
			nlft_executor_root_test::CallbackObserver::make(
					[gate = allow_start.get_future().share()](graph::GraphEvent event) {
						if (event.kind == graph::GraphEventKind::task_start) {
							gate.wait();
						}
					}));
	REQUIRE(context.has_value());
	auto submitted = nlft_graph::submit_inverse_graph(
			*context, std::move(*plan),
			qsp_tools::polynomial::Laurent<Scalar>{forward->a},
			qsp_tools::polynomial::Laurent<Scalar>{forward->b}, true);
	REQUIRE(submitted.has_value());
	auto completed = nlft_graph::project_inverse_root(
			*context, std::move(submitted->root),
			std::move(submitted->reflection_coefficients));
	auto observed = std::move(completed).then(
			hpx::launch::sync, [workspace = submitted->workspace](auto ready) {
				return std::pair{ready.get(), workspace->telemetry()};
			});
	allow_start.set_value();

	auto const [result, telemetry] = observed.get();
	REQUIRE(result.has_value());
	REQUIRE(result->reflection_coefficients.size() == count);
	CHECK(std::abs(result->reflection_coefficients.front() - expected.front()) <
	      1e-10);
	CHECK(telemetry.resident_coefficients_bytes == 0);
	CHECK(telemetry.active_coefficient_leases == 0);
	CHECK(telemetry.active_leases == 0);
	CHECK(telemetry.pending_requests == 0);
}

TEST_CASE("Inverse and gamma-only NLFT roundtrip support under both executors",
          "[unit][nlft][graph][scheduled][scheduled-parity][kernel-roundtrip]") {
	REQUIRE(hpx::get_runtime_ptr() == nullptr);
	auto const workers = scheduled_worker_count();
	REQUIRE((workers == 1 || workers == 2 || workers == 4));
	auto runtime = RuntimeOwner{workers};
	REQUIRE(runtime.started());
	auto scheduled = hpx::run_as_hpx_thread([] {
		auto& pool = hpx::resource::get_thread_pool("default");
		return graph::make_scheduled_executor(pool);
	});

	// Include singleton leaves, unequal splits, and both sides of the existing
	// serial cutoff. The original reflection data is the roundtrip oracle.
	for (auto const count : {1U, 2U, 3U, 4U, 5U, 8U, 17U, 2048U, 2049U, 2050U}) {
		CAPTURE(count);
		auto const expected = input(count);
		constexpr auto delay = -7;
		auto const forward = nlft::forward_transform(expected, delay);
		REQUIRE(forward.has_value());
		auto const full_plan = nlft_detail::make_inverse_plan(
				count, forward->a.offset(), forward->b.offset(), sizeof(Scalar));
		REQUIRE(full_plan.has_value());
		auto const exact_options = nlft::Options{
				.max_work = full_plan->work(),
				.max_resident_bytes = full_plan->requested_workspace_bytes()};

		auto const check_executor = [&](auto executor, std::size_t worker_count) {
			CAPTURE(worker_count);
			auto const full = nlft::submit_inverse_transform(
						executor, forward->a, forward->b, exact_options)
					.get();
			REQUIRE(full.has_value());
			REQUIRE(full->reflection_coefficients.size() == expected.size());
			REQUIRE(full->xi.allocated_range() == std::pair{0, int(count) - 1});
			REQUIRE(full->eta.allocated_range() == std::pair{0, int(count) - 1});
			for (auto index = std::size_t{}; index < expected.size(); ++index) {
				CHECK(std::abs(full->reflection_coefficients[index] - expected[index]) <
				      1e-10);
				CHECK(std::abs(full->xi.at(static_cast<int>(index)) -
				               forward->b.at(static_cast<int>(index) + delay)) < 1e-10);
				CHECK(std::abs(full->eta.at(static_cast<int>(index)) -
				               std::conj(forward->a.at(-static_cast<int>(index)))) <
				      1e-10);
			}

			// Gamma-only execution has no standalone public root. Exercise its
			// existing graph seam, including drainage and released workspace.
			auto plan = nlft_detail::make_gamma_plan(
					count, forward->a.offset(), forward->b.offset(), sizeof(Scalar));
			REQUIRE(plan.has_value());
			auto context = graph::make_graph_context(
					executor,
					graph::RootDescriptor{.domain = 0x4b4552U, .instance = count},
					worker_count, worker_count,
					graph::GraphOptions{.transient_workspace_capacity = 0});
			REQUIRE(context.has_value());
			auto submitted = nlft_graph::submit_inverse_graph(
					*context, std::move(*plan),
					qsp_tools::polynomial::Laurent<Scalar>{forward->a},
					qsp_tools::polynomial::Laurent<Scalar>{forward->b}, true);
			REQUIRE(submitted.has_value());
			auto const gamma_only = nlft_graph::project_inverse_root(
						*context, std::move(submitted->root),
						std::move(submitted->reflection_coefficients))
					.get();
			REQUIRE(gamma_only.has_value());
			CHECK(gamma_only->reflection_coefficients == full->reflection_coefficients);
			auto const telemetry = submitted->workspace->telemetry();
			CHECK(telemetry.resident_coefficients_bytes == 0);
			CHECK(telemetry.active_coefficient_leases == 0);
			CHECK(telemetry.active_leases == 0);
			CHECK(telemetry.pending_requests == 0);
			CHECK(telemetry.known_high_water_bytes <=
			      submitted->plan.requested_workspace_bytes());

			if (count == 2049U) {
				auto work_under = exact_options;
				--work_under.max_work;
				auto const rejected_work = nlft::submit_inverse_transform(
							executor, forward->a, forward->b, work_under)
						.get();
				REQUIRE_FALSE(rejected_work.has_value());
				CHECK(rejected_work.error() == nlft::Error::ResourceLimit);
				auto resident_under = exact_options;
				--resident_under.max_resident_bytes;
				auto const rejected_residence = nlft::submit_inverse_transform(
							executor, forward->a, forward->b, resident_under)
						.get();
				REQUIRE_FALSE(rejected_residence.has_value());
				CHECK(rejected_residence.error() == nlft::Error::ResourceLimit);
			}
		};
		check_executor(hpx::execution::sequenced_executor{}, 1U);
		check_executor(scheduled, workers);
	}
}

TEST_CASE("Caller-owned HPX execution is deterministic and restores full fenv",
          "[unit][nlft][graph][scheduled][scheduled-parity][deadlock][fenv]") {
	REQUIRE(hpx::get_runtime_ptr() == nullptr);
	auto const workers = scheduled_worker_count();
	REQUIRE((workers == 1 || workers == 2 || workers == 4));
	auto environment_owner = FloatingEnvironmentOwner{};
	auto runtime = RuntimeOwner{workers};
	REQUIRE(runtime.started());
	auto executor = hpx::run_as_hpx_thread([] {
		auto& pool = hpx::resource::get_thread_pool("default");
		return graph::make_scheduled_executor(pool);
	});

	auto const initialized_worker_environments =
			initialize_worker_fenv(executor, workers);
	REQUIRE(initialized_worker_environments.size() == workers);
	REQUIRE(std::ranges::all_of(
			initialized_worker_environments, [&](auto const& observed) {
				return observed == initialized_worker_environments.front();
			}));
	REQUIRE(initialized_worker_environments.front().rounding == FE_UPWARD);
	REQUIRE((initialized_worker_environments.front().flags & FE_ALL_EXCEPT) ==
	        FE_ALL_EXCEPT);

	// Stock HPX may raise sticky arithmetic flags while retiring a recursive
	// future graph after its final callback. Saturating every status bit makes
	// the next-task state a non-clearing oracle for each numerical leaf to
	// restore.
	auto const worker_environments = observe_worker_fenv(executor, workers);
	REQUIRE(worker_environments.size() == workers);
	REQUIRE(std::ranges::all_of(worker_environments, [&](auto const& observed) {
		return observed == worker_environments.front();
	}));
	REQUIRE(worker_environments.front().rounding == FE_UPWARD);
	REQUIRE((worker_environments.front().flags & FE_ALL_EXCEPT) == FE_ALL_EXCEPT);
	{
		auto observations = std::make_shared<FenvEventState>();
		auto plan = nlft_detail::make_forward_plan(2049, 0, sizeof(Scalar), {});
		REQUIRE(plan.has_value());
		auto context = graph::make_graph_context(
				executor,
				graph::GraphDescriptor{.graph_id = graph::GraphId{0xF3A9U},
		                           .requested_workers = workers,
		                           .effective_workers = workers},
				graph::GraphOptions{.transient_workspace_capacity = 0},
				make_fenv_recording_observer(observations));
		REQUIRE(context.has_value());
		auto submitted = nlft_graph::submit_forward_graph(
				*context, std::move(*plan), input(2049), 0);
		REQUIRE(submitted.has_value());
		auto completed =
				nlft_graph::project_graph_root(*context, std::move(submitted->root));
		REQUIRE(completed.get().has_value());
		for (auto const& record : snapshot(observations)) {
			if (record.event.kind != graph::GraphEventKind::task_start &&
			    record.event.kind != graph::GraphEventKind::task_finish &&
			    record.event.kind != graph::GraphEventKind::graph_finish) {
				continue;
			}
			CAPTURE(static_cast<int>(record.event.kind),
			        static_cast<int>(record.event.semantic),
			        record.event.subject.index);
			CHECK(record.environment.rounding ==
			      worker_environments.front().rounding);
			CHECK(record.environment.flags == worker_environments.front().flags);
#if defined(__SSE__)
			CHECK(record.environment.mxcsr == worker_environments.front().mxcsr);
#endif
		}
	}

	// The immutable plan is topological authority. A scheduled recursive lower
	// subtree may publish its edges after eager parent edges, so compare keyed
	// edge sets rather than observer arrival order.
	{
		constexpr auto nested_count = std::size_t{4097};
		auto const nested_forward = nlft::forward_transform(input(nested_count));
		REQUIRE(nested_forward.has_value());
		auto nested_plan = nlft_detail::make_inverse_plan(
				nested_count, nested_forward->a.offset(), nested_forward->b.offset(),
				sizeof(Scalar));
		REQUIRE(nested_plan.has_value());
		auto observations = std::make_shared<ObserverState>();
		auto context = graph::make_graph_context(
				executor,
				graph::RootDescriptor{
						.domain = 0x4e4553U, .instance = nested_count, .attempt = workers},
				workers, workers,
				graph::GraphOptions{.transient_workspace_capacity = 0},
				RecordingObserver{observations});
		REQUIRE(context.has_value());
		auto submitted = nlft_graph::submit_inverse_graph(
				*context, std::move(*nested_plan),
				qsp_tools::polynomial::Laurent<Scalar>{nested_forward->a},
				qsp_tools::polynomial::Laurent<Scalar>{nested_forward->b});
		REQUIRE(submitted.has_value());
		auto const terminal = submitted->root.node;
		auto completed = nlft_graph::project_inverse_root(
				*context, std::move(submitted->root),
				std::move(submitted->reflection_coefficients));
		REQUIRE(completed.get().has_value());

		auto const events = nlft_executor_root_test::snapshot(observations);
		auto observed_dependencies = std::vector<nlft_detail::Dependency>{};
		std::ranges::transform(
				events | std::views::filter([](auto const& event) {
					return event.kind == graph::GraphEventKind::edge &&
			           event.subject.stage == graph::StageId::inverse_nlft;
				}),
				std::back_inserter(observed_dependencies), [](auto const& event) {
					return nlft_detail::Dependency{.predecessor = event.peer.index,
				                                   .successor = event.subject.index};
				});
		CHECK(canonical_dependencies(std::move(observed_dependencies)) ==
		      canonical_dependencies(std::vector<nlft_detail::Dependency>{
						submitted->plan.dependencies().begin(),
						submitted->plan.dependencies().end()}));
		CHECK(std::ranges::none_of(events, [](auto const& event) {
			return event.subject.stage == graph::StageId::preparation &&
			       (event.semantic == graph::SemanticNode::nlft_inverse_upper ||
			        event.semantic == graph::SemanticNode::nlft_inverse_midpoint ||
			        event.semantic == graph::SemanticNode::nlft_inverse_lower ||
			        event.semantic == graph::SemanticNode::nlft_inverse_output);
		}));
		auto graph_finishes =
				events | std::views::filter([](auto const& event) {
					return event.kind == graph::GraphEventKind::graph_finish;
				});
		REQUIRE(std::ranges::distance(graph_finishes) == 1);
		CHECK(graph_finishes.begin()->subject == terminal);
	}

	// 2,049 coefficients cross both frozen serial-work cutoffs, so every worker
	// count exercises recursive continuations rather than only a serial leaf.
	auto const gamma = input(2049);

	REQUIRE(std::feclearexcept(FE_ALL_EXCEPT) == 0);
	REQUIRE(std::fesetround(FE_DOWNWARD) == 0);
	REQUIRE(std::feraiseexcept(FE_INEXACT) == 0);
#if defined(__SSE__)
	constexpr auto flush_to_zero = 1U << 15U;
	_mm_setcsr(_mm_getcsr() & ~flush_to_zero);
#endif
	auto const caller_environment = observe_fenv();

	// The oracle and graph must run under the same non-default root environment.
	// Reinstall it after ordinary sequenced evaluation raises status flags.
	auto const expected = nlft::forward_transform(gamma, -3);
	REQUIRE(expected.has_value());
	auto const expected_inverse =
			nlft::inverse_transform(expected->a, expected->b);
	REQUIRE(expected_inverse.has_value());
	REQUIRE(std::feclearexcept(FE_ALL_EXCEPT) == 0);
	REQUIRE(std::fesetround(FE_DOWNWARD) == 0);
	REQUIRE(std::feraiseexcept(FE_INEXACT) == 0);
#if defined(__SSE__)
	_mm_setcsr(_mm_getcsr() & ~flush_to_zero);
#endif
	CHECK(observe_fenv() == caller_environment);

	auto first = nlft::submit_forward_transform(
			executor, std::vector<Scalar>{gamma}, -3, nlft::Options{});
	auto second = nlft::submit_forward_transform(
			executor, std::vector<Scalar>{gamma}, -3, nlft::Options{});
	CHECK(observe_fenv() == caller_environment);
	auto independent = hpx::async(executor, [] noexcept { return 42; });
	CHECK(independent.get() == 42);
	auto first_result = first.get();
	auto second_result = second.get();
	check_forward_exact(first_result, expected);
	check_forward_exact(second_result, expected);
	CHECK(observe_fenv() == caller_environment);
	auto const forward_worker_environments =
			observe_worker_fenv(executor, workers);
	for (auto const& observed : forward_worker_environments) {
		CHECK(observed.rounding == worker_environments.front().rounding);
		CHECK(observed.flags == worker_environments.front().flags);
#if defined(__SSE__)
		CHECK(observed.mxcsr == worker_environments.front().mxcsr);
#endif
	}

	auto inverse = nlft::submit_inverse_transform(
			executor, qsp_tools::polynomial::Laurent<Scalar>(first_result->a),
			qsp_tools::polynomial::Laurent<Scalar>(first_result->b), nlft::Options{});
	CHECK(observe_fenv() == caller_environment);
	check_inverse_exact(inverse.get(), expected_inverse);
	CHECK(observe_fenv() == caller_environment);
	auto const inverse_worker_environments =
			observe_worker_fenv(executor, workers);
	for (auto const& observed : inverse_worker_environments) {
		CHECK(observed.rounding == worker_environments.front().rounding);
		CHECK(observed.flags == worker_environments.front().flags);
#if defined(__SSE__)
		CHECK(observed.mxcsr == worker_environments.front().mxcsr);
#endif
	}
}
