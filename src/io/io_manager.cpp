//
// Created by Erich Essmann on 30/10/2025.
//
module;
#include <array>
#include <span>
#include <string_view>

module io;

namespace {
using namespace std::literals::string_view_literals;
constexpr std::array<std::string_view, 2> FORMAT_REGISTRY{"HDF5"sv, "JSON"sv};
}


namespace io {
auto supported_formats() -> std::span<const std::string_view> {
	return FORMAT_REGISTRY;
}

}  // namespace io
