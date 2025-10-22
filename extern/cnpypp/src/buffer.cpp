// Copyright (C) 2023 Maximilian Reininghaus
// Released under MIT License
// license available in LICENSE file, or at
// http://www.opensource.org/licenses/mit-license.php

#include <cstddef>

#include <boost/iostreams/device/mapped_file.hpp>

#include <cnpy++/buffer.hpp>

cnpypp::InMemoryBuffer::InMemoryBuffer(size_t size)
    : buffer{std::make_unique<std::byte[]>(size)} {}

auto cnpypp::InMemoryBuffer::data() const -> std::byte const* { return buffer.get(); };

auto cnpypp::InMemoryBuffer::data() -> std::byte* {
  return const_cast<std::byte*>(
      static_cast<InMemoryBuffer const&>(*this).data());
}

static auto const alignment = boost::iostreams::mapped_file::alignment();

cnpypp::MemoryMappedBuffer::MemoryMappedBuffer(std::string const& path,
                                               size_t offset_, size_t length)
    : offset{offset_ % alignment},
      buffer{path, boost::iostreams::mapped_file::mapmode::priv,
             offset + length,
             static_cast<boost::iostreams::stream_offset>(
                 (offset_ / alignment) * alignment)} {}

auto cnpypp::MemoryMappedBuffer::data() const -> std::byte const* {
  return reinterpret_cast<std::byte const*>(buffer.data() + offset);
}

auto cnpypp::MemoryMappedBuffer::data() -> std::byte* {
  return reinterpret_cast<std::byte*>(buffer.data() + offset);
}
