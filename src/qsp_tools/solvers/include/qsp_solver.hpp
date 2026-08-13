//
// Unified QSP phase solvers and utilities.
//
#pragma once

#include "config/eigen.hpp"
#include "qsp_phase_convention.hpp"

#include <cmath>
#include <complex>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <new>
#include <numbers>
#include <numeric>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <fmt/format.h>
#include <fmt/os.h>
#include <fmt/std.h>
#include <autodiff/forward/dual.hpp>
#include <intervals.hpp>

#include "qsp_utils.hpp"

namespace qsp_tools::solvers {

/**
 * @file qsp_solver.hpp
 * @brief Interfaces and implementations for Quantum Signal Processing (QSP)
 *        phase finding and polynomial approximation.
 *
 * Provides:
 * - Parameter structs and evidence-bearing synthesis reports.
 * - CRTP-style interface `QSPSolverInterface` with helpers for:
 *   - `synthesize_phases(...)` for classic phases and the explicitly scoped
 *     converted-Chebyshev residual bounds
 *   - `synthesize_controls(...)` for generalized controls and the pre-lowering
 *     NLFT reflection-response residual bound
 *   - `find_phases(...)` in the classic `Wx` convention
 *   - `find_controls(...)` for generalized control matrices
 *   - `approximate(...)` for Chebyshev minimax approximation (Remez)
 * - NLFT-based solver `NLFTSolver` that constructs angles or controls
 *   via Weiss autocompletion and nonlinear Laurent Fourier Transform inversion.
 */

// QSP parameters
/**
 * @brief Configuration parameters for QSP phase solvers.
 */
template <floating_point Real>
struct SynthesisOptions {
	/** Finite solver tolerance strictly between zero and one. */
	Real tolerance = Real(1e-12);
	/** Remez exchange cap, or Weiss spectral-attempt cap for NLFT synthesis. */
	int max_iterations = 1000;
	bool verbose = false;
	/** Per-stage grid cap; Weiss norm admission and factorization do not share
	 * it. */
	std::size_t max_grid_size = weiss::Options{}.max_grid_size;
	/** Per-stage explicit-workspace cap, not an aggregate or RSS budget. */
	std::size_t max_workspace_bytes = weiss::Options{}.max_workspace_bytes;
	/** Per-stage logical-work cap, not an aggregate pipeline budget. */
	std::size_t max_work = weiss::Options{}.max_work;
};

/**
 * @brief Exact single-qubit control sequence for generalized QSP/QSVT.
 *
 * Each matrix is an explicit control unitary on the signal qubit. For the
 * generalized-QSVT export, the final gate already includes the fixed
 * right-multiplication which moves the target polynomial from the upper-right
 * entry of Theorem 3.3 (arXiv:2505.12615) into the upper-left entry used by
 * GQET/GQSVT (arXiv:2312.00723).
 */
template <floating_point Real>
struct GQSPControlSequence {
	using complex_type = std::complex<Real>;
	using gate_type = Eigen::Matrix<complex_type, 2, 2>;

	std::vector<gate_type> gates;
};

namespace details {
/** @cond INTERNAL */
class SynthesisIssuer;
/** @endcond */
}  // namespace details

/**
 * @brief Shared reflection-solve output for the NLFT pipeline.
 *
 * Owns the certified Weiss completion, the normalized Laurent target, the
 * inverse-NLFT reflection coefficients, and an outward coefficient-l1 bound
 * on the forward reconstruction error. The original support shift records the
 * monomial normalization applied before inverse NLFT.
 */
template <floating_point Real>
class ReflectionReport final {
	/** @cond INTERNAL */
	friend class details::SynthesisIssuer;
	/** @endcond */

	using completion_type = weiss::CompletionReport<std::complex<Real>>;
	using polynomial_type = polynomial::Laurent<std::complex<Real>>;

	class Bound final {
		friend class ReflectionReport;
		explicit Bound(Real upper_bound) : upper_bound_{upper_bound} {}

	 public:
		Bound(Bound const&) = default;
		Bound(Bound&&) noexcept = default;
		auto operator=(Bound const&) -> Bound& = delete;
		auto operator=(Bound&&) noexcept -> Bound& = delete;
		[[nodiscard]] auto upper_bound() const noexcept -> Real {
			return upper_bound_;
		}

	 private:
		Real upper_bound_{};
	};

	class Evidence final {
		friend class ReflectionReport;
		Evidence(Real reconstruction_upper_bound, Real response_upper_bound)
				: reconstruction_{reconstruction_upper_bound},
					response_{response_upper_bound} {}

	 public:
		Evidence(Evidence const&) = default;
		Evidence(Evidence&&) noexcept = default;
		auto operator=(Evidence const&) -> Evidence& = delete;
		auto operator=(Evidence&&) noexcept -> Evidence& = delete;
		[[nodiscard]] auto reconstruction() const noexcept -> Bound const& {
			return reconstruction_;
		}
		[[nodiscard]] auto response() const noexcept -> Bound const& {
			return response_;
		}

	 private:
		Bound reconstruction_;
		Bound response_;
	};

	ReflectionReport(completion_type completion,
	                 polynomial_type target,
	                 std::vector<std::complex<Real>> reflection_coefficients,
	                 Real reconstruction_upper_bound,
	                 Real response_upper_bound,
	                 int support_shift)
			: completion_{std::move(completion)},
				target_{std::move(target)},
				reflection_coefficients_{std::move(reflection_coefficients)},
				evidence_{reconstruction_upper_bound, response_upper_bound},
				support_shift_{support_shift} {}

 public:
	using complex_type = std::complex<Real>;
	using weiss_report_type = completion_type;

	ReflectionReport(ReflectionReport const&) = default;
	ReflectionReport(ReflectionReport&&) noexcept = default;
	auto operator=(ReflectionReport const&) -> ReflectionReport& = delete;
	auto operator=(ReflectionReport&&) noexcept -> ReflectionReport& = delete;
	~ReflectionReport() = default;

	[[nodiscard]] auto target() const noexcept -> polynomial_type const& {
		return target_;
	}
	[[nodiscard]] auto reflection_coefficients() const noexcept
			-> std::vector<complex_type> const& {
		return reflection_coefficients_;
	}
	[[nodiscard]] auto completion() const noexcept -> completion_type const& {
		return completion_;
	}
	[[nodiscard]] auto evidence() const noexcept -> Evidence const& {
		return evidence_;
	}
	[[nodiscard]] auto support_shift() const noexcept -> int {
		return support_shift_;
	}

 private:
	completion_type completion_;
	polynomial_type target_;
	std::vector<complex_type> reflection_coefficients_;
	Evidence evidence_;
	int support_shift_{};
};

/**
 * @brief Standard-QSP phases with evidence scoped to the converted Chebyshev
 *        target.
 *
 * For non-Chebyshev inputs, the reported bounds begin after ordinary basis
 * conversion. They certify the subsequent real/parity projection and exported
 * phase response against that converted Chebyshev polynomial; they do not
 * enclose error introduced by the basis conversion itself.
 */
template <floating_point Real>
class PhaseSynthesisReport final {
	/** @cond INTERNAL */
	friend class details::SynthesisIssuer;
	/** @endcond */

	using phases_type_impl = WxSymmetricPhases<Real>;

