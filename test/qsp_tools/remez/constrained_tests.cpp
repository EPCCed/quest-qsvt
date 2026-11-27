#include <catch2/catch_test_macros.hpp>

#include <qsp_approximation_constrained.hpp>
#include <qsp_executor.hpp>

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <array>
#include <cfenv>

namespace app = qsp_tools::approximation;
namespace execution = qsp_tools::execution;

namespace {
template <app::ConstrainedMethod Method, typename Executor>
auto check_inverse(Executor executor) -> std::array<double, 2> {
	auto method = app::ConstrainedMinimax<Method>{};
	method.options.global_bound = 0.75;
	method.options.sampling_nodes = 5;
	method.options.separation_nodes = 129;
	auto request = app::FixedDegreeRequest<double>::create(
			{.degree = 1,
			 .fitting_set = {{-1, -0.5}, {0.5, 1}},
			 .strict_slack = 0.5,
			 .parity = app::ParityRequirement::odd});
	REQUIRE(request);
	CHECK(method.supports(*request));
	auto result = app::approximate(
			executor, method, [](double x) { return 1 / x; }, *request);
	REQUIRE(result);
	// Independent exact constrained optimum: p=(3/4)T1, error=5/8.
	// The formulation is checked in constrained-reference.wlt.
	REQUIRE(result->coefficients().size() == 2);
	CHECK(result->coefficients()[0] == 0);
	CHECK(std::abs(result->coefficients()[1] - 0.75) < 2e-10);
	CHECK(std::abs(result->evaluate(0.5) - 0.375) < 2e-10);
	CHECK(result->method() == method.name);
	CHECK(result->fitting_set().size() == 2);
	CHECK(result->output_scale() == 0.5);
	CHECK(result->requested_degree() == 1);
	CHECK(result->producing_precision() == app::ScalarPrecision::of<double>());
	REQUIRE(result->error().sampled_maximum);
	CHECK(std::abs(result->error().sampled_maximum->value - 0.625) < 2e-10);
	CHECK(result->error().sampled_maximum->samples > 0);
	CHECK_FALSE(result->error().uniform_upper_bound);
	CHECK_FALSE(result->error().minimax_gap);
	CHECK_FALSE(result->minimax_proof_kind());
	REQUIRE(result->optimizer_stopping());
	CHECK(result->optimizer_stopping()->absolute ==
	      method.options.optimizer_tolerance);
	return {result->coefficients()[0], result->coefficients()[1]};
}

template <typename Executor>
auto check_methods(Executor executor) -> std::array<std::array<double, 2>, 2> {
	return {check_inverse<app::ConstrainedMethod::simplex>(executor),
	        check_inverse<app::ConstrainedMethod::active_set>(executor)};
}
}  // namespace

TEST_CASE(
		"Installed constrained strategies preserve the bounded inverse problem",
		"[unit][constrained][installed_constrained]") {
	auto const sequenced = check_methods(execution::SequencedExecutor{});
	auto runtime = hpx::manage_runtime{};
	auto parameters = hpx::init_params{};
	parameters.mode = hpx::runtime_mode::local;
	parameters.cfg = {"hpx.os_threads=1", "hpx.scheduler=local-priority-fifo"};
#if !defined(__APPLE__)
	parameters.cfg.emplace_back("hpx.use_process_mask!=1");
#endif
	REQUIRE(runtime.start(0, nullptr, parameters));
	struct StopRuntime final {
		hpx::manage_runtime& runtime;
		~StopRuntime() { static_cast<void>(runtime.stop()); }
	} stop{runtime};
	auto executor = hpx::run_as_hpx_thread([] {
		return execution::make_scheduled_executor(
				hpx::resource::get_thread_pool("default"));
	});
	CHECK(check_methods(executor) == sequenced);
}

namespace {
template <app::ConstrainedMethod Method, typename Executor>
void check_distinct_physical_singletons(Executor executor) {
	struct RestoreRounding final {
		int mode{std::fegetround()};
		~RestoreRounding() { static_cast<void>(std::fesetround(mode)); }
	} restore;
	REQUIRE(restore.mode != -1);
	REQUIRE(std::fesetround(FE_TONEAREST) == 0);
	constexpr auto first = -0x1p-56;
	auto request = app::FixedDegreeRequest<double>::create(
			{.degree = 0,
			 .physical_domain = {-1, 0},
			 .fitting_set = {{first, first}, {0, 0}}});
	REQUIRE(request);
	// Exact binary64 collision: 1/2-2^-56 rounds to 1/2. The two
	// physical points remain distinct target constraints at the same y.
	CHECK(first != 0);
	CHECK(request->domain_map().standard_argument(first) == 1);
	CHECK(request->domain_map().standard_argument(0.0) == 1);
	auto method = app::ConstrainedMinimax<Method>{};
	method.options.global_bound = 0.75;
	method.options.sampling_nodes = 2;
	method.options.separation_nodes = 2;
	method.options.max_separation_iterations = 1;
	auto result = app::approximate(
			executor, method, [](double x) { return x == 0 ? 0.5 : 0.0; }, *request);
	INFO("method: " << method.name);
	REQUIRE(result);
	// min_c max(|c|,|c-1/2|)=1/4, attained uniquely at c=1/4;
	// the global 3/4 bound is inactive for this constant polynomial.
	REQUIRE(result->coefficients().size() == 1);
	CHECK(std::abs(result->coefficients()[0] - 0.25) < 2e-10);
	CHECK(std::abs(result->evaluate(first) - 0.25) < 2e-10);
	CHECK(std::abs(result->evaluate(0) - 0.25) < 2e-10);
	REQUIRE(result->error().sampled_maximum);
	CHECK(std::abs(result->error().sampled_maximum->value - 0.25) < 2e-10);
	CHECK(result->error().sampled_maximum->samples == 2);
	CHECK_FALSE(result->error().uniform_upper_bound);
	CHECK_FALSE(result->error().minimax_gap);
	CHECK_FALSE(result->completion_failure());
}

template <typename Executor>
void check_singleton_methods(Executor executor) {
	SECTION("simplex") {
		check_distinct_physical_singletons<app::ConstrainedMethod::simplex>(
				executor);
	}
	SECTION("active set") {
		check_distinct_physical_singletons<app::ConstrainedMethod::active_set>(
				executor);
	}
}
}  // namespace

TEST_CASE(
		"Distinct physical fitting singletons survive mapped-coordinate collisions",
		"[unit][constrained][constrained_singleton_collision]") {
	SECTION("sequenced") {
		check_singleton_methods(execution::SequencedExecutor{});
	}
	SECTION("HPX") {
		auto runtime = hpx::manage_runtime{};
		auto parameters = hpx::init_params{};
		parameters.mode = hpx::runtime_mode::local;
		parameters.cfg = {"hpx.os_threads=1", "hpx.scheduler=local-priority-fifo"};
#if !defined(__APPLE__)
		parameters.cfg.emplace_back("hpx.use_process_mask!=1");
#endif
		REQUIRE(runtime.start(0, nullptr, parameters));
		struct StopRuntime final {
			hpx::manage_runtime& runtime;
			~StopRuntime() { static_cast<void>(runtime.stop()); }
		} stop{runtime};
		auto executor = hpx::run_as_hpx_thread([] {
			return execution::make_scheduled_executor(
					hpx::resource::get_thread_pool("default"));
		});
		check_singleton_methods(executor);
	}
}
