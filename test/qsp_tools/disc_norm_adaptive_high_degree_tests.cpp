#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <numeric>
#include <optional>
#include <tuple>
#include <utility>

#include <boost/math/constants/constants.hpp>
#include <boost/multiprecision/cpp_dec_float.hpp>
#include <Eigen/Core>

#include "disc_norm_report_test_utils.hpp"
#include "polynomial.hpp"
#include "polynomial/disc_norm.hpp"

namespace polynomial = qsp_tools::polynomial;
namespace report_test = qsp_tools::test::disc_norm_report;

namespace {
using Real = double;
using Complex = std::complex<Real>;
using High = boost::multiprecision::cpp_dec_float_100;

struct HighComplex {
	High real{};
	High imaginary{};
};

auto operator*(HighComplex const& left, HighComplex const& right)
		-> HighComplex {
	return {(left.real * right.real) - (left.imaginary * right.imaginary),
	        (left.real * right.imaginary) + (left.imaginary * right.real)};
}

template <typename Value, typename Error>
auto require_value(std::expected<Value, Error> result) -> Value {
	REQUIRE(result.has_value());
	return std::move(*result);
}

auto high_power(HighComplex base, std::uint64_t exponent) -> HighComplex {
	auto result = HighComplex{High{1}, High{}};
	while (exponent != 0) {
		if ((exponent & 1U) != 0U) {
			result = result * base;
		}
		exponent >>= 1U;
		if (exponent != 0) {
			base = base * base;
		}
	}
	return result;
}

auto magnitude(HighComplex const& value) -> High {
	return sqrt((value.real * value.real) + (value.imaginary * value.imaginary));
}

auto dyadic_angle(polynomial::DyadicAngleProvenance angle) -> High {
	return (High{2} * boost::math::constants::pi<High>() *
	        High{angle.numerator()}) /
	       pow(High{2}, angle.denominator_power());
}

template <int Degree>
auto two_term_value_at(HighComplex constant, High leading, High theta) -> High {
	auto const point = HighComplex{cos(theta), sin(theta)};
	auto const power = high_power(point, Degree);
	return magnitude({constant.real + (leading * power.real),
	                  constant.imaginary + (leading * power.imaginary)});
}

template <int Degree>
auto independent_initial_grid_max(HighComplex constant,
                                  High leading,
                                  std::size_t grid_size) -> High {
	static_assert(Degree > 0);
	auto const pi = boost::math::constants::pi<High>();
	auto const phase_grid =
			grid_size / std::gcd(static_cast<std::size_t>(Degree), grid_size);
	auto const target_phase = atan2(constant.imaginary, constant.real);
	auto const target_index = target_phase * High{phase_grid} / (High{2} * pi);
	auto const lower = floor(target_index).convert_to<std::int64_t>();
	auto const upper = lower + 1;
	auto sample_phase = [&](std::int64_t index) {
		auto const theta = High{2} * pi * High{index} / High{phase_grid};
		return magnitude({constant.real + (leading * cos(theta)),
		                  constant.imaginary + (leading * sin(theta))});
	};
	// The sampled z^Degree values form the phase_grid root set exactly.
	return std::max(sample_phase(lower), sample_phase(upper));
}

template <int Degree>
auto certify_two_term(polynomial::Monomial<Complex> const& value,
                      polynomial::SupNormConfig<Real> const& config)
		-> std::expected<polynomial::SupNormEnclosure<Real>,
                     polynomial::SupNormFailure> {
	static_assert(Degree > 0);
	return polynomial::make_certified_disc_norm_input(value, Complex{}, Real{1})
	    .and_then([&](auto input) {
				return polynomial::certify_sup_norm_on_disc(std::move(input), config);
			});
}

auto degree_2000_fixture() -> polynomial::Monomial<Complex> {
	Eigen::VectorX<Complex> coefficients = Eigen::VectorX<Complex>::Zero(2001);
	coefficients[0] = Complex{3.0, 4.0};
	coefficients[2000] = Complex{7.0, 0.0};
	return polynomial::Monomial<Complex>{std::move(coefficients)};
}

auto degree_8105_fixture() -> polynomial::Monomial<Complex> {
	Eigen::VectorX<Complex> coefficients = Eigen::VectorX<Complex>::Zero(8106);
	coefficients[0] = Complex{580.0, 741.0};
	coefficients[8105] = Complex{681.0, 0.0};
	return polynomial::Monomial<Complex>{std::move(coefficients)};
}

}  // namespace

