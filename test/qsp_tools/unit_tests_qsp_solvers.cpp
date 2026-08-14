//
// Created by Erich Essmann on 14/07/2025.
//
#include <spdlog/spdlog.h>
#include <algorithm>
#include <array>
#include <catch2/benchmark/catch_benchmark.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <complex>
#include <concepts>
#include <limits>
#include <numbers>
#include <random>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

#include "formatter.hpp"
#include "pennylane_inverse_catalog.hpp"
#include "polynomial.hpp"
#include "qsp.hpp"
#include "qsp_oracles.hpp"
#include "qsp_solver.hpp"

using namespace qsp_tools;
using namespace qsp_tools::solvers;

static_assert(QSPPhaseConvention<WxSymmetricPhases<double>>);
static_assert(QSPPhaseConvention<WxLaurentPhases<double>>);
static_assert(QSPPhaseConvention<CanonicalWxImagU00Phases<double>>);
static_assert(
		std::same_as<
				typename decltype(std::declval<
															NLFTSolver<std::complex<double>> const&>()
                              .find_phases(std::declval<
																					 polynomial::Monomial<std::complex<
																							 double>> const&>()))::value_type,
				WxSymmetricPhases<double>>);
static_assert(std::is_nothrow_move_constructible_v<WxSymmetricPhases<double>>);
static_assert(std::is_nothrow_move_assignable_v<WxSymmetricPhases<double>>);
static_assert(std::is_nothrow_move_constructible_v<WxLaurentPhases<double>>);
static_assert(std::is_nothrow_move_assignable_v<WxLaurentPhases<double>>);
static_assert(
		std::is_nothrow_move_constructible_v<CanonicalWxImagU00Phases<double>>);
static_assert(
		std::is_nothrow_move_assignable_v<CanonicalWxImagU00Phases<double>>);
static_assert(!std::is_default_constructible_v<ReflectionReport<double>>);
static_assert(std::is_move_constructible_v<ReflectionReport<double>>);
static_assert(!std::is_move_assignable_v<ReflectionReport<double>>);
static_assert(
		std::same_as<
				decltype(std::declval<ReflectionReport<double> const&>().target()),
				polynomial::Laurent<std::complex<double>> const&>);
static_assert(
		std::same_as<
				decltype(std::declval<ReflectionReport<double> const&>().target()),
				polynomial::Laurent<std::complex<double>> const&>);
static_assert(
		std::same_as<decltype(std::declval<ReflectionReport<double> const&>()
                              .reflection_coefficients()),
                 std::vector<std::complex<double>> const&>);
static_assert(!std::is_default_constructible_v<PhaseSynthesisReport<double>>);
static_assert(std::is_move_constructible_v<PhaseSynthesisReport<double>>);
static_assert(!std::is_move_assignable_v<PhaseSynthesisReport<double>>);
static_assert(!std::is_default_constructible_v<ControlSynthesisReport<double>>);
static_assert(std::is_move_constructible_v<ControlSynthesisReport<double>>);
static_assert(!std::is_move_assignable_v<ControlSynthesisReport<double>>);
static_assert(
		std::same_as<decltype(std::declval<ControlSynthesisReport<double> const&>()
                              .controls()),
                 GQSPControlSequence<double> const&>);

template <typename Report>
concept HasGenericPreprocessingResidual = requires(Report const& report) {
	report.preprocessing_residual_upper_bound();
};

template <typename Report>
concept HasLegacyResponseResidual =
		requires(Report const& report) { report.response_residual_upper_bound(); };

static_assert(!HasGenericPreprocessingResidual<PhaseSynthesisReport<double>>);
static_assert(!HasLegacyResponseResidual<PhaseSynthesisReport<double>>);
static_assert(!HasLegacyResponseResidual<ControlSynthesisReport<double>>);

enum class ApproximationFault : std::uint8_t { BadAllocation, LengthError };

template <ApproximationFault Fault>
struct ThrowingMoveCertifiedFunction final {
	ThrowingMoveCertifiedFunction() = default;
	ThrowingMoveCertifiedFunction(ThrowingMoveCertifiedFunction const&) = default;
	ThrowingMoveCertifiedFunction(ThrowingMoveCertifiedFunction&&) {
		if constexpr (Fault == ApproximationFault::BadAllocation) {
			throw std::bad_alloc{};
		} else {
			throw std::length_error{"synthetic target sealing failure"};
		}
	}

	template <typename Value>
	[[nodiscard]] auto operator()(Value const& value) const -> Value {
		return value;
	}
};

template <ApproximationFault Fault>
struct ThrowingEvaluationCertifiedFunction final {
	template <typename Value>
	[[nodiscard]] auto operator()(Value const&) const -> Value {
		if constexpr (Fault == ApproximationFault::BadAllocation) {
			throw std::bad_alloc{};
		} else {
			throw std::length_error{"synthetic Remez dispatch failure"};
		}
	}
};

static_assert(qsp_tools::remez::CertifyingRemezFunction<
							ThrowingMoveCertifiedFunction<ApproximationFault::BadAllocation>,
							double>);
static_assert(
		qsp_tools::remez::CertifyingRemezFunction<
				ThrowingEvaluationCertifiedFunction<ApproximationFault::LengthError>,
				double>);
static_assert(requires(PhaseSynthesisReport<double> const& report) {
	{ report.evidence().projection().upper_bound() } -> std::same_as<double>;
	{ report.evidence().response().upper_bound() } -> std::same_as<double>;
});
static_assert(requires(ControlSynthesisReport<double> const& report) {
	{
		report.reflection().evidence().response().upper_bound()
	} -> std::same_as<double>;
});

namespace {
template <polynomial::PolynomialError Failure,
          polynomial::Basis BasisValue = polynomial::Basis::Monomial>
class ConversionFailurePolynomial final {
 public:
	using scalar_type = std::complex<double>;
	static constexpr auto basis_v = BasisValue;

	explicit ConversionFailurePolynomial(std::size_t& calls, int size = 4)
			: calls_(&calls),
				coefficients_(
						Eigen::VectorXcd::Constant(size, scalar_type{0.125, 0.0})) {}

	[[nodiscard]] auto size() const noexcept -> int {
		return static_cast<int>(coefficients_.size());
	}

	[[nodiscard]] auto coeffs_dense() const noexcept -> Eigen::VectorXcd const& {
		return coefficients_;
	}

	template <polynomial::Basis To>
	[[nodiscard]] auto convert_to() const
			-> std::expected<polynomial::Polynomial<scalar_type, To>,
	                     polynomial::PolynomialError> {
		++*calls_;
		return std::unexpected(Failure);
	}

 private:
	std::size_t* calls_;
	Eigen::VectorXcd coefficients_;
};

class LengthErrorConversionPolynomial final {
 public:
	using scalar_type = std::complex<double>;
	static constexpr auto basis_v = polynomial::Basis::Monomial;

	[[nodiscard]] auto size() const noexcept -> int { return 1; }

	[[nodiscard]] auto coeffs_dense() const noexcept -> Eigen::VectorXcd const& {
		return coefficients_;
	}

	template <polynomial::Basis To>
	[[nodiscard]] auto convert_to() const
			-> std::expected<polynomial::Polynomial<scalar_type, To>,
	                     polynomial::PolynomialError> {
		throw std::length_error{"synthetic conversion allocation overflow"};
	}