	class Bound final {
		friend class PhaseSynthesisReport;
		explicit Bound(Real upper_bound) : upper_bound_{upper_bound} {}

	 public:
		Bound(Bound const&) = default;
		Bound(Bound&&) noexcept = default;
		auto operator=(Bound const&) -> Bound& = delete;
		auto operator=(Bound&&) noexcept -> Bound& = delete;
		[[nodiscard]] auto upper_bound() const noexcept -> Real {
			return upper_bound_;
		}

	 private:
		Real upper_bound_{};
	};

	class Evidence final {
		friend class PhaseSynthesisReport;
		Evidence(Real projection_upper_bound, Real response_upper_bound)
				: projection_{projection_upper_bound},
					response_{response_upper_bound} {}

	 public:
		Evidence(Evidence const&) = default;
		Evidence(Evidence&&) noexcept = default;
		auto operator=(Evidence const&) -> Evidence& = delete;
		auto operator=(Evidence&&) noexcept -> Evidence& = delete;
		[[nodiscard]] auto projection() const noexcept -> Bound const& {
			return projection_;
		}
		[[nodiscard]] auto response() const noexcept -> Bound const& {
			return response_;
		}

	 private:
		Bound projection_;
		Bound response_;
	};

	PhaseSynthesisReport(
			phases_type_impl phases,
			ReflectionReport<Real> reflection,
			Real tolerance,
			Real converted_chebyshev_projection_residual_upper_bound,
			Real converted_chebyshev_phase_response_residual_upper_bound)
			: phases_{std::move(phases)},
				reflection_{std::move(reflection)},
				tolerance_{tolerance},
				evidence_{converted_chebyshev_projection_residual_upper_bound,
	                converted_chebyshev_phase_response_residual_upper_bound} {}

 public:
	using phases_type = phases_type_impl;

	PhaseSynthesisReport(PhaseSynthesisReport const&) = default;
	PhaseSynthesisReport(PhaseSynthesisReport&&) noexcept = default;
	auto operator=(PhaseSynthesisReport const&) -> PhaseSynthesisReport& = delete;
	auto operator=(PhaseSynthesisReport&&) noexcept
			-> PhaseSynthesisReport& = delete;
	~PhaseSynthesisReport() = default;

	[[nodiscard]] auto phases() const noexcept -> phases_type const& {
		return phases_;
	}
	[[nodiscard]] auto reflection() const noexcept
			-> ReflectionReport<Real> const& {
		return reflection_;
	}
	[[nodiscard]] auto tolerance() const noexcept -> Real { return tolerance_; }
	[[nodiscard]] auto evidence() const noexcept -> Evidence const& {
		return evidence_;
	}
	[[nodiscard]] auto into_phases() && -> phases_type {
		return std::move(phases_);
	}

 private:
	phases_type phases_;
	ReflectionReport<Real> reflection_;
	Real tolerance_{};
	Evidence evidence_;
};

/**
 * @brief Generalized controls with retained pre-control NLFT reflection
 *        evidence.
 *
 * The reflection bound applies to the normalized Laurent target and recovered
 * NLFT coefficients before angle and matrix lowering. The returned control
 * matrices are not themselves enclosed or certified by that bound.
 */
template <floating_point Real>
class ControlSynthesisReport final {
	/** @cond INTERNAL */
	friend class details::SynthesisIssuer;
	/** @endcond */

	using controls_type_impl = GQSPControlSequence<Real>;

	ControlSynthesisReport(controls_type_impl controls,
	                       ReflectionReport<Real> reflection,
	                       Real tolerance)
			: controls_{std::move(controls)},
				reflection_{std::move(reflection)},
				tolerance_{tolerance} {}

 public:
	using controls_type = controls_type_impl;

	ControlSynthesisReport(ControlSynthesisReport const&) = default;
	ControlSynthesisReport(ControlSynthesisReport&&) noexcept = default;
	auto operator=(ControlSynthesisReport const&)
			-> ControlSynthesisReport& = delete;
	auto operator=(ControlSynthesisReport&&) noexcept
			-> ControlSynthesisReport& = delete;
	~ControlSynthesisReport() = default;

	[[nodiscard]] auto controls() const noexcept -> controls_type const& {
		return controls_;
	}
	[[nodiscard]] auto reflection() const noexcept
			-> ReflectionReport<Real> const& {
		return reflection_;
	}
	[[nodiscard]] auto tolerance() const noexcept -> Real { return tolerance_; }
	[[nodiscard]] auto into_controls() && -> controls_type {
		return std::move(controls_);
	}

 private:
	controls_type controls_;
	ReflectionReport<Real> reflection_;
	Real tolerance_{};
};

/**
 * @brief Error categories for QSP phase solving and preprocessing.
 */
enum class SynthesisError : uint8_t {
	ConvergenceFailure,
	InvalidParameters,
	InvalidPolynomial,
	InvalidPolynomialBasisConversion,
	InvalidPolynomialNonContractive,
	NumericalInstability,
	UnknownError,
	ResourceLimit
};

template <typename Real>
using ReflectionResult = std::expected<ReflectionReport<Real>, SynthesisError>;

template <typename Real>
using PhaseResult = std::expected<PhaseSynthesisReport<Real>, SynthesisError>;

template <typename Real>
using ControlResult =
		std::expected<ControlSynthesisReport<Real>, SynthesisError>;

namespace details {
/**
 * @brief Fixed right-multiplying gate that moves the GQSP target to (0,0).
 */
template <floating_point Real>
auto target_upper_left_gate() -> typename GQSPControlSequence<Real>::gate_type {
	using complex_type = typename GQSPControlSequence<Real>::complex_type;
	using gate_type = typename GQSPControlSequence<Real>::gate_type;
	return (gate_type{} << complex_type{Real{0}, Real{0}},
	        complex_type{Real{-1}, Real{0}}, complex_type{Real{1}, Real{0}},
	        complex_type{Real{0}, Real{0}})
	    .finished();
}

/**
 * @brief Map NLFT layer errors to QSP-level errors.
 */
auto promote_error(nlft::Error err) -> SynthesisError;

/**
 * @brief Map polynomial-operation failures at a solver boundary.
 */
auto promote_error(polynomial::PolynomialError err) -> SynthesisError;

template <floating_point Real>
auto accumulate_coefficient_residual(
		quest_qsvt::intervals::interval<Real>& total,
		polynomial::Laurent<std::complex<Real>> const& expected,
		polynomial::Laurent<std::complex<Real>> const& reconstructed) -> bool {
	using interval_type = quest_qsvt::intervals::interval<Real>;
	if (expected.size() <= 0 || reconstructed.size() <= 0) {
		return false;
	}
	auto const expected_last = static_cast<std::int64_t>(expected.offset()) +
	                           static_cast<std::int64_t>(expected.size()) - 1;
	auto const reconstructed_last =
			static_cast<std::int64_t>(reconstructed.offset()) +
			static_cast<std::int64_t>(reconstructed.size()) - 1;
	auto const first =
			std::min<std::int64_t>(expected.offset(), reconstructed.offset());
	auto const last = std::max(expected_last, reconstructed_last);
	if (first < std::numeric_limits<int>::min() ||
	    last > std::numeric_limits<int>::max()) {
		return false;
	}

	for (auto exponent = first; exponent <= last; ++exponent) {
		auto const left = expected.at(static_cast<int>(exponent));
		auto const right = reconstructed.at(static_cast<int>(exponent));
		if (!std::isfinite(left.real()) || !std::isfinite(left.imag()) ||
		    !std::isfinite(right.real()) || !std::isfinite(right.imag())) {
			return false;
		}
		auto const real =
				interval_type::point(left.real()) - interval_type::point(right.real());
		auto const imaginary =
				interval_type::point(left.imag()) - interval_type::point(right.imag());
		auto const magnitude =
				quest_qsvt::intervals::sqrt(quest_qsvt::intervals::square(real) +
		                                quest_qsvt::intervals::square(imaginary));
		if (magnitude.is_empty() || !std::isfinite(magnitude.upper_unchecked())) {
			return false;
		}
		total += magnitude;
		if (total.is_empty() || !std::isfinite(total.upper_unchecked())) {
			return false;
		}
	}
	return true;
}

/** @brief Outward coefficient-l1 response bound on the unit circle. */
template <floating_point Real>
auto coefficient_residual_upper_bound(
		polynomial::Laurent<std::complex<Real>> const& expected,
		polynomial::Laurent<std::complex<Real>> const& reconstructed)
		-> std::expected<Real, SynthesisError> {
	using interval_type = quest_qsvt::intervals::interval<Real>;
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(SynthesisError::NumericalInstability);
	}
	auto total = interval_type::point(Real{});
	if (!accumulate_coefficient_residual(total, expected, reconstructed) ||
	    total.is_empty() || !std::isfinite(total.upper_unchecked()) ||
	    total.upper_unchecked() < Real{}) {
		return std::unexpected(SynthesisError::NumericalInstability);
	}
	return total.upper_unchecked();
}

template <floating_point Real>
auto add_residual_upper_bounds(Real lhs, Real rhs)
		-> std::expected<Real, SynthesisError> {
	using interval_type = quest_qsvt::intervals::interval<Real>;
	if (!std::isfinite(lhs) || !std::isfinite(rhs) || lhs < Real{} ||
	    rhs < Real{}) {
		return std::unexpected(SynthesisError::NumericalInstability);
	}
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(SynthesisError::NumericalInstability);
	}
	auto const total = interval_type::point(lhs) + interval_type::point(rhs);
	if (total.is_empty() || !std::isfinite(total.upper_unchecked())) {
		return std::unexpected(SynthesisError::NumericalInstability);
	}
	return total.upper_unchecked();
}

