#include <qsp_approximation.hpp>

#include <hpx/modules/executors.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

using namespace qsp_tools;

TEST_CASE("Fixed-degree Remez records scaled physical Chebyshev output",
          "[unit][remez][approximation]") {
    auto request = approximation::FixedDegreeRequest<double>::create({
        .degree = 1,
        .physical_domain = {2.0, 6.0},
        .normalization = 2.0,
        .strict_slack = 0.25,
        .required_contractivity_margin = 1e-12});
    REQUIRE(request);
    auto function = []<typename Scalar>(Scalar const& x) -> Scalar {
        return (x - Scalar{4.0}) / Scalar{8.0};
    };
    auto result = approximation::approximate(
        hpx::execution::sequenced_executor{},
        approximation::CertifiedRemez<double>{}, function, *request);
    REQUIRE(result);
    CHECK(result->requested_degree() == 1);
    CHECK(result->method() == "certified_remez");
    CHECK(result->precision_digits() == 53);
    CHECK(result->output_scale() == 0.375);
    CHECK_THAT(result->evaluate(6.0), Catch::Matchers::WithinAbs(0.09375, 1e-12));
    REQUIRE(result->error().uniform_upper_bound);
    CHECK(result->error().uniform_upper_bound->value < 1e-12);
    REQUIRE(result->error().minimax_gap);
    CHECK(result->error().minimax_gap->upper_bound < 1e-12);
    CHECK_FALSE(result->error().sampled_maximum);
    CHECK(result->global_domain() == approximation::GlobalDomain::real_unit_interval);
    REQUIRE(result->fitting_set().size() == 1);
    CHECK(result->fitting_set().front().lower_unchecked() == 2.0);
    CHECK(result->fitting_set().front().upper_unchecked() == 6.0);
}