 private:
	Eigen::VectorXcd coefficients_ =
			Eigen::VectorXcd::Constant(1, scalar_type{0.125, 0.0});
};

auto wx_signal(double x) -> Eigen::Matrix2cd {
	double const s = std::sqrt(std::max(0.0, 1.0 - x * x));
	return (Eigen::Matrix2cd{} << x, std::complex<double>{0.0, s},
	        std::complex<double>{0.0, s}, x)
	    .finished();
}

auto z_phase(double phi) -> Eigen::Matrix2cd {
	return (Eigen::Matrix2cd{} << std::exp(std::complex<double>{0.0, phi}), 0.0,
	        0.0, std::exp(std::complex<double>{0.0, -phi}))
	    .finished();
}

auto eval_qsp_sequence(std::span<double const> phases,
                       Eigen::Matrix2cd const& signal) -> Eigen::Matrix2cd {
	Eigen::Matrix2cd seq = z_phase(phases.front());
	for (std::size_t idx = 1; idx < phases.size(); ++idx) {
		seq = seq * signal * z_phase(phases[idx]);
	}
	return seq;
}

auto analytic_signal(std::complex<double> z) -> Eigen::Matrix2cd {
	return (Eigen::Matrix2cd{} << z, 0.0, 0.0, 1.0).finished();
}

auto eval_gqsp_sequence(std::vector<Eigen::Matrix2cd> const& controls,
                        std::complex<double> z) -> Eigen::Matrix2cd {
	Eigen::Matrix2cd seq = controls.front();
	for (std::size_t idx = 1; idx < controls.size(); ++idx) {
		seq = seq * analytic_signal(z) * controls[idx];
	}
	return seq;
}

template <typename Poly>
auto eval_real_poly(Poly const& poly, double x) -> double {
	std::complex<double> value = poly.evaluate(x);
	return std::real(value);
}

auto wrap_phase(double angle) -> double {
	return std::remainder(angle, 2.0 * std::numbers::pi);
}

auto phase_gap(std::span<double const> lhs, std::span<double const> rhs)
		-> double {
	if (lhs.size() != rhs.size() || lhs.empty()) {
		return std::numeric_limits<double>::infinity();
	}

	double const shift = wrap_phase(lhs.front() - rhs.front());
	double gap = 0.0;
	for (std::size_t idx = 0; idx < lhs.size(); ++idx) {
		gap = std::max(gap, std::abs(wrap_phase(lhs[idx] - rhs[idx] - shift)));
	}
	return gap;
}

template <typename Scalar>
auto monomial_poly(std::vector<double> const& coeffs)
		-> qsp_tools::polynomial::Monomial<Scalar> {
	qsp_tools::polynomial::Monomial<Scalar> poly(
			Eigen::VectorX<Scalar>::Zero(static_cast<Eigen::Index>(coeffs.size())));
	for (std::size_t idx = 0; idx < coeffs.size(); ++idx) {
		poly.coeffs_dense()(static_cast<Eigen::Index>(idx)) =
				Scalar{coeffs[idx], 0.0};
	}
	return poly;
}

template <typename Scalar>
auto chebyshev_poly(std::span<double const> coeffs)
		-> qsp_tools::polynomial::Chebyshev<Scalar> {
	Eigen::Map<Eigen::VectorXd const> coeffs_real(
			coeffs.data(), static_cast<Eigen::Index>(coeffs.size()));
	return qsp_tools::polynomial::Chebyshev<Scalar>{
			coeffs_real.template cast<Scalar>(), 0};
}

auto check_classic_case(
		qsp_tools::solvers::NLFTSolver<std::complex<double>> const& solver,
		test::oracles::ClassicCase const& oracle) -> void {
	auto const poly =
			monomial_poly<std::complex<double>>(oracle.monomial_coefficients);
	auto ours = solver.find_phases(poly);
	REQUIRE(ours.has_value());
	REQUIRE_FALSE(oracle.pyqsp_angles.empty());
	REQUIRE_FALSE(oracle.nlft_qsp_angles.empty());
	REQUIRE(oracle.pyqsp_samples.size() == oracle.nlft_qsp_samples.size());

	INFO("case=" << oracle.name);
	INFO("pyqsp_phase_gap=" << phase_gap(ours->values(), oracle.pyqsp_angles));
	INFO("nlft_phase_gap=" << phase_gap(ours->values(), oracle.nlft_qsp_angles));

	for (std::size_t sample = 0; sample < oracle.pyqsp_samples.size(); ++sample) {
		auto const& py = oracle.pyqsp_samples[sample];
		auto const& nlft = oracle.nlft_qsp_samples[sample];
		REQUIRE(py.x == nlft.x);

		double const x = py.x;
		auto const signal = wx_signal(x);
		double const ours_value =
				std::imag(eval_qsp_sequence(ours->values(), signal)(0, 0));
		double const target = eval_real_poly(poly, x);

		INFO("x=" << x);
		INFO("target=" << target);
		INFO("ours=" << ours_value);
		INFO("pyqsp=" << py.value);
		INFO("nlft_qsp=" << nlft.value);

		CHECK_THAT(py.value, Catch::Matchers::WithinAbs(target, 5e-8));
		CHECK_THAT(nlft.value, Catch::Matchers::WithinAbs(target, 5e-8));
		CHECK_THAT(ours_value, Catch::Matchers::WithinAbs(py.value, 5e-8));
		CHECK_THAT(ours_value, Catch::Matchers::WithinAbs(nlft.value, 5e-8));
	}
}

}  // namespace

TEST_CASE("QSP runtime version follows the configured package version",
          "[unit][qsp][version]") {
	CHECK(qsp_tools::version() == "0.4.0");
}

TEST_CASE("QSP approximation returns the complete Remez report",
          "[unit][qsp_solver][remez][evidence]") {
	NLFTSolver<std::complex<double>> solver;
	auto const exact_constant = []<typename Scalar>(Scalar) {
		return Scalar{1.0};
	};

	auto approximation = solver.approximate(exact_constant, 0);

	REQUIRE(approximation);
	REQUIRE(approximation->termination() ==
	        qsp_tools::remez::RemezTermination::Certified);
	REQUIRE(approximation->proof_kind() ==
	        qsp_tools::remez::RemezProofKind::ExactZeroGlobalBound);
	REQUIRE_THAT(approximation->polynomial().evaluate(0.25),
	             Catch::Matchers::WithinAbs(1.0, 1e-12));
}

TEST_CASE("QSP approximation validates and propagates its workspace cap",
          "[unit][qsp_solver][remez][resource][configuration]") {
	NLFTSolver<std::complex<double>> solver;
	auto const exact_constant = []<typename Scalar>(Scalar) {
		return Scalar{1.0};
	};

	SECTION("a zero shared resource cap is invalid configuration") {
		auto params = SynthesisOptions<double>{};
		params.max_workspace_bytes = 0;

		auto result = solver.approximate(exact_constant, 0, -1.0, 1.0, params);

		REQUIRE_FALSE(result);
		CHECK(result.error() ==
		      qsp_tools::remez::RemezFailure::InvalidConfiguration);
	}

	SECTION("one byte below the degree-one alternation workspace is rejected") {
		constexpr auto reference_count = std::size_t{3};
		constexpr auto workspace_requirement =
				(reference_count * reference_count + 2U * reference_count) *
				sizeof(double);
		static_assert(workspace_requirement == 120);
		auto params = SynthesisOptions<double>{};
		params.max_workspace_bytes = workspace_requirement - 1U;

		auto result = solver.approximate(exact_constant, 1, -1.0, 1.0, params);

		REQUIRE_FALSE(result);
		CHECK(result.error() == qsp_tools::remez::RemezFailure::ResourceLimit);
	}
}

TEST_CASE("QSP approximation seals allocation failures in its expected result",
          "[unit][qsp_solver][remez][resource]") {
	NLFTSolver<std::complex<double>> solver;

	auto check_sealing = [&solver]<ApproximationFault Fault>() {
		auto function = ThrowingMoveCertifiedFunction<Fault>{};
		auto result = std::optional<decltype(solver.approximate(function, 1))>{};
		REQUIRE_NOTHROW(result.emplace(solver.approximate(function, 1)));
		REQUIRE(result.has_value());
		REQUIRE_FALSE(result->has_value());
		CHECK(result->error() == qsp_tools::remez::RemezFailure::AllocationFailure);
	};
	auto check_dispatch = [&solver]<ApproximationFault Fault>() {
		auto function = ThrowingEvaluationCertifiedFunction<Fault>{};
		auto result = std::optional<decltype(solver.approximate(function, 1))>{};
		REQUIRE_NOTHROW(result.emplace(solver.approximate(function, 1)));
		REQUIRE(result.has_value());
		REQUIRE_FALSE(result->has_value());
		CHECK(result->error() == qsp_tools::remez::RemezFailure::AllocationFailure);
	};

	check_sealing.template operator()<ApproximationFault::BadAllocation>();
	check_sealing.template operator()<ApproximationFault::LengthError>();
	check_dispatch.template operator()<ApproximationFault::BadAllocation>();
	check_dispatch.template operator()<ApproximationFault::LengthError>();
}

