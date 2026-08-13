#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cfenv>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <initializer_list>
#include <limits>
#include <optional>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

#include <boost/math/constants/constants.hpp>
#include <boost/multiprecision/cpp_dec_float.hpp>

#include "disc_norm_adaptive.hpp"
#include "disc_norm_general.hpp"
#include "polynomial.hpp"
#include "polynomial/disc_norm.hpp"

namespace polynomial = qsp_tools::polynomial;
namespace adaptive = qsp_tools::polynomial::detail::adaptive;
namespace general = qsp_tools::polynomial::detail::general_disc;

namespace {
using Real = double;
using Complex = std::complex<Real>;
using High = boost::multiprecision::cpp_dec_float_100;
using HighComplex = std::complex<High>;
using Interval = quest_qsvt::intervals::interval<Real>;
using Rectangle = polynomial::ComplexRectangle<Real>;
using TaylorContext = general::GeneralTaylorContext<Real>;
using Working = general::TrimmedWorkingPolynomial<Real>;

template <typename Value, typename Error>
auto require_value(std::expected<Value, Error> result) -> Value {
	if (!result) {
		INFO("unexpected error code: " << static_cast<int>(result.error()));
	}
	REQUIRE(result.has_value());
	return std::move(*result);
}

template <polynomial::Basis B>
auto certify(polynomial::Polynomial<Complex, B> const& value,
             Complex center,
             Real radius,
             polynomial::SupNormConfig<Real> const& config = {})
		-> std::expected<polynomial::SupNormEnclosure<Real>,
                     polynomial::SupNormFailure> {
	return polynomial::make_certified_disc_norm_input(value, center, radius)
	    .and_then([&](auto input) {
				return polynomial::certify_sup_norm_on_disc(std::move(input), config);
			});
}

auto exact_component(Interval const& component, Real value) -> bool {
	return component.lower_unchecked() == value &&
	       component.upper_unchecked() == value;
}

auto contains(Interval const& interval, High const& value) -> bool {
	return High{interval.lower_unchecked()} <= value &&
	       value <= High{interval.upper_unchecked()};
}

auto contains(Rectangle const& rectangle, HighComplex const& value) -> bool {
	return contains(rectangle.real(), value.real()) &&
	       contains(rectangle.imaginary(), value.imag());
}

auto high_magnitude(HighComplex const& value) -> High {
	using boost::multiprecision::sqrt;
	return sqrt((value.real() * value.real()) + (value.imag() * value.imag()));
}

auto high_power(HighComplex base, int exponent) -> HighComplex {
	auto const signed_exponent = static_cast<std::int64_t>(exponent);
	auto remaining = signed_exponent < 0
	                     ? static_cast<std::uint64_t>(-signed_exponent)
	                     : static_cast<std::uint64_t>(signed_exponent);
	auto result = HighComplex{High{1}, High{}};
	while (remaining != 0) {
		if ((remaining & std::uint64_t{1}) != 0) {
			result *= base;
		}
		remaining >>= 1U;
		if (remaining != 0) {
			base *= base;
		}
	}
	return signed_exponent < 0 ? HighComplex{High{1}, High{}} / result : result;
}

auto high_dyadic_unit_root(std::int64_t numerator, std::uint64_t denominator)
		-> HighComplex {
	auto residue = numerator % static_cast<std::int64_t>(denominator);
	if (residue < 0) {
		residue += static_cast<std::int64_t>(denominator);
	}
	auto const quarter = static_cast<std::int64_t>(denominator / 4);
	if (residue == 0) {
		return {High{1}, High{}};
	}
	if (residue == quarter) {
		return {High{}, High{1}};
	}
	if (residue == 2 * quarter) {
		return {-High{1}, High{}};
	}
	if (residue == 3 * quarter) {
		return {High{}, -High{1}};
	}
	auto const theta =
			(High{2} * boost::math::constants::pi<High>() * High{residue}) /
			High{denominator};
	using boost::multiprecision::cos;
	using boost::multiprecision::sin;
	return {cos(theta), sin(theta)};
}

auto high_value_and_angular_derivative(
		std::span<HighComplex const> coefficients,
		int first_exponent,
		HighComplex const& physical_point,
		HighComplex const& unit_root,
		High const& radius) -> std::pair<HighComplex, HighComplex> {
	auto value = HighComplex{};
	auto derivative = HighComplex{};
	for (auto index = std::size_t{}; index < coefficients.size(); ++index) {
		auto const exponent = first_exponent + static_cast<int>(index);
		value += coefficients[index] * high_power(physical_point, exponent);
		if (exponent != 0) {
			derivative += High{exponent} * coefficients[index] *
			              high_power(physical_point, exponent - 1);
		}
	}
	auto const angular =
			HighComplex{High{}, High{1}} * radius * unit_root * derivative;
	return {value, angular};
}

auto rectangle_point(Complex value) -> Rectangle {
	return {Interval::point(value.real()), Interval::point(value.imag())};
}

struct injected_rounding_state {
	int mode{FE_TONEAREST};
	int set_calls{};
	bool fail_current{};
	bool fail_upward{};
	bool fail_restore{};
};

struct injected_rounding_control {
	injected_rounding_state* state{};
	[[nodiscard]] auto current() const noexcept -> int {
		return state->fail_current ? -1 : state->mode;
	}
	[[nodiscard]] auto set(int mode) const noexcept -> bool {
		++state->set_calls;
		if ((mode == FE_UPWARD && state->fail_upward) ||
		    (mode != FE_UPWARD && state->fail_restore)) {
			return false;
		}
		state->mode = mode;
		return true;
	}
};

class rounding_restore final {
 public:
	rounding_restore() noexcept : mode_{std::fegetround()} {}
	~rounding_restore() noexcept {
		if (mode_ >= 0) {
			static_cast<void>(std::fesetround(mode_));
		}
	}

