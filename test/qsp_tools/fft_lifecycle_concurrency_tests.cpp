#include "config/eigen.hpp"

#include <catch2/catch_test_macros.hpp>

#if defined(EIGEN_FFTW_DEFAULT)

#include <algorithm>
#include <barrier>
#include <complex>
#include <cstddef>
#include <expected>
#include <future>
#include <iterator>
#include <ranges>
#include <type_traits>
#include <utility>
#include <vector>

#include <Eigen/Eigen>

#include "dct.hpp"
#include "nlft.hpp"
#include "polynomial.hpp"
#include "weiss.hpp"

namespace {

using Real = double;
using Scalar = std::complex<Real>;
using Laurent = qsp_tools::polynomial::Laurent<Scalar>;

constexpr auto repetitions = std::size_t{4};

struct DctResult final {
	Eigen::VectorX<Real> transformed;
	Eigen::VectorX<Real> recovered;
};

[[nodiscard]] auto dct_input() -> Eigen::VectorX<Real> {
	auto values = Eigen::VectorX<Real>(64);
	for (auto index = Eigen::Index{}; index < values.size(); ++index) {
		values[index] = static_cast<Real>((5 * index) % 13 - 6) * Real{0x1p-4};
	}
	return values;
}

[[nodiscard]] auto polynomial_input(Eigen::Index count,
                                    int real_stride,
                                    int imaginary_stride,
                                    int offset) -> Laurent {
	auto coefficients = Eigen::VectorX<Scalar>(count);
	for (auto index = Eigen::Index{}; index < count; ++index) {
		auto const real = static_cast<Real>((real_stride * index) % 11 - 5);
		auto const imaginary =
				static_cast<Real>((imaginary_stride * index) % 9 - 4);
		coefficients[index] = Scalar{real * Real{0x1p-7}, imaginary * Real{0x1p-8}};
	}
	return Laurent{std::move(coefficients), offset};
}

[[nodiscard]] auto interpolation_points() -> Eigen::VectorX<Scalar> {
	auto points = Eigen::VectorX<Scalar>(64);
	for (auto index = Eigen::Index{}; index < points.size(); ++index) {
		auto const real = static_cast<Real>((3 * index) % 17 - 8);
		auto const imaginary = static_cast<Real>((7 * index) % 15 - 7);
		points[index] = Scalar{real * Real{0x1p-6}, imaginary * Real{0x1p-7}};
	}
	return points;
}

[[nodiscard]] auto reflection_coefficients() -> std::vector<Scalar> {
	// This is the smallest count above the frozen forward serial-work cutoff,
	// so the public root constructs, executes, and destroys a prepared FFT lane.
	auto values = std::vector<Scalar>(2049, Scalar{});
	values.front() = Scalar{Real{0x1p-5}, Real{-0x1p-6}};
	values[1024] = Scalar{Real{-0x1p-6}, Real{0x1p-7}};
	values.back() = Scalar{Real{0x1p-7}, Real{0x1p-8}};
	return values;
}

template <typename Operation>
[[nodiscard]] auto repeat(Operation operation) {
	using Result = std::invoke_result_t<Operation&>;
	auto results = std::vector<Result>{};
	results.reserve(repetitions);
	std::ranges::generate_n(std::back_inserter(results), repetitions, operation);
	return results;
}

auto check_exact(Eigen::VectorX<Real> const& actual,
                 Eigen::VectorX<Real> const& expected) -> void {
	REQUIRE(actual.size() == expected.size());
	CHECK((actual.array() == expected.array()).all());
}

auto check_exact(Laurent const& actual, Laurent const& expected) -> void {
	REQUIRE(actual.offset() == expected.offset());
	REQUIRE(actual.size() == expected.size());
	CHECK(
			(actual.coeffs_dense().array() == expected.coeffs_dense().array()).all());
}

}  // namespace

TEST_CASE(
		"Concurrent project FFTW paths share one plan-lifecycle authority without "
		"changing deterministic results",
		"[unit][fft][backend][fftw][lifecycle][concurrent]") {
	auto const dct_values = dct_input();
	auto const run_dct = [&] {
		auto transformed = utils::transform::dct2(dct_values);
		return DctResult{.transformed = transformed,
		                 .recovered = utils::transform::dct3(transformed)};
	};
	auto const expected_dct = run_dct();

	auto const left = polynomial_input(33, 3, 5, -16);
	auto const right = polynomial_input(29, 7, 2, -14);
	auto const run_product = [&] {
		return qsp_tools::polynomial::multiply(left, right);
	};
	auto const expected_product = run_product();
	REQUIRE(expected_product.has_value());

	auto const points = interpolation_points();
	auto const run_interpolation = [&] {
		return qsp_tools::weiss::interpolate_laurent(points);
	};
	auto const expected_interpolation = run_interpolation();
	REQUIRE(expected_interpolation.has_value());

	auto const reflections = reflection_coefficients();
	auto const expected_forward = qsp_tools::nlft::forward_transform(reflections);
	REQUIRE(expected_forward.has_value());

	auto start = std::barrier{std::ptrdiff_t{4}};
	auto dct_future = std::async(std::launch::async, [&] {
		start.arrive_and_wait();
		return repeat(run_dct);
	});
	auto product_future = std::async(std::launch::async, [&] {
		start.arrive_and_wait();
		return repeat(run_product);
	});
	auto interpolation_future = std::async(std::launch::async, [&] {
		start.arrive_and_wait();
		return repeat(run_interpolation);
	});
	auto forward_future = std::async(std::launch::async, [&] {
		start.arrive_and_wait();
		return qsp_tools::nlft::forward_transform(reflections);
	});

	for (auto const& actual : dct_future.get()) {
		check_exact(actual.transformed, expected_dct.transformed);
		check_exact(actual.recovered, expected_dct.recovered);
	}
	for (auto const& actual : product_future.get()) {
		REQUIRE(actual.has_value());
		check_exact(*actual, *expected_product);
	}
	for (auto const& actual : interpolation_future.get()) {
		REQUIRE(actual.has_value());
		check_exact(*actual, *expected_interpolation);
	}
	auto const actual_forward = forward_future.get();
	REQUIRE(actual_forward.has_value());
	check_exact(actual_forward->a, expected_forward->a);
	check_exact(actual_forward->b, expected_forward->b);
}

#endif
