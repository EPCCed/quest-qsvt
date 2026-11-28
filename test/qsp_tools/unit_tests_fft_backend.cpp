#include "config/eigen.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <functional>
#include <limits>
#include <numbers>
#include <numeric>
#include <ranges>
#include <span>
#include <vector>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <Eigen/Dense>
#include <unsupported/Eigen/FFT>

#include "dct.hpp"
#include "polynomial.hpp"

namespace {

template <typename Real>
using Complex = std::complex<Real>;

template <typename Real>
[[nodiscard]] constexpr auto tolerance_for(Complex<Real> expected) noexcept
		-> Real {
	return Real{4096} * std::numeric_limits<Real>::epsilon() *
	       std::max(Real{1}, std::abs(expected));
}

template <typename Real>
[[nodiscard]] auto direct_dft(std::span<Complex<Real> const> input,
                              bool inverse) -> std::vector<Complex<Real>> {
	auto const indices = std::views::iota(std::size_t{0}, input.size());
	auto result = std::vector<Complex<Real>>(input.size());
	auto const sign = inverse ? Real{1} : Real{-1};
	auto const angular_scale = sign * Real{2} * std::numbers::pi_v<Real> /
	                           static_cast<Real>(input.size());

	std::ranges::transform(indices, result.begin(), [&](std::size_t k) {
		auto const value = std::transform_reduce(
				input.begin(), input.end(), indices.begin(), Complex<Real>{},
				std::plus<>{}, [&](Complex<Real> sample, std::size_t n) {
					auto const phase =
							angular_scale * static_cast<Real>(k) * static_cast<Real>(n);
					return sample * std::exp(Complex<Real>{Real{0}, phase});
				});
		return inverse ? value / static_cast<Real>(input.size()) : value;
	});
	return result;
}

template <typename Real>
void check_close(std::span<Complex<Real> const> actual,
                 std::span<Complex<Real> const> expected) {
	REQUIRE(actual.size() == expected.size());
	auto const indices = std::views::iota(std::size_t{0}, actual.size());
	std::ranges::for_each(indices, [&](std::size_t index) {
		INFO("coefficient " << index);
		CHECK(std::abs(actual[index] - expected[index]) <=
		      tolerance_for(expected[index]));
	});
}

template <typename Scalar>
[[nodiscard]] auto direct_orthonormal_dct2(Eigen::VectorX<Scalar> const& input)
		-> Eigen::VectorX<Scalar> {
	using Real = typename Eigen::NumTraits<Scalar>::Real;
	auto result = Eigen::VectorX<Scalar>(input.size());
	auto const indices = std::views::iota(Eigen::Index{0}, input.size());
	auto const count = static_cast<Real>(input.size());

	std::ranges::for_each(indices, [&](Eigen::Index k) {
		auto const scale =
				k == 0 ? Real{1} / std::sqrt(count) : std::sqrt(Real{2} / count);
		auto const sum = std::transform_reduce(
				input.begin(), input.end(), indices.begin(), Scalar{}, std::plus<>{},
				[&](Scalar sample, Eigen::Index n) {
					auto const angle = std::numbers::pi_v<Real> *
			                       (static_cast<Real>(n) + Real{0x1p-1}) *
			                       static_cast<Real>(k) / count;
					return sample * std::cos(angle);
				});
		result[k] = scale * sum;
	});
	return result;
}

template <typename Scalar>
void check_close(Eigen::VectorX<Scalar> const& actual,
                 Eigen::VectorX<Scalar> const& expected) {
	using Real = typename Eigen::NumTraits<Scalar>::Real;
	REQUIRE(actual.size() == expected.size());
	auto const indices = std::views::iota(Eigen::Index{0}, actual.size());
	std::ranges::for_each(indices, [&](Eigen::Index index) {
		INFO("coefficient " << index);
		auto const scale =
				std::max(Real{1}, static_cast<Real>(std::abs(expected[index])));
		auto const tolerance =
				Real{4096} * std::numeric_limits<Real>::epsilon() * scale;
		CHECK(std::abs(actual[index] - expected[index]) <= tolerance);
	});
}

template <typename Scalar, std::size_t Size>
[[nodiscard]] auto to_eigen(std::array<Scalar, Size> const& values)
		-> Eigen::VectorX<Scalar> {
	using Vector = Eigen::VectorX<Scalar>;
	return Eigen::Map<Vector const>{values.data(),
	                                static_cast<Eigen::Index>(values.size())}
	    .eval();
}

template <typename Scalar, std::size_t LeftSize, std::size_t RightSize>
[[nodiscard]] constexpr auto direct_convolution(
		std::array<Scalar, LeftSize> const& left,
		std::array<Scalar, RightSize> const& right)
		-> std::array<Scalar, LeftSize + RightSize - 1> {
	auto result = std::array<Scalar, LeftSize + RightSize - 1>{};
	std::ranges::for_each(
			std::views::iota(std::size_t{0}, LeftSize), [&](std::size_t i) {
				std::ranges::for_each(
						std::views::iota(std::size_t{0}, RightSize),
						[&](std::size_t j) { result[i + j] += left[i] * right[j]; });
			});
	return result;
}

template <qsp_tools::polynomial::Basis Basis, typename Real>
void check_polynomial_convolution() {
	using Scalar = Complex<Real>;
	using Polynomial = qsp_tools::polynomial::Polynomial<Scalar, Basis>;

	auto const left_coefficients = std::array{
			Scalar{Real{0x1p-1}, Real{-0x1p-2}},
			Scalar{Real{-0x1.8p-1}, Real{0x1p-3}}, Scalar{Real{0x1p+0}, Real{0x1p-1}},
			Scalar{Real{-0x1p-3}, Real{-0x1.8p-2}}};
	auto const right_coefficients =
			std::array{Scalar{Real{0x1.8p-1}, Real{0x1p-2}},
	               Scalar{Real{-0x1p-1}, Real{0x1.8p-2}},
	               Scalar{Real{0x1p-2}, Real{-0x1p-1}}};
	auto const expected =
			direct_convolution(left_coefficients, right_coefficients);

	constexpr int left_offset =
			Basis == qsp_tools::polynomial::Basis::Laurent ? -2 : 0;
	constexpr int right_offset =
			Basis == qsp_tools::polynomial::Basis::Laurent ? 1 : 0;
	auto const left = Polynomial{to_eigen(left_coefficients), left_offset};
	auto const right = Polynomial{to_eigen(right_coefficients), right_offset};
	auto const product = qsp_tools::polynomial::multiply(left, right);

	REQUIRE(product.has_value());
	CHECK(product->offset() == left_offset + right_offset);
	REQUIRE(product->size() == static_cast<int>(expected.size()));
	std::ranges::for_each(
			std::views::iota(std::size_t{0}, expected.size()),
			[&](std::size_t index) {
				INFO("coefficient " << index);
				auto const actual =
						product->coeffs_dense()[static_cast<Eigen::Index>(index)];
				CHECK(std::abs(actual - expected[index]) <=
		          tolerance_for(expected[index]));
			});
}

}  // namespace

