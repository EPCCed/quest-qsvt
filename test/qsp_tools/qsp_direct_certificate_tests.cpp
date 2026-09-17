#include "qsp_direct_certificate_test_access.hpp"

#include <boost/multiprecision/cpp_bin_float.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cfenv>
#include <cmath>
#include <complex>
#include <cstddef>
#include <expected>
#include <limits>
#include <numbers>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

namespace direct = qsp_tools::solvers::direct_certificate;
namespace access = qsp_tools::solvers::direct_certificate::test_access;

using High = boost::multiprecision::cpp_bin_float_100;
using direct::Failure;
using direct::Options;
using direct::Plan;

struct HighComplex final {
	High real{};
	High imaginary{};
};

[[nodiscard]] auto add(HighComplex const& left, HighComplex const& right)
		-> HighComplex {
	return {left.real + right.real, left.imaginary + right.imaginary};
}

[[nodiscard]] auto subtract(HighComplex const& left, HighComplex const& right)
		-> HighComplex {
	return {left.real - right.real, left.imaginary - right.imaginary};
}

[[nodiscard]] auto multiply(HighComplex const& left, HighComplex const& right)
		-> HighComplex {
	return {left.real * right.real - left.imaginary * right.imaginary,
	        left.real * right.imaginary + left.imaginary * right.real};
}

[[nodiscard]] auto multiply(High scale, HighComplex const& value)
		-> HighComplex {
	return {scale * value.real, scale * value.imaginary};
}

[[nodiscard]] auto conjugate(HighComplex const& value) -> HighComplex {
	return {value.real, -value.imaginary};
}

[[nodiscard]] auto magnitude(HighComplex const& value) -> High {
	using boost::multiprecision::sqrt;
	return sqrt(value.real * value.real + value.imaginary * value.imaginary);
}

template <typename Real>
[[nodiscard]] auto exact_bits(std::complex<Real> value) -> HighComplex {
	return {High{value.real()}, High{value.imag()}};
}

template <typename Real>
[[nodiscard]] auto intended(std::string_view value) -> Real {
	// Parse the mathematical decimal in multiprecision before the deliberate
	// fixture conversion; an unsuffixed binary64 literal is not the oracle.
	return static_cast<Real>(High{value.data()});
}

template <typename FactorAt>
[[nodiscard]] auto reference_recurrence(std::size_t count, FactorAt factor_at)
		-> std::pair<std::vector<HighComplex>, std::vector<HighComplex>> {
	auto a = std::vector<HighComplex>{{High{1}, High{0}}};
	auto b = std::vector<HighComplex>{{High{0}, High{0}}};
	for (auto layer = std::size_t{}; layer < count; ++layer) {
		auto const [c, d] = factor_at(layer);
		auto next_a = std::vector<HighComplex>(layer + 1U);
		auto next_b = std::vector<HighComplex>(layer + 1U);
		if (layer == 0U) {
			next_a[0] = subtract(multiply(c, a[0]), multiply(conjugate(d), b[0]));
			next_b[0] = add(multiply(d, a[0]), multiply(c, b[0]));
		} else {
			for (auto index = std::size_t{}; index <= layer; ++index) {
				auto const a_term =
						index == 0U ? HighComplex{} : multiply(c, a[index - 1U]);
				auto const shifted_b =
						index == layer ? HighComplex{} : multiply(conjugate(d), b[index]);
				next_a[index] = subtract(a_term, shifted_b);
				auto const shifted_a =
						index == 0U ? HighComplex{} : multiply(d, a[index - 1U]);
				auto const b_term =
						index == layer ? HighComplex{} : multiply(c, b[index]);
				next_b[index] = add(shifted_a, b_term);
			}
		}
		a = std::move(next_a);
		b = std::move(next_b);
	}
	return {std::move(a), std::move(b)};
}

template <typename Real>
[[nodiscard]] auto reference_gamma(std::span<std::complex<Real> const> gamma)
		-> std::pair<std::vector<HighComplex>, std::vector<HighComplex>> {
	using boost::multiprecision::sqrt;
	return reference_recurrence(gamma.size(), [&](std::size_t index) {
		auto const exact = exact_bits(gamma[index]);
		auto const c = High{1} / sqrt(High{1} + exact.real * exact.real +
		                              exact.imaginary * exact.imaginary);
		return std::pair{c, multiply(c, exact)};
	});
}

template <typename Real>
[[nodiscard]] auto reference_phases(std::span<Real const> phases)
		-> std::pair<std::vector<HighComplex>, std::vector<HighComplex>> {
	using boost::multiprecision::cos;
	using boost::multiprecision::sin;
	return reference_recurrence(phases.size(), [&](std::size_t index) {
		auto const phase = High{phases[index]};
		return std::pair{cos(phase), HighComplex{sin(phase), High{0}}};
	});
}

