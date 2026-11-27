#include <catch2/catch_test_macros.hpp>

#include <qsp_approximation_constrained.hpp>
#include <qsp_approximation_synthesis.hpp>
#include <qsp_executor.hpp>

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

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

template <typename Candidate>
void check_completion_failure(Candidate const& candidate) {
	if constexpr (requires { candidate.completion_failure(); }) {
		REQUIRE(candidate.completion_failure());
		CHECK(candidate.completion_failure()->code ==
		      app::FailureCode::nonconvergence);
	} else {
		FAIL("Complete unsuccessful numerical candidates have no failure metadata");
	}
	CHECK_FALSE(candidate.error().uniform_upper_bound);
	CHECK_FALSE(candidate.error().minimax_gap);
	CHECK_FALSE(candidate.minimax_proof_kind());
}

template <app::ConstrainedMethod Method, typename Executor>
void check_coarse_sign(Executor executor) {
	auto method = app::ConstrainedMinimax<Method>{};
	method.options.global_bound = 15.0 / 16;
	method.options.sampling_nodes = 2;
	method.options.separation_nodes = 129;
	method.options.max_separation_iterations = 1;
	auto options = app::ToleranceOptions<double>{};
	options.construction = {.degree = 3,
	                        .fitting_set = {{-1, -0.5}, {0.5, 1}},
	                        .strict_slack = 1.0 / 16,
	                        .parity = app::ParityRequirement::odd};
	// Even this permissive sampled criterion cannot erase a required failed
	// producer check. The criterion must not be evaluated after that failure.
	options.criterion = {.tolerance = 2,
	                     .evidence = app::AcceptanceEvidence::equispaced_samples,
	                     .samples_per_interval = 9};
	options.limits.max_degree = 3;
	options.retention = app::CandidateRetention::last_and_best;
	options.retain_history = true;
	auto request = app::ToleranceRequest<double>::create(options);
	REQUIRE(request);
	auto calls = std::size_t{};
	auto target = [&](double x) {
		++calls;
		return x < 0 ? -1.0 : 1.0;
	};
	auto fixed =
			app::approximate(executor, method, target, request->construction());
	REQUIRE_FALSE(fixed);
	CHECK(fixed.error().code == app::FailureCode::nonconvergence);
	auto const producer_calls = calls;
	calls = 0;
	auto failed = app::approximate_tolerance(executor, std::tuple{method}, target,
	                                         *request);
	REQUIRE(failed.failure);
	CHECK(failed.failure->code == app::FailureCode::nonconvergence);
	CHECK_FALSE(failed.result);
	CHECK_FALSE(failed.accepted_error);
	CHECK_FALSE(failed.best);
	CHECK_FALSE(failed.last_error);
	CHECK(failed.history.empty());
	CHECK(failed.attempts == 1);
	CHECK(calls == producer_calls);
	REQUIRE(failed.last);
	auto const& last =
			std::get<app::ChebyshevApproximation<double>>(*failed.last);
	check_completion_failure(last);
	REQUIRE(last.coefficients().size() == 4);
	CHECK(last.coefficients()[0] == 0);
	CHECK(last.coefficients()[2] == 0);
	// Independent exact endpoint fit; its between-node maximum exceeds one.
	CHECK(std::abs(last.coefficients()[1] - 1.25) < 2e-10);
	CHECK(std::abs(last.coefficients()[3] + 0.3125) < 2e-10);
	CHECK(last.evaluate(0.75) > 1);
	auto submitted = solvers::run_approximation_qsp(executor, last);
	REQUIRE_FALSE(submitted.synthesis);
	auto const* rejected = std::get_if<solvers::PipelineFailure<double>>(
			&submitted.synthesis.error());
	REQUIRE(rejected);
	CHECK(rejected->code() ==
	      solvers::PipelineFailureCode::non_contractive_target);

	auto synthesis_options = solvers::ApproximationSynthesisOptions<double>{};
	synthesis_options.retain_approximation_on_failure = true;
	auto pipeline = solvers::run_function_qsp(
			executor, method, target, request->construction(), synthesis_options);
	REQUIRE_FALSE(pipeline.synthesis);
	auto const* producer_failure =
			std::get_if<app::Failure>(&pipeline.synthesis.error());
	REQUIRE(producer_failure);
	CHECK(producer_failure->code == app::FailureCode::nonconvergence);
	REQUIRE(pipeline.approximation);
	check_completion_failure(*pipeline.approximation);
	CHECK(
			pipeline.approximation->coefficients().isApprox(last.coefficients(), 0));
	synthesis_options.max_retained_approximation_bytes =
			last.modeled_storage_bytes() - 1;
	calls = 0;
	auto denied = solvers::run_function_qsp(
			executor, method, target, request->construction(), synthesis_options);
	REQUIRE_FALSE(denied.synthesis);
	CHECK_FALSE(denied.approximation);
	REQUIRE(std::get_if<app::Failure>(&denied.synthesis.error()));
	CHECK(std::get<app::Failure>(denied.synthesis.error()).code ==
	      app::FailureCode::resource_limit);
	CHECK(calls == 0);

	options.limits.max_resident_bytes = failed.planned_peak_bytes - 1;
	auto capped = app::ToleranceRequest<double>::create(options);
	REQUIRE(capped);
	auto capped_outcome =
			app::approximate_tolerance(executor, std::tuple{method}, target, *capped);
	REQUIRE(capped_outcome.failure);
	CHECK(capped_outcome.failure->code == app::FailureCode::resource_limit);
	CHECK(capped_outcome.attempts == 0);
	CHECK_FALSE(capped_outcome.last);
	CHECK(calls == 0);
	options.limits.max_resident_bytes = std::size_t{1} << 30U;
	options.retention = app::CandidateRetention::none;
	auto omitted = app::ToleranceRequest<double>::create(options);
	REQUIRE(omitted);
	auto unretained = app::approximate_tolerance(executor, std::tuple{method},
	                                             target, *omitted);
	REQUIRE(unretained.failure);
	CHECK_FALSE(unretained.last);
}

