#include <qsp_approximation_hamiltonian.hpp>
#include <qsp_approximation_synthesis.hpp>

#include <catch2/catch_test_macros.hpp>
#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <cfenv>

namespace app = qsp_tools::approximation;
namespace execution = qsp_tools::execution;
namespace solvers = qsp_tools::solvers;

namespace {
template <typename Executor>
void check_producer_boundaries(Executor executor) {
	auto fixed = app::FixedDegreeRequest<double>::create({.degree = 12});
	REQUIRE(fixed);
	auto target = app::HamiltonianSine<double>{-1};
	auto method = app::JacobiAnger<double>{};
	auto plan = method.resource_plan(*fixed, fixed->degree());
	REQUIRE(plan);
	method.options = {.max_work = plan->work_units,
	                  .max_workspace_bytes = plan->peak_bytes};
	auto baseline = app::approximate(executor, method, target, *fixed);
	REQUIRE(baseline);
	for (auto resource : {app::Resource::logical_work,
	                      app::Resource::modeled_bytes}) {
		auto capped = method;
		if (resource == app::Resource::logical_work)
			--capped.options.max_work;
		else
			--capped.options.max_workspace_bytes;
		auto failed = app::approximate(executor, capped, target, *fixed);
		REQUIRE_FALSE(failed);
		CHECK(failed.error().code == app::FailureCode::resource_limit);
		REQUIRE(failed.error().exhausted);
		CHECK(failed.error().exhausted->resource == resource);
	}
	auto options = fixed->options();
	options.max_result_bytes = 1;
	auto limited = app::FixedDegreeRequest<double>::create(options);
	REQUIRE(limited);
	auto failed = app::approximate(executor, method, target, *limited);
	REQUIRE_FALSE(failed);
	CHECK(failed.error().code == app::FailureCode::resource_limit);
	CHECK(failed.error().available_bytes == 1);
	// Resource retry remains an explicit call on the original request.
	REQUIRE(app::approximate(executor, method, target, *fixed));

	// Capture after HPX runtime startup and restore the executing thread's mode,
	// including when a REQUIRE unwinds the test. The pool has one worker.
	struct RestoreRounding final {
		Executor executor;
		int original;
		~RestoreRounding() {
			hpx::dataflow(executor,
			              [mode = original] {
				              static_cast<void>(std::fesetround(mode));
			              })
			    .get();
		}
	} restore{
			executor,
			hpx::dataflow(executor, [] { return std::fegetround(); }).get()};
	for (auto mode : {FE_UPWARD, FE_DOWNWARD}) {
		REQUIRE(hpx::dataflow(executor, [mode] { return std::fesetround(mode); })
		            .get() == 0);
		auto actual = app::approximate(executor, method, target, *fixed);
		REQUIRE(actual);
		CHECK(actual->coefficients() == baseline->coefficients());
		CHECK(hpx::dataflow(executor, [] { return std::fegetround(); }).get() == mode);
		auto unresolved = app::approximate(
				executor, method, app::HamiltonianSine<double>{1048577}, *fixed);
		REQUIRE_FALSE(unresolved);
		CHECK(unresolved.error().code == app::FailureCode::nonconvergence);
		CHECK(hpx::dataflow(executor, [] { return std::fegetround(); }).get() == mode);
	}
}

template <typename Executor, typename Target>
void check_component(Executor executor,
                     Target target,
                     app::ParityRequirement parity) {
	auto fixed = app::FixedDegreeRequest<double>::create(
			{.degree = 9,
			 .physical_domain = {-2, 2},
			 .normalization = 2,
			 .strict_slack = 0.125,
			 .required_contractivity_margin = 0.0625,
			 .parity = parity});
	REQUIRE(fixed);
	auto source =
			app::approximate(executor, app::JacobiAnger<double>{}, target, *fixed);
	REQUIRE(source);
	auto request = solvers::make_approximation_phase_request(*source);
	REQUIRE(request);
	CHECK(&request->polynomial() == &source->polynomial());
	auto admitted = solvers::admit_qsp(executor, std::move(*request));
	REQUIRE(admitted);
	auto reuse = solvers::make_admitted_phase_request(*admitted);
	REQUIRE(reuse);
	auto synthesized = solvers::run_qsp(executor, std::move(*reuse));
	REQUIRE(synthesized);
	REQUIRE(synthesized->numerical);
	CHECK_FALSE(synthesized->numerical->phases.values().empty());
	CHECK_FALSE(source->error().uniform_upper_bound);

	auto options = solvers::ApproximationSynthesisOptions<double>{};
	options.retain_approximation_on_failure = true;
	options.pipeline.nlft.max_resident_bytes = 1;
	auto failed = solvers::run_approximation_qsp(executor, *source, options);
	REQUIRE_FALSE(failed.synthesis);
	REQUIRE(failed.approximation);
	CHECK(&failed.approximation->polynomial() == &source->polynomial());
	auto const* failure =
			std::get_if<solvers::PipelineFailure<double>>(&failed.synthesis.error());
	REQUIRE(failure);
	CHECK(failure->location().stage == solvers::PipelineStage::inverse_nlft);

	// Retry is an explicit new call with a caller-selected resource budget.
	auto retried =
			solvers::run_approximation_qsp(executor, *failed.approximation);
	REQUIRE(retried.synthesis);
	REQUIRE(retried.synthesis->numerical);
}

template <typename Executor>
void check_executor(Executor executor) {
	check_producer_boundaries(executor);
	check_component(executor, app::HamiltonianCosine<double>{-0.5},
	                app::ParityRequirement::even);
	check_component(executor, app::HamiltonianSine<double>{-0.5},
	                app::ParityRequirement::odd);
	// A numerical constructor does not replace actual polynomial admission.
	auto request = app::FixedDegreeRequest<double>::create(
			{.degree = 0, .normalization = 0.5});
	REQUIRE(request);
	auto options = solvers::ApproximationSynthesisOptions<double>{};
	options.retain_approximation_on_failure = true;
	auto rejected = solvers::run_function_qsp(
			executor, app::JacobiAnger<double>{}, app::HamiltonianCosine<double>{0},
			*request, options);
	REQUIRE_FALSE(rejected.synthesis);
	REQUIRE(rejected.approximation);
	auto const* failure = std::get_if<solvers::PipelineFailure<double>>(
			&rejected.synthesis.error());
	REQUIRE(failure);
	CHECK(failure->code() ==
	      solvers::PipelineFailureCode::non_contractive_target);
}
}  // namespace

TEST_CASE(
		"Jacobi-Anger uses actual admission and explicit retained retries on both "
		"executors",
		"[unit][approximation][jacobi_anger][jacobi_anger_synthesis]") {
	check_executor(execution::SequencedExecutor{});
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
	check_executor(executor);
}
