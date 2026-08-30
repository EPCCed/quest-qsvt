#include <array>
#include <cmath>
#include <complex>
#include <expected>
#include <initializer_list>
#include <limits>
#include <map>
#include <new>
#include <optional>
#include <random>
#include <ranges>
#include <stdexcept>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <spdlog/spdlog.h>
#include <catch2/benchmark/catch_benchmark_all.hpp>
#include <catch2/catch_get_random_seed.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_all.hpp>
#include <Eigen/Eigen>

#include "formatter.hpp"
#include "nlft.hpp"
#include "nlft_bench_models.hpp"
#include "nlft_inverse_benchmark_fixture.hpp"
#include "polynomial.hpp"
#include "random_poly_helpers.hpp"
#include "weiss.hpp"

using namespace qsp_tools;
using namespace qsp_tools::polynomial;
using namespace qsp_tools::nlft;
using namespace Catch;

namespace {

// Helper to compute relative error
template <typename Original, typename Recovered>
double compute_L_infinity_error(Original const& original,
                                Recovered const& recovered) {
	double orig_norm = original.template lpNorm<Eigen::Infinity>();
	if (orig_norm < 1e-14) {
		// For near-zero vectors, use absolute error
		return (original - recovered).template lpNorm<Eigen::Infinity>();
	}
	return (original - recovered).template lpNorm<Eigen::Infinity>() / orig_norm;
}
}  // namespace

TEST_CASE("Forward NLFT applies its support delay once and roundtrips",
          "[unit][nlft][support]") {
	using S = std::complex<double>;
	std::vector<S> const gamma{S{0.15, -0.05}, S{-0.2, 0.1}, S{0.05, 0.25}};

	for (int const delay : {3, -4, std::numeric_limits<int>::min()}) {
		nlft::ForwardResult<S> forward = std::unexpected(nlft::Error::InvalidInput);
		INFO("delay=" << delay);
		REQUIRE_NOTHROW(forward = nlft::forward_transform(gamma, delay));
		REQUIRE(forward.has_value());
		CHECK(forward->a.offset() == -2);
		CHECK(forward->a.size() == 3);
		CHECK(forward->b.offset() == delay);
		CHECK(forward->b.size() == 3);

		auto inverse = nlft::inverse_transform(forward->a, forward->b);
		REQUIRE(inverse.has_value());
		REQUIRE(inverse->reflection_coefficients.size() == gamma.size());
		for (std::size_t idx = 0; idx < gamma.size(); ++idx) {
			CHECK_THAT(std::abs(inverse->reflection_coefficients[idx] - gamma[idx]),
			           Matchers::WithinAbs(0.0, 1e-12));
		}
	}
}

TEMPLATE_TEST_CASE("NLFT roundtrips every supported scalar precision",
                   "[unit][nlft][precision]",
                   float,
                   double,
                   long double) {
	using Real = TestType;
	using S = std::complex<Real>;
	auto const tolerance = Real{4096} * std::numeric_limits<Real>::epsilon();
	std::vector<S> const gamma{S{Real{0.15}, Real{-0.05}},
	                           S{Real{-0.2}, Real{0.1}},
	                           S{Real{0.05}, Real{0.25}}};

	auto const forward = nlft::forward_transform(gamma, -3);
	REQUIRE(forward.has_value());
	CHECK(forward->a.offset() == -2);
	CHECK(forward->b.offset() == -3);
	CHECK(forward->a.coeffs_dense().allFinite());
	CHECK(forward->b.coeffs_dense().allFinite());

	auto const inverse = nlft::inverse_transform(forward->a, forward->b);
	REQUIRE(inverse.has_value());
	REQUIRE(inverse->reflection_coefficients.size() == gamma.size());
	for (std::size_t idx = 0; idx < gamma.size(); ++idx) {
		INFO("index=" << idx);
		CHECK(std::abs(inverse->reflection_coefficients[idx] - gamma[idx]) <=
		      tolerance);
	}
}

