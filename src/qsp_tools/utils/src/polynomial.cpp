//
// Created by Erich Essmann on 26/08/2025.
//
#include <format>
#include <string_view>

#include "formatter.hpp"
#include "polynomial.hpp"

// enum class PolynomialError : uint8_t {
//   SizeMismatch,
//   UnsupportedBasisConversion,
//   NotLaurent,
//   InvalidArgument
// };

// Helper function to format error messages
auto fmt::formatter<qsp_tools::polynomial::PolynomialError>::format(
		qsp_tools::polynomial::PolynomialError polynomial_error,
		format_context& ctx) const -> format_context::iterator {
	using namespace qsp_tools::polynomial;
	using namespace std::string_view_literals;
	std::string_view name;
	switch (polynomial_error) {
		case PolynomialError::SizeMismatch:
			name = "polynomial error: polynomial size mismatch"sv;
			break;
		case PolynomialError::UnsupportedBasisConversion:
			name = "polynomial error: unsupported basis conversion"sv;
			break;
		case PolynomialError::NotLaurent:
			name = "polynomial error: not in Laurent basis"sv;
			break;
		case PolynomialError::InvalidArgument:
			name = "polynomial error: invalid argument"sv;
			break;
		case PolynomialError::InvalidBasisParameters:
			name = "polynomial error: invalid basis parameters"sv;
			break;
		case PolynomialError::IncompatibleBasisParameters:
			name = "polynomial error: incompatible basis parameters"sv;
			break;
		case PolynomialError::ExponentRangeOverflow:
			name = "polynomial error: exponent range overflow"sv;
			break;
		case PolynomialError::ResourceOverflow:
			name = "polynomial error: resource overflow"sv;
			break;
		case PolynomialError::AllocationFailure:
			name = "polynomial error: allocation failure"sv;
			break;
		default:
			name = "polynomial error: unknown state"sv;
			break;
	}

	return formatter<string_view>::format(name, ctx);
}
