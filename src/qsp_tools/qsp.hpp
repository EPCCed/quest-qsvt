//
// Created by Erich Essmann on 06/03/2025.
//
#pragma once
#include "config/eigen.hpp"

#include <string_view>

#include "qsp_solver.hpp"
#include "qsp_utils.hpp"

namespace qsp_tools {

auto version() -> std::string_view;

}  // namespace qsp_tools
