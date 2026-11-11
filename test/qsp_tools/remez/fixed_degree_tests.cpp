#include <qsp_approximation.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <hpx/modules/executors.hpp>

using namespace qsp_tools;

TEST_CASE("Fixed-degree Remez records scaled physical Chebyshev output",
          "[unit][remez][approximation]") {
	auto request = approximation::FixedDegreeRequest<double>::create(
			{.degree = 1,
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
	CHECK(result->global_domain() ==
	      approximation::GlobalDomain::real_unit_interval);
	REQUIRE(result->fitting_set().size() == 1);
	CHECK(result->fitting_set().front().lower_unchecked() == 2.0);
	CHECK(result->fitting_set().front().upper_unchecked() == 6.0);
}

namespace {
struct EndpointLine final {
	static constexpr std::string_view name = "test_endpoint_line";
	template <typename Executor, typename Function>
	auto operator()(Executor const&,
	                Function const& function,
	                approximation::FixedDegreeRequest<double> const& request)
			const -> std::expected<approximation::NumericalConstruction<double>,
			                       approximation::Failure> {
		auto const& domain = request.domain_map().domain();
		auto const left = function(domain.lower_unchecked());
		auto const right = function(domain.upper_unchecked());
		auto coefficients =
				Eigen::Vector2d{(left + right) / 2.0, (right - left) / 2.0};
		auto maximum = 0.0;
		for (auto const& interval : request.fitting_set()) {
			for (auto point :
			     {interval.lower_unchecked(), interval.upper_unchecked()}) {
				auto const value =
						coefficients[0] +
						coefficients[1] * request.domain_map().standard_argument(point);
				maximum = std::max(maximum, std::abs(value - function(point)));
			}
		}
		return approximation::NumericalConstruction<double>{
				.coefficients = std::move(coefficients),
				.sampled_maximum = approximation::SampledMaximum<double>{
						maximum, 2U * request.fitting_set().size()}};
	}
};
}  // namespace

TEST_CASE(
		"Point-only numerical constructors retain a fitting set without inventing "
		"a proof",
		"[unit][remez][approximation]") {
	auto function = [](double x) { return 0.25 * x * x; };
	static_assert(!remez::CertifyingRemezFunction<decltype(function), double>);
	auto request = approximation::FixedDegreeRequest<double>::create(
			{.degree = 1,
			 .fitting_set = {{-1.0, -0.5}, {0.5, 1.0}},
			 .normalization = 2.0});
	REQUIRE(request);
	auto result = approximation::approximate(hpx::execution::sequenced_executor{},
	                                         EndpointLine{}, function, *request);
	REQUIRE(result);
	CHECK(result->method() == "test_endpoint_line");
	CHECK(result->requested_degree() == 1);
	CHECK_THAT(result->evaluate(0.0), Catch::Matchers::WithinAbs(0.125, 1e-14));
	REQUIRE(result->error().sampled_maximum);
	CHECK(result->error().sampled_maximum->samples == 4);
	CHECK_THAT(result->error().sampled_maximum->value,
	           Catch::Matchers::WithinAbs(0.09375, 1e-14));
	CHECK_FALSE(result->error().uniform_upper_bound);
	CHECK_FALSE(result->error().minimax_gap);
	CHECK_FALSE(result->optimizer_stopping());
	REQUIRE(result->fitting_set().size() == 2);
	CHECK(result->domain_map().domain().contains(0.0));
	CHECK_FALSE(result->fitting_set().front().contains(0.0));
	CHECK_FALSE(result->fitting_set().back().contains(0.0));
}
