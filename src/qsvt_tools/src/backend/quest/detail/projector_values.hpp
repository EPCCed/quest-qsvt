#pragma once

#include <gates/traits.hpp>

#include <quest.h>

#include <cstdint>

namespace qsvt_tools::backend::quest::detail {

enum class ProjectorTransform : std::uint8_t {
	phase,
	reflection,
};

enum class ProjectorView : std::uint8_t {
	direct,
	adjoint,
};

struct ProjectorCoefficients final {
	qcomp identity{};
	qcomp projector{};
	auto operator==(ProjectorCoefficients const&) const -> bool = default;
};

struct CoordinateProjectorValues final {
	qcomp baseline{};
	qcomp relative{};
	auto operator==(CoordinateProjectorValues const&) const -> bool = default;
};

[[nodiscard]] auto projector_coefficients(ProjectorTransform,
                                          double phase,
                                          gates::Orientation) noexcept
		-> ProjectorCoefficients;
[[nodiscard]] auto coordinate_projector_values(ProjectorTransform,
                                               double phase,
                                               gates::Orientation) noexcept
		-> CoordinateProjectorValues;

}  // namespace qsvt_tools::backend::quest::detail
