#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <new>
#include <span>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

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

class PlanBuilder final {
 public:
	[[nodiscard]] static auto make(PlanOperation operation,
	                               std::size_t coefficient_count,
	                               int a_offset,
	                               int b_offset,
	                               std::size_t scalar_bytes,
	                               PlanLimits limits,
	                               std::size_t forward_source_slots)
			-> std::expected<NlftPlan, PlanFailure> {
		try {
			return make_checked(operation, coefficient_count, a_offset, b_offset,
			                    scalar_bytes, limits, forward_source_slots);
		} catch (std::bad_alloc const&) {
			return std::unexpected(PlanFailure::AllocationFailure);
		} catch (std::length_error const&) {
			return std::unexpected(PlanFailure::AllocationFailure);
		}
	}

 private:
	PlanBuilder() = default;

	[[nodiscard]] auto work_score(PlanOperation operation,
	                              std::size_t coefficient_count)
			-> std::expected<std::size_t, PlanFailure> {
		auto& scores = work_scores_[static_cast<std::size_t>(operation)];
		auto const cached = scores.find(coefficient_count);
		if (cached != scores.end()) {
			return cached->second;
		}
		++work_score_evaluations_;
		if (coefficient_count == 0) {
			return std::unexpected(PlanFailure::InvalidSize);
		}

		auto computed = std::expected<std::size_t, PlanFailure>{std::size_t{1}};
		if (coefficient_count != 1) {
			auto const lower_count = coefficient_count / 2U;
			auto const upper_count = coefficient_count - lower_count;
			auto const lower_operation = operation == PlanOperation::Forward
			                                 ? PlanOperation::Forward
			                                 : PlanOperation::Inverse;
			auto const lower = work_score(lower_operation, lower_count);
			auto const upper = work_score(lower_operation, upper_count);
			if (!lower) {
				return std::unexpected(lower.error());
			}
			if (!upper) {
				return std::unexpected(upper.error());
			}

			if (operation == PlanOperation::Forward) {
				auto const transform_size = checked_bit_ceil(coefficient_count);
				if (!transform_size) {
					return std::unexpected(transform_size.error());
				}
				auto const merge =
						kernel_units(*transform_size, coefficient_count, coefficient_count);
				if (!merge) {
					return std::unexpected(merge.error());
				}
				computed = sum3(*lower, *upper, *merge);
			} else {
				auto midpoint_extent = checked_add(coefficient_count, upper_count);
				if (!midpoint_extent) {
					return std::unexpected(midpoint_extent.error());
				}
				--*midpoint_extent;
				auto const midpoint_size = checked_bit_ceil(*midpoint_extent);
				if (!midpoint_size) {
					return std::unexpected(midpoint_size.error());
				}
				auto const midpoint =
						kernel_units(*midpoint_size, lower_count, lower_count);
				if (!midpoint) {
					return std::unexpected(midpoint.error());
				}
				computed = sum3(*upper, *midpoint, *lower);
				if (computed && operation == PlanOperation::Inverse) {
					auto const output_size = checked_bit_ceil(coefficient_count);
					if (!output_size) {
						return std::unexpected(output_size.error());
					}
					auto const output =
							kernel_units(*output_size, coefficient_count, coefficient_count);
					if (!output) {
						return std::unexpected(output.error());
					}
					computed = checked_add(*computed, *output);
				}
			}
		}
		if (!computed) {
			return std::unexpected(computed.error());
		}
		scores.emplace(coefficient_count, *computed);
		return *computed;
	}