template <app::ConstrainedMethod Method, typename Executor>
void check_explicit_reuse(Executor executor) {
	auto method = app::ConstrainedMinimax<Method>{};
	method.options.global_bound = 0.5;
	method.options.sampling_nodes = 2;
	method.options.separation_nodes = 129;
	method.options.max_separation_iterations = 1;
	auto options = app::ToleranceOptions<double>{};
	options.construction = {.degree = 3,
	                        .fitting_set = {{-1, -0.5}, {0.5, 1}},
	                        .strict_slack = 0.5,
	                        .parity = app::ParityRequirement::odd};
	options.criterion = {.tolerance = 1,
	                     .evidence = app::AcceptanceEvidence::equispaced_samples,
	                     .samples_per_interval = 3};
	options.limits.max_degree = 3;
	options.retention = app::CandidateRetention::last_complete;
	auto request = app::ToleranceRequest<double>::create(options);
	REQUIRE(request);
	auto target = [](double x) { return x < 0 ? -1.0 : 1.0; };
	auto failed = app::approximate_tolerance(executor, std::tuple{method}, target,
	                                         *request);
	REQUIRE(failed.failure);
	REQUIRE(failed.last);
	auto const& last =
			std::get<app::ChebyshevApproximation<double>>(*failed.last);
	check_completion_failure(last);
	CHECK(std::abs(last.coefficients()[1] - 2.0 / 3) < 2e-10);
	CHECK(std::abs(last.coefficients()[3] + 1.0 / 6) < 2e-10);
	// The required global bound is genuinely violated: p(3/4)=19/32>1/2.
	// Yet sum |c_k|=5/6<1 establishes room for ordinary phase admission.
	CHECK(std::abs(last.evaluate(0.75) - 19.0 / 32) < 2e-10);
	CHECK(last.evaluate(0.75) > method.options.global_bound);
	CHECK(last.coefficients().cwiseAbs().sum() < 1);
	// An unmet construction contract does not make the polynomial inherently
	// noncontractive. Explicit reuse remains subject to ordinary admission.
	auto submitted = solvers::run_approximation_qsp(executor, last);
	REQUIRE(submitted.synthesis);
	REQUIRE(submitted.synthesis->numerical);
	CHECK_FALSE(submitted.synthesis->numerical->phases.values().empty());
	auto retry = method;
	retry.options.sampling_nodes = retry.options.separation_nodes;
	auto accepted = app::approximate_tolerance(
			executor, std::tuple{method, retry}, target, *request);
	INFO("retry method: " << method.name);
	INFO("entered stages: " << accepted.stage_count
	                        << "; attempts: " << accepted.attempts);
	INFO("final failure code: "
	     << (accepted.failure ? static_cast<int>(accepted.failure->code) : -1));
	INFO("first stage failure code: "
	     << (accepted.outcomes[0].failure
							 ? static_cast<int>(accepted.outcomes[0].failure->code)
							 : -1));
	INFO("second stage failure code: "
	     << (accepted.outcomes[1].failure
							 ? static_cast<int>(accepted.outcomes[1].failure->code)
							 : -1));
	INFO("exhausted resource: "
	     << (accepted.failure && accepted.failure->exhausted
							 ? static_cast<int>(accepted.failure->exhausted->resource)
							 : -1));
	INFO(
			"requested resource: " << (accepted.failure && accepted.failure->exhausted
																		 ? accepted.failure->exhausted->requested
																		 : 0));
	INFO(
			"available resource: " << (accepted.failure && accepted.failure->exhausted
																		 ? accepted.failure->exhausted->available
																		 : 0));
	INFO("charged work: " << accepted.charged_work
	                      << "; planned bytes: " << accepted.planned_peak_bytes);
	auto const* diagnostic_last =
			accepted.last
	        ? &std::get<app::ChebyshevApproximation<double>>(*accepted.last)
	        : nullptr;
	INFO("retained c1: " << (diagnostic_last &&
	                                 diagnostic_last->coefficients().size() == 4
															 ? diagnostic_last->coefficients()[1]
															 : 0));
	INFO("retained c3: " << (diagnostic_last &&
	                                 diagnostic_last->coefficients().size() == 4
															 ? diagnostic_last->coefficients()[3]
															 : 0));
	INFO("retained sampled error: "
	     << (diagnostic_last && diagnostic_last->error().sampled_maximum
							 ? diagnostic_last->error().sampled_maximum->value
							 : -1));
	REQUIRE(accepted.result);
	CHECK_FALSE(accepted.failure);
	CHECK(accepted.stage_count == 2);
	CHECK(accepted.attempts == 2);
	REQUIRE(accepted.outcomes[0].failure);
	CHECK(accepted.outcomes[0].failure->code == app::FailureCode::nonconvergence);
	CHECK(accepted.outcomes[1].accepted);
	auto const& result =
			std::get<app::ChebyshevApproximation<double>>(*accepted.result);
	CHECK(result.coefficients().size() == 4);
	CHECK_FALSE(result.error().uniform_upper_bound);
}
}  // namespace

