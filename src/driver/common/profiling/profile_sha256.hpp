#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <span>
#include <string>

namespace qsvt::cli_driver::profiling::detail {

class Sha256 final {
 public:
	auto update(std::span<std::byte const> bytes) noexcept -> void {
		for (auto const value : bytes) {
			buffer_[buffer_size_++] = std::to_integer<std::uint8_t>(value);
			if (buffer_size_ == buffer_.size()) {
				transform();
				bit_count_ += 512;
				buffer_size_ = 0;
			}
		}
	}

	[[nodiscard]] auto finish() noexcept -> std::array<std::byte, 32> {
		bit_count_ += static_cast<std::uint64_t>(buffer_size_) * 8;
		buffer_[buffer_size_++] = 0x80;
		if (buffer_size_ > 56) {
			while (buffer_size_ < buffer_.size()) {
				buffer_[buffer_size_++] = 0;
			}
			transform();
			buffer_size_ = 0;
		}
		while (buffer_size_ < 56) {
			buffer_[buffer_size_++] = 0;
		}
		for (auto shift = 56; shift >= 0; shift -= 8) {
			buffer_[buffer_size_++] =
					static_cast<std::uint8_t>(bit_count_ >> static_cast<unsigned>(shift));
		}
		transform();

		auto digest = std::array<std::byte, 32>{};
		for (auto index = std::size_t{0}; index < state_.size(); ++index) {
			for (auto byte_index = std::size_t{0}; byte_index < 4; ++byte_index) {
				digest[index * 4 + byte_index] = std::byte{static_cast<std::uint8_t>(
						state_[index] >> static_cast<unsigned>(24 - byte_index * 8))};
			}
		}
		return digest;
	}

 private:
	static constexpr auto constants_ = std::array<std::uint32_t, 64>{
			0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U, 0x3956c25bU,
			0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U, 0xd807aa98U, 0x12835b01U,
			0x243185beU, 0x550c7dc3U, 0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U,
			0xc19bf174U, 0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
			0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU, 0x983e5152U,
			0xa831c66dU, 0xb00327c8U, 0xbf597fc7U, 0xc6e00bf3U, 0xd5a79147U,
			0x06ca6351U, 0x14292967U, 0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU,
			0x53380d13U, 0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
			0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U, 0xd192e819U,
			0xd6990624U, 0xf40e3585U, 0x106aa070U, 0x19a4c116U, 0x1e376c08U,
			0x2748774cU, 0x34b0bcb5U, 0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU,
			0x682e6ff3U, 0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
			0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U};

	static constexpr auto choose(std::uint32_t x,
	                             std::uint32_t y,
	                             std::uint32_t z) noexcept -> std::uint32_t {
		return (x & y) ^ (~x & z);
	}
	static constexpr auto majority(std::uint32_t x,
	                               std::uint32_t y,
	                               std::uint32_t z) noexcept -> std::uint32_t {
		return (x & y) ^ (x & z) ^ (y & z);
	}
	static constexpr auto sigma0(std::uint32_t x) noexcept -> std::uint32_t {
		return std::rotr(x, 2) ^ std::rotr(x, 13) ^ std::rotr(x, 22);
	}
	static constexpr auto sigma1(std::uint32_t x) noexcept -> std::uint32_t {
		return std::rotr(x, 6) ^ std::rotr(x, 11) ^ std::rotr(x, 25);
	}
	static constexpr auto gamma0(std::uint32_t x) noexcept -> std::uint32_t {
		return std::rotr(x, 7) ^ std::rotr(x, 18) ^ (x >> 3);
	}
	static constexpr auto gamma1(std::uint32_t x) noexcept -> std::uint32_t {
		return std::rotr(x, 17) ^ std::rotr(x, 19) ^ (x >> 10);
	}

	auto transform() noexcept -> void {
		auto words = std::array<std::uint32_t, 64>{};
		for (auto index = std::size_t{0}; index < 16; ++index) {
			auto const offset = index * 4;
			words[index] = (static_cast<std::uint32_t>(buffer_[offset]) << 24) |
			               (static_cast<std::uint32_t>(buffer_[offset + 1]) << 16) |
			               (static_cast<std::uint32_t>(buffer_[offset + 2]) << 8) |
			               static_cast<std::uint32_t>(buffer_[offset + 3]);
		}
		for (auto index = std::size_t{16}; index < words.size(); ++index) {
			words[index] = gamma1(words[index - 2]) + words[index - 7] +
			               gamma0(words[index - 15]) + words[index - 16];
		}

		auto a = state_[0];
		auto b = state_[1];
		auto c = state_[2];
		auto d = state_[3];
		auto e = state_[4];
		auto f = state_[5];
		auto g = state_[6];
		auto h = state_[7];
		for (auto index = std::size_t{0}; index < words.size(); ++index) {
			auto const first =
					h + sigma1(e) + choose(e, f, g) + constants_[index] + words[index];
			auto const second = sigma0(a) + majority(a, b, c);
			h = g;
			g = f;
			f = e;
			e = d + first;
			d = c;
			c = b;
			b = a;
			a = first + second;
		}
		state_[0] += a;
		state_[1] += b;
		state_[2] += c;
		state_[3] += d;
		state_[4] += e;
		state_[5] += f;
		state_[6] += g;
		state_[7] += h;
	}

	std::array<std::uint32_t, 8> state_{0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U,
	                                    0xa54ff53aU, 0x510e527fU, 0x9b05688cU,
	                                    0x1f83d9abU, 0x5be0cd19U};
	std::array<std::uint8_t, 64> buffer_{};
	std::size_t buffer_size_{};
	std::uint64_t bit_count_{};
};

[[nodiscard]] inline auto hex(std::span<std::byte const> bytes) -> std::string {
	static constexpr auto digits = "0123456789abcdef";
	auto result = std::string{};
	result.reserve(bytes.size() * 2);
	for (auto const value : bytes) {
		auto const byte = std::to_integer<unsigned>(value);
		result.push_back(digits[byte >> 4U]);
		result.push_back(digits[byte & 0xfU]);
	}
	return result;
}

[[nodiscard]] inline auto sha256_file(std::filesystem::path const& path)
		-> std::expected<std::string, std::string> {
	auto input = std::ifstream{path, std::ios::binary};
	if (!input.is_open()) {
		return std::unexpected("could not open profile artifact for hashing");
	}
	auto state = Sha256{};
	auto buffer = std::array<char, 64 * 1024>{};
	while (input) {
		input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
		auto const count = input.gcount();
		if (count > 0) {
			state.update(std::as_bytes(
					std::span{buffer.data(), static_cast<std::size_t>(count)}));
		}
	}
	if (!input.eof()) {
		return std::unexpected("could not read profile artifact for hashing");
	}
	return hex(state.finish());
}

}  // namespace qsvt::cli_driver::profiling::detail
