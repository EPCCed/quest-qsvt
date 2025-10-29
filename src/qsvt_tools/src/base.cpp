//
// Created by Erich Essmann on 21/02/2025.
//
#include "base.hpp"
#include "config/config.hpp"

#include <fmt/format.h>

namespace qsvt_tools {
auto version() -> void {
	fmt::println("project:\t{}", quest_qsvt::cmake::project_name);
	fmt::println("version:\t{}", quest_qsvt::cmake::project_version);
	fmt::println("git hash:\t{}", quest_qsvt::cmake::git_sha);
}
}  // namespace qsvt_tools