	rounding_restore(rounding_restore const&) = delete;
	auto operator=(rounding_restore const&) -> rounding_restore& = delete;

 private:
	int mode_{};
};

auto adaptive_config() -> polynomial::SupNormConfig<Real> {
	return require_value(polynomial::SupNormConfig<Real>::create(
			{.absolute_tolerance = 1.0e-8,
	     .relative_tolerance = 0.0,
	     .maximum_grid_size = std::size_t{1} << 16,
	     .maximum_arc_count = std::size_t{1} << 17,
	     .maximum_refinements = std::size_t{1} << 15,
	     .maximum_adaptive_work = std::size_t{1} << 28,
	     .maximum_workspace_bytes = std::numeric_limits<std::size_t>::max()}));
}
}  // namespace

static_assert(
		!std::is_copy_constructible_v<general::ConvertedWorkingPolynomial<Real>>);
static_assert(std::is_nothrow_move_constructible_v<
							general::ConvertedWorkingPolynomial<Real>>);
static_assert(
		!std::is_copy_constructible_v<general::TrimmedWorkingPolynomial<Real>>);
static_assert(std::is_nothrow_move_constructible_v<
							general::TrimmedWorkingPolynomial<Real>>);
static_assert(!std::is_aggregate_v<TaylorContext>);
static_assert(!std::is_default_constructible_v<TaylorContext>);
static_assert(
		!std::constructible_from<TaylorContext, Interval, std::optional<Interval>>);
static_assert(requires(Working const& working) {
	{ working.taylor_context() } -> std::same_as<TaylorContext const&>;
});
static_assert(requires(TaylorContext const& context) {
	{ context.second_derivative_bound() } -> std::same_as<Interval const&>;
	{
		context.positive_disc_distance()
	} -> std::same_as<std::optional<Interval> const&>;
});
static_assert(requires(Working const& working,
                       Rectangle const& boundary_point,
                       Rectangle const& unit_root) {
	{
		general::evaluate_taylor_point(working.coefficients(),
		                               working.first_exponent(), boundary_point,
		                               unit_root, Real{1}, working.taylor_context())
	} -> std::same_as<
			std::expected<std::pair<Rectangle, Rectangle>, general::Failure>>;
});
static_assert(
		!std::is_copy_constructible_v<general::ClassifiedWorkingPolynomial<Real>>);
static_assert(std::is_nothrow_move_constructible_v<
							general::ClassifiedWorkingPolynomial<Real>>);

template <typename Classified>
concept exposes_tail_policy =
		requires(Classified const& value) { value.policy(); };

template <typename Classified>
concept exposes_tail_threshold =
		requires(Classified const& value) { value.threshold(); };

static_assert(!exposes_tail_policy<general::ClassifiedWorkingPolynomial<Real>>);
static_assert(
		!exposes_tail_threshold<general::ClassifiedWorkingPolynomial<Real>>);

TEST_CASE("Working conversion exposes an exact structural resource plan",
          "[unit][supnorm][disc][general][conversion][work]") {
	auto const direct = require_value(
			general::outward_conversion_plan<Real>(polynomial::Basis::Monomial, 3));
	CHECK(direct.coefficient_scans == 3);
	CHECK(direct.native_recurrence_steps == 0);
	CHECK(direct.interval_operations == 0);
	CHECK(direct.coefficient_peak_slots == 3);

	auto const chebyshev = require_value(
			general::outward_conversion_plan<Real>(polynomial::Basis::Chebyshev, 3));
	CHECK(chebyshev.coefficient_scans == 9);
	CHECK(chebyshev.native_recurrence_steps == 1);
	CHECK(chebyshev.interval_operations == 12);
	CHECK(chebyshev.coefficient_peak_slots == 12);

	auto const laguerre = require_value(
			general::outward_conversion_plan<Real>(polynomial::Basis::Laguerre, 3));
	CHECK(laguerre.interval_operations == 14);
	auto const jacobi = require_value(
			general::outward_conversion_plan<Real>(polynomial::Basis::Jacobi, 3));
	CHECK(jacobi.interval_operations == 19);

	auto overflow = general::outward_conversion_plan<Real>(
			polynomial::Basis::Chebyshev, std::numeric_limits<std::size_t>::max());
	REQUIRE_FALSE(overflow);
	CHECK(overflow.error() == general::Failure::ResourceOverflow);
}

