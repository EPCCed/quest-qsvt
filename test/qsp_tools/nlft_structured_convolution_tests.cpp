#include <algorithm>
#include <array>
#include <complex>
#include <cstddef>
#include <expected>
#include <limits>
#include <map>
#include <ranges>
#include <string_view>
#include <utility>
#include <vector>

#include <boost/multiprecision/cpp_bin_float.hpp>
#include <boost/multiprecision/cpp_complex.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <unsupported/Eigen/FFT>

#include "detail/nlft_structured_convolution.hpp"

namespace polynomial = qsp_tools::polynomial;
namespace nlft_detail = qsp_tools::nlft::details;

namespace {

using HighReal = boost::multiprecision::cpp_bin_float_100;
using HighComplex = boost::multiprecision::cpp_complex_100;
using HighPolynomial = std::map<int, HighComplex>;
using HighPair = std::array<HighPolynomial, 2>;

template <typename Scalar>
using LaurentPolynomial =
		polynomial::Polynomial<Scalar, polynomial::Basis::Laurent>;

template <typename Real>
[[nodiscard]] constexpr auto as_real(long double value) -> Real {
	return static_cast<Real>(value);
}

template <typename Real>
struct TestLane {
	using Scalar = std::complex<Real>;

	TestLane() { fft_engine.SetFlag(Eigen::FFT<Real>::Unscaled); }

	[[nodiscard]] auto fft() noexcept -> Eigen::FFT<Real>& { return fft_engine; }

	[[nodiscard]] auto resize_buffers(std::size_t size)
			-> std::expected<void, polynomial::PolynomialError> {
		if (size == 0U ||
		    size > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
			return std::unexpected(polynomial::PolynomialError::InvalidArgument);
		}
		try {
			std::ranges::for_each(storage,
			                      [size](auto& buffer) { buffer.resize(size); });
			return {};
		} catch (std::bad_alloc const&) {
			return std::unexpected(polynomial::PolynomialError::AllocationFailure);
		}
	}

	[[nodiscard]] auto buffers() noexcept -> std::array<std::vector<Scalar>, 4>& {
		return storage;
	}

	Eigen::FFT<Real> fft_engine;
	std::array<std::vector<Scalar>, 4> storage;
};

struct CountingObserver {
	auto on_forward_transform() noexcept -> void { ++forward; }
	auto on_inverse_transform() noexcept -> void { ++inverse; }

