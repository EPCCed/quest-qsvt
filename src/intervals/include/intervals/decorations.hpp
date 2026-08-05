#pragma once

#include <cstdint>
#include <string_view>

namespace quest_qsvt::intervals {

enum class decoration : std::uint8_t { ill, trv, def, dac, com };

[[nodiscard]] constexpr auto to_string(decoration value) noexcept
		-> std::string_view {
	switch (value) {
		case decoration::ill:
			return "ill";
		case decoration::trv:
			return "trv";
		case decoration::def:
			return "def";
		case decoration::dac:
			return "dac";
		case decoration::com:
			return "com";
	}

	return "unknown decoration";
}

[[nodiscard]] constexpr auto is_valid_decoration(decoration value) noexcept
		-> bool {
	return decoration::ill <= value && value <= decoration::com;
}

[[nodiscard]] constexpr auto min_decoration(decoration lhs,
                                            decoration rhs) noexcept
		-> decoration {
	return lhs < rhs ? lhs : rhs;
}

}  // namespace quest_qsvt::intervals