TEST_CASE("Degree 2000 exact two-term peak is refined deterministically",
          "[unit][supnorm][disc][adaptive][high-degree][2000]") {
	auto const value = degree_2000_fixture();
	auto const reference = High{12};
	auto const initial =
			independent_initial_grid_max<2000>({High{3}, High{4}}, High{7}, 8192);
	auto const config = require_value(polynomial::SupNormConfig<Real>::create(
			{.absolute_tolerance = 1.0e-6,
	     .relative_tolerance = 0.0,
	     .maximum_grid_size = 32768,
	     .maximum_arc_count = 65536,
	     .maximum_refinements = 128,
	     .maximum_adaptive_work = 20'000'000,
	     .maximum_workspace_bytes = 256U << 20U}));
	auto first = require_value(certify_two_term<2000>(value, config));
	auto second = require_value(certify_two_term<2000>(value, config));

	CHECK(reference - initial > High{config.absolute_tolerance()});
	CHECK(first.termination() ==
	      polynomial::SupNormTermination::CertifiedTolerance);
	CHECK(High{first.lower_bound()} <= reference);
	CHECK(reference <= High{first.upper_bound()});
	REQUIRE(first.gap_certificate());
	CHECK(first.gap_certificate()->certified());
	CHECK(first.work().initial_grid_size() == 8192);
	CHECK(first.work().final_grid_size() == 16384);
	CHECK(first.work().largest_grid_size() == 16384);
	CHECK(first.work().uniform_rebuilds() == 1);
	CHECK(first.work().arc_refinements() == 0);
	CHECK(first.work().adaptive_work_units() == 427892);
	REQUIRE(first.witness());
	REQUIRE(first.witness()->angle());
	REQUIRE(second.witness());
	REQUIRE(second.witness()->angle());
	auto const witnessed = two_term_value_at<2000>(
			{High{3}, High{4}}, High{7}, dyadic_angle(*first.witness()->angle()));
	CHECK(High{first.lower_bound()} <= witnessed);
	CHECK(witnessed <= High{first.upper_bound()});
	CHECK(report_test::same_report(first, second));
}

TEST_CASE("Degree 8105 between-grid peak receives a bounded certificate",
          "[unit][supnorm][disc][adaptive][high-degree][8105]") {
	auto const value = degree_8105_fixture();
	auto const reference = High{1622};
	auto const initial = independent_initial_grid_max<8105>(
			{High{580}, High{741}}, High{681}, 32768);
	auto const deficit = reference - initial;
	auto const config = require_value(polynomial::SupNormConfig<Real>::create(
			{.absolute_tolerance = 1.0e-6,
	     .relative_tolerance = 0.0,
	     .maximum_grid_size = 65536,
	     .maximum_arc_count = 131072,
	     .maximum_refinements = 128,
	     .maximum_adaptive_work = 50'000'000,
	     .maximum_workspace_bytes = 512U << 20U}));
	auto first = require_value(certify_two_term<8105>(value, config));
	auto second = require_value(certify_two_term<8105>(value, config));

	CHECK(deficit > High{config.absolute_tolerance()});
	CHECK(deficit > High{"1.7e-6"});
	CHECK(deficit < High{"1.9e-6"});
	CHECK(first.termination() ==
	      polynomial::SupNormTermination::CertifiedTolerance);
	CHECK(High{first.lower_bound()} <= reference);
	CHECK(reference <= High{first.upper_bound()});
	CHECK(first.upper_bound() - first.lower_bound() <= 1.0e-6);
	REQUIRE(first.gap_certificate());
	CHECK(first.gap_certificate()->certified());
	CHECK(first.work().initial_grid_size() == 32768);
	CHECK(first.work().final_grid_size() == 65536);
	CHECK(first.work().largest_grid_size() == 65536);
	CHECK(first.work().uniform_rebuilds() == 1);
	CHECK(first.work().arc_refinements() == 0);
	CHECK(first.work().adaptive_work_units() == 1908479);
	CHECK(first.work().adaptive_work_units() <= config.maximum_adaptive_work());
	CHECK(first.memory().logical_workspace_peak_bytes() <=
	      config.maximum_workspace_bytes());
	REQUIRE(first.witness());
	REQUIRE(first.witness()->angle());
	REQUIRE(second.witness());
	REQUIRE(second.witness()->angle());
	auto const witnessed =
			two_term_value_at<8105>({High{580}, High{741}}, High{681},
	                            dyadic_angle(*first.witness()->angle()));
	CHECK(High{first.lower_bound()} <= witnessed);
	CHECK(witnessed <= High{first.upper_bound()});

	CHECK(report_test::same_report(first, second));
}