TEST_CASE("QSP phase conventions validate and lower explicitly",
          "[unit][qsp_solver][convention]") {
	using std::numbers::pi;

	SECTION("symmetric py-qsp phases are checked modulo two pi") {
		std::array const raw{0.2, -0.4, 0.2 + 2.0 * pi};
		auto phases = make_pyqsp_wx_symmetric_phases<double>(raw);
		REQUIRE(phases);
		REQUIRE(phases->values().size() == raw.size());

		auto canonical = lower_to_canonical(*phases);
		REQUIRE(canonical.values().size() == raw.size());
		CHECK_THAT(canonical.values().front(),
		           Catch::Matchers::WithinAbs(raw.front(), 1e-12));

		std::array const asymmetric{0.2, -0.4, 0.3};
		auto rejected = make_pyqsp_wx_symmetric_phases<double>(asymmetric);
		REQUIRE_FALSE(rejected);
		CHECK(rejected.error() == QSPPhaseError::NotSymmetric);
	}

	SECTION("invalid symmetry tolerances are rejected before comparison") {
		std::array const asymmetric{0.2, -0.4, 0.3};
		for (auto const tolerance : {
						 -1.0,
						 std::numeric_limits<double>::infinity(),
						 std::numeric_limits<double>::quiet_NaN(),
				 }) {
			auto rejected =
					make_pyqsp_wx_symmetric_phases<double>(asymmetric, tolerance);
			INFO("tolerance=" << tolerance);
			REQUIRE_FALSE(rejected);
			CHECK(rejected.error() == QSPPhaseError::InvalidTolerance);
		}
	}

	SECTION("Laurent response is gauged into imag U00") {
		std::array const raw{0.1, -0.2, 0.3};
		auto phases = make_pyqsp_wx_laurent_phases<double>(raw);
		REQUIRE(phases);

		auto canonical = lower_to_canonical(*phases);
		REQUIRE(canonical.values().size() == raw.size());
		CHECK_THAT(canonical.values().front(),
		           Catch::Matchers::WithinAbs(raw.front() + pi / 2.0, 1e-12));
		CHECK_THAT(canonical.values()[1],
		           Catch::Matchers::WithinAbs(raw[1], 1e-12));
	}

	SECTION("all public phase inputs reject empty and non-finite sequences") {
		std::array<double, 0> const empty{};
		auto empty_symmetric = make_pyqsp_wx_symmetric_phases<double>(empty);
		auto empty_laurent = make_pyqsp_wx_laurent_phases<double>(empty);
		REQUIRE_FALSE(empty_symmetric);
		REQUIRE_FALSE(empty_laurent);
		CHECK(empty_symmetric.error() == QSPPhaseError::Empty);
		CHECK(empty_laurent.error() == QSPPhaseError::Empty);

		std::array const non_finite{0.1, std::numeric_limits<double>::infinity(),
		                            0.1};
		auto rejected = make_pyqsp_wx_symmetric_phases<double>(non_finite);
		REQUIRE_FALSE(rejected);
		CHECK(rejected.error() == QSPPhaseError::NonFinite);
	}

	SECTION("phase moves preserve the validated non-empty invariant") {
		std::array const symmetric_raw{0.2, -0.4, 0.2};
		auto symmetric = make_pyqsp_wx_symmetric_phases<double>(symmetric_raw);
		REQUIRE(symmetric);
		auto symmetric_owner = std::move(*symmetric);
		CHECK(std::ranges::equal(symmetric->values(), symmetric_raw));
		CHECK(std::ranges::equal(symmetric_owner.values(), symmetric_raw));
		CHECK(lower_to_canonical(*symmetric).values().size() ==
		      symmetric_raw.size());

		std::array const laurent_raw{0.1, -0.3};
		std::array const replacement_raw{0.8};
		auto laurent = make_pyqsp_wx_laurent_phases<double>(laurent_raw);
		auto replacement = make_pyqsp_wx_laurent_phases<double>(replacement_raw);
		REQUIRE(laurent);
		REQUIRE(replacement);
		*replacement = std::move(*laurent);
		CHECK(std::ranges::equal(laurent->values(), laurent_raw));
		CHECK(std::ranges::equal(replacement->values(), laurent_raw));

		auto canonical = lower_to_canonical(*laurent);
		auto canonical_owner = std::move(canonical);
		CHECK(canonical.values().size() == laurent_raw.size());
		CHECK(std::ranges::equal(canonical.values(), canonical_owner.values()));
		CHECK(wx_to_projector_phases(canonical).size() == laurent_raw.size());
	}

	SECTION("canonical Wx lowering uses the single projector conversion") {
		std::array const raw{0.25, -0.5, 0.25};
		auto phases = make_pyqsp_wx_symmetric_phases<double>(raw);
		REQUIRE(phases);
		auto projector = wx_to_projector_phases(lower_to_canonical(*phases));
		REQUIRE(projector.size() == raw.size());
		CHECK_THAT(projector[0],
		           Catch::Matchers::WithinAbs(raw[0] - pi / 4.0, 1e-12));
		CHECK_THAT(projector[1],
		           Catch::Matchers::WithinAbs(raw[1] - pi / 2.0, 1e-12));
		CHECK_THAT(projector[2],
		           Catch::Matchers::WithinAbs(raw[2] - pi / 4.0, 1e-12));
	}

	SECTION("the conjugate response gauge is an explicit canonical transform") {
		std::array const raw{0.25, -0.5, 0.25};
		auto phases = make_pyqsp_wx_symmetric_phases<double>(raw);
		REQUIRE(phases);
		auto conjugate =
				canonical_wx_conjugate_response(lower_to_canonical(*phases));
		CHECK_THAT(conjugate.values()[0],
		           Catch::Matchers::WithinAbs(pi / 2.0 - raw[0], 1e-12));
		CHECK_THAT(conjugate.values()[1],
		           Catch::Matchers::WithinAbs(pi - raw[1], 1e-12));
		CHECK_THAT(conjugate.values()[2],
		           Catch::Matchers::WithinAbs(pi / 2.0 - raw[2], 1e-12));
	}
}

TEST_CASE("Error Promotion", "[unit][qsp_solver][error]") {
	SECTION("NLFT errors") {
		REQUIRE(solvers::details::promote_error(nlft::Error::FftDomain) ==
		        SynthesisError::NumericalInstability);
		REQUIRE(solvers::details::promote_error(nlft::Error::MultiplyFailed) ==
		        SynthesisError::NumericalInstability);
		REQUIRE(solvers::details::promote_error(nlft::Error::InvalidInput) ==
		        SynthesisError::InvalidPolynomial);
		REQUIRE(solvers::details::promote_error(nlft::Error::SizeMismatch) ==
		        SynthesisError::InvalidPolynomial);
		REQUIRE(solvers::details::promote_error(nlft::Error::ResourceLimit) ==
		        SynthesisError::ResourceLimit);
	}

	SECTION("polynomial conversion errors") {
		using polynomial::PolynomialError;
		CHECK(solvers::details::promote_error(PolynomialError::ResourceOverflow) ==
		      SynthesisError::ResourceLimit);
		CHECK(solvers::details::promote_error(PolynomialError::AllocationFailure) ==
		      SynthesisError::ResourceLimit);
		CHECK(solvers::details::promote_error(
							PolynomialError::ExponentRangeOverflow) ==
		      SynthesisError::ResourceLimit);
		CHECK(solvers::details::promote_error(
							PolynomialError::UnsupportedBasisConversion) ==
		      SynthesisError::InvalidPolynomialBasisConversion);
	}
}

TEST_CASE("Generalized QSP control construction rejects malformed angles",
          "[unit][qsp_solver][gqsp][controls][invalid]") {
	std::array const psi{0.1, 0.2};
	std::array const mismatched_phi{0.3};
	CHECK_FALSE(make_gqsp_control_sequence<double>(psi, mismatched_phi));

	std::array const finite_angles{0.1, 0.2};
	for (double const invalid : {
					 std::numeric_limits<double>::quiet_NaN(),
					 std::numeric_limits<double>::infinity(),
					 -std::numeric_limits<double>::infinity(),
			 }) {
		std::array const invalid_angles{0.1, invalid};
		INFO("invalid=" << invalid);
		CHECK_FALSE(
				make_gqsp_control_sequence<double>(invalid_angles, finite_angles));
		CHECK_FALSE(
				make_gqsp_control_sequence<double>(finite_angles, invalid_angles));
	}
}

