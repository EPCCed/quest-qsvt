//
// Created by Erich Essmann on 06/03/2025.
//
module;
#include "config/eigen.hpp"

#include <string_view>

export module qsp.tools;
export import qsp.solvers;
export import qsp.utils;

export namespace qsp_tools {

auto version() -> std::string_view;

}  // namespace qsp_tools
