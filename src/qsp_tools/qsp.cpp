//
// Created by Erich Essmann on 14/07/2025.
//
#include "qsp.hpp"

namespace qsp_tools {
auto version() -> std::string_view {
	using namespace std::string_view_literals;
	return "v1.1.0"sv;
}

}  // namespace qsp_tools