TEST_CASE("Forward NLFT rejects empty input and overflowing support",
          "[unit][nlft][invalid][support]") {
	using S = std::complex<double>;

	auto const empty = nlft::forward_transform(std::vector<S>{});
	REQUIRE_FALSE(empty.has_value());
	CHECK(empty.error() == nlft::Error::InvalidInput);

	std::vector<S> const gamma{S{0.1, 0.0}, S{0.2, 0.0}};
	nlft::ForwardResult<S> overflow =
			std::unexpected(nlft::Error::MultiplyFailed);
	auto const invoke_overflowing_support = [&] {
		overflow = nlft::forward_transform(gamma, std::numeric_limits<int>::max());
	};
	REQUIRE_NOTHROW(invoke_overflowing_support());
	REQUIRE_FALSE(overflow.has_value());
	CHECK(overflow.error() == nlft::Error::InvalidInput);
}

TEST_CASE("NLFT preserves the first typed recursion failure",
          "[unit][nlft][resource][propagation]") {
	using Result = std::expected<int, nlft::Error>;

	auto const resource = Result{std::unexpected(nlft::Error::ResourceLimit)};
	auto const invalid = Result{std::unexpected(nlft::Error::InvalidInput)};
	auto const success = Result{1};

	auto const left_resource = nlft::details::first_failure(resource, invalid);
	REQUIRE(left_resource);
	CHECK(*left_resource == nlft::Error::ResourceLimit);

	auto const right_resource = nlft::details::first_failure(success, resource);
	REQUIRE(right_resource);
	CHECK(*right_resource == nlft::Error::ResourceLimit);

	auto const deterministic_left =
			nlft::details::first_failure(invalid, resource);
	REQUIRE(deterministic_left);
	CHECK(*deterministic_left == nlft::Error::InvalidInput);
}

TEST_CASE("NLFT public resource boundary maps allocation exceptions",
          "[unit][nlft][resource][allocation]") {
	using Result = std::expected<int, nlft::Error>;

	auto const bad_alloc_result = nlft::details::translate_resource_exceptions(
			[]() -> Result { throw std::bad_alloc{}; });
	REQUIRE_FALSE(bad_alloc_result);
	CHECK(bad_alloc_result.error() == nlft::Error::ResourceLimit);

	auto const length_error_result = nlft::details::translate_resource_exceptions(
			[]() -> Result { throw std::length_error{"injected length error"}; });
	REQUIRE_FALSE(length_error_result);
	CHECK(length_error_result.error() == nlft::Error::ResourceLimit);
}

TEST_CASE("NLFT rejects non-finite public input",
          "[unit][nlft][invalid][finite]") {
	using S = std::complex<double>;
	using Poly = Laurent<S>;

	std::array<S, 4> const invalid_values{
			S{std::numeric_limits<double>::quiet_NaN(), 0.0},
			S{0.0, std::numeric_limits<double>::quiet_NaN()},
			S{std::numeric_limits<double>::infinity(), 0.0},
			S{0.0, std::numeric_limits<double>::infinity()}};
	for (S const invalid : invalid_values) {
		INFO("invalid=" << invalid);
		auto const forward =
				nlft::forward_transform(std::vector<S>{S{0.1, 0.0}, invalid});
		REQUIRE_FALSE(forward.has_value());
		CHECK(forward.error() == nlft::Error::InvalidInput);

		Poly const valid{{S{0.9, 0.0}}, 0};
		Poly const non_finite{{invalid}, 0};
		auto const bad_a = nlft::inverse_transform(non_finite, valid);
		REQUIRE_FALSE(bad_a.has_value());
		CHECK(bad_a.error() == nlft::Error::InvalidInput);

		auto const bad_b = nlft::inverse_transform(valid, non_finite);
		REQUIRE_FALSE(bad_b.has_value());
		CHECK(bad_b.error() == nlft::Error::InvalidInput);
	}
}

TEST_CASE("NLFT never returns non-finite public outputs",
          "[unit][nlft][finite]") {
	using S = std::complex<double>;
	auto const largest = std::numeric_limits<double>::max();

	auto const forward = nlft::forward_transform(std::vector<S>{S{largest, 0.0}});
	REQUIRE(forward.has_value());
	CHECK(forward->a.coeffs_dense().allFinite());
	CHECK(forward->b.coeffs_dense().allFinite());

	using Poly = Laurent<S>;
	auto const above_zero_guard = 2.0 * polynomial::machine_threshold<S>();
	Poly const a{{S{above_zero_guard, 0.0}}, 0};
	Poly const b{{S{largest, 0.0}}, 0};
	auto const inverse = nlft::inverse_transform(a, b);
	REQUIRE_FALSE(inverse.has_value());
	CHECK(inverse.error() == nlft::Error::InvalidInput);
}

