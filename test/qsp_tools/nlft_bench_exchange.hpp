#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "nlft_bench_hash.hpp"
#include "nlft_bench_immutable_io.hpp"

namespace test::nlft_bench::exchange {

enum class Error : std::uint8_t {
	UnsupportedPlatform,
	InvalidIdentity,
	InvalidShape,
	NonFiniteComponent,
	Truncated,
	InvalidMagic,
	UnsupportedVersion,
	UnsupportedKind,
	UnsupportedScalar,
	ReservedBits,
	CountOverflow,
	TrailingData,
	DigestMismatch,
	IdentityMismatch,
	IoFailure,
	ExistingOutput,
};

struct Identity {
	std::string corpus_sha256;
	std::string case_id;
	std::string scope_id;
	std::int64_t degree = 0;
	friend auto operator==(Identity const&, Identity const&) -> bool = default;
};

struct Polynomial {
	std::int64_t offset = 0;
	std::vector<std::complex<double>> coefficients;
};

struct ScatteringPair {
	Identity identity;
	Polynomial a;
	Polynomial b;
};

struct Gamma {
	Identity identity;
	std::int64_t logical_offset = 0;
	std::vector<std::complex<double>> coefficients;
};

struct Target {
	Identity identity;
	std::int64_t offset = 0;
	std::vector<std::complex<double>> coefficients;
};

enum class SolverBasis : std::uint8_t { Monomial = 1, Laurent = 2 };

struct SolverTarget {
	Identity identity;
	SolverBasis basis = SolverBasis::Monomial;
	std::int64_t offset = 0;
	std::vector<std::complex<double>> coefficients;
};

using Input = std::variant<ScatteringPair, Gamma, Target, SolverTarget>;

[[nodiscard]] constexpr auto binary64_platform() noexcept -> bool {
	return std::numeric_limits<unsigned char>::digits == 8 &&
	       sizeof(double) == 8 && std::numeric_limits<double>::is_iec559 &&
	       std::numeric_limits<double>::radix == 2 &&
	       std::numeric_limits<double>::digits == 53 &&
	       std::numeric_limits<double>::max_exponent == 1024;
}

[[nodiscard]] inline auto case_key(std::string_view case_id) -> std::string {
	return hash::hex(
			hash::sha256(std::as_bytes(std::span{case_id.data(), case_id.size()})));
}

[[nodiscard]] inline auto input_path(std::filesystem::path const& root,
                                     Identity const& identity,
                                     std::string_view role = "input")
		-> std::filesystem::path {
	auto path_identity = identity.scope_id;
	path_identity.push_back('\0');
	path_identity.append(role);
	return root / identity.corpus_sha256 / case_key(identity.case_id) /
	       (case_key(path_identity) + ".qnlft");
}

namespace detail {

inline constexpr auto magic = std::array<std::byte, 8>{
		std::byte{'Q'}, std::byte{'N'}, std::byte{'L'}, std::byte{'F'},
		std::byte{'T'}, std::byte{'X'}, std::byte{'0'}, std::byte{'1'}};
inline constexpr auto fixed_header_size = std::size_t{92};
inline constexpr auto digest_size = std::size_t{32};
inline constexpr auto scalar_binary64 = std::uint8_t{1};

[[nodiscard]] constexpr auto hex_digit(char value) noexcept
		-> std::optional<std::uint8_t> {
	if (value >= '0' && value <= '9') {
		return static_cast<std::uint8_t>(value - '0');
	}
	if (value >= 'a' && value <= 'f') {
		return static_cast<std::uint8_t>(value - 'a' + 10);
	}
	return std::nullopt;
}

[[nodiscard]] inline auto decode_hex_digest(std::string_view encoded)
		-> std::optional<std::array<std::byte, 32>> {
	if (encoded.size() != 64) {
		return std::nullopt;
	}
	auto result = std::array<std::byte, 32>{};
	for (auto index = std::size_t{0}; index < result.size(); ++index) {
		auto const high = hex_digit(encoded[index * 2]);
		auto const low = hex_digit(encoded[index * 2 + 1]);
		if (!high || !low) {
			return std::nullopt;
		}
		result[index] = std::byte{static_cast<std::uint8_t>((*high << 4U) | *low)};
	}
	return result;
}

template <std::unsigned_integral UInt>
inline auto append_unsigned(std::vector<std::byte>& output, UInt value)
		-> void {
	for (auto shift = sizeof(UInt); shift > 0; --shift) {
		output.push_back(std::byte{static_cast<std::uint8_t>(
				value >> static_cast<unsigned>((shift - 1) * 8))});
	}
}

inline auto append_signed(std::vector<std::byte>& output, std::int64_t value)
		-> void {
	append_unsigned(output, std::bit_cast<std::uint64_t>(value));
}

template <std::unsigned_integral UInt>
[[nodiscard]] inline auto read_unsigned(std::span<std::byte const> bytes,
                                        std::size_t offset) noexcept -> UInt {
	auto result = UInt{};
	for (auto index = std::size_t{0}; index < sizeof(UInt); ++index) {
		result = static_cast<UInt>(
				(result << 8U) | std::to_integer<std::uint8_t>(bytes[offset + index]));
	}
	return result;
}

[[nodiscard]] inline auto read_signed(std::span<std::byte const> bytes,
                                      std::size_t offset) noexcept
		-> std::int64_t {
	return std::bit_cast<std::int64_t>(
			read_unsigned<std::uint64_t>(bytes, offset));
}

[[nodiscard]] inline auto checked_add(std::size_t lhs, std::size_t rhs)
		-> std::optional<std::size_t> {
	if (rhs > std::numeric_limits<std::size_t>::max() - lhs) {
		return std::nullopt;
	}
	return lhs + rhs;
}

[[nodiscard]] inline auto checked_mul(std::size_t lhs, std::size_t rhs)
		-> std::optional<std::size_t> {
	if (lhs != 0 && rhs > std::numeric_limits<std::size_t>::max() / lhs) {
		return std::nullopt;
	}
	return lhs * rhs;
}

[[nodiscard]] constexpr auto count_u64(std::size_t value) noexcept
		-> std::uint64_t {
	if constexpr (std::same_as<std::size_t, std::uint64_t>) {
		return value;
	} else {
		return static_cast<std::uint64_t>(value);
	}
}

[[nodiscard]] inline auto valid_identity(Identity const& identity) noexcept
		-> bool {
	auto const printable = [](std::string_view value) {
		auto const component = [](unsigned char ch) {
			return (ch >= '0' && ch <= '9') || (ch >= 'A' && ch <= 'Z') ||
			       (ch >= 'a' && ch <= 'z') || ch == '_' || ch == '-' || ch == '.';
		};
		return !value.empty() &&
		       ((value.front() >= '0' && value.front() <= '9') ||
		        (value.front() >= 'A' && value.front() <= 'Z') ||
		        (value.front() >= 'a' && value.front() <= 'z')) &&
		       value.find("..") == std::string_view::npos &&
		       std::ranges::all_of(value, component);
	};
	auto constexpr scopes = std::array<std::string_view, 5>{
			"inverse_only", "forward_only", "completion_inverse",
			"validated_roundtrip", "full_pipeline"};
	return decode_hex_digest(identity.corpus_sha256).has_value() &&
	       printable(identity.case_id) &&
	       std::ranges::find(scopes, identity.scope_id) != scopes.end() &&
	       identity.case_id.size() <= std::numeric_limits<std::uint16_t>::max() &&
	       identity.scope_id.size() <=
	           std::numeric_limits<std::uint16_t>::max() &&
	       identity.degree >= 0;
}

[[nodiscard]] inline auto finite(std::span<std::complex<double> const> values)
		-> bool {
	return std::ranges::all_of(values, [](auto value) {
		return std::isfinite(value.real()) && std::isfinite(value.imag());
	});
}

inline auto append_component(std::vector<std::byte>& output,
                             std::complex<double> value) -> void {
	append_unsigned(output, std::bit_cast<std::uint64_t>(value.real()));
	append_unsigned(output, std::bit_cast<std::uint64_t>(value.imag()));
}

[[nodiscard]] inline auto read_component(std::span<std::byte const> bytes,
                                         std::size_t offset)
		-> std::complex<double> {
	return {std::bit_cast<double>(read_unsigned<std::uint64_t>(bytes, offset)),
	        std::bit_cast<double>(read_unsigned<std::uint64_t>(
							bytes, offset + sizeof(std::uint64_t)))};
}

[[nodiscard]] inline auto preflight_header(std::span<std::byte const> bytes,
                                           Identity const& expected_identity)
		-> std::expected<std::size_t, Error> {
	if (bytes.size() < fixed_header_size) {
		return std::unexpected(Error::Truncated);
	}
	if (!valid_identity(expected_identity)) {
		return std::unexpected(Error::InvalidIdentity);
	}
	if (!std::ranges::equal(magic, bytes.first(magic.size()))) {
		return std::unexpected(Error::InvalidMagic);
	}
	if (read_unsigned<std::uint16_t>(bytes, 8) != 1) {
		return std::unexpected(Error::UnsupportedVersion);
	}
	auto const kind = read_unsigned<std::uint8_t>(bytes, 10);
	if (kind != 1 && kind != 2 && kind != 3 && kind != 4) {
		return std::unexpected(Error::UnsupportedKind);
	}
	if (read_unsigned<std::uint8_t>(bytes, 11) != scalar_binary64) {
		return std::unexpected(Error::UnsupportedScalar);
	}
	auto const basis = read_unsigned<std::uint8_t>(bytes, 12);
	if ((kind != 4 && basis != 0) ||
	    (kind == 4 && basis != static_cast<std::uint8_t>(SolverBasis::Monomial) &&
	     basis != static_cast<std::uint8_t>(SolverBasis::Laurent)) ||
	    read_unsigned<std::uint8_t>(bytes, 13) != 0 ||
	    read_unsigned<std::uint16_t>(bytes, 14) != 0) {
		return std::unexpected(Error::ReservedBits);
	}

	auto const case_size = read_unsigned<std::uint16_t>(bytes, 48);
	auto const scope_size = read_unsigned<std::uint16_t>(bytes, 50);
	auto const degree = read_signed(bytes, 52);
	auto const first_offset = read_signed(bytes, 60);
	auto const first_count = read_unsigned<std::uint64_t>(bytes, 68);
	auto const second_offset = read_signed(bytes, 76);
	auto const second_count = read_unsigned<std::uint64_t>(bytes, 84);
	auto const expected_corpus =
			decode_hex_digest(expected_identity.corpus_sha256);
	if (!expected_corpus || degree != expected_identity.degree ||
	    static_cast<std::size_t>(case_size) != expected_identity.case_id.size() ||
	    static_cast<std::size_t>(scope_size) !=
	        expected_identity.scope_id.size() ||
	    !std::ranges::equal(bytes.subspan(16, 32), *expected_corpus)) {
		return std::unexpected(Error::IdentityMismatch);
	}
	if (degree < 0) {
		return std::unexpected(Error::CountOverflow);
	}
	if constexpr (std::numeric_limits<std::size_t>::digits <
	              std::numeric_limits<std::uint64_t>::digits) {
		if (first_count > std::numeric_limits<std::size_t>::max() ||
		    second_count > std::numeric_limits<std::size_t>::max()) {
			return std::unexpected(Error::CountOverflow);
		}
	}
	if (kind == 4 && first_count > 0 &&
	    (first_count - 1U > static_cast<std::uint64_t>(
															std::numeric_limits<std::int64_t>::max()) ||
	     first_offset > std::numeric_limits<std::int64_t>::max() -
	                        static_cast<std::int64_t>(first_count - 1U))) {
		return std::unexpected(Error::CountOverflow);
	}
	auto const expected_count = static_cast<std::uint64_t>(degree) + 1U;
	if ((kind == 1 &&
	     (first_offset != -degree || second_offset != 0 ||
	      first_count != expected_count || second_count != expected_count)) ||
	    ((kind == 2 || kind == 3) &&
	     (first_offset != 0 || second_offset != 0 ||
	      first_count != expected_count || second_count != 0)) ||
	    (kind == 4 &&
	     (second_offset != 0 || second_count != 0 || first_count == 0 ||
	      first_count > expected_count ||
	      (basis == static_cast<std::uint8_t>(SolverBasis::Monomial) &&
	       first_offset != 0)))) {
		return std::unexpected(Error::InvalidShape);
	}
	auto size =
			checked_add(fixed_header_size, static_cast<std::size_t>(case_size));
	if (size) {
		size = checked_add(*size, static_cast<std::size_t>(scope_size));
	}
	auto const component_count =
			checked_add(static_cast<std::size_t>(first_count),
	                static_cast<std::size_t>(second_count));
	auto const component_bytes =
			component_count ? checked_mul(*component_count, std::size_t{16})
											: std::nullopt;
	if (size && component_bytes) {
		size = checked_add(*size, *component_bytes);
	}
	if (size) {
		size = checked_add(*size, digest_size);
	}
	if (!size) {
		return std::unexpected(Error::CountOverflow);
	}
	return *size;
}

}  // namespace detail

[[nodiscard]] inline auto sha256_hex(std::span<std::byte const> bytes)
		-> std::string {
	auto const digest = hash::sha256(bytes);
	return hash::hex(digest);
}

[[nodiscard]] inline auto encode(Input const& input)
		-> std::expected<std::vector<std::byte>, Error> {
	if (!binary64_platform()) {
		return std::unexpected(Error::UnsupportedPlatform);
	}
	auto const& identity = std::visit(
			[](auto const& value) -> Identity const& { return value.identity; },
			input);
	if (!detail::valid_identity(identity)) {
		return std::unexpected(Error::InvalidIdentity);
	}
	auto const expected_count = static_cast<std::uint64_t>(identity.degree) + 1U;
	auto kind = std::uint8_t{};
	auto basis = std::uint8_t{};
	auto first_offset = std::int64_t{};
	auto second_offset = std::int64_t{};
	auto first = std::span<std::complex<double> const>{};
	auto second = std::span<std::complex<double> const>{};
	if (auto const* pair = std::get_if<ScatteringPair>(&input)) {
		kind = 1;
		first_offset = pair->a.offset;
		second_offset = pair->b.offset;
		first = pair->a.coefficients;
		second = pair->b.coefficients;
		if (first_offset != -identity.degree || second_offset != 0 ||
		    first.size() != expected_count || second.size() != expected_count) {
			return std::unexpected(Error::InvalidShape);
		}
	} else if (auto const* gamma = std::get_if<Gamma>(&input)) {
		kind = 2;
		first_offset = gamma->logical_offset;
		first = gamma->coefficients;
		if (first_offset != 0 || first.size() != expected_count) {
			return std::unexpected(Error::InvalidShape);
		}
	} else if (auto const* target = std::get_if<Target>(&input)) {
		kind = 3;
		first_offset = target->offset;
		first = target->coefficients;
		if (first_offset != 0 || first.size() != expected_count) {
			return std::unexpected(Error::InvalidShape);
		}
	} else {
		auto const& solver_target = std::get<SolverTarget>(input);
		kind = 4;
		basis = static_cast<std::uint8_t>(solver_target.basis);
		first_offset = solver_target.offset;
		first = solver_target.coefficients;
		if ((solver_target.basis != SolverBasis::Monomial &&
		     solver_target.basis != SolverBasis::Laurent) ||
		    first.empty() || first.size() > expected_count ||
		    (solver_target.basis == SolverBasis::Monomial && first_offset != 0)) {
			return std::unexpected(Error::InvalidShape);
		}
		if (first.size() - 1U > static_cast<std::size_t>(
																std::numeric_limits<std::int64_t>::max()) ||
		    first_offset > std::numeric_limits<std::int64_t>::max() -
		                       static_cast<std::int64_t>(first.size() - 1U)) {
			return std::unexpected(Error::CountOverflow);
		}
	}
	if (!detail::finite(first) || !detail::finite(second)) {
		return std::unexpected(Error::NonFiniteComponent);
	}

	auto encoded_size =
			detail::checked_add(detail::fixed_header_size, identity.case_id.size());
	if (encoded_size) {
		encoded_size = detail::checked_add(*encoded_size, identity.scope_id.size());
	}
	auto const value_count = detail::checked_add(first.size(), second.size());
	auto const value_bytes =
			value_count ? detail::checked_mul(*value_count, std::size_t{16})
									: std::nullopt;
	if (encoded_size && value_bytes) {
		encoded_size = detail::checked_add(*encoded_size, *value_bytes);
	}
	if (encoded_size) {
		encoded_size = detail::checked_add(*encoded_size, detail::digest_size);
	}
	if (!encoded_size) {
		return std::unexpected(Error::CountOverflow);
	}
	auto output = std::vector<std::byte>{};
	output.reserve(*encoded_size);
	output.insert(output.end(), detail::magic.begin(), detail::magic.end());
	detail::append_unsigned(output, std::uint16_t{1});
	detail::append_unsigned(output, kind);
	detail::append_unsigned(output, detail::scalar_binary64);
	detail::append_unsigned(output, basis);
	detail::append_unsigned(output, std::uint8_t{0});
	detail::append_unsigned(output, std::uint16_t{0});
	auto const corpus_digest = detail::decode_hex_digest(identity.corpus_sha256);
	output.insert(output.end(), corpus_digest->begin(), corpus_digest->end());
	detail::append_unsigned(output,
	                        static_cast<std::uint16_t>(identity.case_id.size()));
	detail::append_unsigned(output,
	                        static_cast<std::uint16_t>(identity.scope_id.size()));
	detail::append_signed(output, identity.degree);
	detail::append_signed(output, first_offset);
	detail::append_unsigned(output, detail::count_u64(first.size()));
	detail::append_signed(output, second_offset);
	detail::append_unsigned(output, detail::count_u64(second.size()));
	std::ranges::transform(
			identity.case_id, std::back_inserter(output),
			[](char value) { return std::byte{static_cast<unsigned char>(value)}; });
	std::ranges::transform(
			identity.scope_id, std::back_inserter(output),
			[](char value) { return std::byte{static_cast<unsigned char>(value)}; });
	std::ranges::for_each(
			first, [&](auto value) { detail::append_component(output, value); });
	std::ranges::for_each(
			second, [&](auto value) { detail::append_component(output, value); });
	auto const digest = hash::sha256(output);
	output.insert(output.end(), digest.begin(), digest.end());
	return output;
}

[[nodiscard]] inline auto decode(std::span<std::byte const> bytes,
                                 Identity const& expected_identity)
		-> std::expected<Input, Error> {
	if (!binary64_platform()) {
		return std::unexpected(Error::UnsupportedPlatform);
	}
	if (!detail::valid_identity(expected_identity)) {
		return std::unexpected(Error::InvalidIdentity);
	}
	if (bytes.size() < detail::fixed_header_size + detail::digest_size) {
		return std::unexpected(Error::Truncated);
	}
	if (!std::ranges::equal(detail::magic, bytes.first(detail::magic.size()))) {
		return std::unexpected(Error::InvalidMagic);
	}
	if (detail::read_unsigned<std::uint16_t>(bytes, 8) != 1) {
		return std::unexpected(Error::UnsupportedVersion);
	}
	auto const kind = detail::read_unsigned<std::uint8_t>(bytes, 10);
	if (kind != 1 && kind != 2 && kind != 3 && kind != 4) {
		return std::unexpected(Error::UnsupportedKind);
	}
	if (detail::read_unsigned<std::uint8_t>(bytes, 11) !=
	    detail::scalar_binary64) {
		return std::unexpected(Error::UnsupportedScalar);
	}
	auto const basis = detail::read_unsigned<std::uint8_t>(bytes, 12);
	if ((kind != 4 && basis != 0) ||
	    (kind == 4 && basis != static_cast<std::uint8_t>(SolverBasis::Monomial) &&
	     basis != static_cast<std::uint8_t>(SolverBasis::Laurent)) ||
	    detail::read_unsigned<std::uint8_t>(bytes, 13) != 0 ||
	    detail::read_unsigned<std::uint16_t>(bytes, 14) != 0) {
		return std::unexpected(Error::ReservedBits);
	}

	auto const case_size = detail::read_unsigned<std::uint16_t>(bytes, 48);
	auto const scope_size = detail::read_unsigned<std::uint16_t>(bytes, 50);
	auto const degree = detail::read_signed(bytes, 52);
	auto const first_offset = detail::read_signed(bytes, 60);
	auto const first_count = detail::read_unsigned<std::uint64_t>(bytes, 68);
	auto const second_offset = detail::read_signed(bytes, 76);
	auto const second_count = detail::read_unsigned<std::uint64_t>(bytes, 84);
	if (degree < 0 ||
	    first_count > static_cast<std::uint64_t>(
												std::numeric_limits<std::ptrdiff_t>::max()) ||
	    second_count > static_cast<std::uint64_t>(
												 std::numeric_limits<std::ptrdiff_t>::max())) {
		return std::unexpected(Error::CountOverflow);
	}
	if (kind == 4 && first_count > 0 &&
	    (first_count - 1U > static_cast<std::uint64_t>(
															std::numeric_limits<std::int64_t>::max()) ||
	     first_offset > std::numeric_limits<std::int64_t>::max() -
	                        static_cast<std::int64_t>(first_count - 1U))) {
		return std::unexpected(Error::CountOverflow);
	}
	auto size = detail::checked_add(detail::fixed_header_size,
	                                static_cast<std::size_t>(case_size));
	if (size) {
		size = detail::checked_add(*size, static_cast<std::size_t>(scope_size));
	}
	auto const component_count =
			detail::checked_add(static_cast<std::size_t>(first_count),
	                        static_cast<std::size_t>(second_count));
	auto const component_bytes =
			component_count ? detail::checked_mul(*component_count, std::size_t{16})
											: std::nullopt;
	if (size && component_bytes) {
		size = detail::checked_add(*size, *component_bytes);
	}
	if (size) {
		size = detail::checked_add(*size, detail::digest_size);
	}
	if (!size) {
		return std::unexpected(Error::CountOverflow);
	}
	if (bytes.size() < *size) {
		return std::unexpected(Error::Truncated);
	}
	if (bytes.size() > *size) {
		return std::unexpected(Error::TrailingData);
	}
	auto const payload = bytes.first(bytes.size() - detail::digest_size);
	auto const actual_digest = hash::sha256(payload);
	if (!std::ranges::equal(actual_digest, bytes.last(detail::digest_size))) {
		return std::unexpected(Error::DigestMismatch);
	}

	auto cursor = detail::fixed_header_size;
	auto const expected_corpus =
			detail::decode_hex_digest(expected_identity.corpus_sha256);
	auto const identity_matches =
			degree == expected_identity.degree &&
			static_cast<std::size_t>(case_size) == expected_identity.case_id.size() &&
			static_cast<std::size_t>(scope_size) ==
					expected_identity.scope_id.size() &&
			std::ranges::equal(bytes.subspan(16, 32), *expected_corpus) &&
			std::ranges::equal(
					bytes.subspan(cursor, case_size),
					std::as_bytes(std::span{expected_identity.case_id.data(),
	                                expected_identity.case_id.size()})) &&
			std::ranges::equal(
					bytes.subspan(cursor + case_size, scope_size),
					std::as_bytes(std::span{expected_identity.scope_id.data(),
	                                expected_identity.scope_id.size()}));
	if (!identity_matches) {
		return std::unexpected(Error::IdentityMismatch);
	}
	cursor += static_cast<std::size_t>(case_size) +
	          static_cast<std::size_t>(scope_size);
	auto const expected_count = static_cast<std::uint64_t>(degree) + 1U;
	if ((kind == 1 &&
	     (first_offset != -degree || second_offset != 0 ||
	      first_count != expected_count || second_count != expected_count)) ||
	    ((kind == 2 || kind == 3) &&
	     (first_offset != 0 || second_offset != 0 ||
	      first_count != expected_count || second_count != 0)) ||
	    (kind == 4 &&
	     (second_offset != 0 || second_count != 0 || first_count == 0 ||
	      first_count > expected_count ||
	      (basis == static_cast<std::uint8_t>(SolverBasis::Monomial) &&
	       first_offset != 0)))) {
		return std::unexpected(Error::InvalidShape);
	}
	auto component_cursor = cursor;
	for (auto index = std::uint64_t{0}; index < first_count + second_count;
	     ++index) {
		if (auto const value = detail::read_component(bytes, component_cursor);
		    !std::isfinite(value.real()) || !std::isfinite(value.imag())) {
			return std::unexpected(Error::NonFiniteComponent);
		}
		component_cursor += 16;
	}
	auto read_values = [&](std::uint64_t count) {
		auto result = std::vector<std::complex<double>>{};
		result.reserve(static_cast<std::size_t>(count));
		for (auto index = std::uint64_t{0}; index < count; ++index) {
			result.push_back(detail::read_component(bytes, cursor));
			cursor += 16;
		}
		return result;
	};
	auto first_values = read_values(first_count);
	auto second_values = read_values(second_count);
	auto const identity = expected_identity;
	if (kind == 1) {
		return Input{ScatteringPair{
				.identity = std::move(identity),
				.a = {.offset = first_offset, .coefficients = std::move(first_values)},
				.b = {.offset = second_offset,
		          .coefficients = std::move(second_values)}}};
	}
	if (kind == 2) {
		return Input{Gamma{.identity = std::move(identity),
		                   .logical_offset = first_offset,
		                   .coefficients = std::move(first_values)}};
	}
	if (kind == 4) {
		return Input{SolverTarget{.identity = std::move(identity),
		                          .basis = static_cast<SolverBasis>(basis),
		                          .offset = first_offset,
		                          .coefficients = std::move(first_values)}};
	}
	return Input{Target{.identity = std::move(identity),
	                    .offset = first_offset,
	                    .coefficients = std::move(first_values)}};
}

[[nodiscard]] inline auto read_file(std::filesystem::path const& path,
                                    Identity const& expected_identity)
		-> std::expected<std::pair<Input, std::string>, Error> {
	auto input = std::ifstream{path, std::ios::binary};
	if (!input.is_open()) {
		return std::unexpected(Error::IoFailure);
	}
	auto header = std::array<std::byte, detail::fixed_header_size>{};
	input.read(reinterpret_cast<char*>(header.data()),
	           static_cast<std::streamsize>(header.size()));
	if (input.gcount() != static_cast<std::streamsize>(header.size())) {
		return std::unexpected(Error::Truncated);
	}
	auto const expected_size =
			detail::preflight_header(header, expected_identity);
	if (!expected_size) {
		return std::unexpected(expected_size.error());
	}
	if (*expected_size >
	    static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max())) {
		return std::unexpected(Error::CountOverflow);
	}
	auto size_error = std::error_code{};
	auto const before = std::filesystem::file_size(path, size_error);
	if (size_error || before < *expected_size) {
		return std::unexpected(size_error ? Error::IoFailure : Error::Truncated);
	}
	if (before > *expected_size) {
		return std::unexpected(Error::TrailingData);
	}
	auto bytes = std::vector<std::byte>(*expected_size);
	std::ranges::copy(header, bytes.begin());
	auto const remainder = bytes.size() - header.size();
	if (remainder != 0 &&
	    !input.read(reinterpret_cast<char*>(bytes.data() + header.size()),
	                static_cast<std::streamsize>(remainder))) {
		return std::unexpected(Error::IoFailure);
	}
	if (input.peek() != std::char_traits<char>::eof()) {
		return std::unexpected(Error::TrailingData);
	}
	if (input.bad()) {
		return std::unexpected(Error::IoFailure);
	}
	input.clear();
	input.close();
	if (input.fail()) {
		return std::unexpected(Error::IoFailure);
	}
	auto const after = std::filesystem::file_size(path, size_error);
	if (size_error || after != before) {
		return std::unexpected(Error::IoFailure);
	}
	auto decoded = decode(bytes, expected_identity);
	if (!decoded) {
		return std::unexpected(decoded.error());
	}
	// Re-attest the path after decoding so replacement or same-size mutation is
	// detected before generation-owned values are constructed.
	auto const reread = immutable_io::read_bounded(path, *expected_size);
	if (!reread || *reread != bytes) {
		return std::unexpected(Error::IoFailure);
	}
	return std::pair{std::move(*decoded), sha256_hex(bytes)};
}

[[nodiscard]] inline auto write_file(std::filesystem::path const& path,
                                     Input const& input)
		-> std::expected<std::string, Error> {
	auto encoded = encode(input);
	if (!encoded) {
		return std::unexpected(encoded.error());
	}
	if (encoded->size() >
	    static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max())) {
		return std::unexpected(Error::CountOverflow);
	}
	auto const published = immutable_io::publish_no_clobber(path, *encoded);
	if (!published) {
		return std::unexpected(published.error() ==
		                               immutable_io::Error::ExistingOutput
		                           ? Error::ExistingOutput
		                           : Error::IoFailure);
	}
	return sha256_hex(*encoded);
}

}  // namespace test::nlft_bench::exchange
