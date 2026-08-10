//
// Created by Erich Essmann on 13/06/2025.
//
#include "critical_points.hpp"
#include <format>
#include <string_view>

auto fmt::formatter<qsp_tools::critical_point::CriticalPointError>::format(
		qsp_tools::critical_point::CriticalPointError critical_point_error,
		format_context& ctx) const -> format_context::iterator {
	using namespace qsp_tools::critical_point;
	using namespace std::string_view_literals;
	std::string_view name;
	switch (critical_point_error) {
		case CriticalPointError::InvalidDomain:
			name = "critical point error: invalid domain"sv;
			break;
		case CriticalPointError::NumericalInstability:
			name = "critical point error: numerical instability"sv;
			break;
		case CriticalPointError::DerivativeUndefined:
			name = "critical point error: derivative undefined"sv;
			break;
		case CriticalPointError::CallbackFailure:
			name = "critical point error: callback contract failure"sv;
			break;
		case CriticalPointError::DirectedRoundingFailure:
			name = "critical point error: directed rounding failure"sv;
			break;
		case CriticalPointError::IntervalArithmeticFailure:
			name = "critical point error: interval arithmetic failure"sv;
			break;
		case CriticalPointError::InvalidConfiguration:
			name = "critical point error: invalid configuration"sv;
			break;
		case CriticalPointError::ArithmeticInvariantFailure:
			name = "critical point error: arithmetic invariant failure"sv;
			break;
		default:
			name = "critical point error: unknown error"sv;
			break;
	}

	return formatter<string_view>::format(name, ctx);
}

auto fmt::formatter<qsp_tools::critical_point::CriticalPointType>::format(
		qsp_tools::critical_point::CriticalPointType critical_point_type,
		format_context& ctx) const -> format_context::iterator {
	using namespace qsp_tools::critical_point;
	using namespace std::string_view_literals;
	std::string_view name;
	switch (critical_point_type) {
		case CriticalPointType::LocalMinimum:
			name = "critical point type: local minimum"sv;
			break;
		case CriticalPointType::LocalMaximum:
			name = "critical point type: local maximum"sv;
			break;
		case CriticalPointType::StationaryInflection:
			name = "critical point type: stationary inflection"sv;
			break;
		case CriticalPointType::Undetermined:
			name = "critical point type: undetermined"sv;
			break;
		default:
			name = "critical point type: unknown type"sv;
			break;
	}

	return formatter<string_view>::format(name, ctx);
}
