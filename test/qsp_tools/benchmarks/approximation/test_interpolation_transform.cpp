#include "interpolation_transform.hpp"

#include <catch2/catch_test_macros.hpp>

namespace interp = test::approximation_bench::interpolation;

template <typename Real>
auto check_modes() -> void {
	for (auto const grid : {interp::Grid::extrema, interp::Grid::roots}) {
		for (Eigen::Index n = 1; n <= 17; ++n) {
			for (Eigen::Index mode = 0; mode < n; ++mode) {
				auto samples = Eigen::VectorX<Real>{n};
				for (Eigen::Index j = 0; j < n; ++j) {
					auto const angle =
							grid == interp::Grid::extrema
					        ? (n == 1 ? Real{0.5}
					                  : static_cast<Real>(j) / static_cast<Real>(n - 1))
					        : (static_cast<Real>(j) + Real{0.5}) / static_cast<Real>(n);
					samples[j] = std::cos(std::numbers::pi_v<Real> *
					                      static_cast<Real>(mode) * angle);
				}
				auto real = interp::coefficients(samples, grid);
				REQUIRE(real);
				auto const tolerance = Real{128} * static_cast<Real>(n) *
				                       std::numeric_limits<Real>::epsilon();
				for (Eigen::Index k = 0; k < n; ++k)
					CHECK(std::abs((*real)[k] - (mode == k ? Real{1} : Real{})) <
					      tolerance);
				Eigen::VectorX<std::complex<Real>> complex_samples =
						samples.template cast<std::complex<Real>>() *
						std::complex<Real>{Real{1}, Real{-2}};
				auto complex = interp::coefficients(complex_samples, grid);
				REQUIRE(complex);
				for (Eigen::Index k = 0; k < n; ++k)
					CHECK(std::abs((*complex)[k] -
					               (mode == k ? std::complex<Real>{Real{1}, Real{-2}}
					                          : std::complex<Real>{})) <
					      tolerance * Real{3});
			}
		}
	}
}

TEST_CASE(
		"Interpolation FFT conventions reproduce every small real and complex mode",
		"[interpolation_transform]") {
	SECTION("float") {
		check_modes<float>();
	}
	SECTION("double") {
		check_modes<double>();
	}
	SECTION("long double") {
		check_modes<long double>();
	}
}

TEST_CASE(
		"Fast extrema coefficients agree with the existing dense orthonormal "
		"reference",
		"[interpolation_transform]") {
	for (Eigen::Index n : {2, 3, 4, 5, 16, 17, 32, 33}) {
		Eigen::VectorXd samples(n);
		for (Eigen::Index j = 0; j < n; ++j)
			samples[j] =
					std::sin(static_cast<double>(j)) + static_cast<double>(j) / 13.0;
		auto weighted = samples;
		weighted[0] /= std::numbers::sqrt2;
		weighted[n - 1] /= std::numbers::sqrt2;
		auto reference = utils::transform::dct1(weighted);
		reference *= std::sqrt(2.0 / static_cast<double>(n - 1));
		reference[0] /= std::numbers::sqrt2;
		reference[n - 1] /= std::numbers::sqrt2;
		auto fast = interp::coefficients(samples, interp::Grid::extrema);
		REQUIRE(fast);
		CHECK((*fast - reference).cwiseAbs().maxCoeff() < 1e-13);
	}
}

TEST_CASE(
		"Interpolation transform empty singleton and large extrema grids remain "
		"finite",
		"[interpolation_transform]") {
	for (auto grid : {interp::Grid::extrema, interp::Grid::roots}) {
		auto empty = interp::coefficients(Eigen::VectorXd{}, grid);
		REQUIRE(empty);
		CHECK(empty->size() == 0);
		auto singleton =
				interp::coefficients(Eigen::VectorXd::Constant(1, -3.0).eval(), grid);
		REQUIRE(singleton);
		CHECK((*singleton)[0] == -3.0);
	}
	constexpr Eigen::Index degree = 65536;
	auto samples = Eigen::VectorXd::Ones(degree + 1).eval();
	auto coefficients = interp::coefficients(samples, interp::Grid::extrema);
	REQUIRE(coefficients);
	CHECK((*coefficients)[0] == 1.0);
	CHECK(coefficients->tail(degree).cwiseAbs().maxCoeff() < 1e-12);
}
