//
// Created by Erich Essmann on 24/10/2025.
//
#pragma once
#include <cstdint>
#include <expected>
#include <filesystem>
#include <string>
#include <string_view>
#include <tuple>
#include <variant>
#include <vector>

#include <glaze/glaze.hpp>
#include "qsp_phase_convention.hpp"

#if defined(DOXYGEN)
QUEST_QSVT_DOXYGEN_GLAZE_META
#endif

namespace utils::reader::json {

enum class Basis : std::uint8_t {
	Monomial,
	Chebyshev,
	Hermite,
	Laguerre,
	Jacobi,
	Laurent
};

struct GQSPPhaseAngles {
	std::vector<double> phi;
	std::vector<double> psi;
};

struct Polynomial {
	std::vector<double> coefficients;
	friend auto operator==(Polynomial const& lhs, Polynomial const& rhs) -> bool {
		return std::tie(lhs.coefficients, lhs.basis, lhs.parameters,
		                lhs.minimum_order) == std::tie(rhs.coefficients, rhs.basis,
		                                               rhs.parameters,
		                                               rhs.minimum_order);
	}
	friend auto operator!=(Polynomial const& lhs, Polynomial const& rhs) -> bool {
		return !(lhs == rhs);
	}
	Basis basis = Basis::Chebyshev;
	std::vector<double> parameters;
	int minimum_order = 0;
};

using QSPToolsInput =
		std::variant<qsp_tools::solvers::WxSymmetricPhases<double>,
                 qsp_tools::solvers::WxLaurentPhases<double>,
                 GQSPPhaseAngles,
                 Polynomial>;
using QSPReadResult = std::expected<QSPToolsInput, std::string>;

/**
 * Parse one tagged classic phase sequence, paper-native generalized angle
 * pair, or polynomial payload.
 *
 * Structural and phase-convention admission is performed here; polynomial
 * synthesis and route checks remain driver/transform responsibilities. Error
 * text is a human diagnostic, not a stable enum. This build-tree integration
 * header is not installed.
 */
[[nodiscard]] auto read_json_input(std::filesystem::path const& fpath)
		-> QSPReadResult;

}  // namespace utils::reader::json

template <>
struct glz::meta<utils::reader::json::Basis> {
	using enum utils::reader::json::Basis;
	static constexpr auto value =
			enumerate(Monomial, Chebyshev, Hermite, Laguerre, Jacobi, Laurent);
};
