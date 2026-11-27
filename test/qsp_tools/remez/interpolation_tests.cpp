#include <catch2/catch_test_macros.hpp>

#include <qsp_approximation_interpolation.hpp>
#include <qsp_executor.hpp>

#include <hpx/manage_runtime.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>
#include <hpx/runtime_local/runtime_local_fwd.hpp>

#include <array>
#include <cfenv>
#include <stdexcept>

namespace app = qsp_tools::approximation;
namespace execution = qsp_tools::execution;

namespace {
struct RestoreRounding final {
	int mode{std::fegetround()};
	~RestoreRounding() { static_cast<void>(std::fesetround(mode)); }
};

template <app::InterpolationGrid Grid, typename Executor>
auto check_interpolation(Executor executor) -> std::array<double, 5> {
	auto const method = app::FftChebyshev<Grid, double>{};
	auto fixed = app::FixedDegreeRequest<double>::create(
			{.degree = 4,
			 .physical_domain = {2, 6},
			 .normalization = 2,
			 .strict_slack = 0.25,
			 .parity = app::ParityRequirement::even});
	REQUIRE(fixed);
	auto calls = std::size_t{};
	auto polynomial = [&](double x) {
		++calls;
		auto const y = (x - 4) / 2;
		return 2 * y * y - 1;
	};
	auto result = app::approximate(executor, method, polynomial, *fixed);
	REQUIRE(result);
	CHECK(calls == 5);
	CHECK(result->coefficients().size() == 5);
	CHECK(std::abs(result->coefficients()[2] - 0.375) < 1e-14);
	CHECK(result->coefficients()[1] == 0);
	CHECK(result->coefficients()[3] == 0);
	CHECK(std::abs(result->evaluate(2) - 0.375) < 1e-14);
	CHECK(std::abs(result->evaluate(4) + 0.375) < 1e-14);
	CHECK(std::abs(result->evaluate(6) - 0.375) < 1e-14);
	CHECK(result->method() == method.name);
	CHECK(result->producing_precision() == app::ScalarPrecision::of<double>());
	CHECK_FALSE(result->error().uniform_upper_bound);
	CHECK_FALSE(result->error().minimax_gap);
	CHECK_FALSE(result->error().sampled_maximum);

	// Reusing a value strategy for a new target must create a new sample owner.
	auto changed =
			app::approximate(executor, method, [](double) { return 0.5; }, *fixed);
	REQUIRE(changed);
	CHECK(std::abs(changed->coefficients()[0] - 0.1875) < 1e-14);
	CHECK(changed->coefficients().tail(4).cwiseAbs().maxCoeff() < 1e-14);

	auto options = app::ToleranceOptions<double>{};
	options.construction.degree = 4;
	options.construction.normalization = 4;
	options.criterion = {.tolerance = 0,
	                     .evidence = app::AcceptanceEvidence::equispaced_samples,
	                     .samples_per_interval = 17};
	options.limits.max_degree = 16;
	options.degree_schedule = app::DegreeSchedule::doubling;
	options.retention = app::CandidateRetention::last_and_best;
	options.retain_history = true;
	auto search = app::ToleranceRequest<double>::create(options);
	REQUIRE(search);
	calls = 0;
	auto exp_target = [&](double x) {
		++calls;
		return std::exp(x);
	};
	auto outcome = app::approximate_tolerance(executor, std::tuple{method},
	                                          exp_target, *search);
	REQUIRE(outcome.failure);
	REQUIRE(outcome.failure->exhausted);
	CHECK(outcome.failure->exhausted->resource == app::Resource::degree);
	CHECK(outcome.failure->exhausted->requested == 32);
	CHECK(outcome.attempts == 3);
	CHECK(calls == (Grid == app::InterpolationGrid::extrema ? 17U : 29U) + 51U);
	REQUIRE(outcome.history.size() == 3);
	CHECK(std::get<app::AttemptRecord<double>>(outcome.history[0]).degree == 4);
	CHECK(std::get<app::AttemptRecord<double>>(outcome.history[1]).degree == 8);
	CHECK(std::get<app::AttemptRecord<double>>(outcome.history[2]).degree == 16);
	REQUIRE(outcome.last);
	REQUIRE(outcome.best);
	CHECK(std::get<app::ChebyshevApproximation<double>>(*outcome.last)
	          .requested_degree() == 16);
	CHECK(outcome.planned_peak_bytes > 26U * sizeof(double));
	auto const first_calls = calls;
	options.limits.max_resident_bytes = outcome.planned_peak_bytes - 1;
	auto capped_search = app::ToleranceRequest<double>::create(options);
	REQUIRE(capped_search);
	calls = 0;
	auto overlap_rejected = app::approximate_tolerance(
			executor, std::tuple{method}, exp_target, *capped_search);
	REQUIRE(overlap_rejected.failure);
	CHECK(overlap_rejected.failure->code == app::FailureCode::resource_limit);
	CHECK(overlap_rejected.attempts == 2);
	REQUIRE(overlap_rejected.last);
	CHECK(std::get<app::ChebyshevApproximation<double>>(*overlap_rejected.last)
	          .requested_degree() == 8);
	options.limits.max_resident_bytes = std::size_t{1} << 30U;
	calls = 0;
	auto repeated = app::approximate_tolerance(executor, std::tuple{method},
	                                           exp_target, *search);
	CHECK(calls == first_calls);
	CHECK(repeated.charged_work == outcome.charged_work);
	CHECK(repeated.planned_peak_bytes == outcome.planned_peak_bytes);

	options.criterion.tolerance = 1;
	options.limits.max_work = 1;
	search = app::ToleranceRequest<double>::create(options);
	REQUIRE(search);
	calls = 0;
	auto rejected = app::approximate_tolerance(executor, std::tuple{method},
	                                           exp_target, *search);
	REQUIRE(rejected.failure);
	CHECK(rejected.failure->code == app::FailureCode::resource_limit);
	CHECK(rejected.attempts == 0);
	CHECK(calls == 0);
	options.limits.max_work = std::numeric_limits<std::size_t>::max();
	options.limits.max_resident_bytes = 1;
	search = app::ToleranceRequest<double>::create(options);
	REQUIRE(search);
	rejected = app::approximate_tolerance(executor, std::tuple{method},
	                                      exp_target, *search);
	REQUIRE(rejected.failure);
	REQUIRE(rejected.failure->exhausted);
	CHECK(rejected.failure->exhausted->resource == app::Resource::modeled_bytes);
	CHECK(calls == 0);

	auto capped = method;
	capped.options.max_workspace_bytes = 1;
	auto fixed_rejected = app::approximate(executor, capped, polynomial, *fixed);
	REQUIRE_FALSE(fixed_rejected);
	CHECK(fixed_rejected.error().code == app::FailureCode::resource_limit);
	CHECK(calls == 0);
	capped.options.max_workspace_bytes = std::numeric_limits<std::size_t>::max();
	capped.options.max_work = 1;
	fixed_rejected = app::approximate(executor, capped, polynomial, *fixed);
	REQUIRE_FALSE(fixed_rejected);
	CHECK(fixed_rejected.error().code == app::FailureCode::resource_limit);
	CHECK(calls == 0);

	auto rounding = RestoreRounding{};
	REQUIRE(rounding.mode != -1);
	REQUIRE(std::fesetround(FE_UPWARD) == 0);
	auto scalar = app::FixedDegreeRequest<double>::create(
			{.degree = 0, .normalization = 3, .strict_slack = 0x1.5555555555555p-1});
	REQUIRE(scalar);
	auto constant = app::approximate(
			executor, method,
			[](double) {
				if (std::fegetround() != FE_TONEAREST)
					throw std::runtime_error{"target outside nearest rounding"};
				return 1.0;
			},
			*scalar);
	REQUIRE(constant);
	CHECK(constant->coefficients()[0] == 0x1.c71c71c71c71dp-4);
	CHECK(std::fegetround() == FE_UPWARD);
	auto failed = app::approximate(
			executor, method,
			[](double) -> double {
				throw std::runtime_error{"declared callback failure"};
			},
			*fixed);
	REQUIRE_FALSE(failed);
	CHECK(failed.error().code == app::FailureCode::construction_failure);
	CHECK(std::fegetround() == FE_UPWARD);
	auto overflow = method.resource_plan(*fixed, std::numeric_limits<int>::max());
	REQUIRE_FALSE(overflow);
	CHECK(overflow.error().code == app::FailureCode::resource_overflow);
	CHECK(std::fegetround() == FE_UPWARD);
	auto const& coefficients = result->coefficients();
	return {coefficients[0], coefficients[1], coefficients[2], coefficients[3],
	        coefficients[4]};
}

template <typename Executor>
auto check_grids(Executor executor) -> std::array<std::array<double, 5>, 2> {
	return {check_interpolation<app::InterpolationGrid::extrema>(executor),
	        check_interpolation<app::InterpolationGrid::roots>(executor)};
}
}  // namespace