	[[nodiscard]] static auto make_checked(PlanOperation operation,
	                                       std::size_t coefficient_count,
	                                       int a_offset,
	                                       int b_offset,
	                                       std::size_t scalar_bytes,
	                                       PlanLimits limits,
	                                       std::size_t forward_source_slots)
			-> std::expected<NlftPlan, PlanFailure> {
		if (coefficient_count == 0 || scalar_bytes == 0) {
			return std::unexpected(PlanFailure::InvalidSize);
		}
		if (coefficient_count >
		    static_cast<std::size_t>(std::numeric_limits<int>::max())) {
			return std::unexpected(PlanFailure::FftDomain);
		}

		auto const degree = static_cast<int>(coefficient_count - 1);
		auto const canonical_a = checked_support(-degree, coefficient_count);
		auto const b_support = checked_support(b_offset, coefficient_count);
		if (!canonical_a) {
			return std::unexpected(canonical_a.error());
		}
		if (!b_support) {
			return std::unexpected(b_support.error());
		}
		if (operation != PlanOperation::Forward && a_offset != -degree) {
			return std::unexpected(PlanFailure::InvalidSupport);
		}

		auto const maximum_fft = max_fft_length(operation, coefficient_count);
		if (!maximum_fft) {
			return std::unexpected(maximum_fft.error());
		}
		if (*maximum_fft != 0) {
			auto const narrowed = checked_fft_length(*maximum_fft);
			if (!narrowed) {
				return std::unexpected(narrowed.error());
			}
		}

		auto builder = PlanBuilder{};
		auto const score_capacity =
				2U * static_cast<std::size_t>(std::bit_width(coefficient_count)) + 1U;
		std::ranges::for_each(builder.work_scores_, [score_capacity](auto& scores) {
			scores.reserve(score_capacity);
		});
		auto const work = builder.work_score(operation, coefficient_count);
		auto const transforms =
				planned_transform_counts(operation, coefficient_count);
		auto const resident_slots = lane_scalar_slots(operation, *maximum_fft);
		auto const workspace_slots = workspace_scalar_slots(
				operation, coefficient_count, forward_source_slots);
		if (!work) {
			return std::unexpected(work.error());
		}
		if (!transforms) {
			return std::unexpected(transforms.error());
		}
		if (!resident_slots) {
			return std::unexpected(resident_slots.error());
		}
		if (!workspace_slots) {
			return std::unexpected(workspace_slots.error());
		}
		auto const resident_bytes = checked_multiply(*resident_slots, scalar_bytes);
		auto const workspace_bytes =
				checked_multiply(*workspace_slots, scalar_bytes);
		if (!resident_bytes) {
			return std::unexpected(resident_bytes.error());
		}
		if (!workspace_bytes) {
			return std::unexpected(workspace_bytes.error());
		}
		if (*work > limits.max_work) {
			return std::unexpected(PlanFailure::WorkLimit);
		}
		if (*workspace_bytes > limits.max_resident_bytes) {
			return std::unexpected(PlanFailure::ResidentLimit);
		}

		auto const graph =
				operation == PlanOperation::Forward
						? builder.build_forward(0, coefficient_count)
						: builder.build_inverse(0, coefficient_count,
		                                operation == PlanOperation::Gamma);
		if (!graph) {
			return std::unexpected(graph.error());
		}
		auto const evidence = builder.validate_evidence(*work, *transforms);
		if (!evidence) {
			return std::unexpected(evidence.error());
		}

		return NlftPlan{operation,
		                coefficient_count,
		                *canonical_a,
		                *b_support,
		                *work,
		                *transforms,
		                *resident_bytes,
		                *workspace_bytes,
		                builder.work_score_evaluations_,
		                std::move(builder.nodes_),
		                std::move(builder.dependencies_)};
	}

	[[nodiscard]] auto append_node(NodeKind kind,
	                               CoefficientRange coefficients,
	                               std::size_t fft_length,
	                               std::size_t output0_count,
	                               std::size_t output1_count,
	                               std::size_t modeled_work,
	                               TransformCounts transforms,
	                               std::size_t resident_scalar_slots)
			-> std::expected<std::size_t, PlanFailure> {
		if (nodes_.size() == std::numeric_limits<std::size_t>::max()) {
			return std::unexpected(PlanFailure::ArithmeticOverflow);
		}
		auto const ordinal = nodes_.size();
		nodes_.push_back(PlanNode{.ordinal = ordinal,
		                          .kind = kind,
		                          .coefficients = coefficients,
		                          .fft_length = fft_length,
		                          .output0_count = output0_count,
		                          .output1_count = output1_count,
		                          .modeled_work = modeled_work,
		                          .transforms = transforms,
		                          .resident_scalar_slots = resident_scalar_slots});
		return ordinal;
	}

	auto append_dependency(std::size_t predecessor, std::size_t successor)
			-> void {
		dependencies_.push_back(
				Dependency{.predecessor = predecessor, .successor = successor});
	}

