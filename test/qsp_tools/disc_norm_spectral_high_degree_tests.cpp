#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include <boost/multiprecision/cpp_dec_float.hpp>
#include <catch2/catch_test_macros.hpp>

#include "disc_norm_spectral.hpp"

namespace {

namespace polynomial = qsp_tools::polynomial;
namespace spectral = qsp_tools::polynomial::detail::spectral;

using High = boost::multiprecision::cpp_dec_float_100;

struct HighComplex {
	High real{};
	High imaginary{};
};

[[nodiscard]] auto add(HighComplex const& left, HighComplex const& right)
		-> HighComplex {
	return {left.real + right.real, left.imaginary + right.imaginary};
}

[[nodiscard]] auto multiply(HighComplex const& left, HighComplex const& right)
		-> HighComplex {
	return {(left.real * right.real) - (left.imaginary * right.imaginary),
	        (left.real * right.imaginary) + (left.imaginary * right.real)};
}

[[nodiscard]] auto direct_dft(
		std::span<std::complex<double> const> coefficients,
		std::size_t grid_index,
		std::size_t grid_size,
		bool derivative) -> HighComplex {
	auto const pi = High{"3.1415926535897932384626433832795028841971693993751"};
	auto result = HighComplex{};
	for (auto exponent = std::size_t{}; exponent < coefficients.size();
	     ++exponent) {
		if (coefficients[exponent] == std::complex<double>{}) {
			continue;
		}
		auto const theta =
				High{2} * pi * High{grid_index} * High{exponent} / High{grid_size};
		auto factor = HighComplex{cos(theta), sin(theta)};
		if (derivative) {
			factor = {-High{exponent} * factor.imaginary,
			          High{exponent} * factor.real};
		}
		auto const coefficient = HighComplex{High{coefficients[exponent].real()},
		                                     High{coefficients[exponent].imag()}};
		result = add(result, multiply(coefficient, factor));
	}
	return result;
}

template <typename Real>
[[nodiscard]] auto same_rectangle(
		polynomial::ComplexRectangle<Real> const& left,
		polynomial::ComplexRectangle<Real> const& right) -> bool {
	return left.real().lower_unchecked() == right.real().lower_unchecked() &&
	       left.real().upper_unchecked() == right.real().upper_unchecked() &&
	       left.imaginary().lower_unchecked() ==
	           right.imaginary().lower_unchecked() &&
	       left.imaginary().upper_unchecked() ==
	           right.imaginary().upper_unchecked();
}

template <typename Real>
[[nodiscard]] auto contains(polynomial::ComplexRectangle<Real> const& rectangle,
                            HighComplex const& value) -> bool {
	return High{rectangle.real().lower_unchecked()} <= value.real &&
	       value.real <= High{rectangle.real().upper_unchecked()} &&
	       High{rectangle.imaginary().lower_unchecked()} <= value.imaginary &&
	       value.imaginary <= High{rectangle.imaginary().upper_unchecked()};
}

template <typename Real>
auto check_narrow(polynomial::ComplexRectangle<Real> const& rectangle,
                  HighComplex const& reference) -> void {
	REQUIRE(std::isfinite(rectangle.real().lower_unchecked()));
	REQUIRE(std::isfinite(rectangle.real().upper_unchecked()));
	REQUIRE(std::isfinite(rectangle.imaginary().lower_unchecked()));
	REQUIRE(std::isfinite(rectangle.imaginary().upper_unchecked()));
	auto const real_scale = High{abs(reference.real)};
	auto const imaginary_scale = High{abs(reference.imaginary)};
	auto const scale = std::max({High{1}, real_scale, imaginary_scale});
	CHECK(High{rectangle.real().width()} <= High{"1e-9"} * scale);
	CHECK(High{rectangle.imaginary().width()} <= High{"1e-9"} * scale);
}

template <typename Prepared>
auto check_all_equal(Prepared const& first, Prepared const& second) -> void {
	REQUIRE(first.bundle().template values<0>().size() ==
	        second.bundle().template values<0>().size());
	for (auto index = std::size_t{};
	     index < first.bundle().template values<0>().size(); ++index) {
		CAPTURE(index);
		CHECK(same_rectangle(first.bundle().template values<0>()[index],
		                     second.bundle().template values<0>()[index]));
		CHECK(same_rectangle(first.bundle().template values<1>()[index],
		                     second.bundle().template values<1>()[index]));
	}
}

template <typename Accounting>
auto check_memory(Accounting const& accounting,
                  std::size_t coefficient_count,
                  std::size_t grid_size) -> void {
	auto const rectangle_bytes = sizeof(polynomial::ComplexRectangle<double>);
	auto const prepared_bytes = coefficient_count * rectangle_bytes;
	auto const fft_bytes = 2 * grid_size * rectangle_bytes;
	auto const twiddle_bytes = (grid_size / 2) * rectangle_bytes;
	CHECK(accounting.prepared_coefficient_bytes == prepared_bytes);
	CHECK(accounting.fft_buffer_bytes == fft_bytes);
	CHECK(accounting.twiddle_table_bytes == twiddle_bytes);
	CHECK(accounting.logical_workspace_peak_bytes ==
	      prepared_bytes + fft_bytes + twiddle_bytes);
}

}  // namespace