TEST_CASE("Ordinary conversion stops before an exact-zero allocated suffix",
          "[unit][supnorm][disc][general][conversion][active-support]") {
	constexpr auto source_count = Eigen::Index{1024};
	constexpr auto active_basis_count = std::size_t{2};
	auto const plan = require_value(general::outward_conversion_plan<Real>(
			polynomial::Basis::Chebyshev, static_cast<std::size_t>(source_count),
			active_basis_count));
	CHECK(plan.coefficient_scans == 2050);
	CHECK(plan.native_recurrence_steps == 0);
	CHECK(plan.interval_operations == 6);
	CHECK(plan.coefficient_peak_slots == 4096);
	auto const impossible = general::outward_conversion_plan<Real>(
			polynomial::Basis::Chebyshev, static_cast<std::size_t>(source_count),
			static_cast<std::size_t>(source_count) + 1);
	REQUIRE_FALSE(impossible);
	CHECK(impossible.error() == general::Failure::InvalidSupport);

	Eigen::VectorX<Complex> coefficients =
			Eigen::VectorX<Complex>::Zero(source_count);
	coefficients[0] = Complex{1.0, 0.0};
	coefficients[1] = Complex{1.0, 0.0};
	polynomial::Chebyshev<Complex> const source{std::move(coefficients)};

	auto converted = general::outward_convert_to_working(source);
	REQUIRE(converted.has_value());
	CHECK(converted->coefficients().size() ==
	      static_cast<std::size_t>(source_count));
	REQUIRE(converted->active_support().has_value());
	CHECK(converted->active_support()->first_exponent() == 0);
	CHECK(converted->active_support()->last_exponent() == 1);
	CHECK(converted->active_support()->nonzero_count() == 2);
	CHECK(exact_component(converted->coefficients()[2].real(), 0.0));
	CHECK(exact_component(converted->coefficients().back().real(), 0.0));
}

TEST_CASE("General rounding guard reports setup body and restore failures",
          "[unit][supnorm][disc][general][rounding]") {
	auto state = injected_rounding_state{.fail_current = true};
	auto run = [&] {
		return general::with_upward_rounding(injected_rounding_control{&state}, [] {
			return std::expected<int, general::Failure>{17};
		});
	};
	auto result = run();
	REQUIRE_FALSE(result);
	CHECK(result.error() == general::Failure::DirectedRoundingFailure);
	CHECK(state.set_calls == 0);

	state = injected_rounding_state{.fail_upward = true};
	result = run();
	REQUIRE_FALSE(result);
	CHECK(result.error() == general::Failure::DirectedRoundingFailure);
	CHECK(state.set_calls == 1);

	state = injected_rounding_state{.fail_restore = true};
	result = run();
	REQUIRE_FALSE(result);
	CHECK(result.error() == general::Failure::DirectedRoundingFailure);
	CHECK(state.mode == FE_UPWARD);
	CHECK(state.set_calls == 2);

	state = injected_rounding_state{};
	result = general::with_upward_rounding(injected_rounding_control{&state}, [] {
		return std::expected<int, general::Failure>{
				std::unexpected(general::Failure::NonFiniteCoefficient)};
	});
	REQUIRE_FALSE(result);
	CHECK(result.error() == general::Failure::NonFiniteCoefficient);
	CHECK(state.mode == FE_TONEAREST);

	state = injected_rounding_state{};
	result = general::with_upward_rounding(
			injected_rounding_control{&state},
			[]() -> std::expected<int, general::Failure> { throw std::bad_alloc{}; });
	REQUIRE_FALSE(result);
	CHECK(result.error() == general::Failure::AllocationFailure);
	CHECK(state.mode == FE_TONEAREST);

	state = injected_rounding_state{};
	result = general::with_upward_rounding(
			injected_rounding_control{&state},
			[]() -> std::expected<int, general::Failure> {
				throw std::runtime_error{"injected"};
			});
	REQUIRE_FALSE(result);
	CHECK(result.error() == general::Failure::OutwardArithmeticFailure);
	CHECK(state.mode == FE_TONEAREST);
}

TEST_CASE("General kernels preserve every standard ambient rounding mode",
          "[unit][supnorm][disc][general][rounding][ambient]") {
	rounding_restore restore;
	for (auto mode :
	     std::array{FE_TONEAREST, FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO}) {
		REQUIRE(std::fesetround(mode) == 0);
		polynomial::Monomial<Complex> const value{
				{Complex{1.0, 0.0}, Complex{1.0, 0.0}}};
		auto converted = require_value(general::outward_convert_to_working(value));
		CHECK(std::fegetround() == mode);
		auto trimmed = require_value(general::trim_working_coefficients(
				std::move(converted), polynomial::CoefficientTailPolicy::ExactZero,
				Real{}, Complex{0.5, 0.25}, Real{0.25}));
		CHECK(std::fegetround() == mode);
		auto arc = require_value(general::enclose_dyadic_boundary_arc<Real>(
				Complex{0.5, 0.25}, Real{0.25}, 1, 4));
		CHECK(std::fegetround() == mode);
		auto range = require_value(general::enclose_rectangular_range<Real>(
				trimmed.coefficients(), trimmed.first_exponent(), arc.boundary_arc()));
		CHECK(std::fegetround() == mode);
		REQUIRE(range.enclosure());
		static_cast<void>(
				require_value(general::magnitude_upper(*range.enclosure())));
		CHECK(std::fegetround() == mode);
	}
}

