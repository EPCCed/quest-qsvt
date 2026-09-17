#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cfenv>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <new>
#include <optional>
#include <stdexcept>
#include <tuple>
#include <utility>

#include <Eigen/Core>
#include <hpx/manage_runtime.hpp>
#include <hpx/modules/executors.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#if defined(__SSE__)
#include <xmmintrin.h>
#endif

#include "detail/graph_execution.hpp"
#include "disc_norm_impl.hpp"
#include "disc_norm_report_test_utils.hpp"
#include "polynomial.hpp"
#include "polynomial/disc_norm.hpp"

namespace polynomial = qsp_tools::polynomial;
namespace indexed_engine = qsp_tools::polynomial::detail;
namespace report_test = qsp_tools::test::disc_norm_report;
namespace graph = qsp_tools::detail::graph_execution;

namespace {

using Real = double;
using Complex = std::complex<Real>;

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

auto general_config() -> polynomial::SupNormConfig<Real> {
	auto configured = polynomial::SupNormConfig<Real>::create(
			{.absolute_tolerance = 1.0e-8,
			 .relative_tolerance = 0.0,
			 .minimum_grid_size = 16,
			 .maximum_grid_size = std::size_t{1} << 12,
			 .maximum_arc_count = std::size_t{1} << 13,
			 .maximum_refinements = std::size_t{1} << 12,
			 .maximum_adaptive_work = std::numeric_limits<std::size_t>::max(),
			 .maximum_workspace_bytes = std::numeric_limits<std::size_t>::max()});
	REQUIRE(configured.has_value());
	return *configured;
}

template <graph::GraphExecutor Executor>
auto certify_general(Executor executor) -> polynomial::SupNormEnclosure<Real> {
	using Polynomial =
			polynomial::Polynomial<Complex, polynomial::Basis::Chebyshev>;
	auto const value = Polynomial{{Complex{0.25, -0.5}, Complex{1.0, 0.25}}};
	auto input = polynomial::make_certified_disc_norm_input(
			value, Complex{0.25, 0.5}, Real{0.25});
	REQUIRE(input.has_value());
	auto report = polynomial::certify_sup_norm_on_disc(
										executor, std::move(*input), general_config())
	                  .get();
	REQUIRE(report.has_value());
	return std::move(*report);
}

auto centered_config() -> polynomial::SupNormConfig<Real> {
	auto configured = polynomial::SupNormConfig<Real>::create(
			{.absolute_tolerance = 0.0,
			 .relative_tolerance = 0.0,
			 .tail_policy = polynomial::CoefficientTailPolicy::Threshold,
			 .coefficient_threshold = std::ldexp(Real{1}, -50),
			 .minimum_grid_size = 16,
			 .maximum_grid_size = 512,
			 .maximum_arc_count = 1024,
			 .maximum_refinements = 14,
			 .maximum_adaptive_work = std::numeric_limits<std::size_t>::max(),
			 .maximum_workspace_bytes = std::numeric_limits<std::size_t>::max()});
	REQUIRE(configured.has_value());
	return *configured;
}

auto centered_gaussian_kernel() -> polynomial::Monomial<Complex> {
	Eigen::VectorX<Complex> coefficients = Eigen::VectorX<Complex>::Zero(81);
	auto real_numerator = std::int64_t{1};
	auto imaginary_numerator = std::int64_t{};
	for (auto term = std::size_t{}; term < 17; ++term) {
		auto const exponent = -3 * static_cast<int>(term);
		coefficients[static_cast<Eigen::Index>(5 * term)] =
				Complex{std::ldexp(static_cast<Real>(real_numerator), exponent),
				        std::ldexp(static_cast<Real>(imaginary_numerator), exponent)};
		auto const next_real = (3 * real_numerator) + (4 * imaginary_numerator);
		auto const next_imaginary =
				(-4 * real_numerator) + (3 * imaginary_numerator);
		real_numerator = next_real;
		imaginary_numerator = next_imaginary;
	}
	// This nonzero is classified into the separate discarded tail while the
	// retained support remains the full centered high-degree span.
	coefficients[1] = Complex{std::ldexp(Real{1}, -55), 0.0};
	return polynomial::Monomial<Complex>{std::move(coefficients)};
}

template <graph::GraphExecutor Executor>
auto certify_centered(Executor executor) -> polynomial::SupNormEnclosure<Real> {
	auto const value = centered_gaussian_kernel();
	auto input =
			polynomial::make_certified_disc_norm_input(value, Complex{}, Real{1});
	REQUIRE(input.has_value());
	auto report = polynomial::certify_sup_norm_on_disc(
										executor, std::move(*input), centered_config())
	                  .get();
	REQUIRE(report.has_value());
	return std::move(*report);
}

struct TrackedResult {
	int* live{};
	std::size_t index{};