	[[nodiscard]] auto build_forward(std::size_t begin,
	                                 std::size_t coefficient_count)
			-> std::expected<Subgraph, PlanFailure> {
		auto const score = work_score(PlanOperation::Forward, coefficient_count);
		if (!score) {
			return std::unexpected(score.error());
		}
		if (*score <= forward_serial_work_cutoff) {
			auto const transforms =
					planned_transform_counts(PlanOperation::Forward, coefficient_count);
			auto const fft_length =
					max_fft_length(PlanOperation::Forward, coefficient_count);
			if (!transforms) {
				return std::unexpected(transforms.error());
			}
			if (!fft_length) {
				return std::unexpected(fft_length.error());
			}
			auto const slots = lane_scalar_slots(PlanOperation::Forward, *fft_length);
			if (!slots) {
				return std::unexpected(slots.error());
			}
			auto const node = append_node(
					NodeKind::ForwardSerial,
					CoefficientRange{.begin = begin, .count = coefficient_count},
					*fft_length, coefficient_count, coefficient_count, *score,
					*transforms, *slots);
			if (!node) {
				return std::unexpected(node.error());
			}
			return Subgraph{.entry = *node, .terminal = *node};
		}

		auto const lower_count = coefficient_count / 2;
		auto const upper_count = coefficient_count - lower_count;
		auto const upper_begin = checked_add(begin, lower_count);
		if (!upper_begin) {
			return std::unexpected(upper_begin.error());
		}
		auto const left = build_forward(begin, lower_count);
		if (!left) {
			return std::unexpected(left.error());
		}
		auto const right = build_forward(*upper_begin, upper_count);
		if (!right) {
			return std::unexpected(right.error());
		}
		auto const join = append_node(
				NodeKind::ForwardJoin,
				CoefficientRange{.begin = begin, .count = coefficient_count}, 0, 0, 0,
				0, TransformCounts{}, 0);
		if (!join) {
			return std::unexpected(join.error());
		}
		auto const transform_size = checked_bit_ceil(coefficient_count);
		if (!transform_size) {
			return std::unexpected(transform_size.error());
		}
		auto const merge_work =
				kernel_units(*transform_size, coefficient_count, coefficient_count);
		auto const slots =
				lane_scalar_slots(PlanOperation::Forward, *transform_size);
		if (!merge_work) {
			return std::unexpected(merge_work.error());
		}
		if (!slots) {
			return std::unexpected(slots.error());
		}
		auto const merge = append_node(
				NodeKind::ForwardMerge,
				CoefficientRange{.begin = begin, .count = coefficient_count},
				*transform_size, coefficient_count, coefficient_count, *merge_work,
				TransformCounts{.forward = 4, .inverse = 2}, *slots);
		if (!merge) {
			return std::unexpected(merge.error());
		}
		append_dependency(left->terminal, *join);
		append_dependency(right->terminal, *join);
		append_dependency(*join, *merge);
		return Subgraph{.entry = left->entry, .terminal = *merge};
	}

	[[nodiscard]] auto build_inverse(std::size_t begin,
	                                 std::size_t coefficient_count,
	                                 bool omit_root_output)
			-> std::expected<Subgraph, PlanFailure> {
		auto const local_operation =
				omit_root_output ? PlanOperation::Gamma : PlanOperation::Inverse;
		auto const score = work_score(local_operation, coefficient_count);
		if (!score) {
			return std::unexpected(score.error());
		}
		if (*score <= serial_cutoff(local_operation)) {
			auto const transforms =
					planned_transform_counts(local_operation, coefficient_count);
			auto const fft_length =
					max_fft_length(local_operation, coefficient_count);
			if (!transforms) {
				return std::unexpected(transforms.error());
			}
			if (!fft_length) {
				return std::unexpected(fft_length.error());
			}
			auto const slots = lane_scalar_slots(local_operation, *fft_length);
			if (!slots) {
				return std::unexpected(slots.error());
			}
			auto const node = append_node(
					omit_root_output ? NodeKind::GammaSerial : NodeKind::InverseSerial,
					CoefficientRange{.begin = begin, .count = coefficient_count},
					*fft_length, coefficient_count, coefficient_count, *score,
					*transforms, *slots);
			if (!node) {
				return std::unexpected(node.error());
			}
			return Subgraph{.entry = *node, .terminal = *node};
		}

		auto const lower_count = coefficient_count / 2;
		auto const upper_count = coefficient_count - lower_count;
		auto const upper = build_inverse(begin, upper_count, false);
		if (!upper) {
			return std::unexpected(upper.error());
		}
		auto midpoint_extent = checked_add(coefficient_count, upper_count);
		if (!midpoint_extent) {
			return std::unexpected(midpoint_extent.error());
		}
		--*midpoint_extent;
		auto const midpoint_size = checked_bit_ceil(*midpoint_extent);
		if (!midpoint_size) {
			return std::unexpected(midpoint_size.error());
		}
		auto const midpoint_work =
				kernel_units(*midpoint_size, lower_count, lower_count);
		auto const midpoint_slots =
				lane_scalar_slots(PlanOperation::Inverse, *midpoint_size);
		if (!midpoint_work) {
			return std::unexpected(midpoint_work.error());
		}
		if (!midpoint_slots) {
			return std::unexpected(midpoint_slots.error());
		}
		auto const midpoint = append_node(
				NodeKind::InverseMidpoint,
				CoefficientRange{.begin = begin, .count = coefficient_count},
				*midpoint_size, lower_count, lower_count, *midpoint_work,
				TransformCounts{.forward = 4, .inverse = 2}, *midpoint_slots);
		if (!midpoint) {
			return std::unexpected(midpoint.error());
		}
		auto const dispatch = append_node(
				NodeKind::InverseLowerDispatch,
				CoefficientRange{.begin = begin, .count = coefficient_count}, 0, 0, 0,
				0, TransformCounts{}, 0);
		if (!dispatch) {
			return std::unexpected(dispatch.error());
		}

		auto const lower_begin = checked_add(begin, upper_count);
		if (!lower_begin) {
			return std::unexpected(lower_begin.error());
		}
		auto const lower = build_inverse(*lower_begin, lower_count, false);
		if (!lower) {
			return std::unexpected(lower.error());
		}
		append_dependency(upper->terminal, *midpoint);
		append_dependency(*midpoint, *dispatch);
		append_dependency(*midpoint, lower->entry);
		if (omit_root_output) {
			return Subgraph{.entry = upper->entry, .terminal = lower->terminal};
		}

		auto const output_size = checked_bit_ceil(coefficient_count);
		if (!output_size) {
			return std::unexpected(output_size.error());
		}
		auto const output_work =
				kernel_units(*output_size, coefficient_count, coefficient_count);
		auto const output_slots =
				lane_scalar_slots(PlanOperation::Inverse, *output_size);
		if (!output_work) {
			return std::unexpected(output_work.error());
		}
		if (!output_slots) {
			return std::unexpected(output_slots.error());
		}
		auto const output = append_node(
				NodeKind::InverseOutput,
				CoefficientRange{.begin = begin, .count = coefficient_count},
				*output_size, coefficient_count, coefficient_count, *output_work,
				TransformCounts{.forward = 4, .inverse = 2}, *output_slots);
		if (!output) {
			return std::unexpected(output.error());
		}
		append_dependency(lower->terminal, *output);
		return Subgraph{.entry = upper->entry, .terminal = *output};
	}

