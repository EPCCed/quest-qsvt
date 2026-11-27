#include <catch2/catch_test_macros.hpp>

#include <qsp_approximation_constrained.hpp>
#include <qsp_approximation_synthesis.hpp>
#include <qsp_executor.hpp>

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <cfenv>
#include <stdexcept>

namespace app = qsp_tools::approximation;
namespace execution = qsp_tools::execution;
namespace solvers = qsp_tools::solvers;

namespace {
template <typename Check>
void both_executors(Check check) {
	check(execution::SequencedExecutor{});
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
	check(executor);
}

template <app::ConstrainedMethod Method, typename Executor>
void check_limits_and_rounding(Executor executor) {
	INFO("method: " << app::ConstrainedMinimax<Method>::name);
	// Capture the executing thread after runtime startup. The scheduled path
	// has one worker, so setup, construction and observation address that worker.
	struct RestoreWorkerRounding final {
		Executor executor;
		int original;
		~RestoreWorkerRounding() {
			hpx::dataflow(executor, [mode = original] {
				static_cast<void>(std::fesetround(mode));
			}).get();
		}
	} worker_restore{executor, hpx::dataflow(executor, [] {
															 return std::fegetround();
														 }).get()};
	REQUIRE(worker_restore.original != -1);
	auto method = app::ConstrainedMinimax<Method>{};
	method.options.global_bound = 0.75;
	method.options.sampling_nodes = 5;
	method.options.separation_nodes = 17;
	auto request = app::FixedDegreeRequest<double>::create(
			{.degree = 1,
			 .fitting_set = {{-1, -0.5}, {0.5, 1}},
			 .strict_slack = 0.5,
			 .parity = app::ParityRequirement::odd});
	REQUIRE(request);
	auto calls = std::size_t{};
	auto target = [&](double x) {
		++calls;
		if (std::fegetround() != FE_TONEAREST)
			throw std::runtime_error{"producer callback outside nearest rounding"};
		return 1 / x;
	};
	for (auto resource :
	     {app::Resource::logical_work, app::Resource::modeled_bytes}) {
		auto capped = method;
		if (resource == app::Resource::logical_work)
			capped.options.max_work = 1;
		else
			capped.options.max_workspace_bytes = 1;
		auto rejected = app::approximate(executor, capped, target, *request);
		REQUIRE_FALSE(rejected);
		CHECK(rejected.error().code == app::FailureCode::resource_limit);
		REQUIRE(rejected.error().exhausted);
		CHECK(rejected.error().exhausted->resource == resource);
		CHECK(rejected.error().exhausted->requested >
		      rejected.error().exhausted->available);
		CHECK(calls == 0);
	}
	auto excessive = method.resource_plan(*request, 129);
	REQUIRE_FALSE(excessive);
	CHECK(excessive.error().code == app::FailureCode::resource_limit);
	REQUIRE(excessive.error().exhausted);
	CHECK(excessive.error().exhausted->resource == app::Resource::degree);
	auto overflowing = method;
	overflowing.options.sampling_nodes = std::numeric_limits<std::size_t>::max();
	auto overflow = app::approximate(executor, overflowing, target, *request);
	REQUIRE_FALSE(overflow);
	CHECK(overflow.error().code == app::FailureCode::resource_overflow);
	CHECK(calls == 0);
	auto invalid = method;
	invalid.options.global_bound = 1;
	auto invalid_result = app::approximate(executor, invalid, target, *request);
	REQUIRE_FALSE(invalid_result);
	CHECK(invalid_result.error().code == app::FailureCode::invalid_request);
	CHECK(calls == 0);
	auto capped_optimizer = method;
	capped_optimizer.options.max_optimizer_iterations = 1;
	auto incomplete =
			app::approximate(executor, capped_optimizer, target, *request);
	REQUIRE_FALSE(incomplete);
	CHECK(incomplete.error().code == app::FailureCode::nonconvergence);
	CHECK(calls > 0);
	auto nonfinite = app::approximate(
			executor, method,
			[](double) { return std::numeric_limits<double>::quiet_NaN(); },
			*request);
	REQUIRE_FALSE(nonfinite);
	CHECK(nonfinite.error().code == app::FailureCode::construction_failure);
	struct RestoreRounding final {
		int mode{std::fegetround()};
		~RestoreRounding() { static_cast<void>(std::fesetround(mode)); }
	} restore;
	REQUIRE(restore.mode != -1);
	REQUIRE(std::fesetround(FE_TONEAREST) == 0);
	auto reference = app::approximate(executor, method, target, *request);
	REQUIRE(reference);
	for (auto mode : {FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO}) {
		REQUIRE(std::fesetround(mode) == 0);
		auto result = app::approximate(executor, method, target, *request);
		CHECK(std::fegetround() == mode);
		REQUIRE(result);
		CHECK(result->coefficients().isApprox(reference->coefficients(), 0));
		auto throwing = app::approximate(
				executor, method,
				[](double) -> double {
					throw std::runtime_error{"declared callback failure"};
				},
				*request);
		REQUIRE_FALSE(throwing);
		CHECK(throwing.error().code == app::FailureCode::construction_failure);
		CHECK(std::fegetround() == mode);
	}
	REQUIRE(std::fesetround(FE_TONEAREST) == 0);
	for (auto mode : {FE_UPWARD, FE_DOWNWARD}) {
		REQUIRE(hpx::dataflow(executor, [mode] {
							return std::fesetround(mode);
						}).get() == 0);
		// Verify the setup independently before attributing later changes to
		// the producer rather than executor scheduling behavior.
		REQUIRE(hpx::dataflow(executor, [] { return std::fegetround(); }).get() ==
		        mode);
		auto result = app::approximate(executor, method, target, *request);
		REQUIRE(result);
		CHECK(result->coefficients().isApprox(reference->coefficients(), 0));
		CHECK(hpx::dataflow(executor, [] { return std::fegetround(); }).get() ==
		      mode);
		auto throwing_callback_nearest = false;
		auto throwing = app::approximate(
				executor, method,
				[&](double) -> double {
					throwing_callback_nearest = std::fegetround() == FE_TONEAREST;
					throw std::runtime_error{"declared worker callback failure"};
				},
				*request);
		REQUIRE_FALSE(throwing);
		CHECK(throwing_callback_nearest);
		CHECK(throwing.error().code == app::FailureCode::construction_failure);
		CHECK(hpx::dataflow(executor, [] { return std::fegetround(); }).get() ==
		      mode);
	}
}

template <app::ConstrainedMethod Method, typename Executor>
void check_margin(Executor executor) {
	INFO("method: " << app::ConstrainedMinimax<Method>::name);
	auto method = app::ConstrainedMinimax<Method>{};
	method.options.global_bound = 127.0 / 128;
	method.options.sampling_nodes = 3;
	method.options.separation_nodes = 5;
	auto options = app::FixedDegreeOptions<double>{};
	options.required_contractivity_margin = 1.0 / 32;
	options.parity = app::ParityRequirement::even;
	auto request = app::FixedDegreeRequest<double>::create(options);
	REQUIRE(request);
	auto synthesis_options = solvers::ApproximationSynthesisOptions<double>{};
	synthesis_options.retain_approximation_on_failure = true;
	synthesis_options.pipeline.retention.norm_bound = true;
	synthesis_options.pipeline.retention.admitted_target = true;
	auto target = [](double) { return 63.0 / 64; };
	auto failed = solvers::run_function_qsp(executor, method, target, *request,
	                                        synthesis_options);
	REQUIRE_FALSE(failed.synthesis);
	REQUIRE(failed.approximation);
	CHECK(std::abs(failed.approximation->coefficients()[0] - 63.0 / 64) < 2e-10);
	CHECK_FALSE(failed.approximation->completion_failure());
	auto const* failure =
			std::get_if<solvers::PipelineFailure<double>>(&failed.synthesis.error());
	REQUIRE(failure);
	CHECK(failure->location().stage == solvers::PipelineStage::norm);
	CHECK(failure->code() == solvers::PipelineFailureCode::convergence_failure);
	CHECK(std::get<qsp_tools::weiss::Error>(failure->cause()) ==
	      qsp_tools::weiss::Error::InsufficientContractivityMargin);
	REQUIRE(failure->available_evidence());
	REQUIRE(failure->available_evidence()->norm_bound);
	CHECK_FALSE(failure->available_evidence()->admitted_target);
	CHECK_FALSE(failure->available_evidence()->admitted_gap_lower_bound);
	options.required_contractivity_margin = 1.0 / 128;
	request = app::FixedDegreeRequest<double>::create(options);
	REQUIRE(request);
	auto accepted = solvers::run_function_qsp(executor, method, target, *request,
	                                          synthesis_options);
	REQUIRE(accepted.synthesis);
	REQUIRE(accepted.synthesis->numerical);
	CHECK_FALSE(accepted.synthesis->numerical->phases.values().empty());
}

template <app::ConstrainedMethod Method, typename Executor>
void check_fitting_domains(Executor executor) {
	auto method = app::ConstrainedMinimax<Method>{};
	method.options.global_bound = 0.75;
	method.options.sampling_nodes = 5;
	method.options.separation_nodes = 129;
	auto options = app::FixedDegreeOptions<double>{};
	options.degree = 2;
	options.strict_slack = 0.25;
	options.parity = app::ParityRequirement::even;
	options.fitting_set = {{-1, -0.5}, {0, 0}, {0.5, 1}};
	auto request = app::FixedDegreeRequest<double>::create(options);
	REQUIRE(request);
	auto soft = app::approximate(
			executor, method, [](double x) { return x == 0 ? 1.0 : 0.0; }, *request);
	REQUIRE(soft);
	CHECK(std::abs(soft->coefficients()[0] - 3.0 / 32) < 2e-10);
	CHECK(soft->coefficients()[1] == 0);
	CHECK(std::abs(soft->coefficients()[2] + 3.0 / 8) < 2e-10);
	CHECK(std::abs(soft->evaluate(0) - 15.0 / 32) < 2e-10);
	options.degree = 0;
	options.physical_domain = {-1, 0};
	options.fitting_set = {{-1, -0.2}, {-0.1, -0.1}};
	request = app::FixedDegreeRequest<double>::create(options);
	REQUIRE(request);
	auto physical = app::approximate(
			executor, method, [](double x) { return x == -0.1 ? 1.0 : 0.0; },
			*request);
	REQUIRE(physical);
	CHECK(std::abs(physical->coefficients()[0] - 3.0 / 8) < 2e-10);
	CHECK(physical->domain_map().center() == -0.5);
	CHECK(physical->domain_map().scale() == 0.5);
	CHECK_FALSE(physical->error().uniform_upper_bound);
	CHECK_FALSE(physical->error().minimax_gap);
}
}  // namespace

TEST_CASE(
		"Constrained producer limits precede callbacks and worker rounding is "
		"restored",
		"[unit][constrained][constrained_boundaries]") {
	both_executors([](auto executor) {
		check_limits_and_rounding<app::ConstrainedMethod::simplex>(executor);
		check_limits_and_rounding<app::ConstrainedMethod::active_set>(executor);
	});
}

TEST_CASE(
		"Constrained near-saturation outputs still require the requested admission "
		"margin",
		"[unit][constrained][constrained_boundaries]") {
	both_executors([](auto executor) {
		check_margin<app::ConstrainedMethod::simplex>(executor);
		check_margin<app::ConstrainedMethod::active_set>(executor);
	});
}

TEST_CASE(
		"Constrained soft targets preserve physical fitting domains and "
		"coefficient parity",
		"[unit][constrained][constrained_boundaries]") {
	both_executors([](auto executor) {
		check_fitting_domains<app::ConstrainedMethod::simplex>(executor);
		check_fitting_domains<app::ConstrainedMethod::active_set>(executor);
	});
}
