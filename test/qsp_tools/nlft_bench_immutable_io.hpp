#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <limits>
#include <span>
#include <string>
#include <system_error>
#include <vector>

namespace test::nlft_bench::immutable_io {

enum class Error : std::uint8_t {
	InvalidSize,
	IoFailure,
	ExistingOutput,
	ConcurrentMutation,
};

namespace detail {

[[nodiscard]] inline auto staging_directory(
		std::filesystem::path const& destination)
		-> std::expected<std::filesystem::path, Error> {
	static auto sequence = std::atomic<std::uint64_t>{0};
	auto const tick = static_cast<std::uint64_t>(
			std::chrono::steady_clock::now().time_since_epoch().count());
	for (auto attempt = std::uint64_t{0}; attempt < 64; ++attempt) {
		auto candidate = destination;
		candidate +=
				".publish-" + std::to_string(tick) + "-" +
				std::to_string(sequence.fetch_add(1, std::memory_order_relaxed)) + "-" +
				std::to_string(attempt);
		auto error = std::error_code{};
		if (std::filesystem::create_directory(candidate, error)) {
			return candidate;
		}
		if (error && error != std::errc::file_exists) {
			return std::unexpected(Error::IoFailure);
		}
	}
	return std::unexpected(Error::IoFailure);
}

inline auto cleanup(std::filesystem::path const& staging) noexcept -> void {
	auto ignored = std::error_code{};
	std::filesystem::remove_all(staging, ignored);
}

}  // namespace detail

/**
 * Publish one immutable file without replacing an existing destination.
 *
 * A same-directory hard link is the atomic publication point. The staging
 * directory is atomically claimed first, so concurrent writers neither share a
 * temporary file nor truncate each other's data.
 */
[[nodiscard]] inline auto publish_no_clobber(
		std::filesystem::path const& destination,
		std::span<std::byte const> bytes) -> std::expected<void, Error> {
	if (bytes.size() >
	    static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max())) {
		return std::unexpected(Error::InvalidSize);
	}
	auto filesystem_error = std::error_code{};
	auto const parent = destination.parent_path();
	if (!parent.empty()) {
		std::filesystem::create_directories(parent, filesystem_error);
	}
	if (filesystem_error) {
		return std::unexpected(Error::IoFailure);
	}
	if (std::filesystem::exists(destination, filesystem_error)) {
		return std::unexpected(filesystem_error ? Error::IoFailure
		                                        : Error::ExistingOutput);
	}
	if (filesystem_error) {
		return std::unexpected(Error::IoFailure);
	}

	auto staging = detail::staging_directory(destination);
	if (!staging) {
		return std::unexpected(staging.error());
	}
	auto const staged_file = *staging / "payload";
	{
		auto output =
				std::ofstream{staged_file, std::ios::binary | std::ios::trunc};
		if (!output.is_open()) {
			detail::cleanup(*staging);
			return std::unexpected(Error::IoFailure);
		}
		output.write(reinterpret_cast<char const*>(bytes.data()),
		             static_cast<std::streamsize>(bytes.size()));
		output.flush();
		if (!output.good()) {
			detail::cleanup(*staging);
			return std::unexpected(Error::IoFailure);
		}
		output.close();
		if (output.fail()) {
			detail::cleanup(*staging);
			return std::unexpected(Error::IoFailure);
		}
	}

	std::filesystem::create_hard_link(staged_file, destination, filesystem_error);
	if (filesystem_error) {
		auto const exists = std::filesystem::exists(destination);
		detail::cleanup(*staging);
		return std::unexpected(exists ? Error::ExistingOutput : Error::IoFailure);
	}
	detail::cleanup(*staging);
	return {};
}

[[nodiscard]] inline auto publish_no_clobber(
		std::filesystem::path const& destination,
		std::string const& bytes) -> std::expected<void, Error> {
	return publish_no_clobber(
			destination, std::as_bytes(std::span{bytes.data(), bytes.size()}));
}

/** Read one bounded file and reject growth, truncation, or replacement. */
[[nodiscard]] inline auto read_bounded(std::filesystem::path const& path,
                                       std::size_t maximum_size)
		-> std::expected<std::vector<std::byte>, Error> {
	auto input = std::ifstream{path, std::ios::binary};
	if (!input.is_open()) {
		return std::unexpected(Error::IoFailure);
	}
	auto error = std::error_code{};
	auto const before = std::filesystem::file_size(path, error);
	if (error || before > maximum_size ||
	    before > static_cast<std::uintmax_t>(
									 std::numeric_limits<std::streamsize>::max())) {
		return std::unexpected(Error::InvalidSize);
	}
	auto bytes = std::vector<std::byte>(static_cast<std::size_t>(before));
	if (!bytes.empty() &&
	    !input.read(reinterpret_cast<char*>(bytes.data()),
	                static_cast<std::streamsize>(bytes.size()))) {
		return std::unexpected(Error::IoFailure);
	}
	if (input.peek() != std::char_traits<char>::eof()) {
		return std::unexpected(Error::ConcurrentMutation);
	}
	if (input.bad()) {
		return std::unexpected(Error::IoFailure);
	}
	input.clear();
	input.close();
	if (input.fail()) {
		return std::unexpected(Error::IoFailure);
	}
	auto const after = std::filesystem::file_size(path, error);
	if (error || after != before) {
		return std::unexpected(Error::ConcurrentMutation);
	}
	return bytes;
}

/**
 * Publish an already materialized file without clobbering.
 *
 * An existing byte-identical destination is an idempotent success. A differing
 * destination remains an immutable-publication conflict.
 */
[[nodiscard]] inline auto publish_file_idempotent(
		std::filesystem::path const& source,
		std::filesystem::path const& destination) -> std::expected<void, Error> {
	auto filesystem_error = std::error_code{};
	auto const source_size = std::filesystem::file_size(source, filesystem_error);
	if (filesystem_error) {
		return std::unexpected(Error::InvalidSize);
	}
	if constexpr (std::numeric_limits<std::uintmax_t>::digits >
	              std::numeric_limits<std::size_t>::digits) {
		if (source_size > std::numeric_limits<std::size_t>::max()) {
			return std::unexpected(Error::InvalidSize);
		}
	}
	auto source_bytes =
			read_bounded(source, static_cast<std::size_t>(source_size));
	if (!source_bytes) {
		return std::unexpected(source_bytes.error());
	}
	auto published = publish_no_clobber(destination, *source_bytes);
	if (published || published.error() != Error::ExistingOutput) {
		return published;
	}
	auto destination_bytes =
			read_bounded(destination, static_cast<std::size_t>(source_size));
	if (!destination_bytes || *destination_bytes != *source_bytes) {
		return std::unexpected(Error::ExistingOutput);
	}
	return {};
}

}  // namespace test::nlft_bench::immutable_io