TEST_CASE("Outward conversion trims only after basis cancellation",
          "[unit][supnorm][disc][general][conversion]") {
	polynomial::Chebyshev<Complex> const source{
			{Complex{1.0, 0.0}, Complex{}, Complex{1.0, 0.0}}};
	auto converted = require_value(general::outward_convert_to_working(source));

	CHECK(converted.working_basis() == polynomial::Basis::Monomial);
	CHECK(converted.first_exponent() == 0);
	REQUIRE(converted.coefficients().size() == 3);
	CHECK(exact_component(converted.coefficients()[0].real(), 0.0));
	CHECK(exact_component(converted.coefficients()[0].imaginary(), 0.0));
	CHECK(exact_component(converted.coefficients()[1].real(), 0.0));
	CHECK(exact_component(converted.coefficients()[1].imaginary(), 0.0));
	CHECK(exact_component(converted.coefficients()[2].real(), 2.0));
	CHECK(exact_component(converted.coefficients()[2].imaginary(), 0.0));
	REQUIRE(converted.active_support());
	CHECK(converted.active_support()->first_exponent() == 2);
	CHECK(converted.active_support()->last_exponent() == 2);
	CHECK(converted.active_support()->nonzero_count() == 1);
}

TEST_CASE("Working conversion respects the admitted integer exponent range",
          "[unit][supnorm][disc][general][conversion][portability]") {
	auto invalid = polynomial::Laurent<Complex>::create(
			{Complex{1.0, 0.0}, Complex{1.0, 0.0}}, std::numeric_limits<int>::max());
	REQUIRE_FALSE(invalid);
	CHECK(invalid.error() == polynomial::PolynomialError::ExponentRangeOverflow);

	auto endpoint = require_value(polynomial::Laurent<Complex>::create(
			{Complex{1.0, 0.0}}, std::numeric_limits<int>::max()));
	auto converted = require_value(general::outward_convert_to_working(endpoint));
	CHECK(converted.first_exponent() == std::numeric_limits<int>::max());
	REQUIRE(converted.active_support());
	CHECK(converted.active_support()->first_exponent() ==
	      std::numeric_limits<int>::max());
	CHECK(converted.active_support()->last_exponent() ==
	      std::numeric_limits<int>::max());
}

TEST_CASE("Threshold equality is decided in the outward working domain",
          "[unit][supnorm][disc][general][tail]") {
	auto const threshold = Real{1} / Real{64};
	polynomial::Chebyshev<Complex> const source{
			{Complex{Real{65} / Real{64}, 0.0}, Complex{}, Complex{1.0, 0.0}}};
	auto converted = require_value(general::outward_convert_to_working(source));
	auto const classification_plan =
			general::trim_classification_plan<Real>(converted.coefficients().size());
	CHECK(classification_plan.coefficient_scans == 3);
	CHECK(classification_plan.interval_operations == 3);
	CHECK(classification_plan.transition_index_bytes == 3);
	auto classified = require_value(general::classify_working_coefficients(
			std::move(converted), polynomial::CoefficientTailPolicy::Threshold,
			threshold));
	CHECK(classified.active_span() == 1);
	auto const execution_plan = require_value(
			general::trim_execution_plan(classified, Complex{0.5, 0.0}, Real{0.25}));
	CHECK(execution_plan.coefficient_peak_slots == 7);
	CHECK(execution_plan.transition_index_bytes == 3);
	auto trimmed = require_value(general::execute_trim_working_coefficients(
			std::move(classified), Complex{0.5, 0.0}, Real{0.25}));

	REQUIRE(trimmed.converted_support());
	CHECK(trimmed.converted_support()->first_exponent() == 0);
	CHECK(trimmed.converted_support()->last_exponent() == 2);
	CHECK(trimmed.converted_support()->nonzero_count() == 2);
	REQUIRE(trimmed.retained_support());
	CHECK(trimmed.retained_support()->first_exponent() == 2);
	CHECK(trimmed.retained_support()->last_exponent() == 2);
	CHECK(trimmed.retained_support()->nonzero_count() == 1);
	CHECK(trimmed.discarded_coefficient_count() == 2);
	CHECK(trimmed.discarded_l1_upper_bound() == threshold);
	CHECK(trimmed.disc_weighted_upper_bound() == threshold);
}

TEST_CASE("Trim execution plan charges signed radial work exactly",
          "[unit][supnorm][disc][general][tail][work]") {
	auto const source = polynomial::Laurent<Complex>(
			std::initializer_list<Complex>{Complex{Real{1} / Real{1024}, 0.0},
	                                   Complex{Real{1} / Real{64}, 0.0},
	                                   Complex{Real{1} / Real{8}, 0.0}},
			-1);
	auto converted = require_value(general::outward_convert_to_working(source));
	auto classified = require_value(general::classify_working_coefficients(
			std::move(converted), polynomial::CoefficientTailPolicy::Threshold,
			Real{1}));
	CHECK(classified.active_span() == 0);
	auto const plan = require_value(
			general::trim_execution_plan(classified, Complex{2.0, 0.0}, Real{0.5}));
	CHECK(plan.coefficient_scans == 3);
	CHECK(plan.interval_operations == 18);
	CHECK(plan.exact_geometry_proofs == 1);
	CHECK(plan.coefficient_peak_slots == 6);
	CHECK(plan.transition_index_bytes == 3);

	auto trimmed = require_value(general::execute_trim_working_coefficients(
			std::move(classified), Complex{2.0, 0.0}, Real{0.5}));
	CHECK(trimmed.coefficients().empty());
	CHECK(trimmed.discarded_coefficient_count() == 3);
	CHECK(trimmed.disc_weighted_upper_bound() > Real{});
}