TEST_CASE(
		"Installed FFT interpolation preserves fixed and bounded search contracts",
		"[unit][interpolation][installed_interpolation]") {
	auto const sequenced = check_grids(execution::SequencedExecutor{});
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
	CHECK(check_grids(executor) == sequenced);
}

TEST_CASE(
		"Interpolation chopping changes only the explicit numerical polynomial",
		"[unit][interpolation][installed_interpolation]") {
	auto check = []<app::InterpolationGrid Grid>() {
		auto method = app::FftChebyshev<Grid, double>{};
		auto request = app::FixedDegreeRequest<double>::create({.degree = 8});
		REQUIRE(request);
		auto target = [](double x) {
			return 0.25 + 0x1p-45 * (8 * x * x * x * x - 8 * x * x + 1);
		};
		auto original = app::approximate(execution::SequencedExecutor{}, method,
		                                 target, *request);
		REQUIRE(original);
		CHECK(std::abs(original->coefficients()[4] - 0x1p-45) < 1e-16);
		method.options.chop = true;
		auto chopped = app::approximate(execution::SequencedExecutor{}, method,
		                                target, *request);
		REQUIRE(chopped);
		CHECK(chopped->coefficients().size() == 9);
		CHECK(chopped->coefficients().tail(8).isZero(0));
		CHECK_FALSE(chopped->error().uniform_upper_bound);
		CHECK_FALSE(chopped->error().sampled_maximum);
		CHECK(std::abs(chopped->evaluate(1) - target(1)) > 0x1p-46);
	};
	check.template operator()<app::InterpolationGrid::extrema>();
	check.template operator()<app::InterpolationGrid::roots>();
}

