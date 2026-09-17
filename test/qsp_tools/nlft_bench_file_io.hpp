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

#if defined(_WIN32)
#include <windows.h>
#endif

namespace test::nlft_bench::file_io {

enum class Error : std::uint8_t {
	InvalidSize,
	IoFailure,
	ExistingOutput,
};

enum class Overwrite : bool { No, Yes };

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
				".write-" + std::to_string(tick) + "-" +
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

class CleanupGuard {
 public:
	explicit CleanupGuard(std::filesystem::path const& staging) noexcept
			: staging_{staging} {}
	CleanupGuard(CleanupGuard const&) = delete;
	auto operator=(CleanupGuard const&) -> CleanupGuard& = delete;
	CleanupGuard(CleanupGuard&&) = delete;
	auto operator=(CleanupGuard&&) -> CleanupGuard& = delete;
	~CleanupGuard() { cleanup(staging_); }

 private:
	std::filesystem::path const& staging_;
};

}  // namespace detail

/** Write a bounded file through a same-directory temporary and explicit policy.
 */
[[nodiscard]] inline auto write_atomic(std::filesystem::path const& destination,
                                       std::span<std::byte const> bytes,
                                       Overwrite overwrite)
		-> std::expected<void, Error> {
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
	if (overwrite == Overwrite::No &&
	    std::filesystem::exists(destination, filesystem_error)) {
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
	auto cleanup = detail::CleanupGuard{*staging};
	auto const staged_file = *staging / "payload";
	{
		auto output =
				std::ofstream{staged_file, std::ios::binary | std::ios::trunc};
		if (!output.is_open()) {
			return std::unexpected(Error::IoFailure);
		}
		output.write(reinterpret_cast<char const*>(bytes.data()),
		             static_cast<std::streamsize>(bytes.size()));
		output.flush();
		if (!output.good()) {
			return std::unexpected(Error::IoFailure);
		}
		output.close();
		if (output.fail()) {
			return std::unexpected(Error::IoFailure);
		}
	}

	if (overwrite == Overwrite::No) {
		// A hard-link publication is an atomic create-if-absent operation. The
		// staged file and destination are on the same filesystem.
		std::filesystem::create_hard_link(staged_file, destination,
		                                  filesystem_error);
	} else {
#if defined(_WIN32)
		if (::MoveFileExW(staged_file.c_str(), destination.c_str(),
		                  MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) ==
		    0) {
			filesystem_error = std::error_code{static_cast<int>(::GetLastError()),
			                                   std::system_category()};
		}
#else
		// POSIX rename atomically replaces an existing destination.
		std::filesystem::rename(staged_file, destination, filesystem_error);
#endif
	}
	if (filesystem_error) {
		auto exists_error = std::error_code{};
		auto const exists = std::filesystem::exists(destination, exists_error);
		return std::unexpected(!exists_error && overwrite == Overwrite::No && exists
															 ? Error::ExistingOutput
															 : Error::IoFailure);
	}
	return {};
}

[[nodiscard]] inline auto write_atomic(std::filesystem::path const& destination,
                                       std::string const& bytes,
                                       Overwrite overwrite)
		-> std::expected<void, Error> {
	return write_atomic(destination,
	                    std::as_bytes(std::span{bytes.data(), bytes.size()}),
	                    overwrite);
}

/** Read one regular-sized file with an explicit allocation bound. */
[[nodiscard]] inline auto read_bounded(std::filesystem::path const& path,
                                       std::size_t maximum_size)
		-> std::expected<std::vector<std::byte>, Error> {
	auto input = std::ifstream{path, std::ios::binary};
	if (!input.is_open()) {
		return std::unexpected(Error::IoFailure);
	}
	auto error = std::error_code{};
	auto const size = std::filesystem::file_size(path, error);
	if (error || size > maximum_size ||
	    size > static_cast<std::uintmax_t>(
								 std::numeric_limits<std::streamsize>::max())) {
		return std::unexpected(Error::InvalidSize);
	}
	auto bytes = std::vector<std::byte>(static_cast<std::size_t>(size));
	if (!bytes.empty() &&
	    !input.read(reinterpret_cast<char*>(bytes.data()),
	                static_cast<std::streamsize>(bytes.size()))) {
		return std::unexpected(Error::IoFailure);
	}
	if (input.peek() != std::char_traits<char>::eof() || input.bad()) {
		return std::unexpected(Error::IoFailure);
	}
	return bytes;
}

[[nodiscard]] inline auto copy_atomic(std::filesystem::path const& source,
                                      std::filesystem::path const& destination,
                                      Overwrite overwrite)
		-> std::expected<void, Error> {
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
	return write_atomic(destination, *source_bytes, overwrite);
}

}  // namespace test::nlft_bench::file_io