TEST_CASE("Reflection report preserves Weiss factor, target, and coefficients",
          "[unit][qsp_solver][known]") {
	using Scalar = std::complex<double>;
	polynomial::Laurent b{
			{Scalar{0.1, 0.0}, Scalar{0.1, 0.0}, Scalar{0.1, 0.0}, Scalar{0.1, 0.0}},
			0};
	auto weiss_res = weiss::complete(b);
	REQUIRE(weiss_res.has_value());
	auto const& a = weiss_res->factor();

	spdlog::info("b(z) = {}", b);
	spdlog::info("a(z) = {}", a);

	auto nlft_res = nlft::inverse_transform(a, b);
	REQUIRE(nlft_res.has_value());
	auto& [gamma, xi, eta] = nlft_res.value();
	spdlog::info("xi = {}", xi);
	spdlog::info("eta = {}", eta);
	NLFTSolver<Scalar> solver;

	auto reflection = solver.solve_reflection(b);
	REQUIRE(reflection.has_value());
	REQUIRE(reflection->completion().factor().offset() == a.offset());
	REQUIRE(reflection->completion().factor().size() == a.size());
	REQUIRE(reflection->target().offset() == b.offset());
	REQUIRE(reflection->target().size() == b.size());
	REQUIRE(reflection->support_shift() == 0);
	REQUIRE(reflection->evidence().reconstruction().upper_bound() <= 1e-12);
	REQUIRE(reflection->completion().residual().upper_bound() <= 1e-12);
	for (int idx = 0; idx < a.size(); ++idx) {
		REQUIRE_THAT(
				std::abs(reflection->completion().factor().coeffs_dense()(idx) -
		             a.coeffs_dense()(idx)),
				Catch::Matchers::WithinAbs(0.0, 1e-12));
	}
	for (int idx = 0; idx < b.size(); ++idx) {
		REQUIRE_THAT(std::abs(reflection->target().coeffs_dense()(idx) -
		                      b.coeffs_dense()(idx)),
		             Catch::Matchers::WithinAbs(0.0, 1e-12));
	}
	REQUIRE(reflection->reflection_coefficients().size() == gamma.size());
	for (std::size_t idx = 0; idx < gamma.size(); ++idx) {
		REQUIRE_THAT(
				std::abs(reflection->reflection_coefficients()[idx] - gamma[idx]),
				Catch::Matchers::WithinAbs(0.0, 1e-12));
	}

	std::vector<double> psi;
	std::vector<double> phi;
	psi.reserve(reflection->reflection_coefficients().size());
	phi.reserve(reflection->reflection_coefficients().size());
	for (auto const& gamma_k : reflection->reflection_coefficients()) {
		psi.push_back(std::atan(std::abs(gamma_k)));
		phi.push_back(std::arg(gamma_k));
	}

	auto controls = make_gqsp_control_sequence<double>(psi, phi);
	auto solver_controls = solver.find_controls(b);
	REQUIRE(controls.has_value());
	REQUIRE(solver_controls.has_value());
	REQUIRE(controls->gates.size() ==
	        reflection->reflection_coefficients().size());
	REQUIRE(solver_controls->gates.size() == controls->gates.size());

	Eigen::Matrix2cd const k_matrix =
			(Eigen::Matrix2cd{} << std::complex<double>{0.0, 0.0},
	     std::complex<double>{-1.0, 0.0}, std::complex<double>{1.0, 0.0},
	     std::complex<double>{0.0, 0.0})
					.finished();
	for (std::size_t idx = 0; idx < controls->gates.size(); ++idx) {
		auto const& gate = controls->gates[idx];
		CHECK(
				(gate.adjoint() * gate).isApprox(Eigen::Matrix2cd::Identity(), 1e-12));
		CHECK(gate.isApprox(solver_controls->gates[idx], 1e-12));
		if (idx + 1U == controls->gates.size()) {
			std::complex<double> const phase =
					std::exp(std::complex<double>{0.0, phi[idx]});
			Eigen::Matrix2cd const raw_gate =
					(Eigen::Matrix2cd{} << std::cos(psi[idx]), phase * std::sin(psi[idx]),
			     -std::conj(phase) * std::sin(psi[idx]), std::cos(psi[idx]))
							.finished();
			CHECK(gate.isApprox(raw_gate * k_matrix, 1e-12));
		}
	}

	polynomial::Laurent<double> p{{0.3, 0.2, 0.1, 0.0, 0.1, 0.2, 0.3}, -3};
	spdlog::info("p(x) = {}", p);
	auto poly_res = p.convert_to<polynomial::Basis::Chebyshev>();
	REQUIRE(poly_res.has_value());
	auto& p_cheb = poly_res.value();
	spdlog::info("T(x) = {}", p_cheb);
	auto back_res = p_cheb.convert_to<polynomial::Basis::Laurent>();
	REQUIRE(back_res.has_value());
	auto& p_back = back_res.value();
	spdlog::info("p(x) = {}", p_back);
}

TEST_CASE("Synthesis reports retain scoped immutable completion evidence",
          "[unit][qsp_solver][evidence]") {
	using Scalar = std::complex<double>;
	NLFTSolver<Scalar> solver;
	polynomial::Monomial<Scalar> target(Eigen::VectorX<Scalar>::Zero(4));
	target.coeffs_dense()(3) = Scalar{0.4, 0.0};
	auto const params = SynthesisOptions<double>{
			.tolerance = 1.0e-9,
			.max_iterations = 10,
	};

	auto classic = solver.synthesize_phases(target, params);
	auto generalized = solver.synthesize_controls(target, params);

	INFO("classic_error=" << (classic ? -1 : static_cast<int>(classic.error())));
	REQUIRE(classic);
	REQUIRE(generalized);
	CHECK(classic->tolerance() == params.tolerance);
	CHECK(generalized->tolerance() == params.tolerance);
	CHECK(classic->evidence().projection().upper_bound() <= params.tolerance);
	CHECK(classic->evidence().response().upper_bound() <= params.tolerance);
	CHECK(classic->evidence().response().upper_bound() >=
	      classic->evidence().projection().upper_bound());
	CHECK(generalized->reflection().evidence().response().upper_bound() <=
	      params.tolerance);
	CHECK(generalized->reflection().evidence().response().upper_bound() ==
	      generalized->reflection().evidence().response().upper_bound());
	CHECK(classic->reflection().completion().residual().upper_bound() <=
	      params.tolerance);
	CHECK(generalized->reflection().completion().residual().upper_bound() <=
	      params.tolerance);
	CHECK_FALSE(classic->phases().values().empty());
	CHECK_FALSE(generalized->controls().gates.empty());
}

TEST_CASE("Constant routes retain exact Weiss and scoped reflection evidence",
          "[unit][qsp_solver][constant][evidence]") {
	using Scalar = std::complex<double>;
	NLFTSolver<Scalar> solver;

	for (auto const coefficient : {0.0, 0.5}) {
		Eigen::VectorX<Scalar> values =
				Eigen::VectorX<Scalar>::Constant(1, Scalar{coefficient, 0.0});
		polynomial::Monomial<Scalar> const target{std::move(values), 0};
		auto classic = solver.synthesize_phases(target);
		auto generalized = solver.synthesize_controls(target);

		INFO("coefficient=" << coefficient);
		REQUIRE(classic);
		REQUIRE(generalized);
		CHECK(classic->reflection().completion().termination() ==
		      weiss::Termination::ExactConstant);
		CHECK(generalized->reflection().completion().termination() ==
		      weiss::Termination::ExactConstant);
		CHECK(classic->evidence().response().upper_bound() <= classic->tolerance());
		CHECK(generalized->reflection().evidence().response().upper_bound() <=
		      generalized->tolerance());
	}
}

TEST_CASE("Classic synthesis bounds the ideal converted Chebyshev response",
          "[unit][qsp_solver][classic][certificate]") {
	using Scalar = std::complex<double>;
	NLFTSolver<Scalar> solver;
	polynomial::Monomial<Scalar> target(Eigen::VectorX<Scalar>::Zero(6));
	target.coeffs_dense()(5) = Scalar{0.5, 0.0};
	auto const params = SynthesisOptions<double>{
			.tolerance = 1.0e-9,
			.max_iterations = 10,
	};

	auto report = solver.synthesize_phases(target, params);
	auto const converted =
			target.template convert_to<polynomial::Basis::Chebyshev>();

	INFO("error=" << (report ? -1 : static_cast<int>(report.error())));
	REQUIRE(report);
	REQUIRE(converted);
	REQUIRE(report->evidence().projection().upper_bound() <= params.tolerance);
	REQUIRE(report->evidence().response().upper_bound() <= params.tolerance);
	std::vector<Scalar> exported_gamma;
	exported_gamma.reserve(report->phases().values().size());
	for (auto const phase : report->phases().values()) {
		exported_gamma.emplace_back(std::tan(phase), 0.0);
	}
	auto const reconstructed = nlft::forward_transform(exported_gamma);
	REQUIRE(reconstructed);
	auto const coefficient_bound =
			qsp_tools::solvers::details::coefficient_residual_upper_bound(
					report->reflection().target(), reconstructed->b);
	REQUIRE(coefficient_bound);
	CHECK(*coefficient_bound <= report->evidence().response().upper_bound());

	// The dense matrix evaluation below is an empirical cross-check. Its
	// ordinary floating-point multiplication error is not part of the ideal
	// coefficient certificate above.
	auto const evaluation_roundoff =
			64.0 * std::numeric_limits<double>::epsilon();
	for (int sample = 0; sample <= 64; ++sample) {
		auto const x = -1.0 + 2.0 * static_cast<double>(sample) / 64.0;
		auto const response = std::imag(
				eval_qsp_sequence(report->phases().values(), wx_signal(x))(0, 0));
		auto const error = std::abs(response - eval_real_poly(*converted, x));
		INFO("sample=" << sample);
		CHECK(error <=
		      report->evidence().response().upper_bound() + evaluation_roundoff);
	}
}