	std::size_t forward = 0;
	std::size_t inverse = 0;
};

template <typename Scalar>
[[nodiscard]] auto high(Scalar const& value) -> HighComplex {
	return {HighReal{value.real()}, HighReal{value.imag()}};
}

template <typename Scalar>
[[nodiscard]] auto coefficients(LaurentPolynomial<Scalar> const& value)
		-> HighPolynomial {
	auto result = HighPolynomial{};
	auto const [first, last] = value.allocated_range();
	for (auto exponent = first; exponent <= last; ++exponent) {
		result.emplace(exponent, high(std::as_const(value).at(exponent)));
	}
	return result;
}

[[nodiscard]] auto conjugated(HighPolynomial const& value) -> HighPolynomial {
	auto result = HighPolynomial{};
	std::ranges::for_each(value, [&result](auto const& coefficient) {
		auto const& [exponent, scalar] = coefficient;
		result.emplace(-exponent, HighComplex{scalar.real(), -scalar.imag()});
	});
	return result;
}

[[nodiscard]] auto sharp(HighPolynomial const& value) -> HighPolynomial {
	REQUIRE_FALSE(value.empty());
	auto const first = value.begin()->first;
	auto const last = value.rbegin()->first;
	auto const shift = first == last || first >= 0
	                       ? static_cast<long long>(last) + 1
	                       : static_cast<long long>(last) - first + 1;
	auto result = HighPolynomial{};
	std::ranges::for_each(value, [&result, shift](auto const& coefficient) {
		auto const& [exponent, scalar] = coefficient;
		result.emplace(static_cast<int>(-static_cast<long long>(exponent) + shift),
		               HighComplex{scalar.real(), -scalar.imag()});
	});
	return result;
}

[[nodiscard]] auto convolve(HighPolynomial const& lhs,
                            HighPolynomial const& rhs) -> HighPolynomial {
	auto result = HighPolynomial{};
	for (auto const& [left_exponent, left] : lhs) {
		for (auto const& [right_exponent, right] : rhs) {
			result[left_exponent + right_exponent] += left * right;
		}
	}
	return result;
}

template <int RightSign>
[[nodiscard]] auto combine(HighPolynomial const& lhs, HighPolynomial const& rhs)
		-> HighPolynomial {
	static_assert(RightSign == -1 || RightSign == 1);
	auto const first = std::min(lhs.begin()->first, rhs.begin()->first);
	auto const last = std::max(lhs.rbegin()->first, rhs.rbegin()->first);
	auto result = HighPolynomial{};
	for (auto exponent = first; exponent <= last; ++exponent) {
		auto const left = lhs.contains(exponent) ? lhs.at(exponent) : HighComplex{};
		auto const right =
				rhs.contains(exponent) ? rhs.at(exponent) : HighComplex{};
		result.emplace(exponent, left + HighReal{RightSign} * right);
	}
	return result;
}

template <typename Scalar>
[[nodiscard]] auto forward_reference(
		std::array<LaurentPolynomial<Scalar>, 4> const& input) -> HighPair {
	auto const a_left = coefficients(input[0]);
	auto const b_left = coefficients(input[1]);
	auto const a_right = coefficients(input[2]);
	auto const b_right = coefficients(input[3]);
	return {
			combine<-1>(convolve(a_left, a_right),
	                convolve(b_left, conjugated(b_right))),
			combine<1>(convolve(a_left, b_right),
	               convolve(b_left, conjugated(a_right))),
	};
}

template <typename Scalar>
[[nodiscard]] auto midpoint_reference(
		std::array<LaurentPolynomial<Scalar>, 4> const& input) -> HighPair {
	auto const eta = coefficients(input[0]);
	auto const xi = coefficients(input[1]);
	auto const a_star = coefficients(input[2]);
	auto const b = coefficients(input[3]);
	return {
			combine<1>(convolve(conjugated(eta), a_star),
	               convolve(conjugated(xi), b)),
			combine<-1>(convolve(eta, b), convolve(xi, a_star)),
	};
}

template <typename Scalar>
[[nodiscard]] auto output_reference(
		std::array<LaurentPolynomial<Scalar>, 4> const& input) -> HighPair {
	auto const eta_up = coefficients(input[0]);
	auto const xi_up = coefficients(input[1]);
	auto const xi_down = coefficients(input[2]);
	auto const eta_down = coefficients(input[3]);
	return {
			combine<1>(convolve(sharp(eta_up), xi_down), convolve(xi_up, eta_down)),
			combine<-1>(convolve(eta_up, eta_down), convolve(sharp(xi_up), xi_down)),
	};
}

[[nodiscard]] auto selected(HighPolynomial const& raw,
                            nlft_detail::OutputWindow const& window)
		-> HighPolynomial {
	auto result = HighPolynomial{};
	for (auto exponent = window.first; exponent <= window.last; ++exponent) {
		auto const source = static_cast<long long>(exponent) - window.shift;
		auto const found = source >= std::numeric_limits<int>::min() &&
		                           source <= std::numeric_limits<int>::max()
		                       ? raw.find(static_cast<int>(source))
		                       : raw.end();
		result.emplace(exponent,
		               found == raw.end() ? HighComplex{} : found->second);
	}
	return result;
}

template <typename Real>
auto check_polynomial(LaurentPolynomial<std::complex<Real>> const& actual,
                      HighPolynomial const& expected) -> void {
	REQUIRE_FALSE(expected.empty());
	CHECK(actual.allocated_range() ==
	      std::pair{expected.begin()->first, expected.rbegin()->first});
	CHECK(actual.coeffs_dense().allFinite());
	auto const tolerance_scale =
			HighReal{8192} * HighReal{std::numeric_limits<Real>::epsilon()};
	for (auto const& [exponent, reference] : expected) {
		auto const observed = high(std::as_const(actual).at(exponent));
		auto const tolerance = tolerance_scale * (HighReal{1} + abs(reference));
		INFO("exponent=" << exponent);
		CHECK(abs(observed - reference) <= tolerance);
	}
}

template <typename Real>
[[nodiscard]] auto non_dyadic_forward_inputs()
		-> std::array<LaurentPolynomial<std::complex<Real>>, 4> {
	using Scalar = std::complex<Real>;
	return {
			LaurentPolynomial<Scalar>(
					{Scalar{as_real<Real>(0.3L), as_real<Real>(-0.2L)},
	         Scalar{as_real<Real>(-0.17L), as_real<Real>(0.11L)},
	         Scalar{as_real<Real>(0.07L), as_real<Real>(0.19L)}},
					-3),
			LaurentPolynomial<Scalar>(
					{Scalar{as_real<Real>(-0.23L), as_real<Real>(0.13L)},
	         Scalar{as_real<Real>(0.31L), as_real<Real>(-0.29L)}},
					2),
			LaurentPolynomial<Scalar>(
					{Scalar{as_real<Real>(0.41L), as_real<Real>(0.09L)},
	         Scalar{as_real<Real>(-0.37L), as_real<Real>(0.21L)}},
					-1),
			LaurentPolynomial<Scalar>(
					{Scalar{as_real<Real>(-0.16L), as_real<Real>(-0.27L)},
	         Scalar{as_real<Real>(0.12L), as_real<Real>(0.33L)},
	         Scalar{as_real<Real>(0.28L), as_real<Real>(-0.14L)}},
					4),
	};
}

}  // namespace

