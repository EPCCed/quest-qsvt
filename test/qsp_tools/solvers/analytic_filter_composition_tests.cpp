#include <catch2/catch_test_macros.hpp>

#if __has_include(<qsp_approximation_filters.hpp>)
#include <qsp_approximation_filters.hpp>
#include <qsp_approximation_synthesis.hpp>

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>

#include <array>
#include <tuple>

namespace app = qsp_tools::approximation;
namespace qsp_execution = qsp_tools::execution;
namespace solvers = qsp_tools::solvers;

namespace {
template <qsp_execution::QSPExecutor Executor>
auto exercise(Executor executor) -> std::array<std::size_t, 2> {
	auto target = app::SignTarget<double>{.transition_width = 0.5};
	auto options =
			app::FixedDegreeOptions<double>{.degree = 1,
			                                .fitting_set = {{-1, -0.25}, {0.25, 1}},
			                                .normalization = 4,
			                                .strict_slack = 0.0625,
			                                .required_contractivity_margin = 0.0625,
			                                .parity = app::ParityRequirement::odd};
	auto request = app::FixedDegreeRequest<double>::create(options);
	REQUIRE(request);
	auto strategy = app::GaussianSign<double>{.smoothing = 2};
	auto limited = app::GaussianSign<double>{.smoothing = 2};
	limited.limits.max_work = 1;
	auto preflight = app::approximate(executor, limited, target, *request);
	REQUIRE_FALSE(preflight);
	CHECK(preflight.error().code == app::FailureCode::resource_limit);
	REQUIRE(preflight.error().exhausted);
	CHECK(preflight.error().exhausted->resource == app::Resource::logical_work);
	// All five actual producers are exercised through the selected executor.
	auto erf = app::approximate(executor, app::ErfSign<double>{.smoothing = 2},
	                            target, *request);
	REQUIRE(erf);
	CHECK(erf->coefficients()[0] == 0);
	auto window_request = app::FixedDegreeRequest<double>::create(
			{.degree = 4,
			 .fitting_set = {{-1, -0.625}, {-0.375, 0.375}, {0.625, 1}},
			 .strict_slack = 0.0625,
			 .parity = app::ParityRequirement::even});
	REQUIRE(window_request);
	auto window =
			app::WindowTarget<double>{.half_width = 0.5, .transition_width = 0.25};
	auto erf_window =
			app::approximate(executor, app::ErfWindow<double>{.smoothing = 2}, window,
			                 *window_request);
	auto gaussian_window =
			app::approximate(executor, app::GaussianWindow<double>{.smoothing = 2},
			                 window, *window_request);
	REQUIRE(erf_window);
	REQUIRE(gaussian_window);
	CHECK(erf_window->coefficients()[1] == 0);
	CHECK(gaussian_window->coefficients()[1] == 0);
	auto isolated_request = app::FixedDegreeRequest<double>::create(
			{.degree = 2,
			 .fitting_set = {{-1, -0.125}, {0, 0}, {0.125, 1}},
			 .strict_slack = 0.0625,
			 .parity = app::ParityRequirement::even});
	REQUIRE(isolated_request);
	auto isolated = app::approximate(executor, app::LinTongIsolated<double>{},
	                                 app::IsolatedTarget<double>{.gap = 0.125},
	                                 *isolated_request);
	REQUIRE(isolated);
	CHECK(isolated->coefficients()[1] == 0);
	auto success =
			solvers::run_function_qsp(executor, strategy, target, *request);
	REQUIRE(success.synthesis);
	REQUIRE(success.synthesis->numerical);
	REQUIRE(success.approximation);
	CHECK_FALSE(success.approximation->error().uniform_upper_bound);
	CHECK(success.approximation->method() == "rule_gaussian_sign");

	// A finite source formula and explicit positive slack cannot replace actual
	// target admission: normalization below one makes this degree-one target
	// non-contractive even though it is a valid completed approximation.
	options.normalization = 0.5;
	request = app::FixedDegreeRequest<double>::create(options);
	REQUIRE(request);
	auto synthesis_options = solvers::ApproximationSynthesisOptions<double>{};
	synthesis_options.retain_approximation_on_failure = true;
	auto denied = solvers::run_function_qsp(executor, strategy, target, *request,
	                                        synthesis_options);
	REQUIRE_FALSE(denied.synthesis);
	REQUIRE(denied.approximation);
	auto const* failure =
			std::get_if<solvers::PipelineFailure<double>>(&denied.synthesis.error());
	REQUIRE(failure != nullptr);
	CHECK(failure->code() ==
	      solvers::PipelineFailureCode::non_contractive_target);
	CHECK(denied.approximation->coefficients()[1] > 2);
	synthesis_options.retain_approximation_on_failure = false;
	auto omitted = solvers::run_function_qsp(executor, strategy, target, *request,
	                                         synthesis_options);
	CHECK_FALSE(omitted.synthesis);
	CHECK_FALSE(omitted.approximation);

	options.normalization = 4;
	auto search_options = app::ToleranceOptions<double>{
			.construction = options,
			.criterion = {.tolerance = 0.18,
			              .evidence = app::AcceptanceEvidence::equispaced_samples,
			              .samples_per_interval = 17},
			.limits = {.max_degree = 1},
			.degree_step = 2,
			.retention = app::CandidateRetention::last_and_best,
			.retain_history = true};
	auto search = app::ToleranceRequest<double>::create(search_options);
	REQUIRE(search);
	auto retry =
			std::tuple{app::GaussianSign<double>{.smoothing = 0.125}, strategy};
	auto accepted = app::approximate_tolerance(executor, retry, target, *search);
	REQUIRE(accepted.result);
	CHECK_FALSE(accepted.failure);
	CHECK(accepted.stage_count == 2);
	CHECK(accepted.attempts == 2);
	REQUIRE(accepted.accepted_error);
	CHECK(std::holds_alternative<app::SampledMaximum<double>>(
			*accepted.accepted_error));
	REQUIRE(accepted.history.size() == 2);
	CHECK(std::get<app::AttemptRecord<double>>(accepted.history[0]).status ==
	      app::AttemptStatus::criterion_not_met);
	CHECK(std::get<app::AttemptRecord<double>>(accepted.history[1]).status ==
	      app::AttemptStatus::accepted);

	search_options.limits.max_work = accepted.charged_work - 1;
	search = app::ToleranceRequest<double>::create(search_options);
	REQUIRE(search);
	auto exhausted = app::approximate_tolerance(executor, retry, target, *search);
	CHECK_FALSE(exhausted.result);
	REQUIRE(exhausted.failure);
	CHECK(exhausted.failure->code == app::FailureCode::resource_limit);
	REQUIRE(exhausted.failure->exhausted);
	CHECK(exhausted.failure->exhausted->resource == app::Resource::logical_work);
	CHECK(exhausted.attempts == 1);
	REQUIRE(exhausted.last);
	REQUIRE(exhausted.best);
	CHECK(std::get<app::ChebyshevApproximation<double>>(*exhausted.last)
	          .coefficients()[1] < 1e-6);

	// Requiring a proof never silently accepts a sampled analytic candidate.
	search_options.limits.max_work = std::size_t{1} << 40U;
	search_options.criterion.evidence = app::AcceptanceEvidence::uniform_bound;
	search = app::ToleranceRequest<double>::create(search_options);
	REQUIRE(search);
	auto unproved = app::approximate_tolerance(executor, std::tuple{strategy},
	                                           target, *search);
	CHECK_FALSE(unproved.result);
	REQUIRE(unproved.last);
	CHECK_FALSE(std::get<app::ChebyshevApproximation<double>>(*unproved.last)
	                .error()
	                .uniform_upper_bound);
	return {accepted.charged_work, accepted.planned_peak_bytes};
}
}  // namespace

TEST_CASE(
		"Installed filters compose with synthesis and bounded retries on both "
		"executors",
		"[unit][qsp_solver][production_filters]") {
	auto const sequenced = exercise(qsp_execution::SequencedExecutor{});
	auto runtime = hpx::manage_runtime{};
	auto parameters = hpx::init_params{};
	parameters.mode = hpx::runtime_mode::local;
	parameters.cfg = {"hpx.os_threads=1", "hpx.scheduler=local-priority-fifo"};
#if !defined(__APPLE__)
	parameters.cfg.emplace_back("hpx.use_process_mask!=1");
#endif
	REQUIRE(runtime.start(0, nullptr, parameters));
	struct Stop final {
		hpx::manage_runtime& runtime;
		~Stop() { static_cast<void>(runtime.stop()); }
	} stop{runtime};
	auto executor = hpx::run_as_hpx_thread([] {
		return qsp_execution::make_scheduled_executor(
				hpx::resource::get_thread_pool("default"));
	});
	CHECK(exercise(executor) == sequenced);
}
#else
TEST_CASE("Installed filters enter public synthesis on both executors",
          "[unit][qsp_solver][production_filters]") {
	FAIL("Missing installed analytic filter synthesis strategies");
}
#endif