TEST_CASE(
		"FFT interpolation uses declared nodes and rejects unsupported fitting "
		"sets",
		"[unit][interpolation][installed_interpolation]") {
	auto executor = execution::SequencedExecutor{};
	auto check = [&]<app::InterpolationGrid Grid>() {
		auto method = app::FftChebyshev<Grid, double>{};
		auto request = app::FixedDegreeRequest<double>::create(
				{.degree = 2, .physical_domain = {2, 6}});
		REQUIRE(request);
		auto points = std::vector<double>{};
		auto result = app::approximate(
				executor, method,
				[&](double x) {
					points.push_back(x);
					return 1.0;
				},
				*request);
		REQUIRE(result);
		REQUIRE(points.size() == 3);
		CHECK(points[1] == 4);
		if constexpr (Grid == app::InterpolationGrid::extrema) {
			CHECK(points.front() == 6);
			CHECK(points.back() == 2);
		} else {
			CHECK(std::abs(points.front() - (4 + std::sqrt(3.0))) < 1e-14);
			CHECK(std::abs(points.back() - (4 - std::sqrt(3.0))) < 1e-14);
		}
		for (auto options :
		     {app::FixedDegreeOptions<double>{
							.degree = 4, .fitting_set = {{-1, -0.5}, {0.5, 1}}},
		      app::FixedDegreeOptions<double>{
							.degree = 4, .physical_domain = {1, std::nextafter(1.0, 2.0)}}}) {
			request = app::FixedDegreeRequest<double>::create(options);
			REQUIRE(request);
			points.clear();
			result = app::approximate(
					executor, method,
					[&](double x) {
						points.push_back(x);
						return 1.0;
					},
					*request);
			REQUIRE_FALSE(result);
			CHECK(result.error().code == app::FailureCode::unsupported_request);
			CHECK(points.empty());
		}
	};
	check.template operator()<app::InterpolationGrid::extrema>();
	check.template operator()<app::InterpolationGrid::roots>();
}

TEST_CASE(
		"Explicit interpolation retries keep complete candidates after later "
		"failure",
		"[unit][interpolation][installed_interpolation]") {
	auto options = app::ToleranceOptions<double>{};
	options.construction.degree = 2;
	options.criterion = {.tolerance = 0,
	                     .evidence = app::AcceptanceEvidence::equispaced_samples,
	                     .samples_per_interval = 5};
	options.limits.max_degree = 2;
	options.retention = app::CandidateRetention::last_and_best;
	options.retain_history = true;
	auto request = app::ToleranceRequest<double>::create(options);
	REQUIRE(request);
	auto strategy =
			std::tuple{app::FftChebyshev<app::InterpolationGrid::extrema, double>{},
			           app::FftChebyshev<app::InterpolationGrid::roots, double>{}};
	auto calls = std::size_t{};
	auto outcome = app::approximate_tolerance(
			execution::SequencedExecutor{}, strategy,
			[&](double x) {
				if (++calls > 8)
					throw std::runtime_error{"second producer failure"};
				return std::exp(x);
			},
			*request);
	REQUIRE(outcome.failure);
	CHECK(outcome.failure->code == app::FailureCode::construction_failure);
	CHECK(outcome.stage_count == 2);
	CHECK(outcome.attempts == 2);
	CHECK(calls == 9);
	REQUIRE(outcome.last);
	REQUIRE(outcome.best);
	auto const& last =
			std::get<app::ChebyshevApproximation<double>>(*outcome.last);
	auto const& best =
			std::get<app::ChebyshevApproximation<double>>(*outcome.best);
	CHECK(&last.polynomial() == &best.polynomial());
	CHECK(last.method() == "interpolation_extrema_fft");
	CHECK(outcome.history.size() == 1);
	CHECK_FALSE(last.error().uniform_upper_bound);
}