/**
 * @brief Outward coefficient-l1 upper bound for one reconstructed NLFT pair.
 *
 * On the unit circle, the coefficient l1 norm bounds the pointwise magnitude
 * of each Laurent difference. Summing the A and B bounds therefore certifies
 * both reconstructed responses without relying on a sampling grid.
 */
template <floating_point Real>
auto reconstruction_residual_upper_bound(
		polynomial::Laurent<std::complex<Real>> const& expected_a,
		polynomial::Laurent<std::complex<Real>> const& expected_b,
		polynomial::Laurent<std::complex<Real>> const& reconstructed_a,
		polynomial::Laurent<std::complex<Real>> const& reconstructed_b)
		-> std::expected<Real, SynthesisError> {
	using interval_type = quest_qsvt::intervals::interval<Real>;
	auto rounding = quest_qsvt::intervals::scoped_rounding::create();
	if (!rounding) {
		return std::unexpected(SynthesisError::NumericalInstability);
	}
	auto total = interval_type::point(Real{});

	if (!accumulate_coefficient_residual(total, expected_a, reconstructed_a) ||
	    !accumulate_coefficient_residual(total, expected_b, reconstructed_b) ||
	    total.is_empty() || !std::isfinite(total.upper_unchecked()) ||
	    total.upper_unchecked() < Real{}) {
		return std::unexpected(SynthesisError::NumericalInstability);
	}
	return total.upper_unchecked();
}

}  // namespace details

/**
 * @brief Build exact paper-native generalized control gates from `psi`/`phi`.
 *
 * Constructs the raw single-qubit controls from Eq. (12) of
 * arXiv:2505.12615, then optionally applies the fixed final right-multiplying
 * `K` gate that moves the target entry to the upper-left block used by
 * GQSVT/GQET.
 *
 * Returns nullopt when the input vectors are empty, size-mismatched, contain a
 * non-finite angle, or when control storage cannot be allocated or represented.
 */
template <floating_point Real>
auto make_gqsp_control_sequence(std::span<Real const> psi,
                                std::span<Real const> phi,
                                bool target_upper_left = true)
		-> std::optional<GQSPControlSequence<Real>> {
	if (psi.empty() || psi.size() != phi.size()) {
		return std::nullopt;
	}
	for (std::size_t idx = 0; idx < psi.size(); ++idx) {
		if (!std::isfinite(psi[idx]) || !std::isfinite(phi[idx])) {
			return std::nullopt;
		}
	}

	using complex_type = std::complex<Real>;
	using gate_type = typename GQSPControlSequence<Real>::gate_type;

	try {
		std::vector<gate_type> gates;
		gates.reserve(psi.size());

		complex_type const imag{Real{0}, Real{1}};
		for (std::size_t idx = 0; idx < psi.size(); ++idx) {
			auto const c = std::cos(psi[idx]);
			auto const s = std::sin(psi[idx]);
			complex_type const phase = std::exp(imag * phi[idx]);
			gates.push_back(
					(gate_type{} << c, phase * s, -std::conj(phase) * s, c).finished());
		}

		if (target_upper_left) {
			gates.back() =
					(gates.back() * details::target_upper_left_gate<Real>()).eval();
		}

		return GQSPControlSequence<Real>{std::move(gates)};
	} catch (std::bad_alloc const&) {
		return std::nullopt;
	} catch (std::length_error const&) {
		return std::nullopt;
	}
}

/**
 * @brief CRTP interface exposing common QSP solver utilities.
 *
 * Deriving solvers implement classic-angle and generalized-control exports.
 * The helper `approximate` provides a Chebyshev Remez minimax fit to construct
 * target polynomials from functions.
 *
 * @tparam Scalar Real or complex scalar type associated with the solver.
 */
template <typename Scalar>
class QSPSolverInterface {
	using real_type = real_t<Scalar>;

 public:
	/**
	 * @brief Synthesize standard-QSP phases with evidence against the converted
	 *        Chebyshev target.
	 *
	 * Any ordinary basis conversion occurs before the reported bounds begin and
	 * is not included in them.
	 */
	template <typename Self, typename Poly>
	auto synthesize_phases(this Self const& self,
	                       Poly const& poly,
	                       SynthesisOptions<real_type> params = {})
			-> PhaseResult<real_type> {
		return self.synthesize_phases_impl(poly, params);
	}

	/**
	 * @brief Synthesize generalized controls with retained NLFT reflection
	 *        evidence.
	 *
	 * The returned report does not certify the lowered control matrices.
	 */
	template <typename Self, typename Poly>
	auto synthesize_controls(this Self const& self,
	                         Poly const& poly,
	                         SynthesisOptions<real_type> params = {})
			-> ControlResult<real_type> {
		return self.synthesize_controls_impl(poly, params);
	}

	/**
	 * @brief Compatibility adapter returning only the synthesized QSP phases.
	 */
	template <typename Self, typename Poly>
	auto find_phases(this Self const& self,
	                 Poly const& poly,
	                 SynthesisOptions<real_type> params = {})
			-> std::expected<WxSymmetricPhases<real_type>, SynthesisError> {
		return self.find_phases_impl(poly, params);
	}

