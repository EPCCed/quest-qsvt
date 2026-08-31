//
// Exact generalized-QSP control construction.
//
#pragma once

#include "config/eigen.hpp"
#include "function_info.hpp"

#include <cmath>
#include <complex>
#include <cstddef>
#include <Eigen/Core>
#include <new>
#include <optional>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

namespace qsp_tools::solvers {

/**
 * @file qsp_control_sequence.hpp
 * @brief Exact generalized-QSP control construction.
 */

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

/** @brief Fixed right-multiplying gate that moves the GQSP target to (0,0). */
template <floating_point Real>
auto target_upper_left_gate() -> typename GQSPControlSequence<Real>::gate_type {
	using complex_type = typename GQSPControlSequence<Real>::complex_type;
	using gate_type = typename GQSPControlSequence<Real>::gate_type;
	return (gate_type{} << complex_type{Real{0}, Real{0}},
	        complex_type{Real{-1}, Real{0}}, complex_type{Real{1}, Real{0}},
	        complex_type{Real{0}, Real{0}})
	    .finished();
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

		complex_type const imaginary{Real{0}, Real{1}};
		for (std::size_t idx = 0; idx < psi.size(); ++idx) {
			auto const cosine = std::cos(psi[idx]);
			auto const sine = std::sin(psi[idx]);
			complex_type const phase = std::exp(imaginary * phi[idx]);
			gates.push_back((gate_type{} << cosine, phase * sine,
			                 -std::conj(phase) * sine, cosine)
			                    .finished());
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

}  // namespace qsp_tools::solvers
