//
// Created by Erich Essmann on 21/02/2025.
//
#include "base.hpp"
#include "config/config.hpp"

#include <print>

namespace qsvt_tools {
auto version() -> void {
	std::println("project:\t{}", quest_qsvt::cmake::project_name);
	std::println("version:\t{}", quest_qsvt::cmake::project_version);
	std::println("git hash:\t{}", quest_qsvt::cmake::git_sha);
}
}  // namespace qsvt_tools
