#include <catch2/catch_test_macros.hpp>

#if __has_include(<qsp_approximation_reciprocal.hpp>)
#include <qsp_approximation_reciprocal.hpp>
#include <qsp_executor.hpp>

#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <hpx/manage_runtime.hpp>
#include <hpx/modules/executors.hpp>
#include <hpx/modules/resource_partitioner.hpp>
#include <hpx/runtime_local/run_as_hpx_thread.hpp>

#include <array>
#include <cfenv>
#include <cmath>
#include <limits>

namespace app = qsp_tools::approximation;

namespace {
template <typename Strategy, std::size_t Count>
void check_reciprocal(Strategy const& strategy,
                      std::array<double, Count> const& reference,
                      double radius) {
	auto request = app::FixedDegreeRequest<double>::create(
			{.degree = static_cast<int>(Count) - 1,
			 .physical_domain = {-radius, radius},
			 .fitting_set = {{-radius, -radius / 2}, {radius / 2, radius}},
			 .normalization = 4,
			 .strict_slack = 0.0625,
			 .required_contractivity_margin = 0.03125,
			 .parity = app::ParityRequirement::odd});
	REQUIRE(request);
	auto result = app::approximate(
			hpx::execution::sequenced_executor{}, strategy,
			app::ReciprocalTarget<double>{.gap = radius / 2}, *request);
	REQUIRE(result);
	REQUIRE(result->coefficients().size() == static_cast<Eigen::Index>(Count));
	for (std::size_t index = 0; index < Count; ++index) {
		CHECK_THAT(result->coefficients()[static_cast<Eigen::Index>(index)],
		           Catch::Matchers::WithinAbs(0.234375 * reference[index] / radius,
		                                      4e-15));
		if (index % 2 == 0)
			CHECK(result->coefficients()[static_cast<Eigen::Index>(index)] == 0);
	}
	CHECK(result->method() == Strategy::name);
	CHECK(result->producing_precision() == app::ScalarPrecision::of<double>());
	CHECK(result->stored_precision() == app::ScalarPrecision::of<double>());
	CHECK(result->output_scale() == 0.234375);
	CHECK(result->domain_map().center() == 0);
	CHECK(result->domain_map().scale() == radius);
	REQUIRE(result->fitting_set().size() == 2);
	CHECK(result->fitting_set()[0].upper_unchecked() == -radius / 2);
	CHECK(result->fitting_set()[1].lower_unchecked() == radius / 2);
	CHECK_FALSE(result->error().uniform_upper_bound);
	CHECK_FALSE(result->error().minimax_gap);
	CHECK_FALSE(result->error().sampled_maximum);
	CHECK(result->evaluate(0) == 0);
	CHECK(std::isfinite(result->evaluate(1e-30)));
	CHECK(result->evaluate(1e-30) == -result->evaluate(-1e-30));
}
}  // namespace

TEST_CASE("Installed reciprocal methods preserve independent physical inverses",
          "[unit][approximation][reciprocal_first]") {
	auto radius = 1.0;
	SECTION("unit physical radius") {}
	SECTION("physical dilation changes inverse amplitude") {
		radius = 2;
	}

	// Exact Theorem 1 at n=2 and a=1/2 from Sunderhauf et al.; the
	// independent Mathematica worksheet retains the rational coefficient check.
	check_reciprocal(app::SunderhaufReciprocal<double>{},
	                 std::array{0.0, 14.0 / 9, 0.0, -8.0 / 9}, radius);

	// Independent 60-digit public formula: g_2(y)=2y-y^3 multiplied
	// by the finite integrated-Gaussian high-pass window at half-width 3/8.
	check_reciprocal(
			app::WindowedInverse<double>{.window_degree = 4, .smoothing = 2},
			std::array{0.0, 1.055004725095737714492850162102875868, 0.0,
			           -0.027937474128998320620175789540753309, 0.0,
			           -0.071915755935477545606444136833175308, 0.0,
			           0.006924494483302382906478750022266122},
			radius);
}

