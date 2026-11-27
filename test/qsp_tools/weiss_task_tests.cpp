#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/async_local.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <barrier>
#include <cfenv>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <thread>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(__SSE__)
#include <xmmintrin.h>
#endif

#include "disc_norm_report_test_utils.hpp"
#include "weiss_task_test_access.hpp"

namespace task_fixture = qsp_tools::weiss::task_fixture;
namespace graph = qsp_tools::detail::graph_execution;

namespace {

using Scalar = std::complex<double>;
using Polynomial = qsp_tools::polynomial::Laurent<Scalar>;

class ScopedRoundingMode final {
 public:
	explicit ScopedRoundingMode(int mode) noexcept
			: original_{std::fegetround()}, active_{std::fesetround(mode) == 0} {}
	~ScopedRoundingMode() {
		if (original_ != -1) {
			static_cast<void>(std::fesetround(original_));
		}
	}

	[[nodiscard]] auto active() const noexcept -> bool { return active_; }

 private:
	int original_;
	bool active_;
};

struct ObservationState final {
	std::array<std::atomic_size_t, 32> semantics{};
	std::array<std::atomic_size_t, 32> starts{};
	std::array<std::atomic_size_t, 16> kinds{};
};

struct TopologyObservationState final {
	std::mutex mutex;
	std::vector<graph::GraphEvent> events;
};

class TopologyObserver final {
 public:
	explicit TopologyObserver(
			std::shared_ptr<TopologyObservationState> state) noexcept
			: state_{std::move(state)} {}

	auto operator()(graph::GraphEvent event) noexcept -> void {
		auto lock = std::scoped_lock{state_->mutex};
		state_->events.push_back(event);
	}

 private:
	std::shared_ptr<TopologyObservationState> state_;
};

[[nodiscard]] auto topology_snapshot(
		std::shared_ptr<TopologyObservationState> const& state)
		-> std::vector<graph::GraphEvent> {
	auto lock = std::scoped_lock{state->mutex};
	return state->events;
}

[[nodiscard]] auto submitted_nodes(std::vector<graph::GraphEvent> const& events)
		-> std::vector<graph::NodeId> {
	auto nodes = std::vector<graph::NodeId>{};
	std::ranges::transform(
			events | std::views::filter([](graph::GraphEvent const& event) {
				return event.kind == graph::GraphEventKind::task_submit;
			}),
			std::back_inserter(nodes),
			[](graph::GraphEvent const& event) { return event.subject; });
	return nodes;
}

auto check_unique_submitted_nodes(std::vector<graph::NodeId> nodes) -> void {
	REQUIRE_FALSE(nodes.empty());
	std::ranges::sort(nodes);
	CHECK(std::ranges::adjacent_find(nodes) == nodes.end());
}

class Observer final {
 public:
	explicit Observer(std::shared_ptr<ObservationState> state) noexcept
			: state_{std::move(state)} {}

	auto operator()(graph::GraphEvent event) const noexcept -> void {
		auto const semantic = static_cast<std::size_t>(event.semantic);
		auto const kind = static_cast<std::size_t>(event.kind);
		if (semantic < state_->semantics.size()) {
			state_->semantics[semantic].fetch_add(1, std::memory_order_relaxed);
			if (event.kind == graph::GraphEventKind::task_start) {
				state_->starts[semantic].fetch_add(1, std::memory_order_relaxed);
			}
		}
		if (kind < state_->kinds.size()) {
			state_->kinds[kind].fetch_add(1, std::memory_order_relaxed);
		}
	}

