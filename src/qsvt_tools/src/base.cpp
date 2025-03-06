//
// Created by Erich Essmann on 21/02/2025.
//
#include "base.hpp"

#include <fmt/format.h>
#include "config/config.hpp"


namespace qsvt_tools {
auto version() -> void {
  fmt::println("project:\t{}", rr_qsvt::cmake::project_name);
  fmt::println("version:\t{}", rr_qsvt::cmake::project_version);
  fmt::println("git hash:\t{}", rr_qsvt::cmake::git_sha);
}
}