TEMPLATE_TEST_CASE(
		"Configured Eigen FFT has the mathematical forward sign and "
		"normalized inverse",
		"[unit][fft][backend][oracle]",
		float,
		double,
		long double) {
	using Real = TestType;
	using Scalar = Complex<Real>;
	auto const input = std::vector<Scalar>{Scalar{Real{0x1p-1}, Real{-0x1p-2}},
	                                       Scalar{Real{-0x1.8p-1}, Real{0x1p-3}},
	                                       Scalar{Real{0x1p+0}, Real{0x1p-1}},
	                                       Scalar{Real{-0x1p-3}, Real{-0x1.8p-2}},
	                                       Scalar{Real{0x1p-2}, Real{0x1.8p-1}}};
	auto const expected_spectrum = direct_dft<Real>(input, false);
	auto const expected_inverse = direct_dft<Real>(expected_spectrum, true);

	auto spectrum = std::vector<Scalar>{};
	auto inverse = std::vector<Scalar>{};
	auto roundtrip = std::vector<Scalar>{};
	auto forward_fft = Eigen::FFT<Real>{};
	auto inverse_fft = Eigen::FFT<Real>{};
	auto roundtrip_fft = Eigen::FFT<Real>{};
	forward_fft.fwd(spectrum, input);
	inverse_fft.inv(inverse, expected_spectrum);
	roundtrip_fft.inv(roundtrip, spectrum);

	check_close<Real>(spectrum, expected_spectrum);
	check_close<Real>(inverse, expected_inverse);
	check_close<Real>(expected_inverse, input);
	check_close<Real>(roundtrip, input);
}

TEMPLATE_TEST_CASE("DCT-II matches independent orthonormal cosine sums",
                   "[unit][fft][backend][dct][oracle]",
                   float,
                   double,
                   long double) {
	using Real = TestType;
	using Scalar = Complex<Real>;
	auto const real_values = std::array{
			Real{0x1p-1}, Real{-0x1.8p-1}, Real{0x1p+0}, Real{-0x1p-3}, Real{0x1p-2}};
	auto const complex_values = std::array{Scalar{Real{0x1p-1}, Real{-0x1p-2}},
	                                       Scalar{Real{-0x1.8p-1}, Real{0x1p-3}},
	                                       Scalar{Real{0x1p+0}, Real{0x1p-1}},
	                                       Scalar{Real{-0x1p-3}, Real{-0x1.8p-2}},
	                                       Scalar{Real{0x1p-2}, Real{0x1.8p-1}}};
	auto const real_input = to_eigen(real_values);
	auto const complex_input = to_eigen(complex_values);

	check_close(utils::transform::dct2(real_input),
	            direct_orthonormal_dct2(real_input));
	check_close(utils::transform::dct2(complex_input),
	            direct_orthonormal_dct2(complex_input));
}

TEMPLATE_TEST_CASE("Complex polynomial FFT products match direct convolution",
                   "[unit][fft][backend][polynomial][oracle]",
                   float,
                   double,
                   long double) {
	using Real = TestType;
	check_polynomial_convolution<qsp_tools::polynomial::Basis::Monomial, Real>();
	check_polynomial_convolution<qsp_tools::polynomial::Basis::Laurent, Real>();
}