TEST_CASE(
		"Installed reciprocals keep narrow-gap coefficients in native precision",
		"[unit][reciprocal][reciprocal_boundaries]") {
	auto check = []<typename Real>() {
		auto request = app::FixedDegreeRequest<Real>::create(
				{.degree = 5,
				 .fitting_set = {{Real{-1}, Real{-0.25}}, {Real{0.25}, Real{1}}},
				 .normalization = Real{8},
				 .strict_slack = Real{0.0625},
				 .parity = app::ParityRequirement::odd});
		REQUIRE(request);
		auto source = app::approximate(
				hpx::execution::sequenced_executor{}, app::SunderhaufReciprocal<Real>{},
				app::ReciprocalTarget<Real>{.gap = Real{0.25}}, *request);
		REQUIRE(source);
		CHECK(source->producing_precision() == app::ScalarPrecision::of<Real>());
		CHECK(source->stored_precision() == app::ScalarPrecision::of<Real>());
		// Independent exact degree-five example at a=1/4.
		constexpr auto raw = std::array{Real{}, Real{1108} / Real{625},
		                                Real{}, -Real{832} / Real{625},
		                                Real{}, Real{1024} / Real{625}};
		for (std::size_t j = 0; j < raw.size(); ++j)
			CHECK(std::abs(source->coefficients()[static_cast<Eigen::Index>(j)] -
			               Real{0.1171875} * raw[j]) <
			      Real{32} * std::numeric_limits<Real>::epsilon());
	};
	check.operator()<float>();
	check.operator()<double>();
	check.operator()<long double>();

	auto request = app::FixedDegreeRequest<double>::create(
			{.degree = 31,
			 .fitting_set = {{-1, -0.015625}, {0.015625, 1}},
			 .normalization = 256,
			 .strict_slack = 0.0625,
			 .parity = app::ParityRequirement::odd});
	REQUIRE(request);
	auto source = app::approximate(
			hpx::execution::sequenced_executor{}, app::SunderhaufReciprocal<double>{},
			app::ReciprocalTarget<double>{.gap = 0.015625}, *request);
	REQUIRE(source);
	CHECK(source->coefficients().allFinite());
	CHECK(source->evaluate(0) == 0);
	CHECK(std::isfinite(source->evaluate(1e-100)));
	CHECK(source->evaluate(1e-100) == -source->evaluate(-1e-100));
	CHECK_FALSE(source->error().uniform_upper_bound);
}

TEST_CASE("Installed reciprocal promises and producer resources are checked",
          "[unit][reciprocal][reciprocal_boundaries]") {
	auto options =
			app::FixedDegreeOptions<double>{.degree = 7,
			                                .fitting_set = {{-1, -0.5}, {0.5, 1}},
			                                .normalization = 4,
			                                .strict_slack = 0.0625,
			                                .parity = app::ParityRequirement::odd};
	auto strategy =
			app::WindowedInverse<double>{.window_degree = 4, .smoothing = 2};
	auto target = app::ReciprocalTarget<double>{.gap = 0.5};
	auto expected = app::FailureCode::invalid_request;
	auto resource = std::optional<app::Resource>{};
	SECTION("the fitting promise excludes the physical gap") {
		options.fitting_set[0] = {-1, -0.25};
	}
	SECTION("an inverse target has a positive physical gap") {
		target.gap = 0;
	}
	SECTION("nonfinite gap is rejected") {
		target.gap = std::numeric_limits<double>::infinity();
	}
	SECTION("positive strict slack is explicit") {
		options.strict_slack = 0;
	}
	SECTION("even degree cannot truncate an odd inverse") {
		options.degree = 6;
		expected = app::FailureCode::unsupported_request;
	}
	SECTION("a shifted map changes the physical inverse even without parity") {
		options.physical_domain = {-0.5, 1.5};
		options.fitting_set = {{-0.5, -0.5}, {0.5, 1.5}};
		options.parity = app::ParityRequirement::unrestricted;
		expected = app::FailureCode::unsupported_request;
	}
	SECTION("window subtraction retains a positive odd inverse degree") {
		strategy.window_degree = 8;
	}
	SECTION("the window degree is even") {
		strategy.window_degree = 3;
	}
	SECTION("nonfinite smoothing is rejected") {
		strategy.smoothing = std::numeric_limits<double>::quiet_NaN();
	}
	SECTION("the mapped erf range is bounded") {
		strategy.smoothing = 24;
		expected = app::FailureCode::unsupported_request;
	}
	SECTION("degree preflight precedes arithmetic and allocation") {
		options.degree = std::numeric_limits<int>::max() - 2;
		options.max_result_bytes = std::numeric_limits<std::size_t>::max();
		resource = app::Resource::degree;
	}
	SECTION("modeled producer workspace is bounded") {
		strategy.limits.max_workspace_bytes = 1;
		resource = app::Resource::modeled_bytes;
	}
	SECTION("producer work includes bounded Bessel work") {
		strategy.limits.max_work = 1;
		resource = app::Resource::logical_work;
	}
	if (resource)
		expected = app::FailureCode::resource_limit;
	auto request = app::FixedDegreeRequest<double>::create(options);
	REQUIRE(request);
	auto result = app::approximate(hpx::execution::sequenced_executor{}, strategy,
	                               target, *request);
	REQUIRE_FALSE(result);
	CHECK(result.error().code == expected);
	if (resource) {
		REQUIRE(result.error().exhausted);
		CHECK(result.error().exhausted->resource == *resource);
		CHECK(result.error().exhausted->requested >
		      result.error().exhausted->available);
	}
}