	TrackedResult(int& count, std::size_t slot) noexcept
			: live{&count}, index{slot} {
		++*live;
	}
	TrackedResult(TrackedResult const&) = delete;
	auto operator=(TrackedResult const&) -> TrackedResult& = delete;
	TrackedResult(TrackedResult&& other) noexcept
			: live{std::exchange(other.live, nullptr)}, index{other.index} {}
	auto operator=(TrackedResult&& other) noexcept -> TrackedResult& {
		if (this != &other) {
			if (live) {
				--*live;
			}
			live = std::exchange(other.live, nullptr);
			index = other.index;
		}
		return *this;
	}
	~TrackedResult() {
		if (live) {
			--*live;
		}
	}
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

struct ObserverState {
	std::size_t submits{};
	std::size_t starts{};
	std::size_t finishes{};
	std::size_t skips{};
	std::size_t graph_finishes{};
	std::optional<FenvObservation> task_start_environment;
	std::optional<FenvObservation> task_finish_environment;
	graph::NodeId last_subject{};
	graph::SemanticNode last_semantic{};
	graph::GraphEventOutcome last_outcome{};
};

class RecordingObserver final {
 public:
	explicit RecordingObserver(ObserverState& state) noexcept : state_{&state} {}

	auto operator()(graph::GraphEvent event) const noexcept -> void {
		state_->last_subject = event.subject;
		state_->last_semantic = event.semantic;
		state_->last_outcome = event.outcome;
		switch (event.kind) {
			case graph::GraphEventKind::task_submit:
				++state_->submits;
				break;
			case graph::GraphEventKind::task_start:
				++state_->starts;
				state_->task_start_environment = observe_fenv();
				break;
			case graph::GraphEventKind::task_finish:
				++state_->finishes;
				state_->task_finish_environment = observe_fenv();
				break;
			case graph::GraphEventKind::task_skip:
				++state_->skips;
				break;
			case graph::GraphEventKind::graph_finish:
				++state_->graph_finishes;
				break;
			default:
				break;
		}
	}

