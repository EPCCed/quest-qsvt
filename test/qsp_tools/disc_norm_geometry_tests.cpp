#include <boost/multiprecision/cpp_dec_float.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cfenv>
#include <cmath>
#include <complex>
#include <cstdint>
#include <limits>

#include "disc_norm_impl.hpp"

namespace polynomial = qsp_tools::polynomial;

namespace {
using High = boost::multiprecision::cpp_dec_float_100;

class RoundingModeGuard {
 public:
	explicit RoundingModeGuard(int mode) : previous_{std::fegetround()} {
		REQUIRE(previous_ != -1);
		REQUIRE(std::fesetround(mode) == 0);
	}

	RoundingModeGuard(RoundingModeGuard const&) = delete;
	auto operator=(RoundingModeGuard const&) -> RoundingModeGuard& = delete;

	~RoundingModeGuard() { CHECK(std::fesetround(previous_) == 0); }

 private:
	int previous_{};
};

template <typename Real>
auto contains_zero_exact(std::complex<Real> center, Real radius) -> bool {
	auto result =
			polynomial::detail::closed_disc_contains_zero_exact(center, radius);
	REQUIRE(result.has_value());
	return *result;
}

template <typename Real>
void check_exact_disc_geometry() {
	using Complex = std::complex<Real>;
	auto const infinity = std::numeric_limits<Real>::infinity();
	auto const below_five = std::nextafter(Real{5}, Real{0});
	auto const above_five = std::nextafter(Real{5}, infinity);

	CHECK(contains_zero_exact(Complex{Real{3}, Real{4}}, Real{5}));
	CHECK_FALSE(contains_zero_exact(Complex{Real{3}, Real{4}}, below_five));
	CHECK(contains_zero_exact(Complex{Real{3}, Real{4}}, above_five));
	CHECK(contains_zero_exact(Complex{Real{-3}, Real{4}}, Real{5}));
	CHECK(contains_zero_exact(Complex{Real{4}, Real{-3}}, Real{5}));
	CHECK(contains_zero_exact(Complex{Real{-0.0}, Real{0.0}}, Real{0}));

	auto const denormal = std::numeric_limits<Real>::denorm_min();
	CHECK_FALSE(contains_zero_exact(Complex{denormal, denormal}, denormal));
	CHECK(contains_zero_exact(Complex{denormal, denormal}, Real{2} * denormal));

	auto const large = std::numeric_limits<Real>::max() / Real{2};
	CHECK(contains_zero_exact(Complex{large, Real{0}}, large));
	CHECK_FALSE(contains_zero_exact(Complex{large, large}, large));

	for (auto exponent : {-8, -1, 1, 8}) {
		auto const scale = std::ldexp(Real{1}, exponent);
		CHECK(contains_zero_exact(Complex{Real{3} * scale, Real{4} * scale},
		                          Real{5} * scale));
		CHECK_FALSE(contains_zero_exact(Complex{Real{3} * scale, Real{4} * scale},
		                                std::nextafter(Real{5} * scale, Real{0})));
	}
}
}  // namespace

TEMPLATE_TEST_CASE("Exact disc geometry is independent of ambient rounding",
                   "[unit][supnorm][disc][certified][foundation][geometry]",
                   float,
                   double,
                   long double) {
	SECTION("nearest") {
		RoundingModeGuard const guard{FE_TONEAREST};
		check_exact_disc_geometry<TestType>();
	}

	SECTION("upward") {
		RoundingModeGuard const guard{FE_UPWARD};
		check_exact_disc_geometry<TestType>();
	}

	SECTION("downward") {
		RoundingModeGuard const guard{FE_DOWNWARD};
		check_exact_disc_geometry<TestType>();
	}

	SECTION("toward zero") {
		RoundingModeGuard const guard{FE_TOWARDZERO};
		check_exact_disc_geometry<TestType>();
	}

	SECTION("typed precondition failures") {
		using Real = TestType;
		using Complex = std::complex<Real>;
		auto const nan = std::numeric_limits<Real>::quiet_NaN();
		auto const infinity = std::numeric_limits<Real>::infinity();
		for (auto center :
		     {Complex{nan, Real{0}}, Complex{Real{0}, nan},
		      Complex{infinity, Real{0}}, Complex{Real{0}, infinity}}) {
			auto result =
					polynomial::detail::closed_disc_contains_zero_exact(center, Real{1});
			REQUIRE_FALSE(result.has_value());
			CHECK(result.error() == polynomial::SupNormFailure::NonFiniteCenter);
		}
		for (auto radius : {Real{-1}, nan, infinity}) {
			auto result = polynomial::detail::closed_disc_contains_zero_exact(
					Complex{}, radius);
			REQUIRE_FALSE(result.has_value());
			CHECK(result.error() == polynomial::SupNormFailure::InvalidRadius);
		}
	}
}