TEST_CASE("Reciprocal workspace and native exponent limits are explicit",
          "[unit][reciprocal][reciprocal_boundaries]") {
	auto request = app::FixedDegreeRequest<float>::create(
			{.degree = 7,
			 .fitting_set = {{-1.0F, -0.5F}, {0.5F, 1.0F}},
			 .normalization = 4,
			 .strict_slack = 0.0625F,
			 .parity = app::ParityRequirement::odd});
	REQUIRE(request);
	auto strategy =
			app::WindowedInverse<float>{.window_degree = 4, .smoothing = 2};
	auto plan = strategy.resource_plan(*request, 7);
	REQUIRE(plan);
	// At least the inverse, binomial probabilities, erf input and four affine
	// vectors coexist. The descriptor floor matters for native float too.
	CHECK(plan->peak_bytes >=
	      7 * sizeof(std::vector<float>) + 37 * sizeof(float));
	strategy.limits.max_workspace_bytes = plan->peak_bytes;
	auto source =
			app::approximate(hpx::execution::sequenced_executor{}, strategy,
			                 app::ReciprocalTarget<float>{.gap = 0.5F}, *request);
	REQUIRE(source);
	CHECK(source->stored_precision() == app::ScalarPrecision::of<float>());
	strategy.limits.max_workspace_bytes = plan->peak_bytes - 1;
	auto denied =
			app::approximate(hpx::execution::sequenced_executor{}, strategy,
			                 app::ReciprocalTarget<float>{.gap = 0.5F}, *request);
	REQUIRE_FALSE(denied);
	REQUIRE(denied.error().exhausted);
	CHECK(denied.error().exhausted->requested == plan->peak_bytes);
	CHECK(denied.error().exhausted->available == plan->peak_bytes - 1);
	strategy.limits.max_workspace_bytes = plan->peak_bytes;
	strategy.smoothing = 16;
	auto exponent =
			app::approximate(hpx::execution::sequenced_executor{}, strategy,
			                 app::ReciprocalTarget<float>{.gap = 0.5F}, *request);
	REQUIRE_FALSE(exponent);
	CHECK(exponent.error().code == app::FailureCode::unsupported_request);
}

TEST_CASE("Physical reciprocal errors distinguish inverse action and residual",
          "[unit][reciprocal][reciprocal_boundaries]") {
	auto request = app::FixedDegreeRequest<double>::create(
			{.degree = 3,
			 .fitting_set = {{-1, -0.5}, {0.5, 1}},
			 .normalization = 4,
			 .strict_slack = 0.0625,
			 .parity = app::ParityRequirement::odd});
	REQUIRE(request);
	auto source = app::approximate(
			hpx::execution::sequenced_executor{}, app::SunderhaufReciprocal<double>{},
			app::ReciprocalTarget<double>{.gap = 0.5}, *request);
	REQUIRE(source);
	// Exact diagonal example: P_3(1/2)=P_3(3/4)=5/3, at targets 2 and 4/3.
	auto scaled = 0.0, residual = 0.0, action_square = 0.0;
	for (auto x : {0.5, 0.75}) {
		auto const value = source->evaluate(x);
		CHECK_THAT(value / source->output_scale(),
		           Catch::Matchers::WithinAbs(5.0 / 3, 2e-14));
		scaled = std::max(scaled, std::abs(value - source->output_scale() / x));
		residual =
				std::max(residual, std::abs(1 - x * value / source->output_scale()));
		auto const error = value / source->output_scale() - 1 / x;
		action_square += 0.5 * error * error;
	}
	CHECK_THAT(scaled, Catch::Matchers::WithinAbs(5.0 / 64, 2e-14));
	CHECK_THAT(scaled / source->output_scale(),
	           Catch::Matchers::WithinAbs(1.0 / 3, 2e-14));
	CHECK_THAT(residual, Catch::Matchers::WithinAbs(0.25, 2e-14));
	CHECK_THAT(std::sqrt(action_square),
	           Catch::Matchers::WithinAbs(1.0 / 3, 2e-14));
}