	/**
	 * @brief Compatibility adapter returning only synthesized control gates.
	 *
	 * This follows arXiv:2505.12615, Theorem 3.3, then absorbs the fixed
	 * right-multiplication that places the target polynomial in the upper-left
	 * entry required by GQET/GQSVT in arXiv:2312.00723. Laurent inputs are
	 * treated as analytic GQSP targets Q(z): negative powers are rejected rather
	 * than silently applying the inverse-NLFT monomial shift.
	 */
	template <typename Self, typename Poly>
	auto find_controls(this Self const& self,
	                   Poly const& poly,
	                   SynthesisOptions<real_type> params = {})
			-> std::expected<GQSPControlSequence<real_type>, SynthesisError> {
		return self.find_controls_impl(poly, params);
	}

	/**
	 * @brief Chebyshev minimax approximation of a function on [a, b].
	 *
	 * Uses a certified Remez exchange and returns its complete evidence-bearing
	 * report. `fun` must provide coherent point, outward-interval, and
	 * order-two interval-autodiff evaluation of one mathematical function. The
	 * shared parameter contract is validated, and `max_workspace_bytes` bounds
	 * the explicit Remez alternation-system storage.
	 */
	template <typename Func>
		requires remez::CertifyingRemezFunction<Func, real_type>
	auto approximate(Func fun,
	                 int degree,
	                 real_type a = -1,
	                 real_type b = 1,
	                 SynthesisOptions<real_type> params = {})
			-> std::expected<remez::RemezReport<real_type>, remez::RemezFailure> {
		try {
			if (!std::isfinite(params.tolerance) || params.tolerance <= real_type{} ||
			    params.tolerance >= real_type{1} || params.max_iterations <= 0 ||
			    params.max_grid_size == 0 || params.max_workspace_bytes == 0 ||
			    params.max_work == 0) {
				return std::unexpected(remez::RemezFailure::InvalidConfiguration);
			}
			auto options = remez::RemezOptions<real_type>{};
			options.absolute_tolerance = params.tolerance;
			options.relative_tolerance = params.tolerance;
			options.max_iterations = static_cast<std::size_t>(params.max_iterations);
			options.verbose = params.verbose;
			options.max_workspace_bytes = params.max_workspace_bytes;
			auto rem_config = remez::RemezConfig<real_type>::create(options);
			if (!rem_config) {
				return std::unexpected(rem_config.error());
			}
			auto target = remez::make_certified_target<real_type>(std::move(fun));
			return remez::remez_approximation(
					target, degree, critical_point::interval_t<real_type>{a, b},
					*rem_config);
		} catch (std::bad_alloc const&) {
			return std::unexpected(remez::RemezFailure::AllocationFailure);
		} catch (std::length_error const&) {
			return std::unexpected(remez::RemezFailure::AllocationFailure);
		}
	}
};

/**
 * @brief NLFT-based QSP solver using Weiss completion + inverse NLFT.
 *
 * Pipeline:
 * 1. Convert target polynomial to Laurent basis. `solve_reflection` applies
 *    the inverse-NLFT WLOG support shift. `find_controls` preserves
 *    analytic Laurent targets by rejecting negative powers and padding
 *    positive offsets to offset zero.
 * 2. Weiss completion to solve for \f$A\f$ given \f$B\f$ with
 * \f$\left\|B\right\|_{\infty} < 1\f$ on the unit disc.
 * 3. Inverse NLFT to recover reflection coefficients \f$\gamma_k\f$.
 * 4. Export either:
 *    - classic `Wx` angles for real definite-parity targets, or
 *    - exact generalized control gates using \f$\psi_k = \atan(|\gamma_k|)\f$
 *      and \f$\phi_k = \arg(\gamma_k)\f$, followed by the fixed final
 *      right-multiplication that moves the target entry to the upper-left
 *      GQSVT/GQET convention.
 */
namespace details {

/** @cond INTERNAL */
class SynthesisIssuer final {
	inline static constexpr auto create_reflection =
			[]<floating_point Real>(
					weiss::CompletionReport<std::complex<Real>> completion,
					polynomial::Laurent<std::complex<Real>> target,
					std::vector<std::complex<Real>> reflection_coefficients,
					Real reconstruction_upper_bound,
					Real response_upper_bound,
					int support_shift) -> ReflectionReport<Real> {
		return ReflectionReport<Real>{std::move(completion),
		                              std::move(target),
		                              std::move(reflection_coefficients),
		                              reconstruction_upper_bound,
		                              response_upper_bound,
		                              support_shift};
	};

	inline static constexpr auto create_qsp_report =
			[]<floating_point Real>(
					WxSymmetricPhases<Real> phases,
					ReflectionReport<Real> reflection,
					Real tolerance,
					Real converted_chebyshev_projection_residual_upper_bound,
					Real converted_chebyshev_phase_response_residual_upper_bound)
			-> PhaseSynthesisReport<Real> {
		return PhaseSynthesisReport<Real>{
				std::move(phases), std::move(reflection), tolerance,
				converted_chebyshev_projection_residual_upper_bound,
				converted_chebyshev_phase_response_residual_upper_bound};
	};

	inline static constexpr auto create_gqsp_report =
			[]<floating_point Real>(GQSPControlSequence<Real> controls,
	                            ReflectionReport<Real> reflection,
	                            Real tolerance) -> ControlSynthesisReport<Real> {
		return ControlSynthesisReport<Real>{std::move(controls),
		                                    std::move(reflection), tolerance};
	};

	inline static constexpr auto finite = []<floating_point Real>(Real value) {
		using std::isfinite;
		return isfinite(value);
	};

	inline static constexpr auto has_stored_coefficients =
			[]<typename Poly>(Poly const& poly) { return poly.size() > 0; };

	inline static constexpr auto has_representable_laurent_range =
			[]<typename LaurentScalar>(
					polynomial::Laurent<LaurentScalar> const& poly) -> bool {
		if (!has_stored_coefficients(poly)) {
			return false;
		}
		auto const last = static_cast<std::int64_t>(poly.offset()) +
		                  static_cast<std::int64_t>(poly.size()) - 1;
		return last >= std::numeric_limits<int>::min() &&
		       last <= std::numeric_limits<int>::max();
	};

	inline static constexpr auto validate_params =
			[]<floating_point Real>(SynthesisOptions<Real> const& params)
			-> std::expected<void, SynthesisError> {
		if (!finite(params.tolerance) || params.tolerance <= Real{0} ||
		    params.tolerance >= Real{1} || params.max_iterations <= 0 ||
		    params.max_grid_size == 0 || params.max_workspace_bytes == 0 ||
		    params.max_work == 0) {
			return std::unexpected(SynthesisError::InvalidParameters);
		}
		return {};
	};