 private:
	std::shared_ptr<ObservationState> state_;
};

[[nodiscard]] auto semantic_visits(ObservationState const& state,
                                   graph::SemanticNode semantic)
		-> std::size_t {
	return state.semantics[static_cast<std::size_t>(semantic)].load(
			std::memory_order_relaxed);
}

[[nodiscard]] auto semantic_starts(ObservationState const& state,
                                   graph::SemanticNode semantic)
		-> std::size_t {
	return state.starts[static_cast<std::size_t>(semantic)].load(
			std::memory_order_relaxed);
}

class RuntimeOwner final {
 public:
	RuntimeOwner() {
		auto parameters = hpx::init_params{};
		parameters.mode = hpx::runtime_mode::local;
		parameters.cfg = {"hpx.os_threads=1", "hpx.scheduler=local-priority-fifo"};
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

[[nodiscard]] auto establish_worker_fenv() noexcept -> FenvObservation {
	static_cast<void>(std::feclearexcept(FE_ALL_EXCEPT));
	static_cast<void>(std::fesetround(FE_UPWARD));
	static_cast<void>(std::feraiseexcept(FE_UNDERFLOW));
#if defined(__SSE__)
	constexpr auto flush_to_zero = 1U << 15U;
	_mm_setcsr(_mm_getcsr() | flush_to_zero);
#endif
	return observe_fenv();
}

auto check_polynomial_exact(auto const& actual, auto const& expected) -> void {
	REQUIRE(actual.offset() == expected.offset());
	REQUIRE(actual.size() == expected.size());
	CHECK(
			(actual.coeffs_dense().array() == expected.coeffs_dense().array()).all());
}

auto check_report_exact(auto const& actual, auto const& expected) -> void {
	check_polynomial_exact(actual.factor(), expected.factor());
	CHECK(qsp_tools::test::disc_norm_report::same_report(
			actual.admission().norm_enclosure(),
			expected.admission().norm_enclosure()));
	CHECK(actual.admission().gap_lower_bound() ==
	      expected.admission().gap_lower_bound());
	CHECK(actual.residual().upper_bound() == expected.residual().upper_bound());
	CHECK(actual.termination() == expected.termination());
	CHECK(actual.resources().iterations() == expected.resources().iterations());
	CHECK(actual.resources().final_grid_size() ==
	      expected.resources().final_grid_size());
	CHECK(actual.resources().peak_grid_size() ==
	      expected.resources().peak_grid_size());
	CHECK(actual.resources().final_workspace_bytes() ==
	      expected.resources().final_workspace_bytes());
	CHECK(actual.resources().peak_workspace_bytes() ==
	      expected.resources().peak_workspace_bytes());
	CHECK(actual.resources().work() == expected.resources().work());
}

[[nodiscard]] auto block_weight(task_fixture::block_spec block,
                                std::size_t radius,
                                std::size_t a_size,
                                std::size_t b_size) -> std::size_t {
	auto indices = std::vector<std::size_t>(block.end - block.begin);
	std::iota(indices.begin(), indices.end(), block.begin);
	return std::transform_reduce(indices.begin(), indices.end(), std::size_t{},
	                             std::plus<>{},
	                             [radius, a_size, b_size](std::size_t index) {
																 return task_fixture::residual_pair_weight(
																		 index, radius, a_size, b_size);
															 });
}

}  // namespace

TEST_CASE("Weiss coarse pointwise blocks have fixed worker-independent bounds",
          "[unit][weiss][graph][blocks][pointwise]") {
	STATIC_REQUIRE(task_fixture::pointwise_task_cutoff == std::size_t{16'384});
	STATIC_REQUIRE(task_fixture::pointwise_block_grain == std::size_t{4'096});
	STATIC_REQUIRE(task_fixture::maximum_coarse_blocks == std::size_t{256});

	CHECK(task_fixture::pointwise_block_plan(0).empty());
	auto const serial = task_fixture::pointwise_block_plan(16'383);
	REQUIRE(serial.size() == 1);
	CHECK(serial.front() == task_fixture::block_spec{.begin = 0, .end = 16'383});

	auto const cutoff = task_fixture::pointwise_block_plan(16'384);
	REQUIRE(cutoff.size() == 4);
	CHECK(graph::valid_block_specs({.begin = 0, .end = 16'384}, cutoff));

	auto const maximum = task_fixture::pointwise_block_plan(1U << 20U);
	REQUIRE(maximum.size() == task_fixture::maximum_coarse_blocks);
	CHECK(graph::valid_block_specs({.begin = 0, .end = 1U << 20U}, maximum));
}

TEST_CASE("Weiss residual blocks preserve exact pair work and ordered coverage",
          "[unit][weiss][graph][blocks][residual][accounting]") {
	STATIC_REQUIRE(task_fixture::residual_pair_task_cutoff ==
	               std::size_t{65'536});
	constexpr auto a_size = std::size_t{513};
	constexpr auto b_size = std::size_t{513};
	constexpr auto radius = std::size_t{512};
	constexpr auto coefficient_count = std::size_t{1025};
	constexpr auto pair_operations = a_size * a_size + b_size * b_size;
	auto const blocks = task_fixture::residual_block_plan(
			coefficient_count, radius, a_size, b_size, pair_operations);
	REQUIRE(blocks.size() > 1);
	REQUIRE(blocks.size() <= task_fixture::maximum_coarse_blocks);
	CHECK(
			graph::valid_block_specs({.begin = 0, .end = coefficient_count}, blocks));

	auto weights = std::vector<std::size_t>{};
	weights.reserve(blocks.size());
	std::ranges::transform(blocks, std::back_inserter(weights),
	                       [](task_fixture::block_spec block) {
													 return block_weight(block, radius, a_size, b_size);
												 });
	CHECK(std::reduce(weights.begin(), weights.end(), std::size_t{}) ==
	      pair_operations);
	auto const ideal = pair_operations / blocks.size();
	auto const maximum_coefficient_weight = a_size + b_size;
	CHECK(*std::ranges::max_element(weights) <=
	      ideal + maximum_coefficient_weight);
}

TEST_CASE("Weiss workspace model retains the actual graph-owned slot types",
          "[unit][weiss][graph][workspace][accounting]") {
	constexpr auto grid = std::size_t{64};
	constexpr auto scalar_bytes = grid * std::size_t{16} * sizeof(Scalar);
	constexpr auto status_bytes = grid * sizeof(task_fixture::status_slot);
	auto const workspace =
			task_fixture::modeled_workspace_bytes<Scalar>(grid, 1, 2);
	REQUIRE(workspace.has_value());
	constexpr auto residual_bytes =
			std::size_t{3} * sizeof(task_fixture::residual_slot<Scalar>);
	CHECK(*workspace == scalar_bytes + std::max(status_bytes, residual_bytes));
}

TEST_CASE("Weiss async roots translate synchronous scheduling exceptions",
          "[unit][weiss][graph][async][errors]") {
	using Expected = std::expected<int, qsp_tools::weiss::Error>;
	auto check = []<typename Exception>(Exception exception,
	                                    qsp_tools::weiss::Error expected) {
		auto finished = false;
		auto future = task_fixture::protect_async_root<Expected>(
				[exception = std::move(exception)]() -> hpx::future<Expected> {
					throw exception;
				},
				[&finished]() noexcept { finished = true; });
		CHECK(finished);
		CHECK(future.is_ready());
		auto result = future.get();
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error() == expected);
	};

	check(std::bad_alloc{}, qsp_tools::weiss::Error::AllocationFailure);
	check(std::length_error{"length"}, qsp_tools::weiss::Error::ResourceOverflow);
	check(std::runtime_error{"scheduler"},
	      qsp_tools::weiss::Error::NumericalInstability);
}

TEST_CASE("Weiss executor-first interpolation owns inputs and restores fenv",
          "[unit][weiss][graph][interpolation][ownership][fenv]") {
	Eigen::VectorX<Scalar> points(4);
	points << Scalar{1.0, 0.0}, Scalar{0.0, 1.0}, Scalar{-1.0, 0.0},
			Scalar{0.0, -1.0};
	auto const expected = qsp_tools::weiss::interpolate_laurent(points);
	REQUIRE(expected.has_value());

	auto rounding = ScopedRoundingMode{FE_DOWNWARD};
	REQUIRE(rounding.active());
	auto future = qsp_tools::weiss::interpolate_laurent(
			hpx::execution::sequenced_executor{}, Eigen::VectorX<Scalar>{points}, 1.0,
			0.0);
	points.resize(0);
	auto actual = future.get();
	REQUIRE(actual.has_value());
	check_polynomial_exact(*actual, *expected);
	CHECK(std::fegetround() == FE_DOWNWARD);
}

#if defined(EIGEN_FFTW_DEFAULT)
TEST_CASE(
		"Concurrent Weiss completion roots serialize every stock Eigen FFTW "
		"lifetime",
		"[unit][weiss][graph][completion][fftw][concurrent]") {
	constexpr auto root_count = std::size_t{4};
	Polynomial const b{{Scalar{}, Scalar{0.25, 0.0}}, 0};
	auto const expected = qsp_tools::weiss::complete(b, 1e-10);
	REQUIRE(expected.has_value());

	using Result = qsp_tools::weiss::CompletionResult<Scalar>;
	auto results = std::vector<std::optional<Result>>(root_count);
	auto start = std::barrier{static_cast<std::ptrdiff_t>(root_count)};
	{
		auto workers = std::vector<std::jthread>{};
		workers.reserve(root_count);
		for (auto index = std::size_t{}; index < root_count; ++index) {
			workers.emplace_back([&, index] {
				start.arrive_and_wait();
				results[index].emplace(
						qsp_tools::weiss::complete(hpx::execution::sequenced_executor{},
						                           Polynomial{b}, 1e-10,
						                           qsp_tools::weiss::Options{})
								.get());
			});
		}
	}

	for (auto const& result : results) {
		REQUIRE(result.has_value());
		REQUIRE(result->has_value());
		check_report_exact(**result, *expected);
	}
}
#endif

TEST_CASE("Weiss completion is one same-context graph with exact report parity",
          "[unit][weiss][graph][completion][norm][residual][evidence][fenv]") {
	Polynomial b{{Scalar{}, Scalar{0.25, 0.0}}, 0};
	auto rounding = ScopedRoundingMode{FE_DOWNWARD};
	REQUIRE(rounding.active());
	auto const expected = qsp_tools::weiss::complete(b, 1e-10);
	REQUIRE(expected.has_value());

	auto observations = std::make_shared<ObservationState>();
	auto actual = task_fixture::complete_with_observer(Observer{observations},
	                                                   Polynomial{b}, 1e-10);
	REQUIRE(actual.has_value());
	check_report_exact(*actual, *expected);
	CHECK(std::fegetround() == FE_DOWNWARD);
	CHECK(semantic_visits(*observations, graph::SemanticNode::norm_batch) > 0);
	CHECK(semantic_visits(*observations, graph::SemanticNode::weiss_pointwise) >
	      0);
	CHECK(semantic_visits(*observations, graph::SemanticNode::weiss_interpolate) >
	      0);
	CHECK(semantic_visits(*observations, graph::SemanticNode::weiss_residual) >
	      0);
	CHECK(semantic_visits(*observations, graph::SemanticNode::report_seal) > 0);
}

TEST_CASE("Exact Weiss completion gives its planner and leaf distinct node IDs",
          "[unit][weiss][graph][completion][topology][constant]") {
	Polynomial const b{{Scalar{0.25, 0.0}}, 0};
	auto observations = std::make_shared<TopologyObservationState>();
	auto result = task_fixture::complete_with_observer(
			TopologyObserver{observations}, Polynomial{b}, 1e-10);
	REQUIRE(result.has_value());
	CHECK(result->termination() == qsp_tools::weiss::Termination::ExactConstant);

	auto const events = topology_snapshot(observations);
	auto const nodes = submitted_nodes(events);
	auto const branch_planner =
			graph::NodeId{.stage = graph::StageId::completion, .index = 4};
	auto const exact_leaf =
			graph::NodeId{.stage = graph::StageId::completion, .index = 5};
	CHECK(std::ranges::count(nodes, branch_planner) == 1);
	CHECK(std::ranges::count(nodes, exact_leaf) == 1);
	check_unique_submitted_nodes(nodes);
}

TEST_CASE("Iterative Weiss completion gives continuation and seal distinct IDs",
          "[unit][weiss][graph][completion][topology][iteration][seal]") {
	Polynomial const b{{Scalar{}, Scalar{0.25, 0.0}}, 0};
	auto observations = std::make_shared<TopologyObservationState>();
	auto result = task_fixture::complete_with_observer(
			TopologyObserver{observations}, Polynomial{b}, 1e-10);
	REQUIRE(result.has_value());
	REQUIRE(result->resources().iterations() > 0);

	auto const events = topology_snapshot(observations);
	auto const nodes = submitted_nodes(events);
	auto report_nodes = std::vector<graph::NodeId>{};
	std::ranges::transform(
			events | std::views::filter([](graph::GraphEvent const& event) {
				return event.kind == graph::GraphEventKind::task_submit &&
				       event.semantic == graph::SemanticNode::report_seal;
			}),
			std::back_inserter(report_nodes),
			[](graph::GraphEvent const& event) { return event.subject; });
	REQUIRE(report_nodes.size() == 1);
	auto const report = report_nodes.front();
	constexpr auto first_report_index = std::size_t{1024 + 1886};
	constexpr auto iteration_stride = std::size_t{4096};
	CHECK(report.stage == graph::StageId::completion);
	REQUIRE(report.index >= first_report_index);
	CHECK((report.index - first_report_index) % iteration_stride == 0);
	auto const continuation = graph::NodeId{.stage = graph::StageId::completion,
	                                        .index = report.index - 1};
	CHECK(std::ranges::count(nodes, continuation) == 1);
	CHECK(std::ranges::count(nodes, report) == 1);
	check_unique_submitted_nodes(nodes);
}

TEST_CASE(
		"Same-context Weiss completion retains an independent certified norm "
		"policy",
		"[unit][weiss][graph][completion][norm][resources][policy]") {
	Polynomial const b{{Scalar{}, Scalar{0.25, 0.0}}, 0};
	auto const baseline = qsp_tools::weiss::complete(b, 1e-10);
	REQUIRE(baseline.has_value());

	auto completion_options = qsp_tools::weiss::Options{};
	completion_options.max_iterations = baseline->resources().iterations();
	completion_options.max_grid_size = baseline->resources().peak_grid_size();
	completion_options.max_workspace_bytes =
			baseline->resources().peak_workspace_bytes();
	completion_options.max_work = baseline->resources().work();

	auto const norm_policy =
			task_fixture::norm_options{.max_grid_size = std::size_t{1} << 19U,
			                           .max_workspace_bytes = std::size_t{1} << 29U,
			                           .max_work = std::size_t{1} << 31U};
	REQUIRE(norm_policy.max_grid_size != completion_options.max_grid_size);
	REQUIRE(norm_policy.max_workspace_bytes !=
	        completion_options.max_workspace_bytes);
	REQUIRE(norm_policy.max_work != completion_options.max_work);

	auto observations = std::make_shared<ObservationState>();
	auto result = task_fixture::complete_with_independent_norm_policy(
			Observer{observations}, Polynomial{b}, 1e-10, completion_options,
			norm_policy);

	REQUIRE(result.has_value());
	auto const& retained = result->admission().norm_enclosure().config();
	CHECK(retained.maximum_grid_size() == norm_policy.max_grid_size);
	CHECK(retained.maximum_workspace_bytes() == norm_policy.max_workspace_bytes);
	CHECK(retained.maximum_adaptive_work() == norm_policy.max_work);
	CHECK(result->resources().peak_grid_size() <=
	      completion_options.max_grid_size);
	CHECK(result->resources().peak_workspace_bytes() <=
	      completion_options.max_workspace_bytes);
	CHECK(result->resources().work() <= completion_options.max_work);
	CHECK(semantic_starts(*observations, graph::SemanticNode::norm_batch) > 0);
	CHECK(semantic_starts(*observations, graph::SemanticNode::weiss_pointwise) >
	      0);
}

TEST_CASE("Same-context Weiss completion rejects an empty norm policy",
          "[unit][weiss][graph][completion][norm][resources][validation]") {
	Polynomial const b{{Scalar{}, Scalar{0.25, 0.0}}, 0};
	auto observations = std::make_shared<ObservationState>();
	auto result = task_fixture::complete_with_independent_norm_policy(
			Observer{observations}, Polynomial{b}, 1e-10, qsp_tools::weiss::Options{},
			task_fixture::norm_options{});

	REQUIRE_FALSE(result.has_value());
	CHECK(result.error() == qsp_tools::weiss::Error::InvalidConfiguration);
	CHECK(semantic_starts(*observations, graph::SemanticNode::norm_batch) == 0);
	CHECK(semantic_starts(*observations, graph::SemanticNode::weiss_pointwise) ==
	      0);
}

TEST_CASE(
		"Weiss graph admits exact resource caps and rejects one unit under before "
		"pointwise work",
		"[unit][weiss][graph][completion][resources][work][workspace][boundary]") {
	Polynomial const b{{Scalar{}, Scalar{0.25, 0.0}}, 0};
	auto const baseline = qsp_tools::weiss::complete(b, 1e-10);
	REQUIRE(baseline.has_value());
	REQUIRE(baseline->resources().work() > 0);

	auto config = qsp_tools::weiss::Options{};
	config.max_iterations = baseline->resources().iterations();
	config.max_grid_size = baseline->resources().peak_grid_size();
	config.max_workspace_bytes = baseline->resources().peak_workspace_bytes();
	config.max_work = baseline->resources().work();
	auto exact_observations = std::make_shared<ObservationState>();
	auto exact = task_fixture::complete_with_observer(
			Observer{exact_observations}, Polynomial{b}, 1e-10, config);
	REQUIRE(exact.has_value());
	CHECK(exact->resources().work() == config.max_work);
	CHECK(semantic_starts(*exact_observations,
	                      graph::SemanticNode::weiss_pointwise) > 0);

	--config.max_work;
	auto under_observations = std::make_shared<ObservationState>();
	auto under = task_fixture::complete_with_observer(
			Observer{under_observations}, Polynomial{b}, 1e-10, config);
	REQUIRE_FALSE(under.has_value());
	CHECK(under.error() == qsp_tools::weiss::Error::WorkLimit);
	CHECK(semantic_starts(*under_observations, graph::SemanticNode::norm_batch) >
	      0);
	CHECK(semantic_starts(*under_observations,
	                      graph::SemanticNode::weiss_pointwise) == 0);
	CHECK(semantic_starts(*under_observations,
	                      graph::SemanticNode::weiss_interpolate) == 0);
	CHECK(semantic_starts(*under_observations,
	                      graph::SemanticNode::weiss_residual) == 0);

	config.max_work = baseline->resources().work();
	REQUIRE(config.max_workspace_bytes > 0);
	--config.max_workspace_bytes;
	auto workspace_observations = std::make_shared<ObservationState>();
	auto workspace_under = task_fixture::complete_with_observer(
			Observer{workspace_observations}, Polynomial{b}, 1e-10, config);
	REQUIRE_FALSE(workspace_under.has_value());
	CHECK(workspace_under.error() == qsp_tools::weiss::Error::WorkspaceLimit);
	CHECK(semantic_starts(*workspace_observations,
	                      graph::SemanticNode::norm_batch) > 0);
	CHECK(semantic_starts(*workspace_observations,
	                      graph::SemanticNode::weiss_pointwise) == 0);
}

TEST_CASE(
		"Scheduled Weiss roots preserve parity and floating environments on one "
		"worker",
		"[unit][weiss][graph][completion][scheduled][fenv][deadlock]") {
	REQUIRE(hpx::get_runtime_ptr() == nullptr);
	auto runtime = RuntimeOwner{};
	REQUIRE(runtime.started());
	auto executor = hpx::run_as_hpx_thread([] {
		auto& pool = hpx::resource::get_thread_pool("default");
		return graph::make_scheduled_executor(pool);
	});
	auto const worker_environment =
			hpx::async(executor, establish_worker_fenv).get();

	auto environment_owner = FloatingEnvironmentOwner{};
	REQUIRE(std::feclearexcept(FE_ALL_EXCEPT) == 0);
	REQUIRE(std::fesetround(FE_DOWNWARD) == 0);
	REQUIRE(std::feraiseexcept(FE_INEXACT) == 0);
	auto const caller_environment = observe_fenv();
	Polynomial const b{{Scalar{}, Scalar{0.25, 0.0}}, 0};
	auto const expected = qsp_tools::weiss::complete(b, 1e-10);
	REQUIRE(expected.has_value());

	auto observations = std::make_shared<ObservationState>();
	auto observed = task_fixture::complete_with_observer(
			executor, Observer{observations}, Polynomial{b}, 1e-10);
	auto concurrent = qsp_tools::weiss::complete(executor, Polynomial{b}, 1e-10,
	                                             qsp_tools::weiss::Options{});
	auto independent = hpx::async(executor, [] noexcept { return 42; });
	CHECK(independent.get() == 42);

	auto actual = observed.get();
	auto second = concurrent.get();
	REQUIRE(actual.has_value());
	REQUIRE(second.has_value());
	check_report_exact(*actual, *expected);
	check_report_exact(*second, *expected);
	CHECK(observe_fenv() == caller_environment);
	CHECK(hpx::async(executor, observe_fenv).get() == worker_environment);
	CHECK(semantic_starts(*observations, graph::SemanticNode::norm_batch) > 0);
	CHECK(semantic_starts(*observations, graph::SemanticNode::weiss_pointwise) >
	      0);
	CHECK(semantic_starts(*observations, graph::SemanticNode::weiss_interpolate) >
	      0);
	CHECK(semantic_starts(*observations, graph::SemanticNode::weiss_residual) >
	      0);
}

TEMPLATE_TEST_CASE(
		"Weiss executor-first nonconstant completion preserves every endpoint",
		"[unit][weiss][graph][completion][ownership][types]",
		float,
		double,
		long double) {
	using Real = TestType;
	using TestScalar = std::complex<Real>;
	using TestPolynomial = qsp_tools::polynomial::Laurent<TestScalar>;
	auto const tolerance =
			std::max(Real{4096} * std::numeric_limits<Real>::epsilon(),
			         Real{1} / Real{10'000'000'000});
	TestPolynomial b{{TestScalar{}, TestScalar{Real{0.25}, Real{}}}, 0};
	auto rounding = ScopedRoundingMode{FE_DOWNWARD};
	REQUIRE(rounding.active());
	auto const expected = qsp_tools::weiss::complete(b, tolerance);
	REQUIRE(expected.has_value());
	auto future = qsp_tools::weiss::complete(hpx::execution::sequenced_executor{},
	                                         TestPolynomial{b}, tolerance,
	                                         qsp_tools::weiss::Options{});
	b = TestPolynomial{{TestScalar{}}, 0};
	auto actual = future.get();
	REQUIRE(actual.has_value());
	check_report_exact(*actual, *expected);
	CHECK(std::fegetround() == FE_DOWNWARD);
}

TEST_CASE("Explicit Weiss block policies preserve public reports and fenv",
          "[unit][weiss][block-policy][runtime][fenv]") {
	using Dispatch = qsp_tools::execution::BlockDispatch;
	auto environment_owner = FloatingEnvironmentOwner{};
	REQUIRE(std::feclearexcept(FE_ALL_EXCEPT) == 0);
	REQUIRE(std::fesetround(FE_DOWNWARD) == 0);
	REQUIRE(std::feraiseexcept(FE_INEXACT) == 0);
	auto const caller_environment = observe_fenv();
	Polynomial const b{{Scalar{0.125, 0.0}, Scalar{0.25, 0.0}}, 0};
	auto const baseline = qsp_tools::weiss::complete(b, 1e-10);
	REQUIRE(baseline.has_value());
	CHECK(qsp_tools::weiss::Options{}.block_execution.dispatch ==
	      Dispatch::individual);

	auto check = [&](auto executor) {
		for (auto dispatch :
		     {Dispatch::individual, Dispatch::bulk, Dispatch::chunked}) {
			auto options = qsp_tools::weiss::Options{};
			options.block_execution = {.dispatch = dispatch, .blocks_per_chunk = 3};
			auto actual =
					qsp_tools::weiss::complete(executor, Polynomial{b}, 1e-10, options)
							.get();
			REQUIRE(actual.has_value());
			check_report_exact(*actual, *baseline);
			CHECK(observe_fenv() == caller_environment);
		}
	};
	check(hpx::execution::sequenced_executor{});
	REQUIRE(hpx::get_runtime_ptr() == nullptr);
	{
		auto runtime = RuntimeOwner{};
		REQUIRE(runtime.started());
		auto executor = hpx::run_as_hpx_thread([] {
			return graph::make_scheduled_executor(
					hpx::resource::get_thread_pool("default"));
		});
		auto const worker_environment =
				hpx::async(executor, establish_worker_fenv).get();
		check(executor);
		CHECK(hpx::async(executor, observe_fenv).get() == worker_environment);
		CHECK(hpx::get_runtime_ptr() != nullptr);
	}
	CHECK(hpx::get_runtime_ptr() == nullptr);
}

TEST_CASE("Weiss block policies reject invalid configuration and preserve caps",
          "[unit][weiss][block-policy][resources][runtime]") {
	using Dispatch = qsp_tools::execution::BlockDispatch;
	Polynomial const b{{Scalar{0.125, 0.0}, Scalar{0.25, 0.0}}, 0};
	auto check = [&](auto executor) {
		for (auto dispatch :
		     {Dispatch::individual, Dispatch::bulk, Dispatch::chunked}) {
			auto options = qsp_tools::weiss::Options{};
			options.block_execution = {dispatch, 0};
			auto invalid =
					qsp_tools::weiss::complete(executor, Polynomial{b}, 1e-10, options)
							.get();
			REQUIRE_FALSE(invalid);
			CHECK(invalid.error() == qsp_tools::weiss::Error::InvalidConfiguration);
			options.block_execution.blocks_per_chunk = 2;
			options.max_workspace_bytes = 1;
			auto workspace =
					qsp_tools::weiss::complete(executor, Polynomial{b}, 1e-10, options)
							.get();
			REQUIRE_FALSE(workspace);
			CHECK(workspace.error() == qsp_tools::weiss::Error::WorkspaceLimit);
			options.max_workspace_bytes =
					qsp_tools::weiss::Options{}.max_workspace_bytes;
			options.max_work = 1;
			auto work =
					qsp_tools::weiss::complete(executor, Polynomial{b}, 1e-10, options)
							.get();
			REQUIRE_FALSE(work);
			CHECK(work.error() == qsp_tools::weiss::Error::WorkLimit);
		}
		auto options = qsp_tools::weiss::Options{};
		options.block_execution.dispatch = static_cast<Dispatch>(255);
		auto invalid =
				qsp_tools::weiss::complete(executor, Polynomial{b}, 1e-10, options)
						.get();
		REQUIRE_FALSE(invalid);
		CHECK(invalid.error() == qsp_tools::weiss::Error::InvalidConfiguration);
	};
	check(hpx::execution::sequenced_executor{});
	auto runtime = RuntimeOwner{};
	REQUIRE(runtime.started());
	auto executor = hpx::run_as_hpx_thread([] {
		return graph::make_scheduled_executor(
				hpx::resource::get_thread_pool("default"));
	});
	check(executor);
}
