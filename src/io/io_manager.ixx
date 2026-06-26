//
// Created by Erich Essmann on 30/10/2025.
//
module;
#include <string_view>
#include <span>

export module io;

export import io.json;
export import io.matrix;
export import io.state_vector;
export import io.block_encoding;

export namespace  io {

auto supported_formats() -> std::span<const std::string_view>;

}