 private:
	ObserverState* state_{};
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

auto establish_worker_fenv() noexcept -> FenvObservation {
	static_cast<void>(std::feclearexcept(FE_ALL_EXCEPT));
	static_cast<void>(std::fesetround(FE_UPWARD));
	static_cast<void>(std::feraiseexcept(FE_UNDERFLOW));
#if defined(__SSE__)
	constexpr auto flush_to_zero = 1U << 15U;
	_mm_setcsr(_mm_getcsr() | flush_to_zero);
#endif
	return observe_fenv();
}

template <typename Endpoint>
auto general_config_for() -> polynomial::SupNormConfig<Endpoint> {
	auto configured = polynomial::SupNormConfig<Endpoint>::create(
			{.absolute_tolerance = std::ldexp(Endpoint{1}, -20),
			 .relative_tolerance = Endpoint{},
			 .minimum_grid_size = 16,
			 .maximum_grid_size = std::size_t{1} << 12U,
			 .maximum_arc_count = std::size_t{1} << 13U,
			 .maximum_refinements = std::size_t{1} << 12U,
			 .maximum_adaptive_work = std::numeric_limits<std::size_t>::max(),
			 .maximum_workspace_bytes = std::numeric_limits<std::size_t>::max()});
	REQUIRE(configured.has_value());
	return *configured;
}

template <typename Endpoint, graph::GraphExecutor Executor>
auto certify_general_for(
		Executor executor,
		polynomial::SupNormConfig<Endpoint> config = general_config_for<Endpoint>())
		-> polynomial::SupNormEnclosure<Endpoint> {
	using EndpointComplex = std::complex<Endpoint>;
	using Polynomial =
			polynomial::Polynomial<EndpointComplex, polynomial::Basis::Chebyshev>;
	auto const value =
			Polynomial{{EndpointComplex{Endpoint{0x1p-2}, Endpoint{-0x1p-1}},
			            EndpointComplex{Endpoint{1}, Endpoint{0x1p-2}}}};
	auto input = polynomial::make_certified_disc_norm_input(
			value, EndpointComplex{Endpoint{0x1p-2}, Endpoint{0x1p-1}},
			Endpoint{0x1p-2});
	REQUIRE(input.has_value());
	auto report = polynomial::certify_sup_norm_on_disc(
										executor, std::move(*input), std::move(config))
	                  .get();
	REQUIRE(report.has_value());
	return std::move(*report);
}

template <typename Endpoint, graph::GraphExecutor Executor>
auto certify_constant_for(Executor executor)
		-> polynomial::SupNormEnclosure<Endpoint> {
	using EndpointComplex = std::complex<Endpoint>;
	auto const value = polynomial::Monomial<EndpointComplex>{
			std::initializer_list<EndpointComplex>{
					EndpointComplex{Endpoint{0x1p-2}, Endpoint{-0x1p-3}}}};
	auto input = polynomial::make_certified_disc_norm_input(
			value, EndpointComplex{}, Endpoint{1});
	REQUIRE(input.has_value());
	auto report = polynomial::certify_sup_norm_on_disc(
										executor, std::move(*input), general_config_for<Endpoint>())
	                  .get();
	REQUIRE(report.has_value());
	return std::move(*report);
}

template <typename Endpoint>
[[nodiscard]] constexpr auto exact_initial_workspace() -> std::size_t {
	constexpr auto retained = std::size_t{2};
	constexpr auto grid = std::size_t{16};
	constexpr auto rectangle_bytes =
			sizeof(polynomial::ComplexRectangle<Endpoint>);
	constexpr auto cover_entry_bytes =
			sizeof(indexed_engine::adaptive::Arc<Endpoint>) + sizeof(std::size_t);
	constexpr auto fft_phase = (retained * rectangle_bytes) +
	                           (2 * grid * rectangle_bytes) +
	                           ((grid / 2) * rectangle_bytes);
	constexpr auto cover_phase = (retained * rectangle_bytes) +
	                             (2 * grid * rectangle_bytes) +
	                             (grid * cover_entry_bytes);
	return std::max(fft_phase, cover_phase);
}

template <typename Endpoint>
auto adaptive_config_for(std::size_t workspace)
		-> polynomial::SupNormConfig<Endpoint> {
	auto configured = polynomial::SupNormConfig<Endpoint>::create(
			{.absolute_tolerance = Endpoint{},
			 .relative_tolerance = Endpoint{},
			 .minimum_grid_size = 16,
			 .maximum_grid_size = 16,
			 .maximum_arc_count = 16,
			 .maximum_refinements = 0,
			 .maximum_adaptive_work = std::numeric_limits<std::size_t>::max(),
			 .maximum_workspace_bytes = workspace});
	REQUIRE(configured.has_value());
	return *configured;
}

template <typename Endpoint, graph::GraphExecutor Executor>
auto certify_adaptive_for(Executor executor,
                          polynomial::SupNormConfig<Endpoint> config)
		-> polynomial::SupNormEnclosure<Endpoint> {
	using EndpointComplex = std::complex<Endpoint>;
	auto const value = polynomial::Monomial<EndpointComplex>{
			std::initializer_list<EndpointComplex>{EndpointComplex{1},
			                                       EndpointComplex{-1}}};
	auto input = polynomial::make_certified_disc_norm_input(
			value, EndpointComplex{}, Endpoint{1});
	REQUIRE(input.has_value());
	auto report = polynomial::certify_sup_norm_on_disc(
										executor, std::move(*input), std::move(config))
	                  .get();
	REQUIRE(report.has_value());
	return std::move(*report);
}

template <typename Endpoint>
auto check_scheduled_report_parity(graph::ScheduledExecutor executor) -> void {
	auto const sequenced_constant =
			certify_constant_for<Endpoint>(hpx::execution::sequenced_executor{});
	auto const scheduled_constant = certify_constant_for<Endpoint>(executor);
	CHECK(scheduled_constant.analytic_method() ==
	      polynomial::SupNormAnalyticMethod::Constant);
	CHECK(report_test::same_report(sequenced_constant, scheduled_constant));

	auto const sequenced_general =
			certify_general_for<Endpoint>(hpx::execution::sequenced_executor{});
	auto const scheduled_general = certify_general_for<Endpoint>(executor);
	CHECK(report_test::same_report(sequenced_general, scheduled_general));

	constexpr auto exact_workspace = exact_initial_workspace<Endpoint>();
	static_assert(exact_workspace > 0);
	auto const exact = adaptive_config_for<Endpoint>(exact_workspace);
	auto const sequenced_exact = certify_adaptive_for<Endpoint>(
			hpx::execution::sequenced_executor{}, exact);
	auto const scheduled_exact = certify_adaptive_for<Endpoint>(executor, exact);
	CHECK(sequenced_exact.memory().logical_workspace_peak_bytes() ==
	      exact_workspace);
	CHECK(report_test::same_report(sequenced_exact, scheduled_exact));

	auto const below = adaptive_config_for<Endpoint>(exact_workspace - 1);
	auto const sequenced_below = certify_adaptive_for<Endpoint>(
			hpx::execution::sequenced_executor{}, below);
	auto const scheduled_below = certify_adaptive_for<Endpoint>(executor, below);
	CHECK(sequenced_below.termination() ==
	      polynomial::SupNormTermination::MemoryLimit);
	REQUIRE(sequenced_below.resource_evidence().has_value());
	CHECK(sequenced_below.resource_evidence()->kind() ==
	      polynomial::SupNormResourceKind::WorkspacePeakBytes);
	CHECK(report_test::same_report(sequenced_below, scheduled_below));
}

}  // namespace

TEST_CASE(
		"Serial indexed result batches select the lowest failure and clean "
		"successes",
		"[unit][supnorm][disc][certified][serial][batch][failure]") {
	constexpr auto count = std::size_t{32};
	auto visits = std::array<unsigned int, count>{};
	auto live = int{};
	{
		auto evaluate = [&](std::size_t index) noexcept
				-> std::expected<TrackedResult, polynomial::SupNormFailure> {
			++visits[index];
			if (index == 3) {
				return std::unexpected(
						polynomial::SupNormFailure::OutwardArithmeticFailure);
			}
			if (index == 17) {
				return std::unexpected(polynomial::SupNormFailure::AllocationFailure);
			}
			return TrackedResult{live, index};
		};
		auto batch =
				indexed_engine::ResultBatch<TrackedResult,
				                            polynomial::SupNormFailure>::run(count,
				                                                             evaluate);
		REQUIRE(batch.has_value());
		REQUIRE(batch->first_failure().has_value());
		CHECK(*batch->first_failure() ==
		      polynomial::SupNormFailure::OutwardArithmeticFailure);
		CHECK(live == static_cast<int>(count - 2));
		for (auto index = std::size_t{}; index < count; ++index) {
			CHECK(visits[index] == 1U);
		}
	}
	CHECK(live == 0);
}

TEST_CASE(
		"Sequenced graph roots preserve general and centered disc-norm evidence",
		"[unit][supnorm][disc][certified][graph][sequenced]"
		"[determinism]") {
	auto const general_first =
			certify_general(hpx::execution::sequenced_executor{});
	auto const general_second =
			certify_general(hpx::execution::sequenced_executor{});
	CHECK(report_test::same_report(general_first, general_second));

	auto const centered_first =
			certify_centered(hpx::execution::sequenced_executor{});
	auto const centered_second =
			certify_centered(hpx::execution::sequenced_executor{});
	CHECK(centered_first.tail().policy() ==
	      polynomial::CoefficientTailPolicy::Threshold);
	CHECK(centered_first.tail().discarded_l1_upper_bound() > 0.0);
	CHECK(centered_first.work().arc_refinements() == 14);
	CHECK(report_test::same_report(centered_first, centered_second));
}

TEST_CASE(
		"Disc-norm executor roots own their input and preserve exact evidence",
		"[unit][supnorm][disc][certified][graph][executor]") {
	using Polynomial =
			polynomial::Polynomial<Complex, polynomial::Basis::Chebyshev>;
	auto const value = Polynomial{{Complex{0.25, -0.5}, Complex{1.0, 0.25}}};
	auto sync_input = polynomial::make_certified_disc_norm_input(
			value, Complex{0.25, 0.5}, Real{0.25});
	auto async_input = polynomial::make_certified_disc_norm_input(
			value, Complex{0.25, 0.5}, Real{0.25});
	auto nested_input = polynomial::make_certified_disc_norm_input(
			value, Complex{0.25, 0.5}, Real{0.25});
	REQUIRE(sync_input.has_value());
	REQUIRE(async_input.has_value());
	REQUIRE(nested_input.has_value());

	auto const config = general_config();
	auto synchronous =
			polynomial::certify_sup_norm_on_disc(std::move(*sync_input), config);
	REQUIRE(synchronous.has_value());

	auto asynchronous = polynomial::certify_sup_norm_on_disc(
			hpx::execution::sequenced_executor{}, std::move(*async_input), config);
	auto asynchronous_result = asynchronous.get();
	REQUIRE(asynchronous_result.has_value());
	CHECK(report_test::same_report(*synchronous, *asynchronous_result));

	auto observer_state = ObserverState{};
	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0xD15C0A4U}},
			graph::GraphOptions{}, RecordingObserver{observer_state});
	REQUIRE(context.has_value());
	auto const root = graph::NodeId{.stage = graph::StageId::norm, .index = 11};
	auto submitted = polynomial::detail::submit_certify_sup_norm(
			*context, root, std::move(*nested_input), config);
	CHECK(submitted.node == root);
	auto nested_result = submitted.task.get();
	REQUIRE(nested_result.has_value());
	CHECK(report_test::same_report(*synchronous, *nested_result));
	CHECK(observer_state.submits == 1);
	CHECK(observer_state.starts == 1);
	CHECK(observer_state.finishes == 1);
	CHECK(observer_state.skips == 0);
	CHECK(observer_state.last_subject == root);
	CHECK(observer_state.last_semantic == graph::SemanticNode::norm_batch);
	context->finish(root);
}

