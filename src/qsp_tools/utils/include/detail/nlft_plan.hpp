#pragma once

#include <algorithm>
#include <bit>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

#include "qsp_utils_export.hpp"

/** @cond INTERNAL */
namespace qsp_tools::nlft::details {

inline constexpr auto work_policy_id = std::string_view{"nlft-work-v1"};
inline constexpr auto forward_serial_work_cutoff = std::size_t{903168};
inline constexpr auto inverse_serial_work_cutoff = std::size_t{2867200};
inline constexpr auto gamma_serial_work_cutoff = std::size_t{2723840};

enum class PlanFailure : std::uint8_t {
	InvalidSize,
	InvalidSupport,
	ArithmeticOverflow,
	FftDomain,
	WorkLimit,
	ResidentLimit,
	AllocationFailure,
};

enum class PlanFailureClass : std::uint8_t {
	InvalidInput,
	FftDomain,
	ResourceLimit,
};

[[nodiscard]] constexpr auto classify_plan_failure(PlanFailure failure) noexcept
		-> PlanFailureClass {
	switch (failure) {
		case PlanFailure::InvalidSize:
		case PlanFailure::InvalidSupport:
			return PlanFailureClass::InvalidInput;
		case PlanFailure::FftDomain:
			return PlanFailureClass::FftDomain;
		case PlanFailure::ArithmeticOverflow:
		case PlanFailure::WorkLimit:
		case PlanFailure::ResidentLimit:
		case PlanFailure::AllocationFailure:
			return PlanFailureClass::ResourceLimit;
	}
	return PlanFailureClass::ResourceLimit;
}

enum class PlanOperation : std::uint8_t { Forward, Inverse, Gamma };

enum class NodeKind : std::uint8_t {
	ForwardSerial,
	ForwardJoin,
	ForwardMerge,
	InverseSerial,
	GammaSerial,
	InverseMidpoint,
	InverseLowerDispatch,
	InverseOutput,
};

struct Support final {
	int first{};
	int last{};
	auto operator<=>(Support const&) const = default;
};

struct CoefficientRange final {
	std::size_t begin{};
	std::size_t count{};
	auto operator<=>(CoefficientRange const&) const = default;
};

struct TransformCounts final {
	std::size_t forward{};
	std::size_t inverse{};
	auto operator<=>(TransformCounts const&) const = default;
};

struct Dependency final {
	std::size_t predecessor{};
	std::size_t successor{};
	auto operator<=>(Dependency const&) const = default;
};

struct PlanNode final {
	std::size_t ordinal{};
	NodeKind kind{};
	CoefficientRange coefficients{};
	std::size_t fft_length{};
	std::size_t output0_count{};
	std::size_t output1_count{};
	std::size_t modeled_work{};
	TransformCounts transforms{};
	std::size_t resident_scalar_slots{};
	auto operator<=>(PlanNode const&) const = default;
};

struct PlanLimits final {
	std::size_t max_work{std::numeric_limits<std::size_t>::max()};
	std::size_t max_resident_bytes{std::numeric_limits<std::size_t>::max()};
	auto operator<=>(PlanLimits const&) const = default;
};

namespace implementation {

[[nodiscard]] constexpr auto checked_add(std::size_t left,
                                         std::size_t right) noexcept
		-> std::expected<std::size_t, PlanFailure> {
	if (right > std::numeric_limits<std::size_t>::max() - left) {
		return std::unexpected(PlanFailure::ArithmeticOverflow);
	}
	return left + right;
}

[[nodiscard]] constexpr auto checked_multiply(std::size_t left,
                                              std::size_t right) noexcept
		-> std::expected<std::size_t, PlanFailure> {
	if (left != 0 && right > std::numeric_limits<std::size_t>::max() / left) {
		return std::unexpected(PlanFailure::ArithmeticOverflow);
	}
	return left * right;
}

[[nodiscard]] constexpr auto sum3(std::size_t first,
                                  std::size_t second,
                                  std::size_t third) noexcept
		-> std::expected<std::size_t, PlanFailure> {
	auto const partial = checked_add(first, second);
	if (!partial) {
		return std::unexpected(partial.error());
	}
	return checked_add(*partial, third);
}

}  // namespace implementation

[[nodiscard]] constexpr auto checked_bit_ceil(std::size_t value) noexcept
		-> std::expected<std::size_t, PlanFailure> {
	if (value == 0) {
		return std::unexpected(PlanFailure::InvalidSize);
	}
	if (std::has_single_bit(value)) {
		return value;
	}
	if (value > std::bit_floor(std::numeric_limits<std::size_t>::max())) {
		return std::unexpected(PlanFailure::ArithmeticOverflow);
	}
	return std::bit_ceil(value);
}

[[nodiscard]] constexpr auto checked_fft_length(std::size_t extent) noexcept
		-> std::expected<int, PlanFailure> {
	auto const transform_size = checked_bit_ceil(extent);
	if (!transform_size) {
		return std::unexpected(transform_size.error());
	}
	if (*transform_size >
	    static_cast<std::size_t>(std::numeric_limits<int>::max())) {
		return std::unexpected(PlanFailure::FftDomain);
	}
	return static_cast<int>(*transform_size);
}

[[nodiscard]] constexpr auto checked_support(int first,
                                             std::size_t count) noexcept
		-> std::expected<Support, PlanFailure> {
	if (count == 0) {
		return std::unexpected(PlanFailure::InvalidSize);
	}
	auto const span = count - 1;
	if (span > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
		return std::unexpected(PlanFailure::InvalidSupport);
	}
	auto const signed_span = static_cast<int>(span);
	if (first > std::numeric_limits<int>::max() - signed_span) {
		return std::unexpected(PlanFailure::InvalidSupport);
	}
	return Support{.first = first, .last = first + signed_span};
}

[[nodiscard]] constexpr auto fft_units(std::size_t transform_size) noexcept
		-> std::expected<std::size_t, PlanFailure> {
	if (transform_size == 0) {
		return std::unexpected(PlanFailure::InvalidSize);
	}
	if (!std::has_single_bit(transform_size)) {
		return std::unexpected(PlanFailure::FftDomain);
	}
	auto const logarithm =
			static_cast<std::size_t>(std::bit_width(transform_size) - 1);
	return implementation::checked_multiply(transform_size, logarithm);
}

[[nodiscard]] constexpr auto kernel_units(std::size_t transform_size,
                                          std::size_t output0_count,
                                          std::size_t output1_count) noexcept
		-> std::expected<std::size_t, PlanFailure> {
	if (output0_count > transform_size || output1_count > transform_size) {
		return std::unexpected(PlanFailure::InvalidSize);
	}
	auto const one_transform = fft_units(transform_size);
	if (!one_transform) {
		return std::unexpected(one_transform.error());
	}
	auto const transforms =
			implementation::checked_multiply(*one_transform, std::size_t{6});
	auto const pointwise =
			implementation::checked_multiply(transform_size, std::size_t{2});
	if (!transforms) {
		return std::unexpected(transforms.error());
	}
	if (!pointwise) {
		return std::unexpected(pointwise.error());
	}
	auto total = implementation::sum3(*transforms, *pointwise, output0_count);
	if (!total) {
		return std::unexpected(total.error());
	}
	return implementation::checked_add(*total, output1_count);
}

[[nodiscard]] constexpr auto forward_work(std::size_t coefficient_count)
		-> std::expected<std::size_t, PlanFailure> {
	if (coefficient_count == 0) {
		return std::unexpected(PlanFailure::InvalidSize);
	}
	if (coefficient_count == 1) {
		return std::size_t{1};
	}

	auto const lower_count = coefficient_count / 2;
	auto const upper_count = coefficient_count - lower_count;
	auto const lower = forward_work(lower_count);
	auto const upper = forward_work(upper_count);
	auto const transform_size = checked_bit_ceil(coefficient_count);
	if (!lower) {
		return std::unexpected(lower.error());
	}
	if (!upper) {
		return std::unexpected(upper.error());
	}
	if (!transform_size) {
		return std::unexpected(transform_size.error());
	}
	auto const merge =
			kernel_units(*transform_size, coefficient_count, coefficient_count);
	if (!merge) {
		return std::unexpected(merge.error());
	}
	return implementation::sum3(*lower, *upper, *merge);
}

[[nodiscard]] constexpr auto inverse_work(std::size_t coefficient_count)
		-> std::expected<std::size_t, PlanFailure> {
	if (coefficient_count == 0) {
		return std::unexpected(PlanFailure::InvalidSize);
	}
	if (coefficient_count == 1) {
		return std::size_t{1};
	}

	auto const lower_count = coefficient_count / 2;
	auto const upper_count = coefficient_count - lower_count;
	auto const upper = inverse_work(upper_count);
	auto const lower = inverse_work(lower_count);
	auto midpoint_extent =
			implementation::checked_add(coefficient_count, upper_count);
	if (!upper) {
		return std::unexpected(upper.error());
	}
	if (!lower) {
		return std::unexpected(lower.error());
	}
	if (!midpoint_extent) {
		return std::unexpected(midpoint_extent.error());
	}
	--*midpoint_extent;
	auto const midpoint_size = checked_bit_ceil(*midpoint_extent);
	auto const output_size = checked_bit_ceil(coefficient_count);
	if (!midpoint_size) {
		return std::unexpected(midpoint_size.error());
	}
	if (!output_size) {
		return std::unexpected(output_size.error());
	}
	auto const midpoint = kernel_units(*midpoint_size, lower_count, lower_count);
	auto const output =
			kernel_units(*output_size, coefficient_count, coefficient_count);
	if (!midpoint) {
		return std::unexpected(midpoint.error());
	}
	if (!output) {
		return std::unexpected(output.error());
	}
	auto const subtrees = implementation::sum3(*upper, *midpoint, *lower);
	if (!subtrees) {
		return std::unexpected(subtrees.error());
	}
	return implementation::checked_add(*subtrees, *output);
}

[[nodiscard]] constexpr auto gamma_work(std::size_t coefficient_count)
		-> std::expected<std::size_t, PlanFailure> {
	if (coefficient_count == 0) {
		return std::unexpected(PlanFailure::InvalidSize);
	}
	if (coefficient_count == 1) {
		return std::size_t{1};
	}

	auto const lower_count = coefficient_count / 2;
	auto const upper_count = coefficient_count - lower_count;
	auto const upper = inverse_work(upper_count);
	auto const lower = inverse_work(lower_count);
	auto midpoint_extent =
			implementation::checked_add(coefficient_count, upper_count);
	if (!upper) {
		return std::unexpected(upper.error());
	}
	if (!lower) {
		return std::unexpected(lower.error());
	}
	if (!midpoint_extent) {
		return std::unexpected(midpoint_extent.error());
	}
	--*midpoint_extent;
	auto const midpoint_size = checked_bit_ceil(*midpoint_extent);
	if (!midpoint_size) {
		return std::unexpected(midpoint_size.error());
	}
	auto const midpoint = kernel_units(*midpoint_size, lower_count, lower_count);
	if (!midpoint) {
		return std::unexpected(midpoint.error());
	}
	return implementation::sum3(*upper, *midpoint, *lower);
}

namespace implementation {

[[nodiscard]] constexpr auto transform_counts_for_kernels(
		std::size_t kernel_count) noexcept
		-> std::expected<TransformCounts, PlanFailure> {
	auto const forward = checked_multiply(kernel_count, std::size_t{4});
	auto const inverse = checked_multiply(kernel_count, std::size_t{2});
	if (!forward) {
		return std::unexpected(forward.error());
	}
	if (!inverse) {
		return std::unexpected(inverse.error());
	}
	return TransformCounts{.forward = *forward, .inverse = *inverse};
}

[[nodiscard]] constexpr auto planned_transform_counts(
		PlanOperation operation,
		std::size_t coefficient_count) noexcept
		-> std::expected<TransformCounts, PlanFailure> {
	if (coefficient_count == 0) {
		return std::unexpected(PlanFailure::InvalidSize);
	}
	if (coefficient_count == 1) {
		return TransformCounts{};
	}
	auto const internal_count = coefficient_count - 1;
	auto kernel_count = std::expected<std::size_t, PlanFailure>{internal_count};
	if (operation != PlanOperation::Forward) {
		kernel_count = checked_multiply(internal_count, std::size_t{2});
		if (kernel_count && operation == PlanOperation::Gamma) {
			--*kernel_count;
		}
	}
	if (!kernel_count) {
		return std::unexpected(kernel_count.error());
	}
	return transform_counts_for_kernels(*kernel_count);
}

[[nodiscard]] constexpr auto add_transform_counts(
		TransformCounts left,
		TransformCounts right) noexcept
		-> std::expected<TransformCounts, PlanFailure> {
	auto const forward = checked_add(left.forward, right.forward);
	auto const inverse = checked_add(left.inverse, right.inverse);
	if (!forward) {
		return std::unexpected(forward.error());
	}
	if (!inverse) {
		return std::unexpected(inverse.error());
	}
	return TransformCounts{.forward = *forward, .inverse = *inverse};
}

[[nodiscard]] constexpr auto max_fft_length(PlanOperation operation,
                                            std::size_t coefficient_count)
		-> std::expected<std::size_t, PlanFailure> {
	if (coefficient_count == 1) {
		return std::size_t{};
	}
	if (operation == PlanOperation::Forward) {
		return checked_bit_ceil(coefficient_count);
	}
	auto const upper_count = coefficient_count - coefficient_count / 2;
	auto extent = checked_add(coefficient_count, upper_count);
	if (!extent) {
		return std::unexpected(extent.error());
	}
	--*extent;
	return checked_bit_ceil(*extent);
}

[[nodiscard]] constexpr auto modeled_work(PlanOperation operation,
                                          std::size_t coefficient_count)
		-> std::expected<std::size_t, PlanFailure> {
	switch (operation) {
		case PlanOperation::Forward:
			return forward_work(coefficient_count);
		case PlanOperation::Inverse:
			return inverse_work(coefficient_count);
		case PlanOperation::Gamma:
			return gamma_work(coefficient_count);
	}
	return std::unexpected(PlanFailure::InvalidSize);
}

[[nodiscard]] constexpr auto serial_cutoff(PlanOperation operation) noexcept
		-> std::size_t {
	switch (operation) {
		case PlanOperation::Forward:
			return forward_serial_work_cutoff;
		case PlanOperation::Inverse:
			return inverse_serial_work_cutoff;
		case PlanOperation::Gamma:
			return gamma_serial_work_cutoff;
	}
	return 0;
}

[[nodiscard]] constexpr auto lane_scalar_slots(PlanOperation operation,
                                               std::size_t fft_length) noexcept
		-> std::expected<std::size_t, PlanFailure> {
	if (fft_length == 0) {
		return std::size_t{};
	}
	return checked_multiply(fft_length, operation == PlanOperation::Forward
	                                        ? std::size_t{12}
	                                        : std::size_t{8});
}

[[nodiscard]] constexpr auto workspace_scalar_slots(
		PlanOperation operation,
		std::size_t coefficient_count,
		std::size_t forward_source_slots) noexcept
		-> std::expected<std::size_t, PlanFailure> {
	auto const baseline = checked_multiply(
			coefficient_count,
			operation == PlanOperation::Forward ? std::size_t{24} : std::size_t{36});
	if (!baseline || operation != PlanOperation::Forward) {
		return baseline;
	}
	if (forward_source_slots < coefficient_count) {
		return std::unexpected(PlanFailure::InvalidSize);
	}
	return checked_add(*baseline, forward_source_slots - coefficient_count);
}

struct Subgraph final {
	std::size_t entry{};
	std::size_t terminal{};
};

class PlanBuilder;

}  // namespace implementation

class NlftPlan final {
 public:
	[[nodiscard]] auto operation() const noexcept -> PlanOperation {
		return operation_;
	}
	[[nodiscard]] auto coefficient_count() const noexcept -> std::size_t {
		return coefficient_count_;
	}
	[[nodiscard]] auto a_support() const noexcept -> Support {
		return a_support_;
	}
	[[nodiscard]] auto b_support() const noexcept -> Support {
		return b_support_;
	}
	[[nodiscard]] auto work() const noexcept -> std::size_t { return work_; }
	[[nodiscard]] auto transforms() const noexcept -> TransformCounts {
		return transforms_;
	}
	[[nodiscard]] auto known_resident_bytes() const noexcept -> std::size_t {
		return known_resident_bytes_;
	}
	[[nodiscard]] auto requested_workspace_bytes() const noexcept -> std::size_t {
		return requested_workspace_bytes_;
	}
	[[nodiscard]] auto admitted_workspace_bytes() const noexcept -> std::size_t {
		return admitted_workspace_bytes_;
	}
	[[nodiscard]] auto work_score_evaluations() const noexcept -> std::size_t {
		return work_score_evaluations_;
	}
	[[nodiscard]] auto nodes() const noexcept -> std::span<PlanNode const> {
		return nodes_;
	}
	[[nodiscard]] auto dependencies() const noexcept
			-> std::span<Dependency const> {
		// The vector order is deterministic plan evidence. Dynamic scheduled
		// execution may observe the same edges in a different order, so topology
		// comparisons key or canonicalize predecessor/successor pairs.
		return dependencies_;
	}