TEMPLATE_TEST_CASE(
		"Structured forward composition matches direct Laurent convolution",
		"[unit][nlft][structured][oracle]",
		float,
		double,
		long double) {
	using Real = TestType;
	auto const input = non_dyadic_forward_inputs<Real>();
	auto lane = TestLane<Real>{};
	auto observer = CountingObserver{};

	auto const result =
			nlft_detail::structured_convolution<nlft_detail::ForwardCompose>(
					lane, input, nlft_detail::FullOutputSupport{}, observer);

	REQUIRE(result.has_value());
	auto const expected = forward_reference(input);
	check_polynomial(result->outputs[0], expected[0]);
	check_polynomial(result->outputs[1], expected[1]);
	CHECK(result->evidence.fft_length == 8U);
	CHECK(result->evidence.transforms == nlft_detail::TransformCounts{4U, 2U});
	CHECK(observer.forward == 4U);
	CHECK(observer.inverse == 2U);
}

TEMPLATE_TEST_CASE(
		"Structured midpoint applies Eq. 39 shift before exact cropping",
		"[unit][nlft][structured][oracle][crop]",
		float,
		double,
		long double) {
	using Real = TestType;
	using Scalar = std::complex<Real>;
	auto const input = std::array{
			LaurentPolynomial<Scalar>(
					{Scalar{as_real<Real>(0.73L), as_real<Real>(-0.11L)},
	         Scalar{as_real<Real>(-0.21L), as_real<Real>(0.08L)},
	         Scalar{as_real<Real>(0.09L), as_real<Real>(0.17L)}},
					0),
			LaurentPolynomial<Scalar>(
					{Scalar{as_real<Real>(-0.27L), as_real<Real>(0.14L)},
	         Scalar{as_real<Real>(0.18L), as_real<Real>(-0.31L)},
	         Scalar{as_real<Real>(0.06L), as_real<Real>(0.22L)}},
					0),
			LaurentPolynomial<Scalar>(
					{Scalar{as_real<Real>(0.62L), as_real<Real>(0.05L)},
	         Scalar{as_real<Real>(-0.14L), as_real<Real>(0.12L)},
	         Scalar{as_real<Real>(0.08L), as_real<Real>(-0.19L)},
	         Scalar{as_real<Real>(0.04L), as_real<Real>(0.07L)},
	         Scalar{as_real<Real>(-0.03L), as_real<Real>(0.02L)}},
					0),
			LaurentPolynomial<Scalar>(
					{Scalar{as_real<Real>(-0.15L), as_real<Real>(0.23L)},
	         Scalar{as_real<Real>(0.19L), as_real<Real>(-0.07L)},
	         Scalar{as_real<Real>(0.11L), as_real<Real>(0.13L)},
	         Scalar{as_real<Real>(-0.05L), as_real<Real>(-0.09L)},
	         Scalar{as_real<Real>(0.02L), as_real<Real>(0.04L)}},
					0),
	};
	constexpr auto split = 3;
	constexpr auto remaining = 2;
	auto const support = nlft_detail::CroppedOutputSupport{
			.outputs = {nlft_detail::OutputWindow{0, remaining - 1, 0},
	                nlft_detail::OutputWindow{0, remaining - 1, -split}}};
	auto lane = TestLane<Real>{};
	auto observer = CountingObserver{};

	auto const result =
			nlft_detail::structured_convolution<nlft_detail::InverseMidpoint>(
					lane, input, support, observer);

	REQUIRE(result.has_value());
	auto const raw = midpoint_reference(input);
	check_polynomial(result->outputs[0], selected(raw[0], support.outputs[0]));
	check_polynomial(result->outputs[1], selected(raw[1], support.outputs[1]));
	CHECK(result->evidence.transforms == nlft_detail::TransformCounts{4U, 2U});
}