TEST_CASE(
		"Degree two thousand spectral preparation is deterministic and narrow",
		"[unit][supnorm][disc][spectral][high-degree][2000]") {
	using Complex = std::complex<double>;
	auto coefficients = std::vector<Complex>(2001, Complex{1.0, 0.0});
	auto const grid_size = std::size_t{8192};
	auto first = spectral::prepare_signed_spectrum<double>(
			coefficients, 0, grid_size, spectral::Limits{});
	auto second = spectral::prepare_signed_spectrum<double>(
			coefficients, 0, grid_size, spectral::Limits{});
	REQUIRE(first.has_value());
	REQUIRE(second.has_value());
	CHECK(first->accounting() == second->accounting());
	CHECK(first->accounting().fft_twiddles == 4096);
	CHECK(first->accounting().fft_butterflies == 106496);
	CHECK(first->accounting().total_work_units == 112593);
	check_memory(first->accounting(), coefficients.size(), grid_size);
	auto preflight = spectral::preflight_signed_spectrum<double>(
			coefficients.size(), 0, grid_size, spectral::Limits{});
	REQUIRE(preflight.has_value());
	CHECK(*preflight == first->accounting());
	CHECK(first->bundle().template values<0>()[0].real().contains(2001.0));
	CHECK(first->bundle().template values<0>()[0].imaginary().contains(0.0));
	CHECK(first->bundle().template values<1>()[0].real().contains(0.0));
	CHECK(
			first->bundle().template values<1>()[0].imaginary().contains(2001000.0));
	auto const p_reference = direct_dft(coefficients, 1, grid_size, false);
	auto const d1_reference = direct_dft(coefficients, 1, grid_size, true);
	CHECK(contains(first->bundle().template values<0>()[1], p_reference));
	CHECK(contains(first->bundle().template values<1>()[1], d1_reference));
	check_narrow(first->bundle().template values<0>()[1], p_reference);
	check_narrow(first->bundle().template values<1>()[1], d1_reference);
	check_all_equal(*first, *second);
}

TEST_CASE("Degree eight thousand one hundred five bundled FFT has exact work",
          "[unit][supnorm][disc][spectral][high-degree][8105]") {
	using Complex = std::complex<double>;
	auto coefficients = std::vector<Complex>(8106);
	for (auto term = std::size_t{}; term <= 1621; ++term) {
		coefficients[5 * term] = Complex{(term % 2 == 0) ? 1.0 : -1.0, 0.0};
	}
	auto const grid_size = std::size_t{32768};
	auto first = spectral::prepare_signed_spectrum<double>(
			coefficients, 0, grid_size, spectral::Limits{});
	auto second = spectral::prepare_signed_spectrum<double>(
			coefficients, 0, grid_size, spectral::Limits{});
	REQUIRE(first.has_value());
	REQUIRE(second.has_value());
	CHECK(first->accounting() == second->accounting());
	CHECK(first->accounting().fft_twiddles == 16384);
	CHECK(first->accounting().fft_butterflies == 491520);
	CHECK(first->accounting().total_work_units == 516010);
	check_memory(first->accounting(), coefficients.size(), grid_size);
	auto preflight = spectral::preflight_signed_spectrum<double>(
			coefficients.size(), 0, grid_size, spectral::Limits{});
	REQUIRE(preflight.has_value());
	CHECK(*preflight == first->accounting());
	CHECK(first->bundle().template values<0>()[0].real().contains(0.0));
	CHECK(first->bundle().template values<0>()[0].imaginary().contains(0.0));
	CHECK(first->bundle().template values<1>()[0].real().contains(0.0));
	CHECK(first->bundle().template values<1>()[0].imaginary().contains(-4055.0));
	auto const p_reference = direct_dft(coefficients, 1, grid_size, false);
	auto const d1_reference = direct_dft(coefficients, 1, grid_size, true);
	CHECK(contains(first->bundle().template values<0>()[1], p_reference));
	CHECK(contains(first->bundle().template values<1>()[1], d1_reference));
	check_narrow(first->bundle().template values<0>()[1], p_reference);
	check_narrow(first->bundle().template values<1>()[1], d1_reference);
	check_all_equal(*first, *second);
}