	inline static constexpr auto preflight_classic_preprocessing =
			[]<floating_point Real, typename Poly>(
					Poly const& poly,
					SynthesisOptions<Real> const& params)
			-> std::expected<void, SynthesisError> {
		using complex_type = std::complex<Real>;
		auto const count = static_cast<std::size_t>(poly.size());
		auto const checked_multiply =
				[](std::size_t left, std::size_t right) -> std::optional<std::size_t> {
			if (left != 0 && right > std::numeric_limits<std::size_t>::max() / left) {
				return std::nullopt;
			}
			return left * right;
		};
		auto const checked_add =
				[](std::size_t left, std::size_t right) -> std::optional<std::size_t> {
			if (right > std::numeric_limits<std::size_t>::max() - left) {
				return std::nullopt;
			}
			return left + right;
		};

		auto linear_entries = checked_multiply(count, std::size_t{7});
		if (!linear_entries) {
			return std::unexpected(SynthesisError::ResourceLimit);
		}
		auto workspace_bytes =
				checked_multiply(*linear_entries, sizeof(complex_type));
		auto work = checked_multiply(count, std::size_t{8});
		if (!workspace_bytes || !work) {
			return std::unexpected(SynthesisError::ResourceLimit);
		}

		if constexpr (Poly::basis_v != polynomial::Basis::Chebyshev &&
		              Poly::basis_v != polynomial::Basis::Laurent) {
			auto const square = checked_multiply(count, count);
			auto const conversion_entries =
					square ? checked_add(*square, *linear_entries) : std::nullopt;
			auto coefficient_bytes =
					conversion_entries
							? checked_multiply(*conversion_entries, sizeof(complex_type))
							: std::nullopt;
			auto descriptor_bytes =
					checked_multiply(count, sizeof(Eigen::VectorX<complex_type>));
			workspace_bytes = coefficient_bytes && descriptor_bytes
			                      ? checked_add(*coefficient_bytes, *descriptor_bytes)
			                      : std::nullopt;

			if (count <= 20) {
				auto const cube =
						square ? checked_multiply(*square, count) : std::nullopt;
				auto cubic_work =
						cube ? checked_multiply(*cube, std::size_t{8}) : std::nullopt;
				auto quadratic_work =
						square ? checked_multiply(*square, std::size_t{16}) : std::nullopt;
				work = cubic_work && quadratic_work
				           ? checked_add(*cubic_work, *quadratic_work)
				           : std::nullopt;
			} else if constexpr (Poly::basis_v == polynomial::Basis::Monomial) {
				work =
						square ? checked_multiply(*square, std::size_t{8}) : std::nullopt;
			} else {
				work =
						square ? checked_multiply(*square, std::size_t{32}) : std::nullopt;
			}
		}

		// The model bounds every explicit coefficient, recurrence-vector, and
		// conversion-matrix buffer plus deterministic logical conversion work.
		// Allocator metadata and Eigen/FFT backend-private scratch are excluded.
		if (!workspace_bytes || !work || count > params.max_grid_size ||
		    *workspace_bytes > params.max_workspace_bytes ||
		    *work > params.max_work) {
			return std::unexpected(SynthesisError::ResourceLimit);
		}
		return {};
	};

	inline static constexpr auto has_only_finite_coefficients =
			[]<typename Poly>(Poly const& poly) {
				return poly.coeffs_dense().allFinite();
			};

	inline static constexpr auto solve_reflection_from_laurent_body_impl =
			[]<floating_point Real>(
					polynomial::Laurent<std::complex<Real>> laurent_target,
					SynthesisOptions<Real> params) -> ReflectionResult<Real> {
		using complex_type = std::complex<Real>;
		if (!has_representable_laurent_range(laurent_target) ||
		    !has_only_finite_coefficients(laurent_target)) {
			return std::unexpected(SynthesisError::InvalidPolynomial);
		}
		// WLOG normalization from the paper: shift the allocated support so its
		// minimum degree is zero. Leading stored zeros are retained because they
		// encode a deliberate analytic delay on the GQSP route.
		auto const support_shift = laurent_target.offset();
		if (support_shift == std::numeric_limits<int>::min()) {
			return std::unexpected(SynthesisError::InvalidPolynomial);
		}
		if (support_shift != 0) {
			if (!laurent_target.try_shift(-support_shift)) {
				return std::unexpected(SynthesisError::InvalidPolynomial);
			}
		}

		// Exact trailing zeros carry neither target content nor NLFT degree.
		int active_size = laurent_target.size();
		while (active_size > 0 &&
		       laurent_target.coeffs_dense()[active_size - 1] == complex_type{}) {
			--active_size;
		}
		if (active_size == 0) {
			laurent_target = polynomial::Laurent<complex_type>{
					Eigen::VectorX<complex_type>::Zero(1), 0};
		} else if (active_size != laurent_target.size()) {
			laurent_target = polynomial::Laurent<complex_type>{
					laurent_target.coeffs_dense().head(active_size).eval(), 0,
					laurent_target.params()};
		}

		weiss::Options w_conf{
				.max_iterations = static_cast<std::size_t>(params.max_iterations),
				.verbose = params.verbose,
				.max_grid_size = params.max_grid_size,
				.max_workspace_bytes = params.max_workspace_bytes,
				.max_work = params.max_work};
		auto weiss_res = weiss::complete(laurent_target, params.tolerance, w_conf);
		if (!weiss_res) {
			switch (weiss_res.error()) {
				case weiss::Error::InvalidConfiguration:
					return std::unexpected(SynthesisError::InvalidParameters);
				case weiss::Error::InvalidInterpolationInput:
				case weiss::Error::NonFiniteInput:
				case weiss::Error::NonAnalyticPolynomial:
					return std::unexpected(SynthesisError::InvalidPolynomial);
				case weiss::Error::InvalidPolynomial:
					return std::unexpected(
							SynthesisError::InvalidPolynomialNonContractive);
				case weiss::Error::InsufficientContractivityMargin:
				case weiss::Error::NotConverged:
					return std::unexpected(SynthesisError::ConvergenceFailure);
				case weiss::Error::GridLimit:
				case weiss::Error::WorkspaceLimit:
				case weiss::Error::WorkLimit:
				case weiss::Error::ResourceOverflow:
				case weiss::Error::AllocationFailure:
					return std::unexpected(SynthesisError::ResourceLimit);
				case weiss::Error::SupNormFailure:
				case weiss::Error::DirectedRoundingFailure:
				case weiss::Error::OutwardArithmeticFailure:
				case weiss::Error::NumericalInstability:
					return std::unexpected(SynthesisError::NumericalInstability);
			}
			return std::unexpected(SynthesisError::UnknownError);
		}
		auto completion = std::move(weiss_res).value();

		auto nlifft_res =
				nlft::inverse_transform(completion.factor(), laurent_target);
		if (!nlifft_res) {
			return std::unexpected(details::promote_error(nlifft_res.error()));
		}

		auto reflection_data = std::move(nlifft_res).value();
		auto reconstructed =
				nlft::forward_transform(reflection_data.reflection_coefficients);
		if (!reconstructed) {
			return std::unexpected(details::promote_error(reconstructed.error()));
		}
		auto reconstruction_residual = details::reconstruction_residual_upper_bound(
				completion.factor(), laurent_target, reconstructed->a,
				reconstructed->b);
		auto response_residual = details::coefficient_residual_upper_bound(
				laurent_target, reconstructed->b);
		if (!reconstruction_residual) {
			return std::unexpected(reconstruction_residual.error());
		}
		if (!response_residual) {
			return std::unexpected(response_residual.error());
		}
		if (*reconstruction_residual > params.tolerance ||
		    *response_residual > params.tolerance) {
			return std::unexpected(SynthesisError::ConvergenceFailure);
		}

		return SynthesisIssuer::create_reflection(
				std::move(completion), std::move(laurent_target),
				std::move(reflection_data.reflection_coefficients),
				*reconstruction_residual, *response_residual, support_shift);
	};

