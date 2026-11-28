#include <cmath>
#include <complex>
#include <cstddef>
#include <limits>
#include <map>
#include <random>
#include <ranges>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <catch2/benchmark/catch_benchmark_all.hpp>
#include <catch2/catch_get_random_seed.hpp>
#include <catch2/catch_test_macros.hpp>

#include <Eigen/Dense>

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

TEST_CASE("Solver benchmark validates the exact source before timing",
          "[unit][nlft][benchmark][solver][correctness]") {
	auto const& target =
			solver_targets().at("industrial_inverse_default_kappa2_degree15");
	auto const report =
			test::nlft_bench::run_solver_once(target.poly, target.degree);
	REQUIRE(report.has_value());

	auto const validation =
			test::nlft_bench::validate_control_report(*report, target.poly);
	INFO("validation stage: "
	     << (validation ? "success" : validation.error().stage));
	INFO("validation code: "
	     << (validation ? "success" : validation.error().code));
	REQUIRE(validation.has_value());

	auto const& original = std::get<polynomial::Monomial<S>>(target.poly);
	auto changed_coefficients = original.coeffs_dense();
	changed_coefficients(1) += S{0x1p-20, 0.0};
	auto changed_source = test::nlft_bench::poly_variant{
			polynomial::Monomial<S>{std::move(changed_coefficients),
			                        original.offset(), original.params()}};
	auto const changed_validation =
			test::nlft_bench::validate_control_report(*report, changed_source);
	REQUIRE_FALSE(changed_validation.has_value());
	CHECK(changed_validation.error().code == "control_source_mismatch");
}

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

#define SOLVER_BENCH(_title, _key)                                         \
	{                                                                         \
		auto const& target = solver_targets().at(_key);                          \
		/* Validate the evidence-bearing report once, outside Catch's timer. */ \
		auto const preflight =                                                   \
				test::nlft_bench::run_solver_once(target.poly, target.degree);       \
		REQUIRE(preflight.has_value());                                         \
		auto const validation = test::nlft_bench::validate_control_report(       \
				*preflight, target.poly);                                             \
		INFO("solver benchmark validation stage: "                              \
		     << (validation ? "success" : validation.error().stage));           \
		INFO("solver benchmark validation code: "                               \
		     << (validation ? "success" : validation.error().code));            \
		REQUIRE(validation.has_value());                                        \
		BENCHMARK_ADVANCED(_title)(Catch::Benchmark::Chronometer meter) {        \
			meter.measure([&] {                                                    \
				auto result = test::nlft_bench::run_solver_once(                       \
						target.poly, target.degree);                                         \
				return std::move(result).value();                                     \
			});                                                                    \
		};                                                                       \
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
