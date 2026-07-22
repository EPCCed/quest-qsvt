#pragma once

#include <cstdint>

namespace qsvt_tools::backend::quest::detail {

struct ApplicationIdentity final {
	std::uint64_t source_identity{};
	std::uint64_t parameter_bits{};
	std::uint64_t mode_bits{};
	auto operator==(ApplicationIdentity const&) const -> bool = default;
};

}  // namespace qsvt_tools::backend::quest::detail