TEST_CASE("Taylor preparation charges every retained exponent exactly",
          "[unit][supnorm][disc][general][taylor][work]") {
	struct PlanCase {
		int exponent;
		std::size_t interval_operations;
		std::size_t exact_geometry_proofs;
	};
	constexpr auto cases =
			std::array{PlanCase{0, 3, 0}, PlanCase{1, 5, 0}, PlanCase{2, 10, 0},
	               PlanCase{3, 12, 0}, PlanCase{-1, 16, 1}};

	for (auto const& item : cases) {
		INFO("retained exponent: " << item.exponent);
		polynomial::Laurent<Complex> const source{
				std::initializer_list<Complex>{Complex{1.0, 0.0}}, item.exponent};
		auto converted = require_value(general::outward_convert_to_working(source));
		auto classified = require_value(general::classify_working_coefficients(
				std::move(converted), polynomial::CoefficientTailPolicy::ExactZero,
				Real{}));
		auto const plan = require_value(
				general::trim_execution_plan(classified, Complex{2.0, 0.0}, Real{0.5}));
		CHECK(plan.coefficient_scans == 1);
		CHECK(plan.interval_operations == item.interval_operations);
		CHECK(plan.exact_geometry_proofs == item.exact_geometry_proofs);
		CHECK(plan.coefficient_peak_slots == 3);
		CHECK(plan.transition_index_bytes == 1);

		auto working = require_value(general::execute_trim_working_coefficients(
				std::move(classified), Complex{2.0, 0.0}, Real{0.5}));
		CHECK(working.taylor_context().positive_disc_distance().has_value() ==
		      (item.exponent < 0));
	}
}

TEST_CASE("Outward ordinary-basis recurrences enclose their monomial forms",
          "[unit][supnorm][disc][general][conversion]") {
	auto check = [](auto const& source, std::span<High const> expected) {
		auto converted = require_value(general::outward_convert_to_working(source));
		CHECK(converted.working_basis() == polynomial::Basis::Monomial);
		CHECK(converted.first_exponent() == 0);
		REQUIRE(converted.coefficients().size() == expected.size());
		for (auto index = std::size_t{}; index < expected.size(); ++index) {
			CHECK(contains(converted.coefficients()[index].real(), expected[index]));
			CHECK(exact_component(converted.coefficients()[index].imaginary(), 0.0));
		}
	};

	auto const physicists = polynomial::BasisParams<Real>::hermite(
			polynomial::HermiteConvention::Physicists);
	auto const probabilists = polynomial::BasisParams<Real>::hermite(
			polynomial::HermiteConvention::Probabilists);
	polynomial::Hermite<Complex> const h3_phys{
			{Complex{}, Complex{}, Complex{}, Complex{1.0, 0.0}}, 0, physicists};
	polynomial::Hermite<Complex> const h3_prob{
			{Complex{}, Complex{}, Complex{}, Complex{1.0, 0.0}}, 0, probabilists};
	auto const phys_expected = std::vector<High>{0, -12, 0, 8};
	auto const prob_expected = std::vector<High>{0, -3, 0, 1};
	check(h3_phys, phys_expected);
	check(h3_prob, prob_expected);

	auto const laguerre_params =
			require_value(polynomial::BasisParams<Real>::laguerre(Real{0.5}));
	polynomial::Laguerre<Complex> const l2{
			{Complex{}, Complex{}, Complex{1.0, 0.0}}, 0, laguerre_params};
	auto const laguerre_expected =
			std::vector<High>{High{15} / 8, High{-5} / 2, High{1} / 2};
	check(l2, laguerre_expected);

	auto const jacobi_params = require_value(
			polynomial::BasisParams<Real>::jacobi(Real{0.5}, Real{0.25}));
	polynomial::Jacobi<Complex> const p2{
			{Complex{}, Complex{}, Complex{1.0, 0.0}}, 0, jacobi_params};
	auto const a = High{1} / 2;
	auto const b = High{1} / 4;
	auto const n = High{2};
	auto const s = (High{2} * n) + a + b;
	auto const denominator = High{2} * n * (n + a + b) * (s - High{2});
	auto const x = ((s - 1) * s * (s - 2)) / denominator;
	auto const constant = ((s - 1) * ((a * a) - (b * b))) / denominator;
	auto const previous = (High{2} * (n + a - 1) * (n + b - 1) * s) / denominator;
	auto const p1_constant = (a - b) / 2;
	auto const p1_linear = (a + b + 2) / 2;
	auto const jacobi_expected = std::vector<High>{
			(constant * p1_constant) - previous,
			(x * p1_constant) + (constant * p1_linear), x * p1_linear};
	check(p2, jacobi_expected);
}