TEST_CASE("NLFT preserves a finite extreme complex base direction",
          "[unit][nlft][finite][extreme]") {
	using S = std::complex<double>;
	auto const largest = std::numeric_limits<double>::max();
	auto const expected_component = std::sqrt(0.5);

	auto const forward =
			nlft::forward_transform(std::vector<S>{S{largest, largest}});

	REQUIRE(forward);
	REQUIRE(forward->a.coeffs_dense().allFinite());
	REQUIRE(forward->b.coeffs_dense().allFinite());
	auto const response = forward->b.at(0);
	CHECK_THAT(response.real(), Catch::Matchers::WithinRel(expected_component));
	CHECK_THAT(response.imag(), Catch::Matchers::WithinRel(expected_component));
	CHECK_THAT(std::norm(forward->a.at(0)) + std::norm(response),
	           Catch::Matchers::WithinRel(1.0));

	auto const inverse = nlft::inverse_transform(forward->a, forward->b);
	REQUIRE(inverse);
	REQUIRE(inverse->reflection_coefficients.size() == 1U);
	CHECK(std::isfinite(inverse->reflection_coefficients.front().real()));
	CHECK(std::isfinite(inverse->reflection_coefficients.front().imag()));
	CHECK_THAT(inverse->reflection_coefficients.front().real() / largest,
	           Catch::Matchers::WithinRel(1.0));
	CHECK_THAT(inverse->reflection_coefficients.front().imag() / largest,
	           Catch::Matchers::WithinRel(1.0));
}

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