TEST_CASE("Positive-offset synthesis retains the normalized target evidence",
          "[unit][qsp_solver][gqsp][support][evidence]") {
	using Scalar = std::complex<double>;
	NLFTSolver<Scalar> solver;
	Eigen::VectorX<Scalar> values(2);
	values << Scalar{0.12, 0.03}, Scalar{-0.04, 0.02};
	polynomial::Laurent<Scalar> const target{std::move(values), 2};

	auto report = solver.synthesize_controls(
			target, SynthesisOptions<double>{.tolerance = 1e-9});

	REQUIRE(report);
	REQUIRE(report->reflection().target().offset() == 0);
	REQUIRE(report->reflection().target().size() == 4);
	CHECK(report->reflection().target().at(0) == Scalar{});
	CHECK(report->reflection().target().at(1) == Scalar{});
	CHECK(report->reflection().target().at(2) == target.at(2));
	CHECK(report->reflection().target().at(3) == target.at(3));
}

TEST_CASE("NLFT solver normalizes Laurent inputs with negative support",
          "[unit][qsp_solver][support]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	Eigen::VectorX<Scalar> coeffs(2);
	coeffs << Scalar{0.1, 0.0}, Scalar{0.2, 0.0};
	polynomial::Laurent<Scalar> non_analytic{coeffs, -1};
	auto reflection = solver.solve_reflection(non_analytic);
	auto controls = solver.find_controls(non_analytic);
	REQUIRE(reflection.has_value());
	REQUIRE_FALSE(controls.has_value());
	REQUIRE(controls.error() == SynthesisError::InvalidPolynomial);
	REQUIRE(reflection->target().offset() == 0);
	REQUIRE(reflection->support_shift() == -1);
}

TEST_CASE(
		"NLFT reflection solve shifts support, while GQSP controls preserve "
		"analytic targets",
		"[unit][qsp_solver][support]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	polynomial::Laurent<Scalar> laurent_shifted{
			{Scalar{0.3, 0.0}, Scalar{0.4, 0.0}}, -1};
	polynomial::Monomial<Scalar> monomial_equiv{
			{Scalar{0.3, 0.0}, Scalar{0.4, 0.0}}, 0};

	auto shifted_res = solver.find_controls(laurent_shifted);
	REQUIRE_FALSE(shifted_res.has_value());
	REQUIRE(shifted_res.error() == SynthesisError::InvalidPolynomial);

	auto reflection = solver.solve_reflection(laurent_shifted);
	auto monomial_res = solver.find_controls(monomial_equiv);
	REQUIRE(reflection.has_value());
	REQUIRE(monomial_res.has_value());
	REQUIRE(reflection->target().offset() == 0);
	REQUIRE(reflection->support_shift() == -1);
	REQUIRE(reflection->reflection_coefficients().size() ==
	        monomial_res->gates.size());
}

TEST_CASE("Generalized QSP controls evaluate the requested analytic polynomial",
          "[unit][qsp_solver][gqsp][controls][action]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	polynomial::Laurent<Scalar> poly{
			{Scalar{0.2, -0.1}, Scalar{0.15, 0.05}, Scalar{-0.25, 0.1}}, 0};
	auto controls = solver.find_controls(poly);
	auto reflection = solver.solve_reflection(poly);
	REQUIRE(controls.has_value());
	REQUIRE(reflection.has_value());

	std::vector<double> psi;
	std::vector<double> phi;
	psi.reserve(reflection->reflection_coefficients().size());
	phi.reserve(reflection->reflection_coefficients().size());
	for (auto const& gamma_k : reflection->reflection_coefficients()) {
		psi.push_back(std::atan(std::abs(gamma_k)));
		phi.push_back(std::arg(gamma_k));
	}
	auto raw_controls = make_gqsp_control_sequence<double>(psi, phi, false);
	REQUIRE(raw_controls.has_value());

	for (int sample = 0; sample < 12; ++sample) {
		double const theta =
				2.0 * std::numbers::pi * static_cast<double>(sample) / 12.0;
		std::complex<double> const z = std::exp(std::complex<double>{0.0, theta});
		std::complex<double> const target = poly.evaluate(z);

		INFO("sample=" << sample);
		INFO("z=" << z);
		INFO("target=" << target);
		CHECK_THAT(std::abs(eval_gqsp_sequence(controls->gates, z)(0, 0) - target),
		           Catch::Matchers::WithinAbs(0.0, 5e-8));
		CHECK_THAT(
				std::abs(eval_gqsp_sequence(raw_controls->gates, z)(0, 1) - target),
				Catch::Matchers::WithinAbs(0.0, 5e-8));
	}
}

TEST_CASE(
		"Generalized QSP controls retain complex Laurent targets through "
		"construction",
		"[unit][qsp_solver][gqsp][controls][lifetime]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	polynomial::Laurent<Scalar> poly{{Scalar{0.12, 0.03}, Scalar{-0.04, 0.02}},
	                                 2};
	auto controls = solver.find_controls(poly);
	REQUIRE(controls.has_value());

	for (int sample = 0; sample < 12; ++sample) {
		double const theta =
				2.0 * std::numbers::pi * static_cast<double>(sample) / 12.0;
		std::complex<double> const z = std::exp(std::complex<double>{0.0, theta});
		std::complex<double> const target = poly.evaluate(z);

		INFO("sample=" << sample);
		INFO("z=" << z);
		INFO("target=" << target);
		CHECK_THAT(std::abs(eval_gqsp_sequence(controls->gates, z)(0, 0) - target),
		           Catch::Matchers::WithinAbs(0.0, 5e-8));
	}
}

TEST_CASE(
		"Generalized QSP controls preserve positive-offset real Laurent targets",
		"[unit][qsp_solver][gqsp][controls][lifetime]") {
	qsp_tools::solvers::NLFTSolver<std::complex<double>> solver;

	polynomial::Laurent<double> poly{{0.12, -0.04}, 2};
	auto controls = solver.find_controls(poly);
	REQUIRE(controls.has_value());

	for (int sample = 0; sample < 12; ++sample) {
		double const theta =
				2.0 * std::numbers::pi * static_cast<double>(sample) / 12.0;
		std::complex<double> const z = std::exp(std::complex<double>{0.0, theta});
		std::complex<double> const target = poly.evaluate(z);

		INFO("sample=" << sample);
		INFO("z=" << z);
		INFO("target=" << target);
		CHECK_THAT(std::abs(eval_gqsp_sequence(controls->gates, z)(0, 0) - target),
		           Catch::Matchers::WithinAbs(0.0, 5e-8));
	}
}

TEST_CASE("Generalized QSP controls retain offset-zero real Laurent targets",
          "[unit][qsp_solver][gqsp][controls][lifetime]") {
	qsp_tools::solvers::NLFTSolver<std::complex<double>> solver;

	polynomial::Laurent<double> poly{{0.12, -0.04}, 0};
	auto controls = solver.find_controls(poly);
	REQUIRE(controls.has_value());

	for (int sample = 0; sample < 12; ++sample) {
		double const theta =
				2.0 * std::numbers::pi * static_cast<double>(sample) / 12.0;
		std::complex<double> const z = std::exp(std::complex<double>{0.0, theta});
		std::complex<double> const target = poly.evaluate(z);

		INFO("sample=" << sample);
		INFO("z=" << z);
		INFO("target=" << target);
		CHECK_THAT(std::abs(eval_gqsp_sequence(controls->gates, z)(0, 0) - target),
		           Catch::Matchers::WithinAbs(0.0, 5e-8));
	}
}

TEST_CASE("Generalized QSP controls support the zero analytic target",
          "[unit][qsp_solver][gqsp][controls][zero]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	polynomial::Laurent<Scalar> zero{{Scalar{0.0, 0.0}}, 0};
	auto controls = solver.find_controls(zero);
	REQUIRE(controls.has_value());
	REQUIRE(controls->gates.size() == 1U);
	CHECK((controls->gates.front().adjoint() * controls->gates.front())
	          .isApprox(Eigen::Matrix2cd::Identity(), 1e-12));

	for (int sample = 0; sample < 4; ++sample) {
		double const theta =
				2.0 * std::numbers::pi * static_cast<double>(sample) / 4.0;
		std::complex<double> const z = std::exp(std::complex<double>{0.0, theta});
		CHECK_THAT(std::abs(eval_gqsp_sequence(controls->gates, z)(0, 0)),
		           Catch::Matchers::WithinAbs(0.0, 1e-12));
	}
}

