// Copyright (C) 2023 Maximilian Reininghaus
// Released under MIT License
// license available in LICENSE file, or at
// http://www.opensource.org/licenses/mit-license.php

#pragma once

#include <cstddef>
#include <iostream>
#include <memory>
#include <string>

#include <boost/iostreams/device/mapped_file.hpp>

namespace cnpypp {
class Buffer {
protected:
  Buffer() = default;

public:
  virtual ~Buffer() = default;
  virtual auto data() -> std::byte* = 0;
  [[nodiscard]] virtual auto data() const -> std::byte const* = 0;
};

class InMemoryBuffer : public Buffer {
public:
  explicit InMemoryBuffer(size_t size);
  InMemoryBuffer(InMemoryBuffer const&) = delete;
  InMemoryBuffer(InMemoryBuffer&&) = default;
  ~InMemoryBuffer() override = default;

  auto data() -> std::byte* override;
  [[nodiscard]] auto data() const -> std::byte const* override;

private:
  std::unique_ptr<std::byte[]> buffer;
};

class MemoryMappedBuffer : public Buffer {
public:
  MemoryMappedBuffer(std::string const& path, size_t offset, size_t length);
  MemoryMappedBuffer(MemoryMappedBuffer const&) = delete;
  MemoryMappedBuffer(MemoryMappedBuffer&&) = default;
  ~MemoryMappedBuffer() override = default;

  auto data() -> std::byte* override;
  [[nodiscard]] auto data() const -> std::byte const* override;

private:
  size_t const offset;
  boost::iostreams::mapped_file buffer;
};
} // namespace cnpypp