TEST_CASE("Benchmark target canonicalization removes delay and padding",
          "[unit][nlft][bench][support]") {
	using S = std::complex<double>;
	using Poly = Laurent<S>;
	Eigen::VectorX<S> padded(4);
	padded << S{0.1, 0.02}, S{-0.2, 0.03}, S{}, S{};

	for (int const delay : {3, -3}) {
		INFO("delay=" << delay);
		auto canonical =
				test::nlft_bench::canonicalize_scattering_target(Poly{padded, delay});
		REQUIRE(canonical.has_value());
		CHECK(canonical->offset() == 0);
		REQUIRE(canonical->size() == 2);
		CHECK(canonical->at(0) == padded[0]);
		CHECK(canonical->at(1) == padded[1]);
	}

	auto zero = test::nlft_bench::canonicalize_scattering_target(
			Poly{Eigen::VectorX<S>::Zero(4), 7});
	REQUIRE(zero.has_value());
	CHECK(zero->offset() == 0);
	REQUIRE(zero->size() == 1);
	CHECK(zero->at(0) == S{});

	auto unshiftable = test::nlft_bench::canonicalize_scattering_target(
			Poly{Eigen::VectorX<S>::Constant(1, S{0.1, 0.0}),
	         std::numeric_limits<int>::min()});
	CHECK_FALSE(unshiftable.has_value());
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

TEST_CASE("Benchmark Weiss fixture retains certified setup evidence",
          "[unit][nlft][benchmark][fixture]") {
	using S = std::complex<double>;
	using Poly = Laurent<S>;
	std::mt19937 rng(2723225244U);
	auto const target = test::qsp::random_poly<Poly>(5, 0.5, rng);

	auto const fixture =
			test::nlft_bench::prepare_weiss_inverse_fixture(target, 1e-12);
	REQUIRE(fixture.has_value());
	CHECK(fixture->target.size() == 6);
	CHECK(fixture->factor.size() == 6);
}

TEST_CASE("Benchmark inverse preflight rejects an invalid scattering pair",
          "[unit][nlft][benchmark][fixture]") {
	using S = std::complex<double>;
	using Poly = Laurent<S>;
	Eigen::VectorX<S> factor_coefficients(2);
	factor_coefficients << S{0.2, 0.0}, S{0.1, 0.0};
	Eigen::VectorX<S> target_coefficients(1);
	target_coefficients << S{0.1, 0.0};
	Poly const factor{std::move(factor_coefficients), -1};
	Poly const target{std::move(target_coefficients), 0};

	auto const preflight =
			test::nlft_bench::validate_inverse_preflight(factor, target);
	REQUIRE_FALSE(preflight.has_value());
	CHECK(preflight.error().stage == "setup");
}

TEST_CASE("Benchmark recovery error rejects non-finite components",
          "[unit][nlft][benchmark][fixture]") {
	using S = std::complex<double>;
	auto const finite = std::vector<S>{S{0.1, -0.2}};
	auto nan = finite;
	nan.front() = S{std::numeric_limits<double>::quiet_NaN(), 0.0};
	auto infinity = finite;
	infinity.front() = S{std::numeric_limits<double>::infinity(), 0.0};

	auto const nan_error =
			test::nlft_bench::componentwise_recovery_error(nan, finite);
	REQUIRE_FALSE(nan_error.has_value());
	CHECK(nan_error.error().code == "non_finite_inverse_coefficients");
	auto const infinity_error =
			test::nlft_bench::componentwise_recovery_error(infinity, finite);
	REQUIRE_FALSE(infinity_error.has_value());
	CHECK(infinity_error.error().code == "non_finite_inverse_coefficients");
}

TEST_CASE(
		"Benchmark Weiss fixture surfaces resource failures as setup failures",
		"[unit][nlft][benchmark][fixture][resource]") {
	using S = std::complex<double>;
	using Poly = Laurent<S>;
	Eigen::VectorX<S> coefficients(4);
	coefficients << S{0.12, 0.03}, S{-0.08, 0.02}, S{0.04, -0.01}, S{-0.02, 0.01};
	Poly const target{std::move(coefficients), 0};
	weiss::Options const options{.max_iterations = 8,
	                             .max_grid_size = std::size_t{1} << 12U,
	                             .max_workspace_bytes = 1,
	                             .max_work = std::size_t{4} << 20U};

	auto const fixture =
			test::nlft_bench::prepare_weiss_inverse_fixture(target, 1e-10, options);
	REQUIRE_FALSE(fixture.has_value());
	CHECK(fixture.error().stage == "setup");
	CHECK(fixture.error().code == "WorkspaceLimit");
}

TEST_CASE("Benchmark forward fixture validates canonical scattering support",
          "[unit][nlft][benchmark][fixture]") {
	auto const fixture = test::nlft_bench::prepare_forward_inverse_fixture(8);
	REQUIRE(fixture.has_value());
	CHECK(fixture->factor.offset() == -8);
	CHECK(fixture->target.offset() == 0);
	CHECK(fixture->factor.size() == 9);
	CHECK(fixture->target.size() == 9);
	CHECK(fixture->factor.coeffs_dense().allFinite());
	CHECK(fixture->target.coeffs_dense().allFinite());
}

namespace {
// Aliases — same as your test
using S = std::complex<double>;
using Poly = Laurent<S>;

struct SolverTarget {
	int degree = 0;
	test::nlft_bench::poly_variant poly;
};

template <typename PolyType>
auto scale_to_eta(PolyType const& poly, double eta = 0.5) -> PolyType {
	auto norm_res = polynomial::sup_norm_on_disc(poly, {0.0, 0.0}, 1.0);
	if (!norm_res || norm_res->value <= 0.0 || norm_res->value <= eta) {
		return poly;
	}
	return S{(1.0 - eta) / norm_res->value, 0.0} * poly;
}

auto make_industrial_inverse() -> polynomial::Monomial<S> {
	Eigen::VectorX<S> coeffs(16);
	coeffs << S{0.0, 0.0}, S{5.687499981705958, 0.0}, S{0.0, 0.0},
			S{-39.00312529727978, 0.0}, S{0.0, 0.0}, S{147.49218470787685, 0.0},
			S{0.0, 0.0}, S{-336.75880901595315, 0.0}, S{0.0, 0.0},
			S{476.1441175137327, 0.0}, S{0.0, 0.0}, S{-407.9015577146133, 0.0},
			S{0.0, 0.0}, S{193.9757595753754, 0.0}, S{0.0, 0.0},
			S{-39.286229787424425, 0.0};
	return scale_to_eta(polynomial::Monomial<S>{std::move(coeffs)}, 0.5);
}

auto make_filter_chebyshev(int degree) -> polynomial::Chebyshev<S> {
	Eigen::VectorX<S> coeffs(degree + 1);
	for (int k = 0; k <= degree; ++k) {
		double const sign = (k % 2 == 0 ? 1.0 : -1.0);
		double const val = 0.15 * std::exp(-0.02 * static_cast<double>(k));
		coeffs[k] = S{sign * val, 0.0};
	}
	return scale_to_eta(polynomial::Chebyshev<S>{std::move(coeffs)}, 0.5);
}

auto make_heat_chebyshev(int degree) -> polynomial::Chebyshev<S> {
	Eigen::VectorX<S> coeffs(degree + 1);
	for (int k = 0; k <= degree; ++k) {
		double const val = 0.2 * std::exp(-0.05 * static_cast<double>(k));
		coeffs[k] = S{val, 0.0};
	}
	return scale_to_eta(polynomial::Chebyshev<S>{std::move(coeffs)}, 0.5);
}

auto solver_targets() -> std::map<std::string, SolverTarget>& {
	static std::map<std::string, SolverTarget> cache = [] {
		std::map<std::string, SolverTarget> out;
		std::mt19937_64 rng(424242ULL);

		auto monomial =
				test::qsp::random_poly<polynomial::Monomial<S>>(200, 0.5, rng);
		out.emplace("random_basis_monomial_d200",
		            SolverTarget{.degree = 200, .poly = monomial});

		auto chebyshev =
				test::qsp::random_poly<polynomial::Chebyshev<S>>(200, 0.5, rng);
		auto chebyshev_m = chebyshev.convert_to<polynomial::Basis::Monomial>();
		if (!chebyshev_m) {
			throw std::runtime_error("chebyshev->monomial conversion failed");
		}
		out.emplace("random_basis_chebyshev_d200",
		            SolverTarget{.degree = 200, .poly = chebyshev_m.value()});

		auto hermite =
				test::qsp::random_poly<polynomial::Hermite<S>>(200, 0.5, rng);
		auto hermite_m = hermite.convert_to<polynomial::Basis::Monomial>();
		if (!hermite_m) {
			throw std::runtime_error("hermite->monomial conversion failed");
		}
		out.emplace("random_basis_hermite_d200",
		            SolverTarget{.degree = 200, .poly = hermite_m.value()});

		auto laguerre =
				test::qsp::random_poly<polynomial::Laguerre<S>>(200, 0.5, rng);
		auto laguerre_m = laguerre.convert_to<polynomial::Basis::Monomial>();
		if (!laguerre_m) {
			throw std::runtime_error("laguerre->monomial conversion failed");
		}
		out.emplace("random_basis_laguerre_d200",
		            SolverTarget{.degree = 200, .poly = laguerre_m.value()});

		auto jacobi = test::qsp::random_poly<polynomial::Jacobi<S>>(200, 0.5, rng);
		auto jacobi_m = jacobi.convert_to<polynomial::Basis::Monomial>();
		if (!jacobi_m) {
			throw std::runtime_error("jacobi->monomial conversion failed");
		}
		out.emplace("random_basis_jacobi_d200",
		            SolverTarget{.degree = 200, .poly = jacobi_m.value()});

		auto laurent =
				test::qsp::random_poly<polynomial::Laurent<S>>(200, 0.5, rng);
		out.emplace("random_basis_laurent_d200",
		            SolverTarget{.degree = 200, .poly = laurent});

		auto industrial_inverse = make_industrial_inverse();
		out.emplace("industrial_inverse_default_kappa2_degree15",
		            SolverTarget{.degree = 15, .poly = industrial_inverse});

		auto industrial_filter = make_filter_chebyshev(127);
		auto industrial_filter_m =
				industrial_filter.convert_to<polynomial::Basis::Monomial>();
		if (!industrial_filter_m) {
			throw std::runtime_error(
					"industrial filter chebyshev->monomial conversion failed");
		}
		out.emplace(
				"industrial_filter_chebyshev_d127",
				SolverTarget{.degree = 127, .poly = industrial_filter_m.value()});

		auto industrial_heat = make_heat_chebyshev(127);
		auto industrial_heat_m =
				industrial_heat.convert_to<polynomial::Basis::Monomial>();
		if (!industrial_heat_m) {
			throw std::runtime_error(
					"industrial heat chebyshev->monomial conversion failed");
		}
		out.emplace("industrial_heat_chebyshev_d127",
		            SolverTarget{.degree = 127, .poly = industrial_heat_m.value()});

		return out;
	}();
	return cache;
}
}  // namespace

#define LEGACY_POLY_BENCH(_count, _rng)                             \
	{                                                                 \
		auto target = test::qsp::random_poly<Poly>(_count, 0.5, _rng);  \
		auto fixture = test::nlft_bench::prepare_weiss_inverse_fixture( \
				std::move(target), 1e-12);                                  \
		INFO("Order: " #_count);                                        \
		REQUIRE(fixture.has_value());                                   \
		auto const& a = fixture->factor;                                \
		auto const& b = fixture->target;                                \
		BENCHMARK_ADVANCED("Order: " #_count)(                          \
				Catch::Benchmark::Chronometer meter) {                      \
			meter.measure([&] { return nlft::inverse_transform(a, b); }); \
		};                                                              \
	}

#define FORWARD_PREPARED_POLY_BENCH(_count)                                   \
	{                                                                           \
		auto fixture = test::nlft_bench::prepare_forward_inverse_fixture(_count); \
		INFO("Forward-prepared order: " #_count);                                 \
		REQUIRE(fixture.has_value());                                             \
		auto const& a = fixture->factor;                                          \
		auto const& b = fixture->target;                                          \
		BENCHMARK_ADVANCED("Forward-prepared order: " #_count)(                   \
				Catch::Benchmark::Chronometer meter) {                                \
			meter.measure([&] { return nlft::inverse_transform(a, b); });           \
		};                                                                        \
	}

#define SOLVER_BENCH(_title, _key)                                       \
	BENCHMARK_ADVANCED(_title)(Catch::Benchmark::Chronometer meter) {      \
		auto const& target = solver_targets().at(_key);                      \
		meter.measure([&] {                                                  \
			auto result =                                                      \
					test::nlft_bench::run_solver_once(target.poly, target.degree); \
			REQUIRE(result.has_value());                                       \
			return result.value();                                             \
		});                                                                  \
	}

TEST_CASE("Benchmark: Inverse Transformation (quick)",
          "[!benchmark][nlft][bench][parity][quick]") {
	std::mt19937 rng(getSeed());
	LEGACY_POLY_BENCH(5, rng);
	LEGACY_POLY_BENCH(10, rng);
	LEGACY_POLY_BENCH(20, rng);
	LEGACY_POLY_BENCH(50, rng);
	LEGACY_POLY_BENCH(100, rng);
	LEGACY_POLY_BENCH(200, rng);
	LEGACY_POLY_BENCH(500, rng);
	LEGACY_POLY_BENCH(1000, rng);
	FORWARD_PREPARED_POLY_BENCH(2000);
	FORWARD_PREPARED_POLY_BENCH(5000);
	FORWARD_PREPARED_POLY_BENCH(10000);
	FORWARD_PREPARED_POLY_BENCH(20000);
}

TEST_CASE("Benchmark: Inverse Transformation (full)",
          "[.][!benchmark][nlft][bench][parity][full]") {
	FORWARD_PREPARED_POLY_BENCH(50000);
	FORWARD_PREPARED_POLY_BENCH(100000);
	FORWARD_PREPARED_POLY_BENCH(200000);
	FORWARD_PREPARED_POLY_BENCH(500000);
	FORWARD_PREPARED_POLY_BENCH(1000000);
}

TEST_CASE("Benchmark: NLFT solver random basis families",
          "[!benchmark][nlft][bench][solver][basis][quick]") {
	SOLVER_BENCH("random_basis_monomial_d200", "random_basis_monomial_d200");
	SOLVER_BENCH("random_basis_chebyshev_d200", "random_basis_chebyshev_d200");
	SOLVER_BENCH("random_basis_hermite_d200", "random_basis_hermite_d200");
	SOLVER_BENCH("random_basis_laguerre_d200", "random_basis_laguerre_d200");
	SOLVER_BENCH("random_basis_jacobi_d200", "random_basis_jacobi_d200");
	SOLVER_BENCH("random_basis_laurent_d200", "random_basis_laurent_d200");
}

TEST_CASE("Benchmark: NLFT solver industrial families",
          "[!benchmark][nlft][bench][solver][industrial][quick]") {
	SOLVER_BENCH("industrial_inverse_default_kappa2_degree15",
	             "industrial_inverse_default_kappa2_degree15");
	SOLVER_BENCH("industrial_filter_chebyshev_d127",
	             "industrial_filter_chebyshev_d127");
	SOLVER_BENCH("industrial_heat_chebyshev_d127",
	             "industrial_heat_chebyshev_d127");
}