TEST_CASE("NLFT solver rejects non-finite coefficients in every input basis",
          "[unit][qsp_solver][invalid][finite]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;
	auto const reject_non_finite = [&]<typename Poly>() {
		for (double const invalid : {
						 std::numeric_limits<double>::quiet_NaN(),
						 std::numeric_limits<double>::infinity(),
				 }) {
			Eigen::VectorX<Scalar> coefficients(2);
			coefficients << Scalar{0.0, 0.0}, Scalar{invalid, 0.0};
			Poly const polynomial{coefficients, 0};
			auto controls = solver.find_controls(polynomial);
			INFO("basis=" << static_cast<int>(Poly::basis_v));
			INFO("invalid=" << invalid);
			REQUIRE_FALSE(controls.has_value());
			CHECK(controls.error() == SynthesisError::InvalidPolynomial);
		}
	};

	reject_non_finite.template operator()<polynomial::Monomial<Scalar>>();
	reject_non_finite.template operator()<polynomial::Chebyshev<Scalar>>();
	reject_non_finite.template operator()<polynomial::Hermite<Scalar>>();
	reject_non_finite.template operator()<polynomial::Laguerre<Scalar>>();
	reject_non_finite.template operator()<polynomial::Jacobi<Scalar>>();
	reject_non_finite.template operator()<polynomial::Laurent<Scalar>>();
}

TEST_CASE(
		"NLFT solver rejects invalid public parameters before target analysis",
		"[unit][qsp_solver][invalid][parameters]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;
	polynomial::Monomial<Scalar> target{{Scalar{0.0, 0.0}, Scalar{0.5, 0.0}}, 0};
	auto const invalid_params = std::array{
			SynthesisOptions<double>{.tolerance =
	                                 std::numeric_limits<double>::quiet_NaN()},
			SynthesisOptions<double>{.tolerance =
	                                 std::numeric_limits<double>::infinity()},
			SynthesisOptions<double>{.tolerance = 0.0},
			SynthesisOptions<double>{.tolerance = -1.0},
			SynthesisOptions<double>{.tolerance = 1.0},
			SynthesisOptions<double>{.tolerance = 2.0},
			SynthesisOptions<double>{.tolerance = 1.0e-12, .max_iterations = 0},
			SynthesisOptions<double>{.tolerance = 1.0e-12, .max_iterations = -1},
			SynthesisOptions<double>{.max_grid_size = 0},
			SynthesisOptions<double>{.max_workspace_bytes = 0},
			SynthesisOptions<double>{.max_work = 0},
	};

	for (auto const params : invalid_params) {
		auto reflection = solver.solve_reflection(target, params);
		auto classic = solver.find_phases(target, params);
		auto generalized = solver.find_controls(target, params);
		INFO("tolerance=" << params.tolerance);
		INFO("max_iterations=" << params.max_iterations);
		REQUIRE_FALSE(reflection);
		REQUIRE_FALSE(classic);
		REQUIRE_FALSE(generalized);
		CHECK(reflection.error() == SynthesisError::InvalidParameters);
		CHECK(classic.error() == SynthesisError::InvalidParameters);
		CHECK(generalized.error() == SynthesisError::InvalidParameters);
	}
}

TEST_CASE("Positional synthesis options preserve the verbose setting",
          "[unit][qsp_solver][parameters]") {
	auto const params = SynthesisOptions<double>{1.0e-9, 17, true};

	CHECK(params.tolerance == 1.0e-9);
	CHECK(params.max_iterations == 17);
	CHECK(params.verbose);
	CHECK(params.max_grid_size == weiss::Options{}.max_grid_size);
	CHECK(params.max_workspace_bytes == weiss::Options{}.max_workspace_bytes);
	CHECK(params.max_work == weiss::Options{}.max_work);
}

TEST_CASE("NLFT solver rejects empty targets at every public route",
          "[unit][qsp_solver][invalid][empty]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;
	polynomial::Laurent<Scalar> const empty_laurent{};
	polynomial::Monomial<Scalar> const empty_monomial{};

	auto reflection = solver.solve_reflection(empty_laurent);
	auto classic = solver.find_phases(empty_monomial);
	auto generalized = solver.find_controls(empty_laurent);

	REQUIRE_FALSE(reflection);
	REQUIRE_FALSE(classic);
	REQUIRE_FALSE(generalized);
	CHECK(reflection.error() == SynthesisError::InvalidPolynomial);
	CHECK(classic.error() == SynthesisError::InvalidPolynomial);
	CHECK(generalized.error() == SynthesisError::InvalidPolynomial);
}

TEST_CASE("Explicitly stored zero targets remain supported",
          "[unit][qsp_solver][zero]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;
	polynomial::Monomial<Scalar> const zero{{Scalar{}}, 0};

	auto classic = solver.find_phases(zero);
	auto generalized = solver.find_controls(zero);

	REQUIRE(classic);
	REQUIRE(classic->values().size() == 1U);
	CHECK_THAT(
			std::imag(eval_qsp_sequence(classic->values(), wx_signal(0.25))(0, 0)),
			Catch::Matchers::WithinAbs(0.0, 1e-15));
	REQUIRE(generalized);
	REQUIRE(generalized->gates.size() == 1U);
	CHECK_THAT(std::abs(eval_gqsp_sequence(generalized->gates, 1.0)(0, 0)),
	           Catch::Matchers::WithinAbs(0.0, 1e-15));
}

TEST_CASE("Solver tolerance never erases a nonzero analytic target",
          "[unit][qsp_solver][gqsp][controls][zero]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;
	polynomial::Laurent<Scalar> const target{{Scalar{}, Scalar{0.4, 0.0}}, 0};
	auto const params = SynthesisOptions<double>{.tolerance = 0.45};

	auto controls = solver.find_controls(target, params);

	REQUIRE(controls);
	for (auto const z : {
					 Scalar{1.0, 0.0},
					 Scalar{0.0, 1.0},
					 Scalar{-1.0, 0.0},
			 }) {
		auto const response = eval_gqsp_sequence(controls->gates, z)(0, 0);
		CHECK(std::abs(response - target.evaluate(z)) <= params.tolerance);
		CHECK(std::abs(response) > 0.2);
	}
}

TEST_CASE("Impossible Laurent support arithmetic returns a typed QSP error",
          "[unit][qsp_solver][invalid][support][overflow]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;
	auto minimum_values = Eigen::VectorX<Scalar>::Constant(1, Scalar{0.25, 0.0});
	auto maximum_values = Eigen::VectorX<Scalar>::Constant(1, Scalar{0.25, 0.0});
	polynomial::Laurent<Scalar> const minimum_offset{
			std::move(minimum_values), std::numeric_limits<int>::min()};
	polynomial::Laurent<Scalar> const overflowing_positive_offset{
			std::move(maximum_values), std::numeric_limits<int>::max()};

	auto normalized = solver.solve_reflection(minimum_offset);
	auto padded = solver.find_controls(overflowing_positive_offset);

	REQUIRE_FALSE(normalized);
	REQUIRE_FALSE(padded);
	CHECK(normalized.error() == SynthesisError::InvalidPolynomial);
	CHECK(padded.error() == SynthesisError::InvalidPolynomial);
}

TEST_CASE("Positive Laurent delay obeys preallocation resource limits",
          "[unit][qsp_solver][resource][support]") {
	using Scalar = std::complex<double>;
	NLFTSolver<Scalar> solver;
	auto values = Eigen::VectorX<Scalar>::Constant(1, Scalar{0.25, 0.0});
	polynomial::Laurent<Scalar> const delayed{std::move(values), 32};
	auto params = SynthesisOptions<double>{};
	params.max_grid_size = 32;

	auto result = solver.synthesize_controls(delayed, params);

	REQUIRE_FALSE(result);
	CHECK(result.error() == SynthesisError::ResourceLimit);
}

TEST_CASE("Polynomial conversion resource failures retain their QSP category",
          "[unit][qsp_solver][resource][conversion]") {
	NLFTSolver<std::complex<double>> solver;
	auto check_routes = [&solver](auto const& target) {
		auto reflection = solver.solve_reflection(target);
		auto classic = solver.synthesize_phases(target);
		auto generalized = solver.synthesize_controls(target);
		REQUIRE_FALSE(reflection);
		REQUIRE_FALSE(classic);
		REQUIRE_FALSE(generalized);
		CHECK(reflection.error() == SynthesisError::ResourceLimit);
		CHECK(classic.error() == SynthesisError::ResourceLimit);
		CHECK(generalized.error() == SynthesisError::ResourceLimit);
	};

	for (auto const allocation_failure : {false, true}) {
		std::size_t calls = 0;
		if (allocation_failure) {
			auto const target = ConversionFailurePolynomial<
					polynomial::PolynomialError::AllocationFailure>{calls};
			check_routes(target);
		} else {
			auto const target = ConversionFailurePolynomial<
					polynomial::PolynomialError::ResourceOverflow>{calls};
			check_routes(target);
		}
		CHECK(calls == 3);
	}
}