	[[nodiscard]] auto validate_evidence(std::size_t expected_work,
	                                     TransformCounts expected_transforms)
			const noexcept -> std::expected<void, PlanFailure> {
		auto work = std::size_t{};
		auto transforms = TransformCounts{};
		for (auto const& node : nodes_) {
			auto const next_work = checked_add(work, node.modeled_work);
			auto const next_transforms =
					add_transform_counts(transforms, node.transforms);
			if (!next_work) {
				return std::unexpected(next_work.error());
			}
			if (!next_transforms) {
				return std::unexpected(next_transforms.error());
			}
			work = *next_work;
			transforms = *next_transforms;
		}
		if (work != expected_work || transforms != expected_transforms) {
			return std::unexpected(PlanFailure::ArithmeticOverflow);
		}
		return {};
	}

	std::vector<PlanNode> nodes_;
	std::vector<Dependency> dependencies_;
	std::array<std::unordered_map<std::size_t, std::size_t>, 3> work_scores_;
	std::size_t work_score_evaluations_{};
};

}  // namespace implementation

[[nodiscard]] inline auto make_forward_plan(std::size_t coefficient_count,
                                            int b_offset,
                                            std::size_t scalar_bytes,
                                            PlanLimits limits = {},
                                            std::size_t source_slots = 0)
		-> std::expected<NlftPlan, PlanFailure> {
	if (source_slots == 0) {
		source_slots = coefficient_count;
	}
	return implementation::PlanBuilder::make(PlanOperation::Forward,
	                                         coefficient_count, 0, b_offset,
	                                         scalar_bytes, limits, source_slots);
}

[[nodiscard]] inline auto make_inverse_plan(std::size_t coefficient_count,
                                            int a_offset,
                                            int b_offset,
                                            std::size_t scalar_bytes,
                                            PlanLimits limits = {})
		-> std::expected<NlftPlan, PlanFailure> {
	return implementation::PlanBuilder::make(
			PlanOperation::Inverse, coefficient_count, a_offset, b_offset,
			scalar_bytes, limits, coefficient_count);
}

[[nodiscard]] inline auto make_gamma_plan(std::size_t coefficient_count,
                                          int a_offset,
                                          int b_offset,
                                          std::size_t scalar_bytes,
                                          PlanLimits limits = {})
		-> std::expected<NlftPlan, PlanFailure> {
	return implementation::PlanBuilder::make(
			PlanOperation::Gamma, coefficient_count, a_offset, b_offset, scalar_bytes,
			limits, coefficient_count);
}

}  // namespace qsp_tools::nlft::details
/** @endcond */
