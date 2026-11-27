#include <catch2/catch_test_macros.hpp>

#if __has_include(<qsp_approximation_filters.hpp>)
#include <qsp_approximation_filters.hpp>

#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <hpx/modules/executors.hpp>

#include <array>
#include <cfenv>
#include <limits>
#include <tuple>

namespace app = qsp_tools::approximation;

namespace {
auto sign_options() -> app::FixedDegreeOptions<double> {
	return {.degree = 7,
	        .fitting_set = {{-1, -0.25}, {0.25, 1}},
	        .strict_slack = 0.0625,
	        .parity = app::ParityRequirement::odd};
}
auto window_options() -> app::FixedDegreeOptions<double> {
	return {.degree = 4,
	        .fitting_set = {{-1, -0.625}, {-0.375, 0.375}, {0.625, 1}},
	        .strict_slack = 0.0625,
	        .parity = app::ParityRequirement::even};
}
template <typename Strategy, typename Target, std::size_t Count>
void check_reference(Strategy strategy,
                     Target target,
                     app::FixedDegreeOptions<double> options,
                     std::array<double, Count> const& reference) {
	auto request = app::FixedDegreeRequest<double>::create(options);
	REQUIRE(request);
	auto result = app::approximate(hpx::execution::sequenced_executor{}, strategy,
	                               target, *request);
	REQUIRE(result);
	REQUIRE(result->coefficients().size() == static_cast<Eigen::Index>(Count));
	for (std::size_t j = 0; j < Count; ++j) {
		CHECK_THAT(result->coefficients()[static_cast<Eigen::Index>(j)],
		           Catch::Matchers::WithinAbs(0.9375 * reference[j], 4e-15));
		if (reference[j] == 0)
			CHECK(result->coefficients()[static_cast<Eigen::Index>(j)] == 0);
	}
	CHECK(result->method() == Strategy::name);
	CHECK(result->producing_precision() == app::ScalarPrecision::of<double>());
	CHECK(result->output_scale() == 0.9375);
	CHECK(result->fitting_set().size() == options.fitting_set.size());
	CHECK_FALSE(result->error().uniform_upper_bound);
	CHECK_FALSE(result->error().minimax_gap);
	CHECK_FALSE(result->error().sampled_maximum);
}
}  // namespace

TEST_CASE("Installed analytic filters keep native scalar precision",
          "[unit][remez][production_filters]") {
	auto check = []<typename Real>() {
		auto request = app::FixedDegreeRequest<Real>::create(
				{.degree = 7,
				 .fitting_set = {{Real{-1}, Real{-0.25}}, {Real{0.25}, Real{1}}},
				 .strict_slack = Real{0.0625},
				 .parity = app::ParityRequirement::odd});
		REQUIRE(request);
		auto result = app::approximate(
				hpx::execution::sequenced_executor{},
				app::ErfSign<Real>{.smoothing = Real{2}},
				app::SignTarget<Real>{.transition_width = Real{0.5}}, *request);
		REQUIRE(result);
		CHECK(result->producing_precision() == app::ScalarPrecision::of<Real>());
		CHECK(result->stored_precision() == app::ScalarPrecision::of<Real>());
		constexpr auto reference =
				Real{0.9375} * static_cast<Real>(1.182039490698208639418717032746348L);
		CHECK(std::abs(result->coefficients()[1] - reference) <=
		      Real{24} * std::numeric_limits<Real>::epsilon());
	};
	check.operator()<float>();
	check.operator()<double>();
	check.operator()<long double>();
}

TEST_CASE(
		"Installed analytic filters reproduce independent source coefficients",
		"[unit][remez][production_filters]") {
	// Independent exact rational / 80-digit Mathematica source references from
	// .26; these test the public producer, not the build-tree prototype.
	check_reference(
			app::ErfSign<double>{.smoothing = 2},
			app::SignTarget<double>{.transition_width = 0.5}, sign_options(),
			std::array{0.0, 1.1820394906982086394, 0.0, -0.2320762426967633762, 0.0,
			           0.0550785594251093786, 0.0, -0.0092821188061678964});
	check_reference(
			app::GaussianSign<double>{.smoothing = 2},
			app::SignTarget<double>{.transition_width = 0.5}, sign_options(),
			std::array{0.0, 1.1960978604148946976, 0.0, -0.2418233414527718025, 0.0,
			           0.0533771014295139442, 0.0, -0.0085071722787331637});
	check_reference(
			app::ErfWindow<double>{.smoothing = 2},
			app::WindowTarget<double>{.half_width = 0.5, .transition_width = 0.25},
			window_options(),
			std::array{0.3871052338054041480, 0.0, -0.3295678872773500906, 0.0,
			           0.0526985184223244318});
	check_reference(
			app::GaussianWindow<double>{.smoothing = 2},
			app::WindowTarget<double>{.half_width = 0.5, .transition_width = 0.25},
			window_options(),
			std::array{1.0 / 3.0, 0.0, -0.4293753754843843306, 0.0,
			           0.1014112829747187121});
	check_reference(app::LinTongIsolated<double>{},
	                app::IsolatedTarget<double>{.gap = 0.125},
	                {.degree = 2,
	                 .fitting_set = {{-1, -0.125}, {0, 0}, {0.125, 1}},
	                 .strict_slack = 0.0625,
	                 .parity = app::ParityRequirement::even},
	                std::array{1.0 / 65.0, 0.0, -64.0 / 65.0});
}