TEST_CASE("Laurent trimming uses outward rho and delta exponent weights",
          "[unit][supnorm][disc][general][tail]") {
	polynomial::Laurent<Complex> const source{
			{Complex{Real{1} / 64, 0.0}, Complex{2.0, 0.0}}, -1};
	auto converted = require_value(general::outward_convert_to_working(source));
	auto trimmed = require_value(general::trim_working_coefficients(
			std::move(converted), polynomial::CoefficientTailPolicy::Threshold,
			Real{1} / 64, Complex{2.0, 0.0}, Real{0.5}));

	CHECK(trimmed.discarded_coefficient_count() == 1);
	CHECK(trimmed.discarded_l1_upper_bound() >= Real{1} / 64);
	CHECK(trimmed.disc_weighted_upper_bound() >= Real{1} / 96);
	REQUIRE(trimmed.retained_support());
	CHECK(trimmed.retained_support()->first_exponent() == 0);
	CHECK(trimmed.retained_support()->last_exponent() == 0);
	CHECK_FALSE(trimmed.taylor_context().positive_disc_distance());

	auto touching = require_value(general::outward_convert_to_working(source));
	auto rejected = general::trim_working_coefficients(
			std::move(touching), polynomial::CoefficientTailPolicy::Threshold,
			Real{1} / 64, Complex{0.5, 0.0}, Real{0.5});
	REQUIRE_FALSE(rejected);
	CHECK(rejected.error() == general::Failure::NonPositiveDiscDistance);
}

TEST_CASE("Exact-zero trimming skips unused radial geometry",
          "[unit][supnorm][disc][general][tail][portability]") {
	polynomial::Monomial<Complex> const value{{Complex{1.0, 0.0}, Complex{}}};
	auto converted = require_value(general::outward_convert_to_working(value));
	auto const largest = std::numeric_limits<Real>::max();
	auto trimmed = general::trim_working_coefficients(
			std::move(converted), polynomial::CoefficientTailPolicy::ExactZero,
			Real{}, Complex{largest, largest}, Real{1});
	REQUIRE(trimmed);
	CHECK(trimmed->discarded_coefficient_count() == 1);
	CHECK(trimmed->discarded_l1_upper_bound() == Real{});
	CHECK(trimmed->disc_weighted_upper_bound() == Real{});
}

TEST_CASE("Laurent tail weighting uses exact positive disc distance",
          "[unit][supnorm][disc][general][tail][near-tangent]") {
	auto const radius = std::nextafter(std::sqrt(Real{2}), Real{});
	polynomial::Laurent<Complex> const source{
			std::initializer_list<Complex>{Complex{Real{1} / Real{1024}, Real{}}},
			-1};
	auto converted = require_value(general::outward_convert_to_working(source));
	auto trimmed = require_value(general::trim_working_coefficients(
			std::move(converted), polynomial::CoefficientTailPolicy::Threshold,
			Real{1} / Real{1024}, Complex{1, 1}, radius));

	CHECK(trimmed.discarded_coefficient_count() == 1);
	CHECK(std::isfinite(trimmed.disc_weighted_upper_bound()));
	CHECK(trimmed.disc_weighted_upper_bound() > Real{});
	CHECK_FALSE(trimmed.taylor_context().positive_disc_distance());
}

TEST_CASE("Affine Taylor context encloses the exact angular curvature",
          "[unit][supnorm][disc][general][taylor][affine]") {
	polynomial::Monomial<Complex> const source{
			{Complex{0.5, -0.25}, Complex{3.0, 4.0}}};
	auto converted = require_value(general::outward_convert_to_working(source));
	auto working = require_value(general::trim_working_coefficients(
			std::move(converted), polynomial::CoefficientTailPolicy::ExactZero,
			Real{}, Complex{0.75, -0.25}, Real{0.25}));
	auto const& context = working.taylor_context();
	auto const& bound = context.second_derivative_bound();

	CHECK_FALSE(bound.is_empty());
	CHECK(std::isfinite(bound.lower_unchecked()));
	CHECK(std::isfinite(bound.upper_unchecked()));
	CHECK(contains(bound, High{5} / High{4}));
	CHECK_FALSE(context.positive_disc_distance());
}

TEST_CASE("Laurent Taylor context encloses reciprocal curvature and distance",
          "[unit][supnorm][disc][general][taylor][laurent]") {
	polynomial::Laurent<Complex> const source{
			std::initializer_list<Complex>{Complex{1.0, 0.0}}, -1};
	auto converted = require_value(general::outward_convert_to_working(source));
	auto working = require_value(general::trim_working_coefficients(
			std::move(converted), polynomial::CoefficientTailPolicy::ExactZero,
			Real{}, Complex{2.0, 0.0}, Real{0.5}));
	auto const& context = working.taylor_context();

	CHECK(contains(context.second_derivative_bound(), High{10} / High{27}));
	REQUIRE(context.positive_disc_distance());
	CHECK(contains(*context.positive_disc_distance(), High{3} / High{2}));
	CHECK(context.positive_disc_distance()->lower_unchecked() > Real{});
}

TEST_CASE("Near-tangent Laurent Taylor context retains a positive distance",
          "[unit][supnorm][disc][general][taylor][near-tangent]") {
	auto const radius = std::nextafter(std::sqrt(Real{2}), Real{});
	polynomial::Laurent<Complex> const source{
			std::initializer_list<Complex>{Complex{1.0, 0.0}}, -1};
	auto converted = require_value(general::outward_convert_to_working(source));
	auto working = require_value(general::trim_working_coefficients(
			std::move(converted), polynomial::CoefficientTailPolicy::ExactZero,
			Real{}, Complex{1.0, 1.0}, radius));
	auto const& context = working.taylor_context();
	REQUIRE(context.positive_disc_distance());
	auto const exact_distance = sqrt(High{2}) - High{radius};

	CHECK(context.positive_disc_distance()->lower_unchecked() > Real{});
	CHECK(std::isfinite(context.positive_disc_distance()->upper_unchecked()));
	CHECK(contains(*context.positive_disc_distance(), exact_distance));
	CHECK(std::isfinite(context.second_derivative_bound().upper_unchecked()));
}