TEST_CASE("Reciprocal non-dyadic physical mapping restores caller rounding",
          "[unit][reciprocal][reciprocal_boundaries]") {
	auto exercise = [](auto executor) {
		struct Restore final {
			int mode{std::fegetround()};
			~Restore() { static_cast<void>(std::fesetround(mode)); }
		} restore;
		REQUIRE(restore.mode != -1);
		REQUIRE(std::fesetround(FE_TONEAREST) == 0);
		auto request = app::FixedDegreeRequest<double>::create(
				{.degree = 7,
				 .physical_domain = {-1.3, 1.3},
				 .fitting_set = {{-1.3, -0.3}, {0.3, 1.3}},
				 .normalization = 8,
				 .strict_slack = 0.0625,
				 .parity = app::ParityRequirement::odd});
		REQUIRE(request);
		auto check = [&](auto strategy) {
			REQUIRE(std::fesetround(FE_TONEAREST) == 0);
			auto nearest =
					app::approximate(executor, strategy,
					                 app::ReciprocalTarget<double>{.gap = 0.3}, *request);
			REQUIRE(nearest);
			for (auto mode : {FE_DOWNWARD, FE_UPWARD}) {
				REQUIRE(std::fesetround(mode) == 0);
				auto source = app::approximate(
						executor, strategy, app::ReciprocalTarget<double>{.gap = 0.3},
						*request);
				REQUIRE(source);
				CHECK(std::fegetround() == mode);
				CHECK(
						(source->coefficients().array() == nearest->coefficients().array())
								.all());
				auto invalid =
						app::approximate(executor, strategy,
						                 app::ReciprocalTarget<double>{.gap = 0}, *request);
				REQUIRE_FALSE(invalid);
				CHECK(std::fegetround() == mode);
			}
			// The HPX pool has one worker. Set and observe its mode directly;
			// changing only the native caller's mode does not exercise this guard.
			struct RestoreWorkerRounding final {
				decltype(executor) scheduled;
				int original;
				~RestoreWorkerRounding() {
					hpx::dataflow(scheduled, [mode = original] {
						static_cast<void>(std::fesetround(mode));
					}).get();
				}
			} worker_restore{executor, hpx::dataflow(executor, [] {
																	 return std::fegetround();
																 }).get()};
			REQUIRE(worker_restore.original != -1);
			for (auto mode : {FE_DOWNWARD, FE_UPWARD}) {
				REQUIRE(hpx::dataflow(executor, [mode] {
									return std::fesetround(mode);
								}).get() == 0);
				auto source = app::approximate(
						executor, strategy, app::ReciprocalTarget<double>{.gap = 0.3},
						*request);
				REQUIRE(source);
				CHECK(source->coefficients() == nearest->coefficients());
				CHECK(hpx::dataflow(executor, [] { return std::fegetround(); }).get() ==
				      mode);
				// The valid strategy/request passes producer preflight. Physical
				// gap validation occurs inside the guarded executor operation.
				auto invalid =
						app::approximate(executor, strategy,
						                 app::ReciprocalTarget<double>{.gap = 0}, *request);
				REQUIRE_FALSE(invalid);
				CHECK(invalid.error().code == app::FailureCode::invalid_request);
				CHECK(hpx::dataflow(executor, [] { return std::fegetround(); }).get() ==
				      mode);
			}
		};
		check(app::SunderhaufReciprocal<double>{});
		check(app::WindowedInverse<double>{.window_degree = 4, .smoothing = 2.3});
	};
	SECTION("sequenced executor") {
		exercise(qsp_tools::execution::SequencedExecutor{});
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
			return qsp_tools::execution::make_scheduled_executor(
					hpx::resource::get_thread_pool("default"));
		});
		exercise(executor);
	}
}
#else
TEST_CASE("Installed reciprocal methods preserve independent physical inverses",
          "[unit][approximation][reciprocal_first]") {
	FAIL("The installed reciprocal approximation header is missing");
}
#endif
