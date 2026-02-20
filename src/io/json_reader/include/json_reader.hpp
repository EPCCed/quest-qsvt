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

namespace utils::reader::json {

enum class Basis : std::uint8_t {
	Monomial,
	Chebyshev,
	Hermite,
	Laguerre,
	Jacobi,
	Laurent
};

struct QSPPhaseAngles {
	std::vector<double> angles;
};

struct GQSPPhaseAngles {
	std::vector<double> theta;
	std::vector<double> psi;
	double lambda = 0.0;
	// Legacy alias retained for backward compatibility.
	std::vector<double> phi;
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

using QSPToolsInput = std::variant<QSPPhaseAngles, GQSPPhaseAngles, Polynomial>;
using QSPReadResult = std::expected<QSPToolsInput, glz::error_ctx>;

[[nodiscard]] auto read_json_input(std::filesystem::path const& fpath) -> QSPReadResult;

}  // namespace utils::reader::json

template <>
struct glz::meta<utils::reader::json::Basis> {
	using enum utils::reader::json::Basis;
	static constexpr auto value = enumerate(Monomial, Chebyshev, Hermite, Laguerre, Jacobi, Laurent);
};
