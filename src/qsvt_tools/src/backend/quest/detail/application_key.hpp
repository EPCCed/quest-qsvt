#pragma once

#include "content_catalog.hpp"
#include "projector_values.hpp"

#include <gates/traits.hpp>

#include <array>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <variant>

namespace qsvt_tools::backend::quest::detail {

enum class NativeRepresentation : std::uint8_t {
	dense,
	diagonal,
};

[[nodiscard]] constexpr auto normalized_parameter_bits(double value) noexcept
		-> std::uint64_t {
	return value == 0.0 ? 0U : std::bit_cast<std::uint64_t>(value);
}

struct NativeMatrixKey final {
	ContentId content{};
	NativeRepresentation representation{};
	gates::Orientation orientation{};
	auto operator<=>(NativeMatrixKey const&) const = default;
};

struct DenseApplicationKey final {
	ContentId content{};
	gates::Orientation orientation{};
	auto operator==(DenseApplicationKey const&) const -> bool = default;
};

struct DiagonalApplicationKey final {
	ContentId content{};
	gates::Orientation orientation{};
	auto operator==(DiagonalApplicationKey const&) const -> bool = default;
};

struct StructuredProjectorApplicationKey final {
	ContentId content{};
	std::uint64_t normalized_phase{};
	gates::Orientation orientation{};
	ProjectorView view{};
	ProjectorTransform transform{};
	auto operator==(StructuredProjectorApplicationKey const&) const
			-> bool = default;
};

struct CoordinateProjectorApplicationKey final {
	ContentId content{};
	std::uint64_t normalized_phase{};
	gates::Orientation orientation{};
	ProjectorTransform transform{};
	auto operator==(CoordinateProjectorApplicationKey const&) const
			-> bool = default;
};

enum class PauliApplicationMode : std::uint8_t {
	string,
	gadget,
};

struct PauliApplicationKey final {
	ContentId content{};
	std::uint64_t normalized_phase{};
	gates::Orientation orientation{};
	PauliApplicationMode mode{};
	auto operator==(PauliApplicationKey const&) const -> bool = default;
};

struct InlineApplicationKey final {
	std::uint16_t gate_ordinal{};
	gates::Orientation orientation{};
	std::array<std::uint64_t, 4> normalized_parameters{};
	std::uint8_t parameter_count{};
	auto operator==(InlineApplicationKey const&) const -> bool = default;
};

using ApplicationKey = std::variant<DenseApplicationKey,
                                    DiagonalApplicationKey,
                                    StructuredProjectorApplicationKey,
                                    CoordinateProjectorApplicationKey,
                                    PauliApplicationKey,
                                    InlineApplicationKey>;

[[nodiscard]] constexpr auto application_key_is_valid(
		ApplicationKey const& key) noexcept -> bool {
	return std::visit(
			[](auto const& selected) noexcept {
				using Key = std::remove_cvref_t<decltype(selected)>;
				if constexpr (std::same_as<Key, InlineApplicationKey>) {
					return selected.parameter_count <=
			           selected.normalized_parameters.size();
				} else {
					return selected.content.valid();
				}
			},
			key);
}

[[nodiscard]] constexpr auto dense_application_key(
		ContentId content,
		gates::Orientation orientation) noexcept -> ApplicationKey {
	return DenseApplicationKey{content, orientation};
}

[[nodiscard]] constexpr auto diagonal_application_key(
		ContentId content,
		gates::Orientation orientation) noexcept -> ApplicationKey {
	return DiagonalApplicationKey{content, orientation};
}

[[nodiscard]] constexpr auto structured_projector_application_key(
		ContentId content,
		double phase,
		gates::Orientation orientation,
		ProjectorView view,
		ProjectorTransform transform) noexcept -> ApplicationKey {
	return StructuredProjectorApplicationKey{
			content, normalized_parameter_bits(phase), orientation, view, transform};
}

[[nodiscard]] constexpr auto coordinate_projector_application_key(
		ContentId content,
		double phase,
		gates::Orientation orientation,
		ProjectorTransform transform) noexcept -> ApplicationKey {
	return CoordinateProjectorApplicationKey{
			content, normalized_parameter_bits(phase), orientation, transform};
}

}  // namespace qsvt_tools::backend::quest::detail