TEST_CASE("Classic preprocessing enforces resource caps before conversion",
          "[unit][qsp_solver][resource][conversion][preflight]") {
	NLFTSolver<std::complex<double>> solver;
	constexpr auto count = std::size_t{4};
	constexpr auto square = count * count;
	constexpr auto workspace_requirement =
			(square + std::size_t{7} * count) * sizeof(std::complex<double>) +
			count * sizeof(Eigen::VectorXcd);
	constexpr auto direct_workspace_requirement =
			std::size_t{7} * count * sizeof(std::complex<double>);
	constexpr auto work_requirement =
			std::size_t{8} * square * count + std::size_t{16} * square;

	auto check_preflight = [&solver](SynthesisOptions<double> params,
	                                 auto basis_tag) {
		constexpr auto basis = decltype(basis_tag)::value;
		std::size_t calls = 0;
		auto const target = ConversionFailurePolynomial<
				polynomial::PolynomialError::UnsupportedBasisConversion, basis>{calls};
		auto const result = solver.synthesize_phases(target, params);
		REQUIRE_FALSE(result);
		CHECK(result.error() == SynthesisError::ResourceLimit);
		CHECK(calls == 0);
	};

	SECTION("grid") {
		auto params = SynthesisOptions<double>{};
		params.max_grid_size = count - 1;
		check_preflight(params,
		                std::integral_constant<polynomial::Basis,
		                                       polynomial::Basis::Monomial>{});
	}
	SECTION("workspace") {
		auto params = SynthesisOptions<double>{};
		params.max_workspace_bytes = workspace_requirement - 1;
		check_preflight(params,
		                std::integral_constant<polynomial::Basis,
		                                       polynomial::Basis::Monomial>{});
	}
	SECTION("work") {
		auto params = SynthesisOptions<double>{};
		params.max_work = work_requirement - 1;
		check_preflight(params,
		                std::integral_constant<polynomial::Basis,
		                                       polynomial::Basis::Monomial>{});
	}
	SECTION("direct Chebyshev workspace") {
		auto params = SynthesisOptions<double>{};
		params.max_workspace_bytes = direct_workspace_requirement - 1;
		check_preflight(params,
		                std::integral_constant<polynomial::Basis,
		                                       polynomial::Basis::Chebyshev>{});
	}
	SECTION("orthogonal small-system work") {
		auto params = SynthesisOptions<double>{};
		params.max_work = work_requirement - 1;
		check_preflight(params,
		                std::integral_constant<polynomial::Basis,
		                                       polynomial::Basis::Hermite>{});
	}
}

TEST_CASE("Expected QSP endpoints translate length allocation failures",
          "[unit][qsp_solver][resource][allocation]") {
	NLFTSolver<std::complex<double>> solver;
	auto const target = LengthErrorConversionPolynomial{};
	auto reflection = solver.solve_reflection(target);
	auto classic = solver.synthesize_phases(target);
	auto generalized = solver.synthesize_controls(target);

	REQUIRE_FALSE(reflection);
	REQUIRE_FALSE(classic);
	REQUIRE_FALSE(generalized);
	CHECK(reflection.error() == SynthesisError::ResourceLimit);
	CHECK(classic.error() == SynthesisError::ResourceLimit);
	CHECK(generalized.error() == SynthesisError::ResourceLimit);
}

TEST_CASE("GQSP control storage reports its workspace limit after reflection",
          "[unit][qsp_solver][resource][controls]") {
	using Scalar = std::complex<double>;
	NLFTSolver<Scalar> solver;
	polynomial::Laurent<Scalar> const zero{{Scalar{}}, 0};
	auto params = SynthesisOptions<double>{};
	params.max_workspace_bytes =
			sizeof(GQSPControlSequence<double>::gate_type) - 1U;

	auto reflection = solver.solve_reflection(zero, params);
	auto controls = solver.synthesize_controls(zero, params);

	REQUIRE(reflection);
	REQUIRE_FALSE(controls);
	CHECK(controls.error() == SynthesisError::ResourceLimit);
}

TEST_CASE("QSP maps undecided certified norm resource evidence",
          "[unit][qsp_solver][resource][norm-admission]") {
	using Scalar = std::complex<double>;
	NLFTSolver<Scalar> solver;
	polynomial::Laurent<Scalar> const unresolved{
			{Scalar{0.4, 0.0}, Scalar{0.4, 0.0}, Scalar{-0.4, 0.0}}, 0};

	auto check = [&solver, &unresolved](SynthesisOptions<double> params) {
		auto result = solver.solve_reflection(unresolved, params);
		REQUIRE_FALSE(result.has_value());
		CHECK(result.error() == SynthesisError::ResourceLimit);
	};

	SECTION("grid") {
		auto params = SynthesisOptions<double>{};
		params.max_grid_size = 1;
		check(params);
	}
	SECTION("workspace") {
		auto params = SynthesisOptions<double>{};
		params.max_workspace_bytes = 1;
		check(params);
	}
	SECTION("work") {
		auto params = SynthesisOptions<double>{};
		params.max_work = 1;
		check(params);
	}
}

TEST_CASE("NLFT solver rejects polynomials with unit-disc sup norm >= 1",
          "[unit][qsp_solver][invalid]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	polynomial::Laurent<Scalar> non_contractive{
			{Scalar{-0.5, 0.0}, Scalar{0.0, 0.0}, Scalar{1.0, 0.0}}, 0};
	auto res = solver.find_controls(non_contractive);
	REQUIRE_FALSE(res.has_value());
	REQUIRE(res.error() == SynthesisError::InvalidPolynomialNonContractive);
}

TEST_CASE("NLFT solver does not mislabel an uncertified contractivity margin",
          "[unit][qsp_solver][invalid][contractivity]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;
	polynomial::Laurent<Scalar> near_boundary{{Scalar{0.9995, 0.0}}, 0};
	auto const params = SynthesisOptions<double>{.tolerance = 1e-3};

	auto result = solver.solve_reflection(near_boundary, params);

	REQUIRE_FALSE(result);
	CHECK(result.error() == SynthesisError::ConvergenceFailure);
}

TEST_CASE("NLFT solver exports Wx QSP angles for simple 0.5x^n monomials",
          "[unit][qsp_solver][classic][wx]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	for (int degree = 1; degree <= 5; ++degree) {
		polynomial::Monomial<Scalar> poly(Eigen::VectorX<Scalar>::Zero(degree + 1));
		poly.coeffs_dense()(degree) = Scalar{0.5, 0.0};

		auto angles_res = solver.find_phases(poly);
		REQUIRE(angles_res.has_value());
		REQUIRE_FALSE(angles_res->values().empty());
		for (double angle : angles_res->values()) {
			CHECK(std::isfinite(angle));
			CHECK(std::abs(angle) < std::numbers::pi);
		}

		for (int sample = 0; sample <= 40; ++sample) {
			double const x = -1.0 + 2.0 * static_cast<double>(sample) / 40.0;
			auto const wx_seq = eval_qsp_sequence(angles_res->values(), wx_signal(x));
			auto const target = eval_real_poly(poly, x);
			CHECK_THAT(std::imag(wx_seq(0, 0)),
			           Catch::Matchers::WithinAbs(target, 5e-8));
		}
	}
}

TEST_CASE("Classic QSP export rejects parity-mixed real targets",
          "[unit][qsp_solver][classic][invalid]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	polynomial::Monomial<Scalar> parity_mixed{
			{Scalar{0.25, 0.0}, Scalar{0.1, 0.0}}, 0};
	auto res = solver.find_phases(parity_mixed);
	REQUIRE_FALSE(res.has_value());
	REQUIRE(res.error() == SynthesisError::InvalidPolynomial);
}

TEST_CASE("Classic QSP admission is structurally real and definite parity",
          "[unit][qsp_solver][classic][invalid][structure]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;
	auto constexpr small_nonzero = 5.0e-10;
	polynomial::Monomial<Scalar> const nonreal{
			{Scalar{}, Scalar{0.25, small_nonzero}}, 0};
	polynomial::Monomial<Scalar> const parity_mixed{
			{Scalar{small_nonzero, 0.0}, Scalar{0.25, 0.0}}, 0};

	auto nonreal_result = solver.find_phases(nonreal);
	auto parity_result = solver.find_phases(parity_mixed);

	REQUIRE_FALSE(nonreal_result);
	REQUIRE_FALSE(parity_result);
	CHECK(nonreal_result.error() == SynthesisError::InvalidPolynomial);
	CHECK(parity_result.error() == SynthesisError::InvalidPolynomial);
}

TEST_CASE("Generalized QSP synthesizes a nonzero constant response",
          "[unit][qsp_solver][gqsp][controls][constant][weiss-integration]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;
	polynomial::Laurent<Scalar> const constant{{Scalar{0.5, 0.0}}, 0};

	auto controls = solver.find_controls(constant);

	REQUIRE(controls);
	REQUIRE(controls->gates.size() == 1U);
	CHECK_THAT(std::abs(eval_gqsp_sequence(controls->gates, Scalar{1.0})(0, 0) -
	                    Scalar{0.5, 0.0}),
	           Catch::Matchers::WithinAbs(0.0, 5e-8));
}