TEST_CASE("Dyadic Taylor arcs enclose the unit arc and affine boundary",
          "[unit][supnorm][disc][general][arc]") {
	auto const pi = require_value(
			qsp_tools::polynomial::detail::spectral::rigorous_pi<Real>());
	auto arc = require_value(general::enclose_dyadic_boundary_arc<Real>(
			Complex{2.0, 0.5}, Real{0.25}, 1, 2, pi));
	auto const root_half = sqrt(High{0.5});

	CHECK(contains(arc.unit_arc().real(), -root_half));
	CHECK(contains(arc.unit_arc().real(), root_half));
	CHECK(contains(arc.unit_arc().imaginary(), root_half));
	CHECK(exact_component(arc.center_root().real(), 0.0));
	CHECK(exact_component(arc.center_root().imaginary(), 1.0));
	CHECK(exact_component(arc.boundary_point().real(), 2.0));
	CHECK(exact_component(arc.boundary_point().imaginary(), 0.75));
	CHECK(contains(arc.boundary_arc().real(), High{2} - (root_half / 4)));
	CHECK(contains(arc.boundary_arc().real(), High{2} + (root_half / 4)));
	CHECK(
			contains(arc.boundary_arc().imaginary(), High{1} / 2 + (root_half / 4)));
}

TEST_CASE("Taylor point evaluation encloses signed-power value and derivative",
          "[unit][supnorm][disc][general][taylor][point]") {
	auto const center = Complex{2.0, 0.0};
	constexpr auto radius = Real{0.5};
	auto const high_center = HighComplex{High{2}, High{}};
	auto const high_radius = High{1} / High{2};

	auto check = [&](auto const& source, int expected_first_exponent,
	                 std::vector<HighComplex> const& high_coefficients) {
		auto converted = require_value(general::outward_convert_to_working(source));
		auto working = require_value(general::trim_working_coefficients(
				std::move(converted), polynomial::CoefficientTailPolicy::ExactZero,
				Real{}, center, radius));
		REQUIRE(working.first_exponent() == expected_first_exponent);
		REQUIRE(working.coefficients().size() == high_coefficients.size());
		CHECK(working.taylor_context().positive_disc_distance().has_value() ==
		      (expected_first_exponent < 0));

		constexpr auto denominator_power = std::uint32_t{5};
		constexpr auto denominator = std::uint64_t{1} << denominator_power;
		for (auto numerator = std::int64_t{};
		     numerator < static_cast<std::int64_t>(denominator); ++numerator) {
			INFO("first exponent: " << expected_first_exponent
			                        << ", numerator: " << numerator);
			auto boundary = require_value(general::enclose_dyadic_boundary_arc<Real>(
					center, radius, numerator, denominator_power));
			auto evaluated = require_value(general::evaluate_taylor_point(
					working.coefficients(), working.first_exponent(),
					boundary.boundary_point(), boundary.center_root(), radius,
					working.taylor_context()));
			auto const unit_root = high_dyadic_unit_root(numerator, denominator);
			auto const physical_point = high_center + (high_radius * unit_root);
			auto const oracle = high_value_and_angular_derivative(
					high_coefficients, expected_first_exponent, physical_point, unit_root,
					high_radius);

			CHECK(contains(evaluated.first, oracle.first));
			CHECK(contains(evaluated.second, oracle.second));
		}
	};

	polynomial::Monomial<Complex> const zero_origin{
			{Complex{0.5, -0.25}, Complex{-0.125, 0.5}}};
	check(zero_origin, 0,
	      {{High{1} / 2, -High{1} / 4}, {-High{1} / 8, High{1} / 2}});

	polynomial::Monomial<Complex> const positive_origin{
			{Complex{}, Complex{}, Complex{0.25, 0.125}, Complex{-0.0625, 0.03125}}};
	check(positive_origin, 2,
	      {{High{1} / 4, High{1} / 8}, {-High{1} / 16, High{1} / 32}});

	polynomial::Laurent<Complex> const negative_origin{
			{Complex{0.125, -0.0625}, Complex{-0.25, 0.125}}, -2};
	check(negative_origin, -2,
	      {{High{1} / 8, -High{1} / 16}, {-High{1} / 4, High{1} / 8}});
}

