//
// Created by Erich Essmann on 30/10/2025.
//
#pragma once
#include "config/eigen.hpp"

#include <string_view>
#include <span>

#include "json_reader.hpp"
#include "matrix_reader.hpp"
#include "state_vector_io.hpp"
#include "block_encoding_io.hpp"

namespace  io {

auto supported_formats() -> std::span<const std::string_view>;

}
