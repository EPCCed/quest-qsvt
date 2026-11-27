#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <qsp_approximation_reciprocal.hpp>
#include <qsp_approximation_synthesis.hpp>

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>

#include <array>
#include <cmath>
#include <tuple>

namespace app = qsp_tools::approximation;
namespace execution = qsp_tools::execution;
namespace solvers = qsp_tools::solvers;

namespace {
auto inverse_options(int degree, double normalization = 8)
		-> app::FixedDegreeOptions<double> {
	return {.degree = degree,
	        .fitting_set = {{-1, -0.5}, {0.5, 1}},
	        .normalization = normalization,
	        .strict_slack = 0.0625,
	        .required_contractivity_margin = 0.03125,
	        .parity = app::ParityRequirement::odd};
}

template <execution::QSPExecutor Executor, typename Strategy>
void check_synthesis(Executor executor, Strategy strategy, int degree) {
	auto request =
			app::FixedDegreeRequest<double>::create(inverse_options(degree));
	REQUIRE(request);
	auto limited = strategy;
	limited.limits.max_work = 1;
	auto preflight = app::approximate(
			executor, limited, app::ReciprocalTarget<double>{.gap = 0.5}, *request);
	REQUIRE_FALSE(preflight);
	CHECK(preflight.error().code == app::FailureCode::resource_limit);
	REQUIRE(preflight.error().exhausted);
	CHECK(preflight.error().exhausted->resource == app::Resource::logical_work);
	auto source = app::approximate(
			executor, strategy, app::ReciprocalTarget<double>{.gap = 0.5}, *request);
	REQUIRE(source);
	auto phase_request = solvers::make_approximation_phase_request(*source);
	REQUIRE(phase_request);
	CHECK(&phase_request->polynomial() == &source->polynomial());
	auto admitted = solvers::admit_qsp(executor, std::move(*phase_request));
	REQUIRE(admitted);
	CHECK(admitted->covers_margin(0.03125));
	auto options = solvers::PipelineOptions<double>{};
	options.required_contractivity_margin = 0.015625;
	options.retention.admitted_target = true;
	auto reuse = solvers::make_admitted_phase_request(*admitted, options);
	REQUIRE(reuse);
	auto result = solvers::run_qsp(executor, std::move(*reuse));
	REQUIRE(result);
	REQUIRE(result->numerical);
	CHECK_FALSE(result->numerical->phases.values().empty());
	REQUIRE(result->retained);
	REQUIRE(result->retained->admitted_target);
	CHECK(&result->retained->admitted_target->polynomial() ==
	      &admitted->polynomial());
	CHECK_FALSE(result->analysis.phase_certificate);
	CHECK_FALSE(source->error().uniform_upper_bound);

	auto failure_options = solvers::ApproximationSynthesisOptions<double>{};
	failure_options.pipeline.nlft.max_resident_bytes = 1;
	failure_options.retain_approximation_on_failure = true;
	auto failed =
			solvers::run_approximation_qsp(executor, *source, failure_options);
	REQUIRE_FALSE(failed.synthesis);
	REQUIRE(failed.approximation);
	CHECK(&failed.approximation->polynomial() == &source->polynomial());
	auto const* failure =
			std::get_if<solvers::PipelineFailure<double>>(&failed.synthesis.error());
	REQUIRE(failure);
	CHECK(failure->location().stage == solvers::PipelineStage::inverse_nlft);
	failure_options.retain_approximation_on_failure = false;
	auto omitted =
			solvers::run_approximation_qsp(executor, *source, failure_options);
	CHECK_FALSE(omitted.synthesis);
	CHECK_FALSE(omitted.approximation);
	failure_options.retain_approximation_on_failure = true;
	failure_options.max_retained_approximation_bytes = 1;
	auto denied = solvers::run_function_qsp(
			executor, strategy, app::ReciprocalTarget<double>{.gap = 0.5}, *request,
			failure_options);
	REQUIRE_FALSE(denied.synthesis);
	CHECK_FALSE(denied.approximation);
	auto const* retention = std::get_if<app::Failure>(&denied.synthesis.error());
	REQUIRE(retention);
	CHECK(retention->code == app::FailureCode::resource_limit);
	CHECK(retention->available_bytes == 1);
}

template <execution::QSPExecutor Executor>
auto exercise(Executor executor) -> std::array<std::size_t, 2> {
	check_synthesis(executor, app::SunderhaufReciprocal<double>{}, 3);
	check_synthesis(
			executor,
			app::WindowedInverse<double>{.window_degree = 4, .smoothing = 2}, 7);

	// A highly accurate physical inverse still has central-gap growth. Admission
	// checks the actual stored target independently of the fitting observations.
	for (auto normalization : {2.0, 8.0}) {
		auto request = app::FixedDegreeRequest<double>::create(
				inverse_options(31, normalization));
		REQUIRE(request);
		auto source =
				app::approximate(executor, app::SunderhaufReciprocal<double>{},
				                 app::ReciprocalTarget<double>{.gap = 0.5}, *request);
		REQUIRE(source);
		for (auto x : {-1.0, -0.75, -0.5, 0.5, 0.75, 1.0})
			CHECK(std::abs(source->evaluate(x) / source->output_scale() - 1 / x) <
			      1e-6);
		CHECK(std::abs(source->evaluate(0.25) / source->output_scale()) > 3);
		auto options = solvers::PipelineOptions<double>{};
		options.retention.source = true;
		options.retention.norm_bound = true;
		auto phase_request =
				solvers::make_approximation_phase_request(*source, options);
		REQUIRE(phase_request);
		auto admitted = solvers::admit_qsp(executor, std::move(*phase_request));
		if (normalization == 2) {
			REQUIRE_FALSE(admitted);
			CHECK(admitted.error().code() ==
			      solvers::PipelineFailureCode::non_contractive_target);
			CHECK(admitted.error().location().stage == solvers::PipelineStage::norm);
			REQUIRE(admitted.error().available_evidence());
			CHECK(admitted.error().available_evidence()->source);
			CHECK(admitted.error().available_evidence()->norm_bound);
			CHECK_FALSE(
					admitted.error().available_evidence()->admitted_gap_lower_bound);
			CHECK_FALSE(admitted.error().available_evidence()->completion);
		} else {
			REQUIRE(admitted);
			CHECK(admitted->covers_margin(0.03125));
		}
	}

	auto search_options = app::ToleranceOptions<double>{
			.construction = inverse_options(7),
			.criterion = {.tolerance = 0.005,
			              .evidence = app::AcceptanceEvidence::equispaced_samples,
			              .samples_per_interval = 17},
			.limits = {.max_degree = 7},
			.degree_step = 2,
			.retention = app::CandidateRetention::last_and_best,
			.retain_history = true};
	auto search = app::ToleranceRequest<double>::create(search_options);
	REQUIRE(search);
	auto retry = std::tuple{
			app::WindowedInverse<double>{.window_degree = 4, .smoothing = 2},
			app::SunderhaufReciprocal<double>{}};
	auto accepted = app::approximate_tolerance(
			executor, retry, app::ReciprocalTarget<double>{.gap = 0.5}, *search);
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
	auto const& selected =
			std::get<app::ChebyshevApproximation<double>>(*accepted.result);
	CHECK(selected.method() == "sunderhauf_reciprocal");
	CHECK(selected.output_scale() == 0.1171875);

	search_options.limits.max_work = accepted.charged_work - 1;
	search = app::ToleranceRequest<double>::create(search_options);
	REQUIRE(search);
	auto exhausted = app::approximate_tolerance(
			executor, retry, app::ReciprocalTarget<double>{.gap = 0.5}, *search);
	CHECK_FALSE(exhausted.result);
	REQUIRE(exhausted.failure);
	CHECK(exhausted.failure->code == app::FailureCode::resource_limit);
	REQUIRE(exhausted.failure->exhausted);
	CHECK(exhausted.failure->exhausted->resource == app::Resource::logical_work);
	CHECK(exhausted.attempts == 1);
	REQUIRE(exhausted.last);
	REQUIRE(exhausted.best);
	CHECK(
			std::get<app::ChebyshevApproximation<double>>(*exhausted.last).method() ==
			"windowed_inverse");

	search_options.limits.max_work = std::size_t{1} << 30U;
	search_options.criterion.evidence = app::AcceptanceEvidence::uniform_bound;
	search = app::ToleranceRequest<double>::create(search_options);
	REQUIRE(search);
	auto unproved = app::approximate_tolerance(
			executor, std::tuple{app::SunderhaufReciprocal<double>{}},
			app::ReciprocalTarget<double>{.gap = 0.5}, *search);
	CHECK_FALSE(unproved.result);
	REQUIRE(unproved.failure);
	REQUIRE(unproved.last);
	CHECK_FALSE(std::get<app::ChebyshevApproximation<double>>(*unproved.last)
	                .error()
	                .uniform_upper_bound);
	return {accepted.charged_work, accepted.planned_peak_bytes};
}
}  // namespace