	inline static constexpr auto solve_reflection_from_poly_impl =
			[]<floating_point Real, typename Poly>(
					Poly const& poly,
					SynthesisOptions<Real> params) -> ReflectionResult<Real> {
		if (!has_stored_coefficients(poly) || !has_only_finite_coefficients(poly)) {
			return std::unexpected(SynthesisError::InvalidPolynomial);
		}
		auto laurent_poly_res =
				poly.template convert_to<polynomial::Basis::Laurent>();
		if (!laurent_poly_res) {
			return std::unexpected(details::promote_error(laurent_poly_res.error()));
		}
		if (!has_only_finite_coefficients(laurent_poly_res.value())) {
			return std::unexpected(SynthesisError::InvalidPolynomial);
		}
		return solve_reflection_from_laurent_body_impl(laurent_poly_res.value(),
		                                               params);
	};

	inline static constexpr auto make_gqsp_laurent_target =
			[]<floating_point Real, typename LaurentScalar>(
					polynomial::Laurent<LaurentScalar> laurent_target,
					SynthesisOptions<Real> const& params)
			-> std::expected<polynomial::Laurent<std::complex<Real>>,
	                     SynthesisError> {
		using complex_type = std::complex<Real>;
		if (!has_representable_laurent_range(laurent_target) ||
		    !has_only_finite_coefficients(laurent_target)) {
			return std::unexpected(SynthesisError::InvalidPolynomial);
		}
		laurent_target = laurent_target.trimmed(real_t<LaurentScalar>{});
		if (laurent_target.size() == 0) {
			return polynomial::Laurent<complex_type>{
					Eigen::VectorX<complex_type>::Zero(1), 0};
		}
		if (laurent_target.offset() < 0) {
			return std::unexpected(SynthesisError::InvalidPolynomial);
		}
		auto const target_coeffs =
				laurent_target.coeffs_dense().template cast<complex_type>().eval();
		if (!target_coeffs.allFinite()) {
			return std::unexpected(SynthesisError::InvalidPolynomial);
		}
		if (laurent_target.offset() == 0) {
			return polynomial::Laurent<complex_type>{target_coeffs, 0};
		}

		auto const offset = laurent_target.offset();
		auto const size = laurent_target.size();
		if (offset > std::numeric_limits<int>::max() - size) {
			return std::unexpected(SynthesisError::InvalidPolynomial);
		}
		auto const padded_size =
				static_cast<std::size_t>(offset) + static_cast<std::size_t>(size);
		auto const padded_bytes =
				padded_size <=
								std::numeric_limits<std::size_t>::max() / sizeof(complex_type)
						? padded_size * sizeof(complex_type)
						: std::numeric_limits<std::size_t>::max();
		if (padded_size > params.max_grid_size ||
		    padded_bytes > params.max_workspace_bytes) {
			return std::unexpected(SynthesisError::ResourceLimit);
		}
		if (padded_size > static_cast<std::size_t>(
													std::numeric_limits<Eigen::Index>::max()) ||
		    padded_size >
		        std::numeric_limits<std::size_t>::max() / sizeof(complex_type)) {
			return std::unexpected(SynthesisError::InvalidPolynomial);
		}
		Eigen::VectorX<complex_type> coeffs = Eigen::VectorX<complex_type>::Zero(
				static_cast<Eigen::Index>(padded_size));
		coeffs.segment(static_cast<Eigen::Index>(offset),
		               static_cast<Eigen::Index>(size)) = target_coeffs;
		return polynomial::Laurent<complex_type>{std::move(coeffs), 0};
	};

	inline static constexpr auto make_gqsp_angles_from_gamma =
			[]<floating_point Real>(std::vector<std::complex<Real>> const& gamma)
			-> std::pair<std::vector<Real>, std::vector<Real>> {
		auto angles = std::pair<std::vector<Real>, std::vector<Real>>{};
		auto& [psi, phi] = angles;
		psi.reserve(gamma.size());
		phi.reserve(gamma.size());
		for (auto const& gamma_k : gamma) {
			psi.push_back(std::atan(std::abs(gamma_k)));
			phi.push_back(std::arg(gamma_k));
		}
		return angles;
	};

	inline static constexpr auto make_qsp_laurent_target =
			[]<floating_point Real, typename Poly>(Poly const& poly,
	                                           SynthesisOptions<Real> params)
			-> std::expected<std::pair<polynomial::Laurent<std::complex<Real>>, Real>,
	                     SynthesisError> {
		using complex_type = std::complex<Real>;
		using interval_type = quest_qsvt::intervals::interval<Real>;
		if (!has_stored_coefficients(poly) || !has_only_finite_coefficients(poly)) {
			return std::unexpected(SynthesisError::InvalidPolynomial);
		}
		auto cheb_res = poly.template convert_to<polynomial::Basis::Chebyshev>();
		if (!cheb_res) {
			return std::unexpected(details::promote_error(cheb_res.error()));
		}

		auto cheb_poly = cheb_res.value().trimmed(Real{});
		if (!has_only_finite_coefficients(cheb_poly)) {
			return std::unexpected(SynthesisError::InvalidPolynomial);
		}
		if (!has_stored_coefficients(cheb_poly)) {
			return std::pair{polynomial::Laurent<complex_type>{
													 Eigen::VectorX<complex_type>::Zero(1), 0},
			                 Real{}};
		}

		int parity = 0;
		auto dominant_real_magnitude = Real{};
		for (int degree = 0; degree < cheb_poly.size(); ++degree) {
			auto const magnitude =
					std::abs(std::real(cheb_poly.coeffs_dense()(degree)));
			if (magnitude > dominant_real_magnitude) {
				dominant_real_magnitude = magnitude;
				parity = degree & 1;
			}
		}

		Eigen::VectorX<complex_type> projected =
				Eigen::VectorX<complex_type>::Zero(cheb_poly.size());
		int degree = -1;
		for (int index = 0; index < cheb_poly.size(); ++index) {
			auto const coefficient = cheb_poly.coeffs_dense()(index);
			auto const retained_parity = (index & 1) == parity;
			if (retained_parity) {
				projected(index) = complex_type{coefficient.real(), Real{}};
				if (coefficient.real() != Real{}) {
					degree = index;
				}
			}
		}

		auto preprocessing_residual_upper = Real{};
		{
			auto rounding = quest_qsvt::intervals::scoped_rounding::create();
			if (!rounding) {
				return std::unexpected(SynthesisError::NumericalInstability);
			}
			auto preprocessing_residual = interval_type::point(Real{});
			for (int index = 0; index < cheb_poly.size(); ++index) {
				auto const coefficient = cheb_poly.coeffs_dense()(index);
				auto const retained_parity = (index & 1) == parity;
				auto const discarded_real =
						retained_parity ? Real{} : coefficient.real();
				auto const discarded_imaginary = coefficient.imag();
				auto const magnitude = quest_qsvt::intervals::sqrt(
						quest_qsvt::intervals::square(
								interval_type::point(discarded_real)) +
						quest_qsvt::intervals::square(
								interval_type::point(discarded_imaginary)));
				if (magnitude.is_empty() ||
				    !std::isfinite(magnitude.upper_unchecked())) {
					return std::unexpected(SynthesisError::NumericalInstability);
				}
				preprocessing_residual += magnitude;
				if (preprocessing_residual.is_empty() ||
				    !std::isfinite(preprocessing_residual.upper_unchecked())) {
					return std::unexpected(SynthesisError::NumericalInstability);
				}
			}
			preprocessing_residual_upper = preprocessing_residual.upper_unchecked();
		}
		if (preprocessing_residual_upper > params.tolerance) {
			return std::unexpected(SynthesisError::InvalidPolynomial);
		}
		if (degree < 0) {
			return std::pair{polynomial::Laurent<complex_type>{
													 Eigen::VectorX<complex_type>::Zero(1), 0},
			                 preprocessing_residual_upper};
		}

		Eigen::VectorX<complex_type> laurent_coeffs =
				Eigen::VectorX<complex_type>::Zero(degree + 1);
		for (int k = 0; k <= degree; ++k) {
			complex_type const coeff = projected(k);
			complex_type const half = coeff / complex_type{2};
			auto const upper = static_cast<int>(
					(static_cast<std::int64_t>(degree) + static_cast<std::int64_t>(k)) /
					2);
			auto const lower = static_cast<int>(
					(static_cast<std::int64_t>(degree) - static_cast<std::int64_t>(k)) /
					2);
			laurent_coeffs(upper) += half;
			laurent_coeffs(lower) += half;
		}

		// The correspondence uses z = e^{2 i theta}, so e^{i n theta} T_k(cos
		// theta) contributes z^{(n+k)/2} and z^{(n-k)/2}, not z^{n+k} / z^{n-k}.
		polynomial::Laurent<complex_type> laurent_target{laurent_coeffs, 0};
		laurent_target = laurent_target.trimmed(Real{});
		return std::pair{std::move(laurent_target), preprocessing_residual_upper};
	};

