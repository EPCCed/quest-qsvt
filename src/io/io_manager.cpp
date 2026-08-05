//
// Created by Erich Essmann on 30/10/2025.
//
#include "io_manager.hpp"

#include <string_view>
#include <vector>

namespace {
using namespace std::literals::string_view_literals;
constexpr std::array<std::string_view, 2> FORMAT_REGISTRY{"HDF5"sv, "JSON"sv};
}  // namespace

namespace io {
auto supported_formats() -> std::span<std::string_view const> {
	return FORMAT_REGISTRY;
}

}  // namespace io