TEST_CASE("Classic QSP synthesizes a nonzero constant response",
          "[unit][qsp_solver][classic][constant][weiss-integration]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;
	polynomial::Monomial<Scalar> const constant{{Scalar{0.5, 0.0}}, 0};

	auto phases = solver.find_phases(constant);

	REQUIRE(phases);
	REQUIRE(phases->values().size() == 1U);
	CHECK_THAT(
			std::imag(eval_qsp_sequence(phases->values(), wx_signal(-0.75))(0, 0)),
			Catch::Matchers::WithinAbs(0.5, 5e-8));
}

TEST_CASE(
		"Standard-polynomial GQSP export produces explicit generalized control "
		"gates",
		"[unit][qsp_solver][gqsp][controls]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	for (int degree = 1; degree <= 5; ++degree) {
		polynomial::Monomial<Scalar> poly(Eigen::VectorX<Scalar>::Zero(degree + 1));
		poly.coeffs_dense()(degree) = Scalar{0.5, 0.0};

		auto qsp_angles = solver.find_phases(poly);
		auto gqsp_controls = solver.find_controls(poly);
		REQUIRE(qsp_angles.has_value());
		REQUIRE(gqsp_controls.has_value());
		REQUIRE(gqsp_controls->gates.size() == qsp_angles->values().size());

		for (auto const& gate : gqsp_controls->gates) {
			for (int row = 0; row < gate.rows(); ++row) {
				for (int col = 0; col < gate.cols(); ++col) {
					CHECK(std::isfinite(std::real(gate(row, col))));
					CHECK(std::isfinite(std::imag(gate(row, col))));
				}
			}
			CHECK((gate.adjoint() * gate)
			          .isApprox(Eigen::Matrix2cd::Identity(), 1e-12));
		}
	}
}

TEST_CASE("NLFT solver synthesizes representative Pennylane inverse families",
          "[.][unit][qsp_solver][inverse-catalog][nlft]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	std::array<std::pair<int, double>, 3> const representatives{
			std::pair{5, 0.01},
			std::pair{50, 0.01},
			std::pair{500, 0.1},
	};

	for (auto const& [kappa, epsilon] : representatives) {
		auto const* family =
				utils::reader::inverse::PennylaneInverseCatalog::find(kappa, epsilon);
		REQUIRE(family != nullptr);

		auto const poly = chebyshev_poly<Scalar>(family->chebyshev_coefficients);
		auto classic = solver.find_phases(poly);
		auto generalized = solver.find_controls(poly);
		REQUIRE(classic.has_value());
		REQUIRE(generalized.has_value());
		REQUIRE_FALSE(classic->values().empty());
		REQUIRE_FALSE(generalized->gates.empty());
		REQUIRE(generalized->gates.size() == classic->values().size());

		INFO("family=" << family->id);
		INFO("degree=" << family->degree);
		INFO("kappa=" << family->kappa);
		INFO("epsilon=" << family->epsilon);
	}
}

TEST_CASE("Default NLFT work budget admits the degree-3883 inverse family",
          "[unit][qsp_solver][inverse-catalog][resource]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;
	auto const* family =
			utils::reader::inverse::PennylaneInverseCatalog::find(1000, 0.01);
	REQUIRE(family != nullptr);
	REQUIRE(family->degree == 3883);

	auto const poly = chebyshev_poly<Scalar>(family->chebyshev_coefficients);
	auto report = solver.synthesize_phases(poly);
	INFO("family=" << family->id);
	INFO("synthesis_error=" << (report ? -1 : static_cast<int>(report.error())));
	REQUIRE(report.has_value());

	auto const& completion = report->reflection().completion();
	auto const& resources = completion.resources();
	constexpr auto former_default_max_work = std::size_t{1} << 30U;
	CHECK(completion.termination() == weiss::Termination::CertifiedResidual);
	CHECK(completion.residual().upper_bound() <= report->tolerance());
	CHECK(report->evidence().response().upper_bound() <= report->tolerance());
	REQUIRE(report->phases().values().size() == 3884U);
	CHECK(resources.work() > former_default_max_work);
	CHECK(resources.work() <= SynthesisOptions<double>{}.max_work);
}

TEST_CASE(
		"Shared reflection solver certifies every Pennylane inverse family "
		"within default resources",
		"[.][unit][qsp_solver][inverse-catalog][resources]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;
	auto const defaults = SynthesisOptions<double>{};
	// The largest double-precision catalog target has a certified Weiss residual
	// floor just above 1e-12 on GCC. Keep every resource default while using a
	// still-rigorous maintainer tolerance that admits the complete catalog.
	auto const validation_options =
			SynthesisOptions<double>{.tolerance = 2.0e-12};

	for (auto const& family :
	     utils::reader::inverse::PennylaneInverseCatalog::families()) {
		INFO("family=" << family.id);
		INFO("degree=" << family.degree);
		INFO("kappa=" << family.kappa);
		INFO("epsilon=" << family.epsilon);
		auto const poly = chebyshev_poly<Scalar>(family.chebyshev_coefficients);
		auto report = solver.synthesize_phases(poly, validation_options);
		INFO(
				"synthesis_error=" << (report ? -1 : static_cast<int>(report.error())));
		REQUIRE(report.has_value());

		auto const& reflection = report->reflection();
		auto const& completion = reflection.completion();
		auto const& resources = completion.resources();
		CHECK(completion.termination() == weiss::Termination::CertifiedResidual);
		CHECK(completion.residual().upper_bound() <= validation_options.tolerance);
		CHECK(reflection.evidence().response().upper_bound() <=
		      validation_options.tolerance);
		CHECK(resources.iterations() <=
		      static_cast<std::size_t>(defaults.max_iterations));
		CHECK(resources.peak_grid_size() <= defaults.max_grid_size);
		CHECK(resources.peak_workspace_bytes() <= defaults.max_workspace_bytes);
		CHECK(resources.work() <= defaults.max_work);
	}
}

TEST_CASE("Classic oracle fixtures match dense-grid Wx action",
          "[unit][qsp_solver][classic][oracle]") {
	using Scalar = std::complex<double>;
	qsp_tools::solvers::NLFTSolver<Scalar> solver;

	auto const fixture = test::oracles::load_classic();
	if (!fixture) {
		SKIP(
				"Classic oracle fixtures are not committed yet. Regenerate with "
				"`test/data/gen_qsp_oracles.py`.");
	}

	for (auto const& oracle : fixture->cases) {
		check_classic_case(solver, oracle);
	}
}

TEST_CASE("py-qsp 0.2.0 Wx convention fixtures preserve response and order",
          "[unit][qsp_solver][convention][oracle]") {
	auto const fixture = test::oracles::load_pyqsp_conventions();
	REQUIRE(fixture);
	CHECK(fixture->pyqsp_version == "0.2.0");
	REQUIRE(fixture->cases.size() == 12U);

	for (auto const& oracle : fixture->cases) {
		INFO("case=" << oracle.name);
		INFO("convention=" << oracle.convention);
		CHECK(oracle.max_target_error < 1e-4);
		REQUIRE_FALSE(oracle.angles.empty());

		if (oracle.convention == "pyqsp-wx-symmetric") {
			auto phases = make_pyqsp_wx_symmetric_phases<double>(oracle.angles);
			REQUIRE(phases);
			for (auto const& sample : oracle.samples) {
				auto const unitary =
						eval_qsp_sequence(phases->values(), wx_signal(sample.x));
				CHECK_THAT(std::imag(unitary(0, 0)),
				           Catch::Matchers::WithinAbs(sample.value, 1e-12));
				auto const canonical = lower_to_canonical(*phases);
				CHECK_THAT(std::imag(eval_qsp_sequence(canonical.values(),
				                                       wx_signal(sample.x))(0, 0)),
				           Catch::Matchers::WithinAbs(sample.value, 1e-12));
			}
		} else {
			REQUIRE(oracle.convention == "pyqsp-wx-laurent");
			auto phases = make_pyqsp_wx_laurent_phases<double>(oracle.angles);
			REQUIRE(phases);
			Eigen::Vector2cd const plus =
					(Eigen::Vector2cd{} << 1.0, 1.0).finished() / std::sqrt(2.0);
			for (auto const& sample : oracle.samples) {
				auto const unitary =
						eval_qsp_sequence(phases->values(), wx_signal(sample.x));
				auto const expectation = (plus.adjoint() * unitary * plus)(0, 0);
				CHECK_THAT(std::real(expectation),
				           Catch::Matchers::WithinAbs(sample.value, 1e-12));

				auto const canonical = lower_to_canonical(*phases);
				CHECK_THAT(std::imag(eval_qsp_sequence(canonical.values(),
				                                       wx_signal(sample.x))(0, 0)),
				           Catch::Matchers::WithinAbs(sample.value, 1e-12));
			}
		}
	}
}
