#include <qsp.hpp>
#include <qsp_solver.hpp>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <complex>
#include <concepts>
#include <limits>
#include <type_traits>
#include <utility>

using namespace qsp_tools;
using namespace qsp_tools::solvers;

static_assert(QSPPhaseConvention<WxSymmetricPhases<double>>);
static_assert(QSPPhaseConvention<WxLaurentPhases<double>>);
static_assert(QSPPhaseConvention<CanonicalWxImagU00Phases<double>>);
static_assert(std::is_nothrow_move_constructible_v<WxSymmetricPhases<double>>);
static_assert(std::is_nothrow_move_constructible_v<WxLaurentPhases<double>>);
static_assert(
		std::is_nothrow_move_constructible_v<CanonicalWxImagU00Phases<double>>);

using PhaseResult = PhaseSynthesisResult<double>;
using ControlResult = ControlSynthesisResult<double>;
using Completion = weiss::CompletionReport<std::complex<double>>;

static_assert(!std::same_as<PhaseResult, ControlResult>);
static_assert(std::copy_constructible<PhaseResult>);
static_assert(std::is_nothrow_move_constructible_v<PhaseResult>);
static_assert(
		std::same_as<decltype(std::declval<PhaseResult>().numerical),
		             std::shared_ptr<NumericalPhaseResult<double> const>>);
static_assert(
		std::same_as<decltype(std::declval<ControlResult>().numerical),
		             std::shared_ptr<NumericalControlResult<double> const>>);
static_assert(!std::is_copy_assignable_v<Completion>);
static_assert(!std::is_move_assignable_v<Completion>);

TEST_CASE("QSP runtime version follows the configured package version",
          "[unit][qsp][version]") {
	CHECK(qsp_tools::version() == "0.4.0");
}

TEST_CASE("Generalized control construction rejects invalid angle storage",
          "[unit][qsp][controls][validation]") {
	using Real = double;
	std::array const finite{0.1, 0.2};
	std::array const mismatched{0.1};
	std::array<Real, 0> const empty{};
	CHECK_FALSE(make_gqsp_control_sequence<Real>(empty, empty));
	CHECK_FALSE(make_gqsp_control_sequence<Real>(finite, mismatched));
	for (auto const invalid : {std::numeric_limits<Real>::quiet_NaN(),
	                           std::numeric_limits<Real>::infinity(),
	                           -std::numeric_limits<Real>::infinity()}) {
		std::array const angles{0.1, invalid};
		CHECK_FALSE(make_gqsp_control_sequence<Real>(angles, finite));
		CHECK_FALSE(make_gqsp_control_sequence<Real>(finite, angles));
	}
}
