//
// Created by Erich Essmann on 14/07/2025.
//
#include "qsp.hpp"
#include "config/config.hpp"

namespace qsp_tools {
auto version() -> std::string_view {
	return quest_qsvt::cmake::project_version;
}

}  // namespace qsp_tools