TEST_CASE("Disc-norm graph roots translate synchronous submission failures",
          "[unit][supnorm][disc][certified][graph][failure]") {
	using Submitted = graph::IndexedNodeTask<polynomial::SupNormEnclosure<Real>,
	                                         polynomial::SupNormFailure>;
	auto const root = graph::NodeId{.stage = graph::StageId::norm, .index = 7};
	auto run = [&](auto submitter, polynomial::SupNormFailure expected) {
		auto observer_state = ObserverState{};
		auto context = graph::make_graph_context(
				hpx::execution::sequenced_executor{},
				graph::GraphDescriptor{.graph_id = graph::GraphId{0xD15CFA11U}},
				graph::GraphOptions{}, RecordingObserver{observer_state});
		REQUIRE(context.has_value());
		auto result = polynomial::detail::finish_disc_norm_root_submission<Real>(
											*context, root, std::move(submitter))
		                  .get();
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error() == expected);
		CHECK(observer_state.submits == 0);
		CHECK(observer_state.starts == 0);
		CHECK(observer_state.finishes == 0);
		CHECK(observer_state.graph_finishes == 1);
		CHECK(observer_state.last_subject == root);
		CHECK(observer_state.last_semantic == graph::SemanticNode::report_seal);
		CHECK(observer_state.last_outcome ==
		      graph::GraphEventOutcome::infrastructure_failure);
	};

	SECTION("allocation failure") {
		run([](auto const&, graph::NodeId) -> Submitted { throw std::bad_alloc{}; },
		    polynomial::SupNormFailure::AllocationFailure);
	}
	SECTION("length failure") {
		run(
				[](auto const&, graph::NodeId) -> Submitted {
					throw std::length_error{"disc norm submission"};
				},
				polynomial::SupNormFailure::ResourceOverflow);
	}
	SECTION("unexpected submission failure") {
		run(
				[](auto const&, graph::NodeId) -> Submitted {
					throw std::runtime_error{"disc norm submission"};
				},
				polynomial::SupNormFailure::InvalidEnclosure);
	}
}