TEST_CASE(
		"Incomplete constrained candidates retain ownership before pipeline "
		"failure",
		"[unit][constrained][constrained_completion]") {
	both_executors([](auto executor) {
		check_coarse_sign<app::ConstrainedMethod::simplex>(executor);
		check_coarse_sign<app::ConstrainedMethod::active_set>(executor);
	});
}

TEST_CASE(
		"Retained incomplete candidates allow explicit admission and explicit "
		"retry",
		"[unit][constrained][constrained_completion]") {
	both_executors([](auto executor) {
		check_explicit_reuse<app::ConstrainedMethod::simplex>(executor);
		check_explicit_reuse<app::ConstrainedMethod::active_set>(executor);
	});
}

TEST_CASE(
		"Remez iteration stopping remains independent of numerical criterion "
		"acceptance",
		"[unit][constrained][constrained_completion]") {
	auto remez_options = qsp_tools::remez::RemezOptions<double>{};
	remez_options.max_iterations = 1;
	auto config = qsp_tools::remez::RemezConfig<double>::create(remez_options);
	REQUIRE(config);
	auto method = app::CertifiedRemez<double>{*config};
	auto options = app::ToleranceOptions<double>{};
	options.construction.degree = 0;
	options.criterion = {.tolerance = 1e-10,
	                     .evidence = app::AcceptanceEvidence::equispaced_samples,
	                     .samples_per_interval = 2};
	options.limits.max_degree = 0;
	auto request = app::ToleranceRequest<double>::create(options);
	REQUIRE(request);
	auto target = []<typename Scalar>(Scalar const& x) -> Scalar {
		return x * x / Scalar{4};
	};
	auto result = app::approximate_tolerance(execution::SequencedExecutor{},
	                                         method, target, *request);
	REQUIRE(result.result);
	CHECK_FALSE(result.failure);
	CHECK(result.result->optimizer_termination() ==
	      qsp_tools::remez::RemezTermination::IterationLimit);
	REQUIRE(result.result->error().uniform_upper_bound);
	CHECK(result.result->error().uniform_upper_bound->value > 0.2);
	CHECK_FALSE(result.result->minimax_proof_kind());
}
