//
// Created by Erich Essmann on 30/10/2025.
//
#pragma once
#include "config/eigen.hpp"

#include <span>
#include <string_view>

#include "block_encoding_io.hpp"
#include "json_reader.hpp"
#include "matrix_reader.hpp"
#include "state_vector_io.hpp"

namespace io {

auto supported_formats() -> std::span<std::string_view const>;

}
