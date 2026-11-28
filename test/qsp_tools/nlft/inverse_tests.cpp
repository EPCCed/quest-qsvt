#include "test_support.hpp"

#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>
#include <random>
#include <vector>

#include <spdlog/spdlog.h>
#include <catch2/catch_get_random_seed.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>

#include <Eigen/Dense>

#include "formatter.hpp"
#include "nlft.hpp"
#include "polynomial.hpp"
#include "random_poly_helpers.hpp"
#include "weiss.hpp"

using namespace qsp_tools;
using namespace qsp_tools::polynomial;
using namespace qsp_tools::nlft;
using namespace Catch;
using nlft_test_support::compute_L_infinity_error;

TEST_CASE("Inverse NLFT roundtrips a finite large base coefficient",
          "[unit][nlft][finite][roundtrip]") {
	using S = std::complex<double>;
	std::vector<S> const gamma{S{1e15, 0.0}};

	auto const forward = nlft::forward_transform(gamma);
	REQUIRE(forward.has_value());
	auto const inverse = nlft::inverse_transform(forward->a, forward->b);
	REQUIRE(inverse.has_value());
	REQUIRE(inverse->reflection_coefficients.size() == 1);
	CHECK(std::abs((inverse->reflection_coefficients.front() - gamma.front()) /
	               gamma.front()) <=
	      16.0 * std::numeric_limits<double>::epsilon());
}

TEST_CASE("Inverse NLFT validates exact forward scattering support",
          "[unit][nlft][invalid][support]") {
	using S = std::complex<double>;
	using Poly = Laurent<S>;

	auto const forward =
			nlft::forward_transform(std::vector<S>{S{0.1, 0.2}, S{-0.2, 0.1}});
	REQUIRE(forward.has_value());

	Poly const malformed_a{forward->a.coeffs_dense(), 0};
	auto const malformed_a_result =
			nlft::inverse_transform(malformed_a, forward->b);
	REQUIRE_FALSE(malformed_a_result.has_value());
	CHECK(malformed_a_result.error() == nlft::Error::InvalidInput);

	auto const overflowing_b =
			Poly::create(forward->b.coeffs_dense(), std::numeric_limits<int>::max());
	REQUIRE_FALSE(overflowing_b.has_value());
	CHECK(overflowing_b.error() ==
	      polynomial::PolynomialError::ExponentRangeOverflow);

	Poly const short_b(Eigen::VectorX<S>::Constant(1, S{0.1, 0.0}), 0);
	auto const mismatched_size = nlft::inverse_transform(forward->a, short_b);
	REQUIRE_FALSE(mismatched_size.has_value());
	CHECK(mismatched_size.error() == nlft::Error::SizeMismatch);
}

TEST_CASE("Inverse NLFT solves the one-coefficient base case", "[unit][nlft]") {
	using S = std::complex<double>;
	Laurent<S> a_star(Eigen::VectorX<S>::Constant(1, S(1.0, 0.0)), 0, {});
	S g = S(0.3, -0.2);
	double s = std::sqrt(1.0 + std::norm(g));
	Laurent<S> b(Eigen::VectorX<S>::Constant(1, g / S(s)), 0, {});
	a_star = Laurent<S>(Eigen::VectorX<S>::Constant(1, S(1.0 / s, 0.0)), 0, {});

	// Exercise the supported root; the public API accepts a rather than a*.
	auto res = nlft::inverse_transform(a_star.conjugate(), b);
	REQUIRE(res.has_value());
	REQUIRE(res->reflection_coefficients.size() == 1);
	// Expected gamma0 = b0/a0
	S expected = b.coeffs_dense()[0] / a_star.coeffs_dense()[0];
	REQUIRE_THAT(std::abs(res->reflection_coefficients[0] - expected),
	             Matchers::WithinAbs(0.0, 1e-12));
	// Check normalization |xi|^2 + |eta|^2 = 1
	auto xi0 = res->xi.coeffs_dense()[0];
	auto eta0 = res->eta.coeffs_dense()[0];
	REQUIRE_THAT(std::abs(std::norm(xi0) + std::norm(eta0) - 1.0),
	             Matchers::WithinAbs(0.0, 1e-12));
}