TEMPLATE_TEST_CASE(
		"Structured output composition preserves singleton sharp support",
		"[unit][nlft][structured][sharp][singleton]",
		float,
		double,
		long double) {
	using Real = TestType;
	using Scalar = std::complex<Real>;
	auto const input = std::array{
			LaurentPolynomial<Scalar>(
					{Scalar{as_real<Real>(0.7L), as_real<Real>(-0.2L)}}, -7),
			LaurentPolynomial<Scalar>(
					{Scalar{as_real<Real>(-0.3L), as_real<Real>(0.4L)}}, 4),
			LaurentPolynomial<Scalar>(
					{Scalar{as_real<Real>(0.2L), as_real<Real>(0.1L)}}, 0),
			LaurentPolynomial<Scalar>(
					{Scalar{as_real<Real>(0.9L), as_real<Real>(-0.05L)}}, 0),
	};
	auto lane = TestLane<Real>{};
	auto observer = CountingObserver{};

	auto const result =
			nlft_detail::structured_convolution<nlft_detail::InverseOutput>(
					lane, input, nlft_detail::FullOutputSupport{}, observer);

	REQUIRE(result.has_value());
	auto const expected = output_reference(input);
	check_polynomial(result->outputs[0], expected[0]);
	check_polynomial(result->outputs[1], expected[1]);
	CHECK(result->outputs[0].allocated_range() == std::pair{1, 4});
	CHECK(result->outputs[1].allocated_range() == std::pair{-7, 1});
	CHECK(result->evidence.fft_length == 16U);
}