TEMPLATE_TEST_CASE("Certified disc norm checks gradual underflow portably",
                   "[unit][supnorm][disc][certified][foundation][geometry]",
                   float,
                   double,
                   long double) {
	auto environment =
			polynomial::detail::validate_disc_norm_floating_environment<TestType>();
	REQUIRE(environment.has_value());
}

TEMPLATE_TEST_CASE("Magnitude and radial enclosures are exact-square verified",
                   "[unit][supnorm][disc][certified][foundation][geometry]",
                   float,
                   double,
                   long double) {
	using Real = TestType;
	auto magnitude = polynomial::detail::finite_complex_magnitude_enclosure(
			std::complex<Real>{Real{3}, Real{4}});
	REQUIRE(magnitude.has_value());
	CHECK(magnitude->lower_unchecked() == Real{5});
	CHECK(magnitude->upper_unchecked() == Real{5});

	auto radial = polynomial::detail::radial_boundary_point_enclosure(
			std::complex<Real>{Real{3}, Real{4}}, Real{1},
			polynomial::detail::RadialDirection::Outward);
	REQUIRE(radial.has_value());
	// Parse the mathematical decimals independently instead of first rounding
	// them to binary64 and then promoting them to a wider endpoint type.
	auto const expected_real = High{"3.6"};
	auto const expected_imaginary = High{"4.8"};
	CHECK(High{radial->real().lower_unchecked()} <= expected_real);
	CHECK(expected_real <= High{radial->real().upper_unchecked()});
	CHECK(High{radial->imaginary().lower_unchecked()} <= expected_imaginary);
	CHECK(expected_imaginary <= High{radial->imaginary().upper_unchecked()});

	auto axis = polynomial::detail::finite_complex_magnitude_enclosure(
			std::complex<Real>{Real{-0.01}, Real{0}});
	REQUIRE(axis.has_value());
	CHECK(axis->lower_unchecked() == Real{0.01});
	CHECK(axis->upper_unchecked() == Real{0.01});
}

TEMPLATE_TEST_CASE(
		"Positive disc distance uses an exact squared-gap lower bound",
		"[unit][supnorm][disc][certified][foundation][geometry]",
		float,
		double,
		long double) {
	using Real = TestType;
	using Complex = std::complex<Real>;
	auto const radius = std::nextafter(std::sqrt(Real{2}), Real{});
	auto near_tangent =
			polynomial::detail::positive_distance_from_origin_to_disc_enclosure(
					Complex{Real{1}, Real{1}}, radius);
	REQUIRE(near_tangent.has_value());
	CHECK(near_tangent->lower_unchecked() > Real{});
	CHECK(near_tangent->lower_unchecked() <= near_tangent->upper_unchecked());

	auto const denormal = std::numeric_limits<Real>::denorm_min();
	auto unrepresentable =
			polynomial::detail::positive_distance_from_origin_to_disc_enclosure(
					Complex{denormal, denormal}, denormal);
	REQUIRE_FALSE(unrepresentable.has_value());
	CHECK(unrepresentable.error() ==
	      polynomial::SupNormFailure::OutwardArithmeticFailure);
}

TEST_CASE("Integer recurrence parameters are enclosed without narrowing",
          "[unit][supnorm][disc][certified][foundation][geometry]") {
	constexpr auto integer = std::uint64_t{16'777'217};
	auto enclosure =
			polynomial::detail::nonnegative_index_interval<float>(integer);
	REQUIRE(enclosure.has_value());
	CHECK(static_cast<double>(enclosure->lower_unchecked()) <=
	      static_cast<double>(integer));
	CHECK(static_cast<double>(integer) <=
	      static_cast<double>(enclosure->upper_unchecked()));
	CHECK(enclosure->lower_unchecked() < enclosure->upper_unchecked());

	auto check_power_work = [](std::uint64_t exponent, std::size_t expected) {
		auto work = polynomial::detail::power_multiplication_work(exponent);
		REQUIRE(work.has_value());
		CHECK(*work == expected);
	};
	check_power_work(0, 0);
	check_power_work(1, 1);
	check_power_work(8, 4);
	check_power_work(13, 6);
	auto const maximum_int =
			static_cast<std::uint64_t>(std::numeric_limits<int>::max());
	check_power_work(maximum_int,
	                 static_cast<std::size_t>(std::popcount(maximum_int)) +
	                     static_cast<std::size_t>(std::bit_width(maximum_int)) -
	                     1);
	auto const signless_digits =
			static_cast<unsigned>(std::numeric_limits<int>::digits);
	auto const minimum_magnitude = std::uint64_t{1} << signless_digits;
	check_power_work(minimum_magnitude,
	                 static_cast<std::size_t>(signless_digits) + 1);
}