TEST_CASE("Round Trip - Known example", "[unit],[nlft]") {
	using S = std::complex<double>;

	std::vector<S> const gamma{S{1.0, 0.0}, S{2.0, 0.0}, S{3.0, 0.0}};
	auto forward = nlft::forward_transform(gamma);
	REQUIRE(forward.has_value());
	auto const& a = forward->a;
	auto const& b = forward->b;
	spdlog::info("a(z): {}", a);
	spdlog::info("b(z): {}", b);

	auto new_nlft_res = nlft::inverse_transform(a, b);
	REQUIRE(new_nlft_res.has_value());

	auto const& new_gamma = new_nlft_res->reflection_coefficients;
	REQUIRE(new_gamma.size() == gamma.size());
	for (size_t i = 0; i < new_gamma.size(); ++i) {
		REQUIRE_THAT(std::abs(new_gamma[i] - gamma[i]),
		             Matchers::WithinAbs(0.0, 1e-12));
	}

	auto new_poly_res = forward_transform(new_gamma);
	REQUIRE(new_poly_res.has_value());
	auto [new_a, new_b] = new_poly_res.value();
	spdlog::info("a': {}", new_a);
	spdlog::info("b': {}", new_b);

	auto poly_error =
			compute_L_infinity_error(b.coeffs_dense(), new_b.coeffs_dense());
	REQUIRE_THAT(poly_error, Matchers::WithinAbs(0.0, 1e-12));
}

TEST_CASE("Inverse NLFT roundtrips the deterministic recursion matrix",
          "[unit][nlft]") {
	using S = std::complex<double>;

	for (int const size : {2, 3, 4, 5, 8, 9, 17, 33, 65}) {
		INFO("size=" << size);
		std::vector<S> gamma(static_cast<std::size_t>(size));
		for (int index = 0; index < size; ++index) {
			gamma[static_cast<std::size_t>(index)] =
					S{0.0125 * static_cast<double>((3 * index) % 11 - 5),
			      0.01 * static_cast<double>((5 * index) % 13 - 6)};
		}

		auto const forward = nlft::forward_transform(gamma);
		REQUIRE(forward.has_value());
		auto const inverse = nlft::inverse_transform(forward->a, forward->b);
		REQUIRE(inverse.has_value());
		REQUIRE(inverse->reflection_coefficients.size() == gamma.size());
		for (std::size_t index = 0; index < gamma.size(); ++index) {
			CHECK_THAT(
					std::abs(inverse->reflection_coefficients[index] - gamma[index]),
					Matchers::WithinAbs(0.0, 1e-10));
		}
	}
}

TEST_CASE("Inverse NLFT handles a large input", "[.][unit][nlft][big]") {
	using S = std::complex<double>;
	using Poly = Laurent<S>;

	int const order = 4000000;
	std::mt19937 rng(getSeed());

	Poly b = test::qsp::random_poly<Poly>(order, 0.50, rng);
	auto weiss_res = weiss::complete(b, 1e-10);
	REQUIRE(weiss_res.has_value());

	Poly a = weiss_res->factor();
	auto nlift_res = nlft::inverse_transform(a, b);
	REQUIRE(nlift_res.has_value());

	auto& reflection_coefficients = nlift_res.value().reflection_coefficients;
	REQUIRE(reflection_coefficients.size() == order + 1);

	auto nlfft_res = nlft::forward_transform(reflection_coefficients);
	REQUIRE(nlfft_res.has_value());
	auto [a_star, b_star] = nlfft_res.value();
	auto error =
			compute_L_infinity_error(b.coeffs_dense(), b_star.coeffs_dense());
	REQUIRE(b.offset() == b_star.offset());
	REQUIRE_THAT(error, Matchers::WithinAbs(0.0, 5e-10));
	spdlog::info("Error: {}", error);
}

TEST_CASE("A capped Weiss report composes with inverse NLFT",
          "[unit][nlft][weiss]") {
	using S = std::complex<double>;
	using Poly = Laurent<S>;
	constexpr double tolerance = 1e-10;
	Eigen::VectorX<S> coefficients(4);
	coefficients << S{0.12, 0.03}, S{-0.08, 0.02}, S{0.04, -0.01}, S{-0.02, 0.01};
	Poly const b{std::move(coefficients), 0};
	weiss::Options const config{.max_iterations = 8,
	                            .max_grid_size = std::size_t{1} << 12U,
	                            .max_workspace_bytes = std::size_t{4} << 20U,
	                            .max_work = std::size_t{4} << 20U};

	auto completion = weiss::complete(b, tolerance, config);
	REQUIRE(completion.has_value());
	CHECK(completion->residual().upper_bound() <= tolerance);
	CHECK(completion->resources().peak_grid_size() <= config.max_grid_size);
	CHECK(completion->resources().peak_workspace_bytes() <=
	      config.max_workspace_bytes);
	CHECK(completion->resources().work() <= config.max_work);

	auto inverse = nlft::inverse_transform(completion->factor(), b);
	REQUIRE(inverse.has_value());
	REQUIRE(inverse->reflection_coefficients.size() == 4);
	auto reconstructed =
			nlft::forward_transform(inverse->reflection_coefficients);
	REQUIRE(reconstructed.has_value());
	CHECK(compute_L_infinity_error(b.coeffs_dense(),
	                               reconstructed->b.coeffs_dense()) <= 1e-8);
}
