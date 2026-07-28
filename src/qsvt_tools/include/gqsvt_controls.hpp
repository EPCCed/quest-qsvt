#pragma once

#include <qsp_solver.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <expected>
#include <limits>
#include <numbers>
#include <span>
#include <utility>
#include <vector>

namespace qsvt_tools {

enum class GQSVTPostselection : std::uint8_t { None, Odd, Even };

enum class GQSVTStrategy : std::uint8_t {
	Auto,
	DirectHermitian,
	Hermitianized,
	Multiplication
};

enum class GQSVTParity : std::uint8_t { None, Odd, Even };
enum class GQSVTControlKind : std::uint8_t { Direct, Reduced };

enum class GQSVTControlAdmissionErrorCode : std::uint8_t {
	invalid_tolerance,
	empty_sequence,
	non_finite_control,
	non_unitary_control,
	unsupported_control_convention,
	factorization_mismatch,
};

struct GQSVTControlAdmissionError {
	GQSVTControlAdmissionErrorCode code{};
	std::size_t control_index{};
	double observed_defect{};
};

/** Exact typed rotation for one raw Ni-et-al. response control. */
struct GQSVTControlFactor {
	double theta{};
	double phi{};
	double lambda{};
	bool prepend_target_upper_left{};
};

namespace detail {

using GQSPMatrix = qsp_tools::solvers::GQSPControlSequence<double>::gate_type;

[[nodiscard]] inline auto target_upper_left_matrix() -> GQSPMatrix {
	return (GQSPMatrix{} << 0.0, -1.0, 1.0, 0.0).finished();
}

[[nodiscard]] inline auto gqsvt_rotation_matrix(
		GQSVTControlFactor const& factor) -> GQSPMatrix {
	auto constexpr imaginary = std::complex<double>{0.0, 1.0};
	return (GQSPMatrix{} << std::exp(imaginary * (factor.phi + factor.lambda)) *
	                            std::cos(factor.theta),
	        std::exp(imaginary * factor.phi) * std::sin(factor.theta),
	        std::exp(imaginary * factor.lambda) * std::sin(factor.theta),
	        -std::cos(factor.theta))
	    .finished();
}

[[nodiscard]] inline auto max_abs(GQSPMatrix const& matrix) -> double {
	return matrix.cwiseAbs().maxCoeff();
}

[[nodiscard]] inline auto relative_error(GQSPMatrix const& left,
                                         GQSPMatrix const& right) -> double {
	return max_abs(left - right) / std::max({1.0, max_abs(left), max_abs(right)});
}

[[nodiscard]] inline auto finite(GQSPMatrix const& matrix) -> bool {
	return matrix.array().isFinite().all();
}

[[nodiscard]] inline auto relative_unitarity_defect(GQSPMatrix const& matrix)
		-> double {
	auto const identity = GQSPMatrix::Identity().eval();
	return std::max(relative_error(matrix.adjoint() * matrix, identity),
	                relative_error(matrix * matrix.adjoint(), identity));
}

/**
 * Factor one raw Ni-et-al. response control as a paper-native GQSVT rotation.
 *
 * The input is admitted only when it has the exact structural form
 * `[[c, exp(i phi)s],[-exp(-i phi)s,c]]`, up to the supplied tolerance.
 */
[[nodiscard]] inline auto factor_ni_response_control(GQSPMatrix const& raw,
                                                     double tolerance,
                                                     std::size_t index,
                                                     bool prepend_k)
		-> std::expected<GQSVTControlFactor, GQSVTControlAdmissionError> {
	auto const scale = std::max(1.0, max_abs(raw));
	auto const convention_defect =
			std::max({std::abs(std::imag(raw(0, 0))), std::abs(std::imag(raw(1, 1))),
	              std::abs(raw(0, 0) - raw(1, 1)),
	              std::abs(raw(1, 0) + std::conj(raw(0, 1)))}) /
			scale;
	if (!std::isfinite(convention_defect) || convention_defect > tolerance) {
		return std::unexpected(GQSVTControlAdmissionError{
				.code = GQSVTControlAdmissionErrorCode::unsupported_control_convention,
				.control_index = index,
				.observed_defect = convention_defect});
	}

	auto const cosine = std::clamp(
			0.5 * (std::real(raw(0, 0)) + std::real(raw(1, 1))), -1.0, 1.0);
	auto const sine = std::abs(raw(0, 1));
	auto const psi = std::atan2(sine, cosine);
	auto const phi = sine <= tolerance ? 0.0 : std::arg(raw(0, 1));
	auto const factor = GQSVTControlFactor{
			.theta = std::numbers::pi - psi,
			.phi = phi,
			.lambda = std::numbers::pi - phi,
			.prepend_target_upper_left = prepend_k,
	};
	auto const reconstructed = gqsvt_rotation_matrix(factor);
	auto const defect = relative_error(raw, reconstructed);
	if (!std::isfinite(defect) || defect > tolerance) {
		return std::unexpected(GQSVTControlAdmissionError{
				.code = GQSVTControlAdmissionErrorCode::factorization_mismatch,
				.control_index = index,
				.observed_defect = defect});
	}
	return factor;
}

}  // namespace detail

/** Route-bearing, validated generalized-QSP response controls. */
class GQSVTControls final {
 public:
	[[nodiscard]] static auto direct(
			qsp_tools::solvers::GQSPControlSequence<double> sequence,
			double tolerance = 1e-10)
			-> std::expected<GQSVTControls, GQSVTControlAdmissionError> {
		return admit(std::move(sequence), GQSVTControlKind::Direct,
		             GQSVTParity::None, tolerance);
	}

