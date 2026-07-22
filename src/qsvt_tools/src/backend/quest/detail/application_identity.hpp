#pragma once

#include <cstdint>

namespace qsvt_tools::backend::quest::detail {

struct ApplicationIdentity final {
	std::uint64_t owner{};
	std::uint64_t value{};
	std::uint64_t orientation{};
	auto operator==(ApplicationIdentity const&) const -> bool = default;
};

}  // namespace qsvt_tools::backend::quest::detail