	inline static constexpr auto make_gqsp_analytic_target =
			[]<floating_point Real, typename Poly>(Poly const& poly,
	                                           SynthesisOptions<Real> params)
			-> std::expected<polynomial::Monomial<std::complex<Real>>,
	                     SynthesisError> {
		using complex_type = std::complex<Real>;
		(void)params;
		if (!has_stored_coefficients(poly) || !has_only_finite_coefficients(poly)) {
			return std::unexpected(SynthesisError::InvalidPolynomial);
		}
		auto cheb_res = poly.template convert_to<polynomial::Basis::Chebyshev>();
		if (!cheb_res) {
			return std::unexpected(details::promote_error(cheb_res.error()));
		}

		auto cheb_poly = cheb_res.value().trimmed(Real{});
		if (!has_only_finite_coefficients(cheb_poly)) {
			return std::unexpected(SynthesisError::InvalidPolynomial);
		}
		if (!has_stored_coefficients(cheb_poly)) {
			return polynomial::Monomial<complex_type>{
					Eigen::VectorX<complex_type>::Zero(1), 0};
		}
		return polynomial::Monomial<complex_type>{cheb_poly.coeffs_dense(), 0};
	};

	inline static constexpr auto export_qsp_angles_from_reflection =
			[]<floating_point Real>(
					ReflectionReport<Real> reflection,
					Real converted_chebyshev_projection_residual_upper_bound,
					SynthesisOptions<Real> params) -> PhaseResult<Real> {
		using complex_type = std::complex<Real>;
		std::vector<Real> angles;
		angles.reserve(reflection.reflection_coefficients().size());
		for (auto const& gamma_k : reflection.reflection_coefficients()) {
			if (!finite(std::real(gamma_k)) || !finite(std::imag(gamma_k))) {
				return std::unexpected(SynthesisError::NumericalInstability);
			}
			angles.push_back(std::atan(std::real(gamma_k)));
		}
		for (std::size_t index = 0; index < angles.size() / 2U; ++index) {
			auto const mirror = angles.size() - index - 1U;
			auto const symmetric = std::midpoint(angles[index], angles[mirror]);
			angles[index] = symmetric;
			angles[mirror] = symmetric;
		}
		auto phases = make_pyqsp_wx_symmetric_phases<Real>(angles);
		if (!phases) {
			if (params.verbose) {
				spdlog::info(
						"QSP classic phase validation failed with {} for {} "
						"reflection coefficients",
						static_cast<int>(phases.error()), angles.size());
			}
			return std::unexpected(SynthesisError::NumericalInstability);
		}

		std::vector<complex_type> exported_gamma;
		exported_gamma.reserve(phases->values().size());
		for (auto const phase : phases->values()) {
			auto const gamma = std::tan(phase);
			if (!finite(gamma)) {
				return std::unexpected(SynthesisError::NumericalInstability);
			}
			exported_gamma.emplace_back(gamma, Real{});
		}
		auto reconstructed = nlft::forward_transform(exported_gamma);
		if (!reconstructed) {
			if (params.verbose) {
				spdlog::info("QSP classic export forward NLFT failed with {}",
				             static_cast<int>(reconstructed.error()));
			}
			return std::unexpected(details::promote_error(reconstructed.error()));
		}
		auto nlft_response_residual = details::coefficient_residual_upper_bound(
				reflection.target(), reconstructed->b);
		if (!nlft_response_residual) {
			return std::unexpected(nlft_response_residual.error());
		}
		auto converted_chebyshev_phase_response_residual =
				details::add_residual_upper_bounds(
						converted_chebyshev_projection_residual_upper_bound,
						*nlft_response_residual);
		if (!converted_chebyshev_phase_response_residual) {
			return std::unexpected(
					converted_chebyshev_phase_response_residual.error());
		}
		if (*converted_chebyshev_phase_response_residual > params.tolerance) {
			return std::unexpected(SynthesisError::ConvergenceFailure);
		}
		return SynthesisIssuer::create_qsp_report(
				std::move(*phases), std::move(reflection), params.tolerance,
				converted_chebyshev_projection_residual_upper_bound,
				*converted_chebyshev_phase_response_residual);
	};

	inline static constexpr auto controls_from_reflection =
			[]<floating_point Real>(
					ReflectionReport<Real> reflection,
					SynthesisOptions<Real> params) -> ControlResult<Real> {
		auto [psi, phi] =
				make_gqsp_angles_from_gamma(reflection.reflection_coefficients());
		if (!std::ranges::all_of(
						psi, [](auto const angle) { return std::isfinite(angle); }) ||
		    !std::ranges::all_of(
						phi, [](auto const angle) { return std::isfinite(angle); })) {
			return std::unexpected(SynthesisError::InvalidPolynomial);
		}
		using gate_type = typename GQSPControlSequence<Real>::gate_type;
		if (psi.size() > params.max_workspace_bytes / sizeof(gate_type)) {
			return std::unexpected(SynthesisError::ResourceLimit);
		}
		auto controls = make_gqsp_control_sequence<Real>(psi, phi);
		if (!controls) {
			// The angles were validated above, so this optional failure can only
			// represent the helper's caught control-storage allocation failure.
			return std::unexpected(SynthesisError::ResourceLimit);
		}
		return SynthesisIssuer::create_gqsp_report(
				std::move(*controls), std::move(reflection), params.tolerance);
	};

