#include <catch2/catch_test_macros.hpp>

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/async_local.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <cfenv>
#include <complex>
#include <concepts>
#include <cstddef>
#include <expected>
#include <ostream>
#include <variant>
#include <vector>

#if defined(__SSE__)
#include <xmmintrin.h>
#endif

#include "disc_norm_report_test_utils.hpp"
#include "weiss.hpp"

namespace graph = qsp_tools::detail::graph_execution;
namespace {
using Scalar = std::complex<double>;
using Polynomial = qsp_tools::polynomial::Laurent<Scalar>;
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

auto operator<<(std::ostream& output, FenvObservation const& value)
		-> std::ostream& {
	output << "rounding=" << value.rounding << ", flags=" << value.flags;
#if defined(__SSE__)
	output << ", mxcsr=" << value.mxcsr;
#endif
	return output;
}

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

}  // namespace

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
			auto const before_complete = observe_fenv();
			auto actual =
					qsp_tools::weiss::complete(executor, Polynomial{b}, 1e-10, options)
							.get();
			auto const after_complete = observe_fenv();
			INFO("dispatch="
			     << static_cast<int>(dispatch) << ", scheduled="
			     << (std::same_as<decltype(executor), graph::ScheduledExecutor>));
			INFO("captured caller: " << caller_environment);
			INFO("before complete: " << before_complete);
			INFO("after complete: " << after_complete);
			if (!actual) {
				INFO("Weiss error=" << static_cast<int>(actual.error()));
				REQUIRE(actual.has_value());
			}
			REQUIRE(actual.has_value());
			check_report_exact(*actual, *baseline);
			CHECK(observe_fenv() == caller_environment);
		}
	};
	check(hpx::execution::sequenced_executor{});
	REQUIRE(hpx::get_runtime_ptr() == nullptr);
	{
		auto runtime = RuntimeOwner{};
		auto const after_runtime_start = observe_fenv();
		REQUIRE(runtime.started());
		auto executor = hpx::run_as_hpx_thread([] {
			return graph::make_scheduled_executor(
					hpx::resource::get_thread_pool("default"));
		});
		auto const after_executor_setup = observe_fenv();
		auto const worker_environment =
				hpx::async(executor, establish_worker_fenv).get();
		auto const after_worker_setup = observe_fenv();
		INFO("after runtime start: " << after_runtime_start);
		INFO("after executor setup: " << after_executor_setup);
		INFO("after worker setup: " << after_worker_setup);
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

TEST_CASE(
		"Inline Weiss dispatch supports a sequenced boundary without a runtime",
		"[unit][weiss][block-policy][boundary]") {
	REQUIRE(hpx::get_runtime_ptr() == nullptr);
	auto executor = hpx::execution::sequenced_executor{};
	auto deferred = hpx::async(executor, [] { return 42; });
	REQUIRE(deferred.get() == 42);

	enum class Failure { body };
	using Result = graph::NodeResult<std::monostate, Failure>;
	auto const join = graph::NodeId{graph::StageId::completion, 10};
	namespace ex = hpx::execution::experimental;
	auto normalized = graph::implementation::block_sender_future<Failure>(
												ex::just(Result{std::monostate{}}), join)
	                      .get();
	REQUIRE(normalized);
	auto context = graph::make_graph_context(
			executor, graph::GraphDescriptor{},
			graph::GraphOptions{
					.weiss_blocks = {qsp_tools::execution::BlockDispatch::bulk, 1}});
	REQUIRE(context);
	auto result =
			graph::submit_weiss_block_specs(
					*context, graph::StageId::completion, 0,
					graph::SemanticNode::weiss_pointwise, join,
					graph::SemanticNode::weiss_pointwise_join, graph::BlockSpec{0, 1},
					std::vector<graph::BlockSpec>{{0, 1}},
					[](graph::BlockSpec) { return std::size_t{}; },
					[](graph::BlockSpec) -> std::expected<std::size_t, Failure> {
						return 42;
					})
					.get();
	if (!result) {
		INFO("node=" << result.error().node.index);
		if (result.error().infrastructure_error()) {
			INFO("infrastructure="
			     << static_cast<int>(result.error().infrastructure_error()->kind));
			REQUIRE(result);
		}
		REQUIRE(result);
	}
	REQUIRE(result);
	CHECK(*result == std::vector<std::size_t>{42});
}
