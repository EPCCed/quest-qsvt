//
// Created by Erich Essmann on 07/02/2025.
//
module;
#include <type_traits>
#include <concepts>
#include <Eigen/Eigen>

#include <spdlog/spdlog.h>

export module qsp_tools;

import utilities;

export namespace qsp_tools {
// Declaration of the API.
void say_hello() {
  Eigen::Matrix2d mat = Eigen::Matrix2d::Ones();
  spdlog::info("hello, world, {}", mat);
}
}  // namespace qsp_tools