TEST_CASE("Dyadic Taylor upper encloses samples and tightens quadratically",
          "[unit][supnorm][disc][general][taylor][arc]") {
	polynomial::Monomial<Complex> const source{{Complex{}, Complex{1.0, 0.0}}};
	auto converted = require_value(general::outward_convert_to_working(source));
	auto working = require_value(general::trim_working_coefficients(
			std::move(converted), polynomial::CoefficientTailPolicy::ExactZero,
			Real{}, Complex{}, Real{1}));
	auto const parent = adaptive::DyadicCell{0, 8, 0};
	auto const children =
			require_value(adaptive::split_dyadic_cell(parent, {1, 2}));
	auto const high_pi = boost::math::constants::pi<High>();

	auto upper_for = [&](adaptive::DyadicCell const& cell) {
		auto boundary = require_value(general::enclose_dyadic_boundary_arc<Real>(
				Complex{}, Real{1}, cell.center_numerator(), cell.denominator_power()));
		auto evaluated = require_value(general::evaluate_taylor_point(
				working.coefficients(), working.first_exponent(),
				boundary.boundary_point(), boundary.center_root(), Real{1},
				working.taylor_context()));
		auto upper = require_value(adaptive::taylor_arc_upper(
				evaluated.first, evaluated.second,
				working.taylor_context().second_derivative_bound(),
				boundary.half_width()));

		auto const denominator = std::uint64_t{1} << cell.denominator_power();
		auto const center_angle =
				(High{2} * high_pi * High{cell.center_numerator()}) / High{denominator};
		auto const half_width = (High{2} * high_pi) / High{denominator};
		CHECK(contains(boundary.half_width(), half_width));
		for (auto sample = std::size_t{}; sample <= 256; ++sample) {
			auto const offset =
					-half_width + ((High{2} * half_width * High{sample}) / High{256});
			auto const theta = center_angle + offset;
			using boost::multiprecision::cos;
			using boost::multiprecision::sin;
			auto const value = HighComplex{cos(theta), sin(theta)};
			CHECK(high_magnitude(value) <= High{upper.upper_unchecked()});
		}
		return upper.upper_unchecked();
	};

	auto const parent_upper = upper_for(parent);
	auto const left_upper = upper_for(children.front());
	auto const right_upper = upper_for(children.back());
	auto const parent_excess = parent_upper - Real{1};
	auto const child_excess = std::max(left_upper, right_upper) - Real{1};
	REQUIRE(child_excess > Real{});
	CHECK(parent_excess > Real{3.5} * child_excess);
	CHECK(parent_excess < Real{4.5} * child_excess);
}

TEST_CASE("Rectangular Laurent ranges request subdivision only on zero overlap",
          "[unit][supnorm][disc][general][range]") {
	auto const coefficients = std::vector<Rectangle>{
			rectangle_point(Complex{1.0, 0.0}), rectangle_point(Complex{1.0, 0.0})};
	auto coarse_arc = require_value(general::enclose_dyadic_boundary_arc<Real>(
			Complex{0.8, 0.8}, Real{1.0}, 5, 3));
	auto coarse = require_value(general::enclose_rectangular_range<Real>(
			coefficients, -1, coarse_arc.boundary_arc()));
	CHECK(coarse.status() == general::RangeStatus::NeedsSubdivision);
	CHECK_FALSE(coarse.enclosure());

	auto child_arc = require_value(general::enclose_dyadic_boundary_arc<Real>(
			Complex{0.8, 0.8}, Real{1.0}, 19, 5));
	auto child = require_value(general::enclose_rectangular_range<Real>(
			coefficients, -1, child_arc.boundary_arc()));
	CHECK(child.status() == general::RangeStatus::Enclosed);
	REQUIRE(child.enclosure());
	auto upper = require_value(general::magnitude_upper(*child.enclosure()));
	CHECK(std::isfinite(upper));
}

TEST_CASE(
		"General arbitrary-disc refinement certifies a non-dyadic linear peak",
		"[unit][supnorm][disc][general][arbitrary]") {
	polynomial::Monomial<Complex> const value{
			{Complex{1.0, 0.0}, Complex{1.0, 0.0}}};
	auto const center = Complex{0.25, 0.5};
	auto const radius = Real{0.25};
	auto report =
			require_value(certify(value, center, radius, adaptive_config()));
	auto const exact = (sqrt(High{29}) + High{1}) / High{4};

	CHECK(High{report.lower_bound()} <= exact);
	CHECK(exact <= High{report.upper_bound()});
	CHECK(report.termination() ==
	      polynomial::SupNormTermination::CertifiedTolerance);
	CHECK(report.work().arc_refinements() > 0);
	REQUIRE(report.witness());
	CHECK(report.witness()->kind() ==
	      polynomial::SupNormWitnessKind::DyadicBoundaryPoint);
	REQUIRE(report.witness()->angle());
	CHECK(report.witness()->point().real().contains(
			report.witness()->display_point().real()));
	CHECK(report.witness()->point().imaginary().contains(
			report.witness()->display_point().imag()));
}

TEST_CASE("Pole-free reciprocal arcs subdivide without losing a finite cap",
          "[unit][supnorm][disc][general][laurent]") {
	polynomial::Laurent<Complex> const value{
			{Complex{1.0, 0.0}, Complex{1.0, 0.0}}, -1};
	auto report =
			require_value(certify(value, Complex{1.0, 0.0}, 0.75, adaptive_config()));

	CHECK(report.lower_bound() <= 5.0);
	CHECK(5.0 <= report.upper_bound());
	CHECK(std::isfinite(report.upper_bound()));
	CHECK(report.termination() ==
	      polynomial::SupNormTermination::CertifiedTolerance);
	CHECK(report.termination() != polynomial::SupNormTermination::LaurentPole);
}