	inline static constexpr auto solve_reflection_body =
			[]<floating_point Real, typename Poly>(
					Poly const& poly,
					SynthesisOptions<Real> params) -> ReflectionResult<Real> {
		if (auto valid = validate_params(params); !valid) {
			return std::unexpected(valid.error());
		}
		if (!has_stored_coefficients(poly)) {
			return std::unexpected(SynthesisError::InvalidPolynomial);
		}
		try {
			return solve_reflection_from_poly_impl(poly, params);
		} catch (std::bad_alloc const&) {
			return std::unexpected(SynthesisError::ResourceLimit);
		} catch (std::length_error const&) {
			return std::unexpected(SynthesisError::ResourceLimit);
		}
	};

	inline static constexpr auto synthesize_phases_body =
			[]<floating_point Real, typename Poly>(
					Poly const& poly,
					SynthesisOptions<Real> params) -> PhaseResult<Real> {
		if (auto valid = validate_params(params); !valid) {
			return std::unexpected(valid.error());
		}
		if (!has_stored_coefficients(poly)) {
			return std::unexpected(SynthesisError::InvalidPolynomial);
		}
		if (auto admitted = preflight_classic_preprocessing(poly, params);
		    !admitted) {
			return std::unexpected(admitted.error());
		}
		try {
			auto laurent_target = make_qsp_laurent_target(poly, params);
			if (!laurent_target) {
				if (params.verbose) {
					spdlog::info("QSP classic target construction failed with {}",
					             static_cast<int>(laurent_target.error()));
				}
				return std::unexpected(laurent_target.error());
			}
			auto [target, converted_chebyshev_projection_residual_upper_bound] =
					std::move(laurent_target).value();
			auto reflection =
					solve_reflection_from_laurent_body_impl(std::move(target), params);
			if (!reflection) {
				if (params.verbose) {
					spdlog::info("QSP classic reflection solve failed with {}",
					             static_cast<int>(reflection.error()));
				}
				return std::unexpected(reflection.error());
			}
			return export_qsp_angles_from_reflection(
					std::move(reflection).value(),
					converted_chebyshev_projection_residual_upper_bound, params);
		} catch (std::bad_alloc const&) {
			return std::unexpected(SynthesisError::ResourceLimit);
		} catch (std::length_error const&) {
			return std::unexpected(SynthesisError::ResourceLimit);
		}
	};

	inline static constexpr auto synthesize_controls_body =
			[]<floating_point Real, typename Poly>(
					Poly const& poly,
					SynthesisOptions<Real> params) -> ControlResult<Real> {
		if (auto valid = validate_params(params); !valid) {
			return std::unexpected(valid.error());
		}
		if (!has_stored_coefficients(poly)) {
			return std::unexpected(SynthesisError::InvalidPolynomial);
		}
		try {
			if constexpr (Poly::basis_v == polynomial::Basis::Laurent) {
				auto analytic_target = make_gqsp_laurent_target(poly, params);
				if (!analytic_target) {
					return std::unexpected(analytic_target.error());
				}
				auto reflection = solve_reflection_from_laurent_body_impl(
						analytic_target.value(), params);
				if (!reflection) {
					return std::unexpected(reflection.error());
				}
				return controls_from_reflection(std::move(reflection).value(), params);
			} else {
				auto analytic_target = make_gqsp_analytic_target(poly, params);
				if (!analytic_target) {
					return std::unexpected(analytic_target.error());
				}
				auto reflection =
						solve_reflection_from_poly_impl(analytic_target.value(), params);
				if (!reflection) {
					return std::unexpected(reflection.error());
				}
				return controls_from_reflection(std::move(reflection).value(), params);
			}
		} catch (std::bad_alloc const&) {
			return std::unexpected(SynthesisError::ResourceLimit);
		} catch (std::length_error const&) {
			return std::unexpected(SynthesisError::ResourceLimit);
		}
	};

 private:
	inline static constexpr auto run_solver_session =
			[]<typename Operation>(Operation&& operation)
			-> decltype(std::forward<Operation>(operation)()) {
		using result_type = decltype(std::forward<Operation>(operation)());
		auto result = std::optional<result_type>{};
		auto session = [&]() noexcept {
			try {
				result.emplace(std::forward<Operation>(operation)());
			} catch (std::bad_alloc const&) {
				result.emplace(std::unexpected(SynthesisError::ResourceLimit));
			} catch (std::length_error const&) {
				result.emplace(std::unexpected(SynthesisError::ResourceLimit));
			}
		};
		qsp_tools::detail::task_runtime::run_session(session);
		return std::move(*result);
	};

 public:
	/** Checked non-specializable entrypoints that alone mint solver evidence. */
	inline static constexpr auto solve_reflection =
			[]<floating_point Real, typename Poly>(
					Poly const& poly,
					SynthesisOptions<Real> params) -> ReflectionResult<Real> {
		return run_solver_session(
				[&] { return solve_reflection_body(poly, params); });
	};

	inline static constexpr auto synthesize_phases =
			[]<floating_point Real, typename Poly>(
					Poly const& poly,
					SynthesisOptions<Real> params) -> PhaseResult<Real> {
		return run_solver_session(
				[&] { return synthesize_phases_body(poly, params); });
	};

	inline static constexpr auto synthesize_controls =
			[]<floating_point Real, typename Poly>(
					Poly const& poly,
					SynthesisOptions<Real> params) -> ControlResult<Real> {
		return run_solver_session(
				[&] { return synthesize_controls_body(poly, params); });
	};

 private:
	SynthesisIssuer() = delete;
};

/** @endcond */
}  // namespace details

template <typename Scalar>
class NLFTSolver : public QSPSolverInterface<Scalar> {
	using real_type = real_t<Scalar>;

 public:
	template <typename Poly>
	auto solve_reflection(Poly const& poly,
	                      SynthesisOptions<real_type> params = {}) const
			-> ReflectionResult<real_type> {
		return details::SynthesisIssuer::solve_reflection
		    .template operator()<real_type>(poly, params);
	}

	template <typename Poly>
	auto synthesize_phases_impl(Poly const& poly,
	                            SynthesisOptions<real_type> params = {}) const
			-> PhaseResult<real_type> {
		return details::SynthesisIssuer::synthesize_phases
		    .template operator()<real_type>(poly, params);
	}

	template <typename Poly>
	auto find_phases_impl(Poly const& poly,
	                      SynthesisOptions<real_type> params = {}) const
			-> std::expected<WxSymmetricPhases<real_type>, SynthesisError> {
		auto report = synthesize_phases_impl(poly, params);
		if (!report) {
			return std::unexpected(report.error());
		}
		return std::move(report).value().into_phases();
	}

	template <typename Poly>
	auto synthesize_controls_impl(Poly const& poly,
	                              SynthesisOptions<real_type> params = {}) const
			-> ControlResult<real_type> {
		return details::SynthesisIssuer::synthesize_controls
		    .template operator()<real_type>(poly, params);
	}

	template <typename Poly>
	auto find_controls_impl(Poly const& poly,
	                        SynthesisOptions<real_type> params = {}) const
			-> std::expected<GQSPControlSequence<real_type>, SynthesisError> {
		auto report = synthesize_controls_impl(poly, params);
		if (!report) {
			return std::unexpected(report.error());
		}
		return std::move(report).value().into_controls();
	}
};
}  // namespace qsp_tools::solvers