	[[nodiscard]] static auto reduced_odd(
			qsp_tools::solvers::GQSPControlSequence<double> sequence,
			double tolerance = 1e-10)
			-> std::expected<GQSVTControls, GQSVTControlAdmissionError> {
		return admit(std::move(sequence), GQSVTControlKind::Reduced,
		             GQSVTParity::Odd, tolerance);
	}

	[[nodiscard]] static auto reduced_even(
			qsp_tools::solvers::GQSPControlSequence<double> sequence,
			double tolerance = 1e-10)
			-> std::expected<GQSVTControls, GQSVTControlAdmissionError> {
		return admit(std::move(sequence), GQSVTControlKind::Reduced,
		             GQSVTParity::Even, tolerance);
	}

	[[nodiscard]] auto sequence() const noexcept
			-> qsp_tools::solvers::GQSPControlSequence<double> const& {
		return sequence_;
	}
	[[nodiscard]] auto factors() const noexcept
			-> std::span<GQSVTControlFactor const> {
		return factors_;
	}
	[[nodiscard]] auto kind() const noexcept -> GQSVTControlKind { return kind_; }
	[[nodiscard]] auto parity() const noexcept -> GQSVTParity { return parity_; }
	[[nodiscard]] auto tolerance() const noexcept -> double { return tolerance_; }

 private:
	GQSVTControls(qsp_tools::solvers::GQSPControlSequence<double> sequence,
	              std::vector<GQSVTControlFactor> factors,
	              GQSVTControlKind kind,
	              GQSVTParity parity,
	              double tolerance) noexcept
			: sequence_(std::move(sequence)),
				factors_(std::move(factors)),
				kind_(kind),
				parity_(parity),
				tolerance_(tolerance) {}

	[[nodiscard]] static auto admit(
			qsp_tools::solvers::GQSPControlSequence<double> sequence,
			GQSVTControlKind kind,
			GQSVTParity parity,
			double tolerance)
			-> std::expected<GQSVTControls, GQSVTControlAdmissionError> {
		if (!std::isfinite(tolerance) || tolerance <= 0.0) {
			return std::unexpected(GQSVTControlAdmissionError{
					.code = GQSVTControlAdmissionErrorCode::invalid_tolerance});
		}
		if (sequence.gates.empty()) {
			return std::unexpected(GQSVTControlAdmissionError{
					.code = GQSVTControlAdmissionErrorCode::empty_sequence});
		}

		auto factors = std::vector<GQSVTControlFactor>{};
		factors.reserve(sequence.gates.size());
		auto const k = detail::target_upper_left_matrix();
		for (std::size_t index = 0; index < sequence.gates.size(); ++index) {
			auto const& matrix = sequence.gates[index];
			if (!detail::finite(matrix)) {
				return std::unexpected(GQSVTControlAdmissionError{
						.code = GQSVTControlAdmissionErrorCode::non_finite_control,
						.control_index = index,
						.observed_defect = std::numeric_limits<double>::infinity()});
			}
			auto const unitarity = detail::relative_unitarity_defect(matrix);
			if (!std::isfinite(unitarity) || unitarity > tolerance) {
				return std::unexpected(GQSVTControlAdmissionError{
						.code = GQSVTControlAdmissionErrorCode::non_unitary_control,
						.control_index = index,
						.observed_defect = unitarity});
			}

			auto const final = index + 1U == sequence.gates.size();
			auto const raw = final ? (matrix * k.adjoint()).eval() : matrix;
			auto factor =
					detail::factor_ni_response_control(raw, tolerance, index, final);
			if (!factor) {
				return std::unexpected(factor.error());
			}
			auto const reconstructed =
					final ? (detail::gqsvt_rotation_matrix(*factor) * k).eval()
								: detail::gqsvt_rotation_matrix(*factor);
			auto const defect = detail::relative_error(matrix, reconstructed);
			if (!std::isfinite(defect) || defect > tolerance) {
				return std::unexpected(GQSVTControlAdmissionError{
						.code = GQSVTControlAdmissionErrorCode::factorization_mismatch,
						.control_index = index,
						.observed_defect = defect});
			}
			factors.push_back(*factor);
		}
		return GQSVTControls{std::move(sequence), std::move(factors), kind, parity,
		                     tolerance};
	}

	qsp_tools::solvers::GQSPControlSequence<double> sequence_;
	std::vector<GQSVTControlFactor> factors_;
	GQSVTControlKind kind_;
	GQSVTParity parity_;
	double tolerance_;
};

}  // namespace qsvt_tools