template <typename Real>
[[nodiscard]] auto make_laurent(std::span<HighComplex const> coefficients,
                                int offset) -> direct::LaurentPolynomial<Real> {
	auto values = Eigen::VectorX<std::complex<Real>>{
			static_cast<Eigen::Index>(coefficients.size())};
	for (auto index = std::size_t{}; index < coefficients.size(); ++index) {
		values[static_cast<Eigen::Index>(index)] = {
				static_cast<Real>(coefficients[index].real),
				static_cast<Real>(coefficients[index].imaginary)};
	}
	return direct::LaurentPolynomial<Real>{std::move(values), offset};
}

template <typename Real>
[[nodiscard]] auto contains(access::Rectangle<Real> const& enclosure,
                            HighComplex const& value) -> bool {
	return High{enclosure.real.lower_unchecked()} <= value.real &&
	       value.real <= High{enclosure.real.upper_unchecked()} &&
	       High{enclosure.imaginary.lower_unchecked()} <= value.imaginary &&
	       value.imaginary <= High{enclosure.imaginary.upper_unchecked()};
}

template <typename Real>
[[nodiscard]] auto target_bits(direct::LaurentPolynomial<Real> const& target,
                               std::size_t index) -> HighComplex {
	return exact_bits(target.coeffs_dense()[static_cast<Eigen::Index>(index)]);
}

template <typename Real>
[[nodiscard]] auto l1_residual(std::span<HighComplex const> reconstructed,
                               direct::LaurentPolynomial<Real> const& target)
		-> High {
	auto sum = High{};
	for (auto index = std::size_t{}; index < reconstructed.size(); ++index) {
		sum +=
				magnitude(subtract(reconstructed[index], target_bits(target, index)));
	}
	return sum;
}

template <typename Real>
[[nodiscard]] auto dyadic_gamma_fixture() -> std::vector<std::complex<Real>> {
	return {{Real{0x1p-2}, Real{0x1p-3}},
	        {Real{-0x1.8p-2}, Real{0x1p-1}},
	        {Real{0x1p-4}, Real{-0x1p-2}}};
}

template <typename Real>
[[nodiscard]] auto nondyadic_cancellation_fixture()
		-> std::vector<std::complex<Real>> {
	return {{intended<Real>("0.3"), intended<Real>("0.4")},
	        {intended<Real>("-0.3"), intended<Real>("-0.4")},
	        {intended<Real>("0.1"), intended<Real>("-0.2")}};
}

class RoundingModeGuard final {
 public:
	RoundingModeGuard() : previous_{std::fegetround()} {
		REQUIRE(previous_ != -1);
	}
	~RoundingModeGuard() { CHECK(std::fesetround(previous_) == 0); }

	RoundingModeGuard(RoundingModeGuard const&) = delete;
	auto operator=(RoundingModeGuard const&) -> RoundingModeGuard& = delete;

 private:
	int previous_{};
};

