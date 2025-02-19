//
// Created by Erich Essmann on 13/02/2025.
//
module;
#include <fmt/format.h>

module qsvt_tools;

namespace qsvt_tools {
auto version() -> void {
  fmt::println("version: 0.0.1");
}
}