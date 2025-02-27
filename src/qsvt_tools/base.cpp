//
// Created by Erich Essmann on 21/02/2025.
//
module;
#include <fmt/format.h>
#include "config/config.hpp"

module qsvt_tools;
namespace qsvt_tools {
auto version() -> void {
  fmt::println("project:\t{}", rr_qsvt::cmake::project_name);
  fmt::println("version:\t{}", rr_qsvt::cmake::project_version);
  fmt::println("git hash:\t{}", rr_qsvt::cmake::git_sha);
}
}
