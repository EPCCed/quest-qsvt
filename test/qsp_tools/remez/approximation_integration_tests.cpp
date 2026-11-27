#include <qsp_approximation_barycentric.hpp>
#include <qsp_approximation_interpolation.hpp>
#include <qsp_approximation_synthesis.hpp>

#include <catch2/catch_test_macros.hpp>
#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <cmath>
#include <tuple>
#include <variant>

namespace app = qsp_tools::approximation;
namespace execution = qsp_tools::execution;
namespace solvers = qsp_tools::solvers;

namespace {
template <execution::QSPExecutor Executor>
void check_explicit_handoff(Executor const& executor) {
	auto barycentric = app::BarycentricRemez<double>{};
	barycentric.options.initial_references = {-1, 0, 1};
	barycentric.options.max_iterations = 1;
	auto options = app::ToleranceOptions<double>{};
	options.construction = {.degree = 1,
	                       .normalization = 2,
	                       .strict_slack = 0.0625,
	                       .required_contractivity_margin = 0.0625};
	options.criterion = {.tolerance = 0.1,
	                     .evidence = app::AcceptanceEvidence::equispaced_samples,
	                     .samples_per_interval = 17};
	options.limits.max_degree = 1;
	options.retention = app::CandidateRetention::last_and_best;
	options.retain_history = true;
	auto request = app::ToleranceRequest<double>::create(options);
	REQUIRE(request);
	auto target = [](double x) { return std::sin(x); };

	// The first producer keeps its complete polynomial without relaxing its
	// optimizer stopping condition or implicitly selecting another method.
	auto single = app::approximate_tolerance(
			executor, std::tuple{barycentric}, target, *request);
	REQUIRE(single.failure);
	CHECK(single.failure->code == app::FailureCode::nonconvergence);
	CHECK(single.stage_count == 1);
	CHECK(single.attempts == 1);
	CHECK_FALSE(single.result);
	CHECK_FALSE(single.best);
	CHECK(single.history.empty());
	REQUIRE(single.last);
	auto const& first = std::get<app::ChebyshevApproximation<double>>(*single.last);
	CHECK(first.method() == "barycentric_remez");
	REQUIRE(first.completion_failure());
	CHECK(first.completion_failure()->code == app::FailureCode::nonconvergence);

	auto strategy = std::tuple{
			barycentric,
			app::FftChebyshev<app::InterpolationGrid::extrema, double>{}};
	auto outcome = app::approximate_tolerance(executor, strategy, target, *request);
	static_assert(std::variant_size_v<typename decltype(outcome)::candidate_type> == 1);
	REQUIRE_FALSE(outcome.failure);
	REQUIRE(outcome.result);
	CHECK(outcome.stage_count == 2);
	CHECK(outcome.attempts == 2);
	REQUIRE(outcome.outcomes[0].failure);
	CHECK(outcome.outcomes[0].failure->code == app::FailureCode::nonconvergence);
	CHECK_FALSE(outcome.outcomes[0].accepted);
	CHECK(outcome.outcomes[1].accepted);
	auto const& selected = std::get<app::ChebyshevApproximation<double>>(*outcome.result);
	CHECK(selected.method() == "interpolation_extrema_fft");
	CHECK(selected.stored_precision() == app::ScalarPrecision::of<double>());
	CHECK(selected.producing_precision() == app::ScalarPrecision::of<double>());
	CHECK(selected.domain_map().center() == 0);
	CHECK(selected.domain_map().scale() == 1);
	CHECK(selected.request().options().normalization == 2);
	CHECK(selected.request().options().strict_slack == 0.0625);
	CHECK(selected.output_scale() == 0.46875);
	REQUIRE(selected.fitting_set().size() == 1);
	CHECK(selected.fitting_set().front().lower_unchecked() == -1);
	CHECK(selected.fitting_set().front().upper_unchecked() == 1);
	CHECK_FALSE(selected.error().uniform_upper_bound);
	REQUIRE(outcome.accepted_error);
	auto const* sampled = std::get_if<app::SampledMaximum<double>>(&*outcome.accepted_error);
	REQUIRE(sampled);
	CHECK(sampled->value <= 0.1);
	REQUIRE(outcome.history.size() == 1);
	auto const& record = std::get<app::AttemptRecord<double>>(outcome.history.front());
	CHECK(record.method == selected.method());
	CHECK(record.status == app::AttemptStatus::accepted);
	REQUIRE(outcome.last);
	REQUIRE(outcome.best);
	CHECK(&std::get<app::ChebyshevApproximation<double>>(*outcome.last).polynomial() ==
	      &selected.polynomial());
	CHECK(&std::get<app::ChebyshevApproximation<double>>(*outcome.best).polynomial() ==
	      &selected.polynomial());

	// One fewer admitted work unit stops before the second producer and keeps
	// the first complete owner, without manufacturing a criterion observation.
	REQUIRE(outcome.charged_work > 0);
	options.limits.max_work = outcome.charged_work - 1;
	auto limited_request = app::ToleranceRequest<double>::create(options);
	REQUIRE(limited_request);
	auto limited = app::approximate_tolerance(executor, strategy, target, *limited_request);
	REQUIRE(limited.failure);
	CHECK(limited.failure->code == app::FailureCode::resource_limit);
	REQUIRE(limited.failure->exhausted);
	CHECK(limited.failure->exhausted->resource == app::Resource::logical_work);
	CHECK(limited.failure->exhausted->requested == outcome.charged_work);
	CHECK(limited.failure->exhausted->available == options.limits.max_work);
	CHECK(limited.stage_count == 2);
	CHECK(limited.attempts == 1);
	CHECK_FALSE(limited.result);
	CHECK_FALSE(limited.best);
	CHECK_FALSE(limited.last_error);
	CHECK(limited.history.empty());
	REQUIRE(limited.last);
	auto const& retained = std::get<app::ChebyshevApproximation<double>>(*limited.last);
	CHECK(retained.method() == "barycentric_remez");
	REQUIRE(retained.completion_failure());
	CHECK(retained.completion_failure()->code == app::FailureCode::nonconvergence);
	CHECK(retained.coefficients().isApprox(first.coefficients(), 0));

	// The selected owner still enters actual-target admission. Its sampled
	// fitting observation does not authorize synthesis or a stronger margin.
	auto phase_request = solvers::make_approximation_phase_request(selected);
	REQUIRE(phase_request);
	CHECK(&phase_request->polynomial() == &selected.polynomial());
	auto admitted = solvers::admit_qsp(executor, std::move(*phase_request));
	REQUIRE(admitted);
	auto reuse_options = solvers::PipelineOptions<double>{};
	reuse_options.required_contractivity_margin = 0.0625;
	reuse_options.norm.max_workspace_bytes = 1;
	reuse_options.norm.max_work = 1;
	auto reuse = solvers::make_admitted_phase_request(*admitted, reuse_options);
	REQUIRE(reuse);
	auto synthesized = solvers::run_qsp(executor, std::move(*reuse));
	REQUIRE(synthesized);
	REQUIRE(synthesized->numerical);
	CHECK_FALSE(synthesized->numerical->phases.values().empty());
	CHECK_FALSE(synthesized->analysis.phase_certificate);
	reuse_options.required_contractivity_margin =
			std::nextafter(admitted->gap_lower_bound(), 1.0);
	auto uncovered = solvers::make_admitted_phase_request(*admitted, reuse_options);
	REQUIRE_FALSE(uncovered);
	CHECK(uncovered.error().location().stage == solvers::PipelineStage::norm);
}
}  // namespace

TEST_CASE("Explicit Barycentric to FFT retry preserves one budget and synthesis admission",
          "[unit][approximation_integration][explicit_retry]") {
	check_explicit_handoff(execution::SequencedExecutor{});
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
		return execution::make_scheduled_executor(hpx::resource::get_thread_pool("default"));
	});
	check_explicit_handoff(executor);
}
