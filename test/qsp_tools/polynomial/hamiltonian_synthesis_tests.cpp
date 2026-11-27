#include <qsp_approximation_hamiltonian.hpp>
#include <qsp_approximation_synthesis.hpp>

#include <catch2/catch_test_macros.hpp>
#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

namespace app = qsp_tools::approximation;
namespace execution = qsp_tools::execution;
namespace solvers = qsp_tools::solvers;

namespace {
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
