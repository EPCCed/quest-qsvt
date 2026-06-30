module;
#include <fmt/format.h>

export module qsp.utils.critical_points:formatters;
import :finder;

// Formatters
export {
/**
 * @brief fmt formatter for CriticalPointType.
 */
template <>
struct fmt::formatter<qsp_tools::critical_point::CriticalPointType>
		: formatter<string_view> {
	auto format(qsp_tools::critical_point::CriticalPointType critical_point_type,
	            format_context& ctx) const -> format_context::iterator;
};

/**
 * @brief fmt formatter for CriticalPointError.
 */
template <>
struct fmt::formatter<qsp_tools::critical_point::CriticalPointError>
		: formatter<string_view> {
	auto format(
			qsp_tools::critical_point::CriticalPointError critical_point_error,
			format_context& ctx) const -> format_context::iterator;
};

/**
 * @brief fmt formatter for NewtonResult.
 */
template <>
struct fmt::formatter<qsp_tools::critical_point::NewtonResult>
		: formatter<string_view> {
	auto format(qsp_tools::critical_point::NewtonResult newton_result,
	            format_context& ctx) const -> format_context::iterator;
};
	}
