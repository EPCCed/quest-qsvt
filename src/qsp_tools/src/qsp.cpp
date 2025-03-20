//
// Created by Erich Essmann on 06/03/2025.
//
#include "qsp.hpp"

#include <Eigen/Eigen>
#include <spdlog/spdlog.h>
#include "utilities.hpp"


namespace qsp_tools {
// Declaration of the API.
auto say_hello() -> void {
  Eigen::Matrix2d mat = Eigen::Matrix2d::Random();
  mat = Eigen::Matrix2d::Random();
  spdlog::info("hello, world\n{}", mat);
}
}