TEST_CASE(
		"The serial norm leaf keeps self-budgeted memory out of graph telemetry",
		"[unit][supnorm][disc][certified][graph][memory]") {
	using Polynomial =
			polynomial::Polynomial<Complex, polynomial::Basis::Chebyshev>;
	auto const value = Polynomial{{Complex{0x1p-2, -0x1p-1}, Complex{1, 0x1p-2}}};
	auto input = polynomial::make_certified_disc_norm_input(
			value, Complex{0x1p-2, 0x1p-1}, Real{0x1p-2});
	REQUIRE(input.has_value());

	auto context = graph::make_graph_context(
			hpx::execution::sequenced_executor{},
			graph::GraphDescriptor{.graph_id = graph::GraphId{0xD15C0B0U}},
			graph::GraphOptions{.transient_workspace_capacity = 0});
	REQUIRE(context.has_value());
	auto const root = graph::NodeId{.stage = graph::StageId::norm, .index = 3};
	CHECK(polynomial::detail::disc_norm_graph_transient_weight() == 0);
	auto submitted = polynomial::detail::submit_certify_sup_norm(
			*context, root, std::move(*input), general_config());
	auto result = submitted.task.get();
	REQUIRE(result.has_value());
	CHECK(result->memory().logical_workspace_peak_bytes() > 0);
	CHECK(result->memory().logical_workspace_peak_bytes() <=
	      result->config().maximum_workspace_bytes());
	CHECK(context->gate().high_water() == 0);
	context->finish(root);
}

