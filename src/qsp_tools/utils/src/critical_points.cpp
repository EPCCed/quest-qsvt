//
// Created by Erich Essmann on 13/06/2025.
//
module;
#include <format>
#include <string_view>

#include <fmt/format.h>

module qsp.utils.critical_points;

auto fmt::formatter<qsp_tools::critical_point::NewtonResult>::format(
		qsp_tools::critical_point::NewtonResult newton_result,
		format_context& ctx) const -> format_context::iterator {
	using namespace qsp_tools::critical_point;
	using namespace std::string_view_literals;
	std::string_view name;
	switch (newton_result) {
		case NewtonResult::Converged:
			name = "newton method: converged"sv;
			break;
		case NewtonResult::Progress:
			name = "newton method: progress made"sv;
			break;
		case NewtonResult::NoProgress:
			name = "newton method: no progress made"sv;
			break;
		case NewtonResult::EmptyIntersection:
			name = "newton method: empty intersection"sv;
			break;
		default:
			name = "newton method: unknown state"sv;
			break;
	}

	return formatter<string_view>::format(name, ctx);
}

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
		case CriticalPointError::MaxIterationsExceeded:
			name = "critical point error: maximum iterations exceeded"sv;
			break;
		case CriticalPointError::DerivativeUndefined:
			name = "critical point error: derivative undefined"sv;
			break;
		case CriticalPointError::NoRootsFound:
			name = "critical point error: no roots found"sv;
			break;
		case CriticalPointError::IntervalArithmeticFailure:
			name = "critical point error: interval arithmetic failure"sv;
			break;
		case CriticalPointError::EmptyInterval:
			name = "critical point error: empty interval"sv;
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
		case CriticalPointType::InflectionPoint:
			name = "critical point type: inflection point"sv;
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