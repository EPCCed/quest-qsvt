//
// Created by Erich Essmann on 14/07/2025.
//
module;
#include "config/eigen.hpp"

#include <string_view>

module qsp;
namespace qsp_tools {
auto version() -> std::string_view {
	using namespace std::string_view_literals;
	return "v1.1.0"sv;
}

}  // namespace qsp_tools