TEMPLATE_TEST_CASE("direct SU(2) certificate exposes checked canonical plans",
                   "[qsp][direct-certificate][plan]",
                   float,
                   double,
                   long double) {
	using Real = TestType;
	using Rectangle = access::Rectangle<Real>;

	auto const gamma = Plan::gamma<Real>(3U);
	REQUIRE(gamma.has_value());
	CHECK(gamma->factor_layers() == 3U);
	CHECK(gamma->coefficient_updates() == 12U);
	CHECK(gamma->comparison_unions() == 6U);
	CHECK(gamma->work() == 21U);
	CHECK(gamma->workspace_bytes() == 12U * sizeof(Rectangle));
	CHECK(gamma->a_support() == (std::pair{-2, 0}));
	CHECK(gamma->b_support() == (std::pair{0, 2}));
	CHECK(gamma->compares_pair());

	auto const phases = Plan::phases<Real>(3U);
	REQUIRE(phases.has_value());
	CHECK(phases->factor_layers() == 3U);
	CHECK(phases->coefficient_updates() == 12U);
	CHECK(phases->comparison_unions() == 3U);
	CHECK(phases->work() == 18U);
	CHECK(phases->workspace_bytes() == gamma->workspace_bytes());
	CHECK_FALSE(phases->compares_pair());

	STATIC_REQUIRE(
			(std::is_same_v<direct::Result<Real>,
			                std::expected<direct::Report<Real>, Failure>>));
	REQUIRE(Plan::gamma<Real>(8'106U).has_value());
	CHECK(Options{}.max_work >= Plan::gamma<Real>(8'106U)->work());
	CHECK(Options{}.max_workspace_bytes >=
	      Plan::gamma<Real>(8'106U)->workspace_bytes());
}

TEMPLATE_TEST_CASE(
		"direct gamma recurrence encloses independent exact-bit oracle",
		"[qsp][direct-certificate][gamma]",
		float,
		double,
		long double) {
	using Real = TestType;
	for (auto const& gamma :
	     {dyadic_gamma_fixture<Real>(), nondyadic_cancellation_fixture<Real>()}) {
		auto const reference = reference_gamma<Real>(gamma);
		auto reconstructed = access::reconstruct_gamma<Real>(gamma);
		REQUIRE(reconstructed.has_value());
		REQUIRE(reconstructed->a.size() == gamma.size());
		REQUIRE(reconstructed->b.size() == gamma.size());
		for (auto index = std::size_t{}; index < gamma.size(); ++index) {
			CHECK(contains(reconstructed->a[index], reference.first[index]));
			CHECK(contains(reconstructed->b[index], reference.second[index]));
		}

		auto const a = make_laurent<Real>(reference.first,
		                                  -static_cast<int>(gamma.size() - 1U));
		auto const b = make_laurent<Real>(reference.second, 0);
		auto const report = direct::certify_gamma<Real>(gamma, a, b);
		REQUIRE(report.has_value());
		REQUIRE(report->reconstruction_upper_bound().has_value());
		auto const a_residual = l1_residual(reference.first, a);
		auto const b_residual = l1_residual(reference.second, b);
		CHECK(High{*report->reconstruction_upper_bound()} >=
		      a_residual + b_residual);
		CHECK(High{report->response_upper_bound()} >= b_residual);
	}
}

TEMPLATE_TEST_CASE("direct phase recurrence certifies exact stored phase bits",
                   "[qsp][direct-certificate][phase]",
                   float,
                   double,
                   long double) {
	using Real = TestType;
	auto const phases =
			std::vector<Real>{Real{0x1.8p-2}, Real{-0x1p-2}, intended<Real>("0.3")};
	auto const reference = reference_phases<Real>(phases);
	auto reconstructed = access::reconstruct_phases<Real>(phases);
	REQUIRE(reconstructed.has_value());
	for (auto index = std::size_t{}; index < phases.size(); ++index) {
		CHECK(contains(reconstructed->a[index], reference.first[index]));
		CHECK(contains(reconstructed->b[index], reference.second[index]));
	}
	auto const b = make_laurent<Real>(reference.second, 0);
	auto const report = direct::certify_phases<Real>(phases, b);
	REQUIRE(report.has_value());
	CHECK_FALSE(report->reconstruction_upper_bound().has_value());
	auto const b_residual = l1_residual(reference.second, b);
	CHECK(High{report->response_upper_bound()} >= b_residual);
}

TEMPLATE_TEST_CASE("direct phase certificate observes one stored-bit step",
                   "[qsp][direct-certificate][phase][ulp]",
                   float,
                   double,
                   long double) {
	using Real = TestType;
	auto const base = Real{0x1.8p-2};
	auto const changed =
			std::nextafter(base, std::numeric_limits<Real>::infinity());
	auto const base_phases = std::vector<Real>{base};
	auto const changed_phases = std::vector<Real>{changed};
	auto const reference = reference_phases<Real>(base_phases);
	auto const changed_reference = reference_phases<Real>(changed_phases);
	auto const target = make_laurent<Real>(reference.second, 0);

	auto const base_state = access::reconstruct_phases<Real>(base_phases);
	auto const changed_state = access::reconstruct_phases<Real>(changed_phases);
	REQUIRE(base_state.has_value());
	REQUIRE(changed_state.has_value());
	CHECK((base_state->b[0].real.lower_unchecked() !=
	           changed_state->b[0].real.lower_unchecked() ||
	       base_state->b[0].real.upper_unchecked() !=
	           changed_state->b[0].real.upper_unchecked()));
	CHECK(contains(changed_state->b[0], changed_reference.second[0]));

	auto const report = direct::certify_phases<Real>(changed_phases, target);
	REQUIRE(report.has_value());
	auto const exact_changed_residual =
			l1_residual(changed_reference.second, target);
	CHECK(exact_changed_residual > High{});
	CHECK(High{report->response_upper_bound()} >= exact_changed_residual);
}

TEMPLATE_TEST_CASE(
		"direct phase Taylor enclosure remains finite near pi over two",
		"[qsp][direct-certificate][phase][range]",
		float,
		double,
		long double) {
	using Real = TestType;
	auto const rounded_half_pi = std::numbers::pi_v<Real> / Real{2};
	auto const near_half_pi = std::nextafter(rounded_half_pi, Real{});
	auto const phases = std::vector<Real>{near_half_pi};
	auto const reference = reference_phases<Real>(phases);
	auto const target = make_laurent<Real>(reference.second, 0);

	auto const state = access::reconstruct_phases<Real>(phases);
	REQUIRE(state.has_value());
	CHECK(contains(state->a[0], reference.first[0]));
	CHECK(contains(state->b[0], reference.second[0]));
	auto const report = direct::certify_phases<Real>(phases, target);
	REQUIRE(report.has_value());
	CHECK(std::isfinite(report->response_upper_bound()));

	auto const outside = std::vector<Real>{Real{2}};
	auto const rejected = direct::certify_phases<Real>(outside, target);
	REQUIRE_FALSE(rejected.has_value());
	CHECK(rejected.error() == Failure::InvalidInput);
}

TEMPLATE_TEST_CASE("direct certificate caps have exact success semantics",
                   "[qsp][direct-certificate][resources]",
                   float,
                   double,
                   long double) {
	using Real = TestType;
	auto const gamma = dyadic_gamma_fixture<Real>();
	auto const reference = reference_gamma<Real>(gamma);
	auto const a = make_laurent<Real>(reference.first, -2);
	auto const b = make_laurent<Real>(reference.second, 0);
	auto const plan = Plan::gamma<Real>(gamma.size());
	REQUIRE(plan.has_value());

	auto const exact = direct::certify_gamma<Real>(
			gamma, a, b,
			{.max_work = plan->work(),
			 .max_workspace_bytes = plan->workspace_bytes()});
	REQUIRE(exact.has_value());
	auto const work_limited = direct::certify_gamma<Real>(
			gamma, a, b,
			{.max_work = plan->work() - 1U,
			 .max_workspace_bytes = plan->workspace_bytes()});
	REQUIRE_FALSE(work_limited.has_value());
	CHECK(work_limited.error() == Failure::WorkLimit);
	auto const workspace_limited = direct::certify_gamma<Real>(
			gamma, a, b,
			{.max_work = plan->work(),
			 .max_workspace_bytes = plan->workspace_bytes() - 1U});
	REQUIRE_FALSE(workspace_limited.has_value());
	CHECK(workspace_limited.error() == Failure::WorkspaceLimit);
}

TEMPLATE_TEST_CASE("direct certificate validates support and plan scaling",
                   "[qsp][direct-certificate][validation]",
                   float,
                   double,
                   long double) {
	using Real = TestType;
	auto const small = Plan::gamma<Real>(3U);
	auto const large = Plan::gamma<Real>(7U);
	REQUIRE(small.has_value());
	REQUIRE(large.has_value());
	CHECK(small->coefficient_updates() == 3U * 4U);
	CHECK(large->coefficient_updates() == 7U * 8U);
	CHECK(large->workspace_bytes() * 3U == small->workspace_bytes() * 7U);
	CHECK(Plan::gamma<Real>(0U).error() == Failure::InvalidInput);
	auto const unsupported =
			static_cast<std::size_t>(std::numeric_limits<int>::max()) + 1U;
	CHECK(Plan::gamma<Real>(unsupported).error() == Failure::SupportRange);

	auto const gamma = std::vector<std::complex<Real>>{{Real{}, Real{}}};
	auto const reference = reference_gamma<Real>(gamma);
	auto const a = make_laurent<Real>(reference.first, 0);
	auto const wrong_b = make_laurent<Real>(reference.second, 1);
	auto const rejected = direct::certify_gamma<Real>(gamma, a, wrong_b);
	REQUIRE_FALSE(rejected.has_value());
	CHECK(rejected.error() == Failure::SupportRange);
}

TEMPLATE_TEST_CASE(
		"direct certificate restores the caller floating environment",
		"[qsp][direct-certificate][fenv]",
		float,
		double,
		long double) {
	using Real = TestType;
	auto const gamma = dyadic_gamma_fixture<Real>();
	auto const reference = reference_gamma<Real>(gamma);
	auto const a = make_laurent<Real>(reference.first, -2);
	auto const b = make_laurent<Real>(reference.second, 0);

	RoundingModeGuard restore;
	REQUIRE(std::fesetround(FE_DOWNWARD) == 0);
	auto const result = direct::certify_gamma<Real>(gamma, a, b);
	CHECK(std::fegetround() == FE_DOWNWARD);
	REQUIRE(result.has_value());
}

}  // namespace
