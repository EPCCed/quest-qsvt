#pragma once

#include <string_view>

namespace quest_qsvt::intervals {

/**
 * @brief Version marker for the interval library scaffold.
 *
 * The interval library intentionally exposes only a stable public namespace and
 * aggregate header in this task. Interval arithmetic types and algorithms are
 * reserved for later implementation work.
 */
[[nodiscard]] constexpr auto version() noexcept -> std::string_view
{
	return "0.1.0";
}

} // namespace quest_qsvt::intervals