 private:
	friend class implementation::PlanBuilder;

	NlftPlan(PlanOperation operation,
	         std::size_t coefficient_count,
	         Support a_support,
	         Support b_support,
	         std::size_t work,
	         TransformCounts transforms,
	         std::size_t known_resident_bytes,
	         std::size_t requested_workspace_bytes,
	         std::size_t work_score_evaluations,
	         std::vector<PlanNode> nodes,
	         std::vector<Dependency> dependencies)
			: operation_{operation},
				coefficient_count_{coefficient_count},
				a_support_{a_support},
				b_support_{b_support},
				work_{work},
				transforms_{transforms},
				known_resident_bytes_{known_resident_bytes},
				requested_workspace_bytes_{requested_workspace_bytes},
				admitted_workspace_bytes_{requested_workspace_bytes},
				work_score_evaluations_{work_score_evaluations},
				nodes_{std::move(nodes)},
				dependencies_{std::move(dependencies)} {}

	PlanOperation operation_{};
	std::size_t coefficient_count_{};
	Support a_support_{};
	Support b_support_{};
	std::size_t work_{};
	TransformCounts transforms_{};
	std::size_t known_resident_bytes_{};
	std::size_t requested_workspace_bytes_{};
	std::size_t admitted_workspace_bytes_{};
	std::size_t work_score_evaluations_{};
	std::vector<PlanNode> nodes_;
	std::vector<Dependency> dependencies_;
};

namespace implementation {

}  // namespace implementation

/** Construct and validate a forward NLFT execution plan. */
[[nodiscard]] QSP_UTILS_EXPORT auto make_forward_plan(
		std::size_t coefficient_count,
		int b_offset,
		std::size_t scalar_bytes,
		PlanLimits limits = {},
		std::size_t source_slots = 0) -> std::expected<NlftPlan, PlanFailure>;

/** Construct and validate an inverse NLFT execution plan. */
[[nodiscard]] QSP_UTILS_EXPORT auto make_inverse_plan(
		std::size_t coefficient_count,
		int a_offset,
		int b_offset,
		std::size_t scalar_bytes,
		PlanLimits limits = {}) -> std::expected<NlftPlan, PlanFailure>;

/** Construct and validate a gamma-only NLFT execution plan. */
[[nodiscard]] QSP_UTILS_EXPORT auto make_gamma_plan(
		std::size_t coefficient_count,
		int a_offset,
		int b_offset,
		std::size_t scalar_bytes,
		PlanLimits limits = {}) -> std::expected<NlftPlan, PlanFailure>;

}  // namespace qsp_tools::nlft::details
/** @endcond */
