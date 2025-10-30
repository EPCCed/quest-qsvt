//
// Created by Erich Essmann on 30/10/2025.
//
module;
#include "config/eigen.hpp"

#include <string_view>
#include <span>

export module io;
export import io.json;
export import io.matrix;
export import io.state_vector;

export namespace  io {

auto supported_formats() -> std::span<const std::string_view>;

}