TEST_CASE(
		"Installed reciprocals preserve synthesis admission and bounded retries",
		"[unit][reciprocal][reciprocal_composition]") {
	auto const sequenced = exercise(execution::SequencedExecutor{});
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
		return execution::make_scheduled_executor(
				hpx::resource::get_thread_pool("default"));
	});
	CHECK(exercise(executor) == sequenced);
}

TEST_CASE("Reciprocal physical scaling preserves finite stored coefficients",
          "[unit][reciprocal][reciprocal_scaling]") {
	auto check = [](auto executor) {
		auto construct = [&](auto strategy, int degree, double radius, double gap,
		                     double normalization, auto const& expected) {
			auto request = app::FixedDegreeRequest<double>::create(
					{.degree = degree,
					 .physical_domain = {-radius, radius},
					 .fitting_set = {{-radius, -gap}, {gap, radius}},
					 .normalization = normalization,
					 .strict_slack = 0.5,
					 .parity = app::ParityRequirement::odd});
			REQUIRE(request);
			auto target = app::ReciprocalTarget<double>{.gap = gap};
			// The unscaled physical inverse is finite on both fitting intervals.
			CHECK(std::isfinite(target(gap)));
			CHECK(std::isfinite(target(radius)));
			auto source = app::approximate(executor, strategy, target, *request);
			CHECK(source.has_value());
			if (!source)
				return;
			CHECK(source->coefficients().allFinite());
			REQUIRE(source->coefficients().size() ==
			        static_cast<Eigen::Index>(expected.size()));
			for (std::size_t j = 0; j < expected.size(); ++j)
				CHECK_THAT(source->coefficients()[static_cast<Eigen::Index>(j)],
				           Catch::Matchers::WithinAbs(expected[j], 4e-15));
			CHECK(std::isfinite(source->evaluate(gap)));
			CHECK(std::isfinite(source->evaluate(radius)));
			CHECK(source->output_scale() == request->output_scale());
			CHECK_FALSE(source->error().sampled_maximum);
			CHECK_FALSE(source->error().uniform_upper_bound);
			CHECK_FALSE(source->error().minimax_gap);
		};
		// P_1(y)=y/a: scale/(radius*a)=1 at physical gap 1/2.
		construct(app::SunderhaufReciprocal<double>{}, 1, 0x1p1023, 0.5, 1,
		          std::array{0.0, 1.0});
		// At a=7/8, P_3 has exact T_1 and T_3 coefficients 2072/1575
		// and -512/1575; the requested physical amplitude is scale/radius=4/5.
		construct(app::SunderhaufReciprocal<double>{}, 3, 0x1.4p-1024,
		          7 * 0x1.4p-1024 / 8, 0x1p1023,
		          std::array{0.0, 8288.0 / 7875, 0.0, -2048.0 / 7875});
		// Independent high-precision window formula already used by the public
		// constructor test, now at extreme finite physical radii and amplitudes.
		constexpr auto window = std::array{
				0.0, 1.055004725095737714492850162102875868, 0.0,
				-0.027937474128998320620175789540753309, 0.0,
				-0.071915755935477545606444136833175308, 0.0,
				0.006924494483302382906478750022266122};
		for (auto radius : {0x1p1023, 0x1p-1022}) {
			auto expected = window;
			auto const amplitude = radius > 1 ? 0.5 : 0.25;
			for (auto& coefficient : expected)
				coefficient *= amplitude;
			construct(app::WindowedInverse<double>{.window_degree = 4, .smoothing = 2},
			          7, radius, radius / 2,
			          radius > 1 ? 0x1p-1023 : 0x1p1023, expected);
		}
	};
	SECTION("sequenced executor") {
		check(execution::SequencedExecutor{});
	}
	SECTION("HPX executor") {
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
			return execution::make_scheduled_executor(
					hpx::resource::get_thread_pool("default"));
		});
		check(executor);
	}
}