TEMPLATE_TEST_CASE(
		"Structured sharp phases remain accurate at catalog transform size",
		"[unit][nlft][structured][sharp][catalog]",
		float,
		double,
		long double) {
	using Real = TestType;
	using Scalar = std::complex<Real>;
	using Laurent = LaurentPolynomial<Scalar>;
	constexpr auto coefficient_count = Eigen::Index{8105};
	typename Laurent::Vec eta_values = Laurent::Vec::Zero(coefficient_count);
	typename Laurent::Vec xi_values = Laurent::Vec::Zero(coefficient_count);
	for (auto index = Eigen::Index{0}; index < coefficient_count; index += 257) {
		eta_values[index] = Scalar{as_real<Real>(0.17L), as_real<Real>(-0.09L)};
		xi_values[index] = Scalar{as_real<Real>(-0.11L), as_real<Real>(0.13L)};
	}
	eta_values[coefficient_count - 1] =
			Scalar{as_real<Real>(0.07L), as_real<Real>(0.05L)};
	xi_values[coefficient_count - 1] =
			Scalar{as_real<Real>(-0.03L), as_real<Real>(0.04L)};
	auto const input = std::array{
			Laurent{std::move(eta_values), 0},
			Laurent{std::move(xi_values), 0},
			Laurent({Scalar{as_real<Real>(0.2L), as_real<Real>(0.1L)}}, 0),
			Laurent({Scalar{as_real<Real>(0.9L), as_real<Real>(-0.05L)}}, 0),
	};
	auto lane = TestLane<Real>{};
	auto observer = CountingObserver{};

	auto const result =
			nlft_detail::structured_convolution<nlft_detail::InverseOutput>(
					lane, input, nlft_detail::FullOutputSupport{}, observer);

	REQUIRE(result.has_value());
	auto const expected = output_reference(input);
	check_polynomial(result->outputs[0], expected[0]);
	check_polynomial(result->outputs[1], expected[1]);
	CHECK(result->outputs[0].allocated_range() == std::pair{0, 8105});
	CHECK(result->outputs[1].allocated_range() == std::pair{0, 8105});
	CHECK(result->evidence.fft_length == 8192U);
	CHECK(observer.forward == 4U);
	CHECK(observer.inverse == 2U);
}

TEST_CASE("Structured composition keeps cancellation in the allocated result",
          "[unit][nlft][structured][cancellation][support]") {
	using Scalar = std::complex<double>;
	auto const repeated =
			LaurentPolynomial<Scalar>({Scalar{0.31, -0.22}, Scalar{-0.17, 0.09}}, 2);
	auto const symmetric = LaurentPolynomial<Scalar>(
			{Scalar{0.2, 0.0}, Scalar{-0.4, 0.0}, Scalar{0.2, 0.0}}, -1);
	auto const input = std::array{repeated, repeated, symmetric, symmetric};
	auto lane = TestLane<double>{};
	auto observer = CountingObserver{};

	auto const result =
			nlft_detail::structured_convolution<nlft_detail::ForwardCompose>(
					lane, input, nlft_detail::FullOutputSupport{}, observer);

	REQUIRE(result.has_value());
	CHECK(result->outputs[0].allocated_range() == std::pair{1, 4});
	CHECK(result->outputs[0].size() == 4);
	CHECK(result->outputs[0].coeffs_dense().isZero(0.0));
	CHECK(result->evidence.fft_length == 4U);
}

TEST_CASE(
		"Structured composition rejects overflowing product support before FFT",
		"[unit][nlft][structured][support][overflow]") {
	using Scalar = std::complex<double>;
	auto const high = LaurentPolynomial<Scalar>({Scalar{1.0, 0.0}},
	                                            std::numeric_limits<int>::max());
	auto const one = LaurentPolynomial<Scalar>({Scalar{1.0, 0.0}}, 1);
	auto const input = std::array{high, high, one, one};
	auto lane = TestLane<double>{};
	auto observer = CountingObserver{};

	auto const result =
			nlft_detail::structured_convolution<nlft_detail::ForwardCompose>(
					lane, input, nlft_detail::FullOutputSupport{}, observer);

	REQUIRE_FALSE(result.has_value());
	CHECK(result.error() == polynomial::PolynomialError::ExponentRangeOverflow);
	CHECK(observer.forward == 0U);
	CHECK(observer.inverse == 0U);
}
