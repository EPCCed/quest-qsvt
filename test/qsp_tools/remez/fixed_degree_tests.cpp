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

	SECTION("near minimax optimality does not imply a small fitting error") {
		auto options = request->options();
		options.degree = 0;
		auto constant_request =
				approximation::FixedDegreeRequest<double>::create(options);
		REQUIRE(constant_request);
		auto constant = approximation::approximate(
				hpx::execution::sequenced_executor{},
				approximation::CertifiedRemez<double>{}, function, *constant_request);
		REQUIRE(constant);
		REQUIRE(constant->error().uniform_upper_bound);
		REQUIRE(constant->error().minimax_gap);
		CHECK_THAT(constant->error().uniform_upper_bound->value,
		           Catch::Matchers::WithinAbs(0.09375, 1e-12));
		CHECK(constant->error().minimax_gap->upper_bound < 1e-12);
	}
	SECTION("the Remez adapter rejects unsupported fitting sets explicitly") {
		auto options = request->options();
		options.fitting_set = {{2.0, 3.0}, {5.0, 6.0}};
		auto disconnected =
				approximation::FixedDegreeRequest<double>::create(options);
		REQUIRE(disconnected);
		auto rejected = approximation::approximate(
				hpx::execution::sequenced_executor{},
				approximation::CertifiedRemez<double>{}, function, *disconnected);
		REQUIRE_FALSE(rejected);
		CHECK(rejected.error().code ==
		      approximation::FailureCode::unsupported_request);
	}
}

namespace {
struct EndpointLine final {
	static constexpr std::string_view name = "test_endpoint_line";
	template <typename Executor,
	          typename Function,
	          critical_point::interval_real Real>
	auto operator()(Executor const&,
	                Function const& function,
	                approximation::FixedDegreeRequest<Real> const& request) const
			-> std::expected<approximation::NumericalConstruction<Real>,
			                 approximation::Failure> {
		auto const& domain = request.domain_map().domain();
		auto const left = function(domain.lower_unchecked());
		auto const right = function(domain.upper_unchecked());
		auto coefficients = Eigen::Vector<Real, 2>{(left + right) / Real{2},
		                                           (right - left) / Real{2}};
		auto maximum = Real{};
		for (auto const& interval : request.fitting_set()) {
			for (auto point :
			     {interval.lower_unchecked(), interval.upper_unchecked()}) {
				auto const value =
						coefficients[0] +
						coefficients[1] * request.domain_map().standard_argument(point);
				maximum = std::max(maximum, std::abs(value - function(point)));
			}
		}
		return approximation::NumericalConstruction<Real>{
				.coefficients = std::move(coefficients),
				.sampled_maximum = approximation::SampledMaximum<Real>{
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
			 .normalization = 2.0,
			 .parity = approximation::ParityRequirement::even});
	REQUIRE(request);
	auto result = approximation::approximate(hpx::execution::sequenced_executor{},
	                                         EndpointLine{}, function, *request);
	REQUIRE(result);
	CHECK(result->method() == "test_endpoint_line");
	CHECK(result->parity_requirement() == approximation::ParityRequirement::even);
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

	SECTION("a contradictory parity requirement does not silently project") {
		auto options = request->options();
		options.parity = approximation::ParityRequirement::odd;
		auto odd_request =
				approximation::FixedDegreeRequest<double>::create(options);
		REQUIRE(odd_request);
		auto rejected =
				approximation::approximate(hpx::execution::sequenced_executor{},
				                           EndpointLine{}, function, *odd_request);
		REQUIRE_FALSE(rejected);
		CHECK(rejected.error().code == approximation::FailureCode::invalid_output);
	}
	SECTION("result storage is admitted before the callable is evaluated") {
		auto options = request->options();
		options.max_result_bytes = 1;
		auto capped = approximation::FixedDegreeRequest<double>::create(options);
		REQUIRE(capped);
		auto evaluations = std::size_t{};
		auto counted = [&evaluations](double x) {
			++evaluations;
			return 0.25 * x * x;
		};
		auto rejected = approximation::approximate(
				hpx::execution::sequenced_executor{}, EndpointLine{}, counted, *capped);
		REQUIRE_FALSE(rejected);
		CHECK(rejected.error().code == approximation::FailureCode::resource_limit);
		CHECK(rejected.error().available_bytes == 1);
		CHECK(evaluations == 0);
	}
}

TEST_CASE("Point callable results convert to the requested scalar precision",
          "[unit][remez][approximation][approximation_conversion]") {
	auto evaluations = std::size_t{};
	auto function = [&evaluations](float x) -> double {
		++evaluations;
		return 0.25 * static_cast<double>(x);
	};
	static_assert(approximation::PointFunction<decltype(function), float>);
	static_assert(!remez::CertifyingRemezFunction<decltype(function), float>);
	auto request = approximation::FixedDegreeRequest<float>::create(
			{.degree = 1,
			 .normalization = 2.0F,
			 .strict_slack = 0.25F,
			 .parity = approximation::ParityRequirement::odd});
	REQUIRE(request);
	auto result = approximation::approximate(hpx::execution::sequenced_executor{},
	                                         EndpointLine{}, function, *request);
	REQUIRE(result);
	CHECK(evaluations > 0);
	CHECK(result->precision_digits() == 24);
	CHECK(result->evaluate(1.0F) == 0.09375F);
	CHECK(result->evaluate(-1.0F) == -0.09375F);
	REQUIRE(result->error().sampled_maximum);
	CHECK(result->error().sampled_maximum->value == 0.0F);
	CHECK_FALSE(result->error().uniform_upper_bound);
}

TEST_CASE("Consuming a mapped polynomial returns owned coefficient values",
          "[unit][remez][approximation]") {
	auto coefficients = [] {
		auto polynomial = remez::RemezPolynomial<double>::create(
				Eigen::Vector3d{0.25, 0.0, 0.125}, {-1.0, 1.0});
		REQUIRE(polynomial);
		static_assert(
				std::same_as<decltype(std::move(*polynomial).into_coefficients()),
				             Eigen::VectorXd>);
		return std::move(*polynomial).into_coefficients();
	}();
	CHECK(coefficients.size() == 3);
	CHECK_THAT(chebyshev::evaluate_chebyshev(coefficients, 0.0),
	           Catch::Matchers::WithinAbs(0.125, 1e-14));
	CHECK_THAT(chebyshev::evaluate_chebyshev(coefficients, 1.0),
	           Catch::Matchers::WithinAbs(0.375, 1e-14));
}
