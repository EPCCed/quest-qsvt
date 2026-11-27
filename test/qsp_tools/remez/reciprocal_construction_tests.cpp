#include <catch2/catch_test_macros.hpp>

#if __has_include(<qsp_approximation_reciprocal.hpp>)
#include <qsp_approximation_reciprocal.hpp>

#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <hpx/modules/executors.hpp>

#include <array>
#include <cmath>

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
	auto result = app::approximate(hpx::execution::sequenced_executor{}, strategy,
	                               app::ReciprocalTarget<double>{.gap = radius / 2},
	                               *request);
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
	SECTION("physical dilation changes inverse amplitude") { radius = 2; }

	// Exact Theorem 1 at n=2 and a=1/2 from Sunderhauf et al.; the
	// independent Mathematica worksheet retains the rational coefficient check.
	check_reciprocal(app::SunderhaufReciprocal<double>{},
	                 std::array{0.0, 14.0 / 9, 0.0, -8.0 / 9}, radius);

	// Independent 60-digit public formula: g_2(y)=2y-y^3 multiplied
	// by the finite integrated-Gaussian high-pass window at half-width 3/8.
	check_reciprocal(
			app::WindowedInverse<double>{.window_degree = 4, .smoothing = 2},
			std::array{0.0, 1.055004725095737714492850162102875868,
			           0.0, -0.027937474128998320620175789540753309,
			           0.0, -0.071915755935477545606444136833175308,
			           0.0, 0.006924494483302382906478750022266122},
			radius);
}
#else
TEST_CASE("Installed reciprocal methods preserve independent physical inverses",
          "[unit][approximation][reciprocal_first]") {
	FAIL("The installed reciprocal approximation header is missing");
}
#endif