TEST_CASE(
		"Scheduled graph roots preserve disc-norm evidence on a caller-owned "
		"runtime",
		"[unit][supnorm][disc][certified][graph][runtime][determinism]") {
	auto const serial_general =
			certify_general(hpx::execution::sequenced_executor{});
	auto const serial_centered =
			certify_centered(hpx::execution::sequenced_executor{});
	REQUIRE(hpx::get_runtime_ptr() == nullptr);
	auto runtime = RuntimeOwner{};
	REQUIRE(runtime.started());

	auto executor = hpx::run_as_hpx_thread([] {
		auto& pool = hpx::resource::get_thread_pool("default");
		return graph::make_scheduled_executor(pool);
	});
	auto const scheduled_general = certify_general(executor);
	auto const scheduled_centered = certify_centered(executor);
	CHECK(report_test::same_report(serial_general, scheduled_general));
	CHECK(report_test::same_report(serial_centered, scheduled_centered));

	check_scheduled_report_parity<float>(executor);
	check_scheduled_report_parity<double>(executor);
	check_scheduled_report_parity<long double>(executor);

	auto owned_future = [&]() {
		using Endpoint = long double;
		using EndpointComplex = std::complex<Endpoint>;
		using Polynomial =
				polynomial::Polynomial<EndpointComplex, polynomial::Basis::Chebyshev>;
		auto const value =
				Polynomial{{EndpointComplex{Endpoint{0x1p-2}, Endpoint{-0x1p-1}},
				            EndpointComplex{Endpoint{1}, Endpoint{0x1p-2}}}};
		auto input = polynomial::make_certified_disc_norm_input(
				value, EndpointComplex{Endpoint{0x1p-2}, Endpoint{0x1p-1}},
				Endpoint{0x1p-2});
		REQUIRE(input.has_value());
		auto config = general_config_for<Endpoint>();
		return polynomial::certify_sup_norm_on_disc(executor, std::move(*input),
		                                            std::move(config));
	}();
	auto owned_result = owned_future.get();
	REQUIRE(owned_result.has_value());
	auto const ownership_reference =
			certify_general_for<long double>(hpx::execution::sequenced_executor{});
	CHECK(report_test::same_report(*owned_result, ownership_reference));

	auto environment_owner = FloatingEnvironmentOwner{};
	REQUIRE(std::feclearexcept(FE_ALL_EXCEPT) == 0);
	REQUIRE(std::fesetround(FE_DOWNWARD) == 0);
	REQUIRE(std::feraiseexcept(FE_INEXACT) == 0);
	auto const caller_environment = observe_fenv();
	auto const fenv_reference =
			certify_general_for<double>(hpx::execution::sequenced_executor{});
	CHECK(observe_fenv() == caller_environment);
	auto const fenv_scheduled = certify_general_for<double>(executor);
	CHECK(report_test::same_report(fenv_reference, fenv_scheduled));
	CHECK(observe_fenv() == caller_environment);

	auto const worker_environment =
			hpx::async(executor, establish_worker_fenv).get();
	CHECK(worker_environment.rounding == FE_UPWARD);
	CHECK((worker_environment.flags & FE_UNDERFLOW) != 0);
	CHECK(observe_fenv() == caller_environment);

	using Polynomial =
			polynomial::Polynomial<Complex, polynomial::Basis::Chebyshev>;
	auto const value = Polynomial{{Complex{0x1p-2, -0x1p-1}, Complex{1, 0x1p-2}}};
	auto input = polynomial::make_certified_disc_norm_input(
			value, Complex{0x1p-2, 0x1p-1}, Real{0x1p-2});
	REQUIRE(input.has_value());
	auto observer_state = ObserverState{};
	auto context = graph::make_graph_context(
			executor, graph::GraphDescriptor{.graph_id = graph::GraphId{0xD15CFEA0U}},
			graph::GraphOptions{}, RecordingObserver{observer_state});
	REQUIRE(context.has_value());
	auto const root = graph::NodeId{.stage = graph::StageId::norm, .index = 19};
	auto submitted = polynomial::detail::submit_certify_sup_norm(
			*context, root, std::move(*input), general_config_for<double>());
	auto nested_result = submitted.task.get();
	REQUIRE(nested_result.has_value());
	CHECK(report_test::same_report(fenv_reference, *nested_result));
	REQUIRE(observer_state.task_start_environment.has_value());
	REQUIRE(observer_state.task_finish_environment.has_value());
	// task_finish is emitted immediately after restoration. Compare the same
	// leaf's captures because later HPX work may legitimately change sticky
	// flags.
	CHECK(observer_state.task_finish_environment->rounding ==
	      observer_state.task_start_environment->rounding);
	CHECK(observer_state.task_finish_environment->flags ==
	      observer_state.task_start_environment->flags);
#if defined(__SSE__)
	CHECK(observer_state.task_finish_environment->mxcsr ==
	      observer_state.task_start_environment->mxcsr);
#endif
	context->finish(root);
	CHECK(observe_fenv() == caller_environment);
}