TEST_CASE("Installed filters preserve shifted physical interpretation",
          "[unit][remez][production_filters]") {
	auto options = app::FixedDegreeOptions<double>{
			.degree = 2,
			.physical_domain = {2, 6},
			.fitting_set = {{2, 4.25}, {4.5, 4.5}, {4.75, 6}},
			.strict_slack = 0.0625};
	check_reference(app::LinTongIsolated<double>{},
	                app::IsolatedTarget<double>{.center = 4.5, .gap = 0.25},
	                options, std::array{29.0 / 101, 64.0 / 101, -64.0 / 101});
	auto request = app::FixedDegreeRequest<double>::create(options);
	REQUIRE(request);
	auto result = app::approximate(
			hpx::execution::sequenced_executor{}, app::LinTongIsolated<double>{},
			app::IsolatedTarget<double>{4.5, 0.25}, *request);
	REQUIRE(result);
	CHECK(result->domain_map().center() == 4);
	CHECK(result->domain_map().scale() == 2);
	CHECK_THAT(result->evaluate(4.5), Catch::Matchers::WithinAbs(0.9375, 2e-15));
}

TEST_CASE(
		"Installed filters reject incompatible fitting promises and resource "
		"limits",
		"[unit][remez][production_filters]") {
	auto options = sign_options();
	auto strategy = app::ErfSign<double>{.smoothing = 2};
	auto target = app::SignTarget<double>{.transition_width = 0.5};
	auto expected = app::FailureCode::invalid_request;
	auto resource = std::optional<app::Resource>{};
	SECTION("the fitting set excludes the entire transition") {
		options.fitting_set[0] = {-1, -0.125};
	}
	SECTION("zero slack is not a strict analytic-filter request") {
		options.strict_slack = 0;
	}
	SECTION("nonfinite center is rejected") {
		target.center = std::numeric_limits<double>::infinity();
	}
	SECTION(
			"a rounded transition endpoint cannot admit a point inside its band") {
		options.parity = app::ParityRequirement::unrestricted;
		options.fitting_set = {{-1, -0.25}, {1, 1}};
		target.center = 0.5;
		target.transition_width = std::nextafter(1.0, 2.0);
	}
	SECTION("shifted odd parity is unsupported") {
		target.center = 0.125;
		expected = app::FailureCode::unsupported_request;
	}
	SECTION("even degree cannot truncate an odd sign formula") {
		options.degree = 6;
		expected = app::FailureCode::unsupported_request;
	}
	SECTION("Bessel range is bounded") {
		strategy.smoothing = 33;
		expected = app::FailureCode::unsupported_request;
	}
	SECTION("degree is preflighted") {
		strategy.limits.max_degree = 3;
		resource = app::Resource::degree;
	}
	SECTION("producer bytes are preflighted") {
		strategy.limits.max_workspace_bytes = 1;
		resource = app::Resource::modeled_bytes;
	}
	SECTION("producer work is preflighted") {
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

TEST_CASE(
		"Installed filters restore directed rounding after construction and "
		"rejection",
		"[unit][remez][production_filters]") {
	auto request = app::FixedDegreeRequest<double>::create(sign_options());
	REQUIRE(request);
	auto const initial = std::fegetround();
	struct Restore final {
		int mode;
		~Restore() { std::fesetround(mode); }
	} restore{initial};
	for (auto mode : {FE_DOWNWARD, FE_UPWARD}) {
		REQUIRE(std::fesetround(mode) == 0);
		auto result = app::approximate(
				hpx::execution::sequenced_executor{},
				app::ErfSign<double>{.smoothing = 2},
				app::SignTarget<double>{.transition_width = 0.5}, *request);
		REQUIRE(result);
		CHECK(std::fegetround() == mode);
		auto rejected = app::approximate(
				hpx::execution::sequenced_executor{},
				app::ErfSign<double>{.smoothing = 33},
				app::SignTarget<double>{.transition_width = 0.5}, *request);
		REQUIRE_FALSE(rejected);
		CHECK(std::fegetround() == mode);
	}
}
TEST_CASE("Analytic filter workspace admission includes live vector owners",
          "[unit][remez][production_filters][filter_workspace_accounting]") {
	auto request = app::FixedDegreeRequest<float>::create(
			{.degree = 1,
			 .fitting_set = {{-1.0F, -0.25F}, {0.5F, 1.0F}},
			 .strict_slack = 0.0625F});
	REQUIRE(request);
	auto strategy = app::GaussianSign<float>{.smoothing = 2};
	auto plan = strategy.resource_plan(*request, 1);
	REQUIRE(plan);
	// A shifted degree-one polynomial can have its input and four recurrence
	// vectors alive together. Their five owners are live even for float's tiny
	// payload; the resource plan must cover at least this independent lower
	// bound.
	CHECK(plan->peak_bytes >=
	      5 * sizeof(std::vector<float>) + 10 * sizeof(float));
	strategy.limits.max_workspace_bytes = plan->peak_bytes;
	auto source = app::approximate(
			hpx::execution::sequenced_executor{}, strategy,
			app::SignTarget<float>{.center = 0.125F, .transition_width = 0.5F},
			*request);
	REQUIRE(source);
	strategy.limits.max_workspace_bytes = plan->peak_bytes - 1;
	auto rejected = app::approximate(
			hpx::execution::sequenced_executor{}, strategy,
			app::SignTarget<float>{.center = 0.125F, .transition_width = 0.5F},
			*request);
	REQUIRE_FALSE(rejected);
	REQUIRE(rejected.error().exhausted);
	CHECK(rejected.error().exhausted->resource == app::Resource::modeled_bytes);
	CHECK(rejected.error().exhausted->requested == plan->peak_bytes);
	CHECK(rejected.error().exhausted->available == plan->peak_bytes - 1);
}
#else
TEST_CASE("Installed analytic filters expose supported production strategies",
          "[unit][remez][production_filters]") {
	FAIL("Missing installed qsp_approximation_filters.hpp strategy API");
}
#endif
