#include "detail/nlft_graph.hpp"
#include "detail/nlft_plan.hpp"
#include "detail/nlft_workspace.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <expected>
#include <limits>
#include <new>
#include <optional>
#include <ranges>
#include <span>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace qsp_tools::nlft::details {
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

auto make_forward_plan(std::size_t coefficient_count,
                       int b_offset,
                       std::size_t scalar_bytes,
                       PlanLimits limits,
                       std::size_t source_slots)
		-> std::expected<NlftPlan, PlanFailure> {
	if (source_slots == 0) {
		source_slots = coefficient_count;
	}
	return implementation::PlanBuilder::make(PlanOperation::Forward,
	                                         coefficient_count, 0, b_offset,
	                                         scalar_bytes, limits, source_slots);
}

auto make_inverse_plan(std::size_t coefficient_count,
                       int a_offset,
                       int b_offset,
                       std::size_t scalar_bytes,
                       PlanLimits limits)
		-> std::expected<NlftPlan, PlanFailure> {
	return implementation::PlanBuilder::make(
			PlanOperation::Inverse, coefficient_count, a_offset, b_offset,
			scalar_bytes, limits, coefficient_count);
}

auto make_gamma_plan(std::size_t coefficient_count,
                     int a_offset,
                     int b_offset,
                     std::size_t scalar_bytes,
                     PlanLimits limits)
		-> std::expected<NlftPlan, PlanFailure> {
	return implementation::PlanBuilder::make(
			PlanOperation::Gamma, coefficient_count, a_offset, b_offset, scalar_bytes,
			limits, coefficient_count);
}

namespace nlft_workspace_implementation {

auto classify_current_exception() noexcept -> NlftWorkspaceFailureKind {
	try {
		throw;
	} catch (std::bad_alloc const&) {
		return NlftWorkspaceFailureKind::AllocationFailure;
	} catch (std::length_error const&) {
		return NlftWorkspaceFailureKind::ResourceOverflow;
	} catch (...) {
		return NlftWorkspaceFailureKind::BackendFailure;
	}
}

}  // namespace nlft_workspace_implementation

namespace nlft_graph_implementation {

auto map_current_exception() noexcept -> Error {
	return map_infrastructure_failure(
			graph::implementation::classify_current_exception().kind);
}

auto PlanNodeIndex::create(std::span<PlanNode const> nodes) -> PlanNodeIndex {
	auto entries = Entries{};
	entries.reserve(nodes.size());
	std::ranges::for_each(nodes, [&entries](PlanNode node) {
		entries.emplace(Key{.kind = node.kind,
		                    .begin = node.coefficients.begin,
		                    .count = node.coefficients.count},
		                node);
	});
	return PlanNodeIndex{std::move(entries)};
}

auto PlanNodeIndex::find(NodeKind kind,
                         std::size_t begin,
                         std::size_t count) const noexcept -> PlanNode const* {
	auto const found =
			entries_.find(Key{.kind = kind, .begin = begin, .count = count});
	return found == entries_.end() ? nullptr : &found->second;
}

auto PlanNodeIndex::full_inverse_endpoints(std::size_t begin,
                                           std::size_t count) const noexcept
		-> std::optional<FullInverseEndpoints> {
	if (auto const* serial = find(NodeKind::InverseSerial, begin, count);
	    serial != nullptr) {
		return FullInverseEndpoints{.entry = serial, .terminal = serial};
	}
	if (count < 2U) {
		return std::nullopt;
	}
	auto const upper_count = count - count / 2U;
	auto const upper = full_inverse_endpoints(begin, upper_count);
	auto const* output = find(NodeKind::InverseOutput, begin, count);
	if (!upper || output == nullptr) {
		return std::nullopt;
	}
	return FullInverseEndpoints{.entry = upper->entry, .terminal = output};
}

auto PlanNodePlacement::create(NlftPlan const& plan,
                               graph::StageId stage,
                               std::size_t base)
		-> std::expected<PlanNodePlacement, Error> {
	if (plan.nodes().empty()) {
		return std::unexpected(Error::InvalidInput);
	}
	auto const maximum = std::ranges::max(plan.nodes(), {}, &PlanNode::ordinal);
	if (maximum.ordinal > std::numeric_limits<std::size_t>::max() - base) {
		return std::unexpected(Error::ResourceLimit);
	}
	return PlanNodePlacement{stage, base, maximum.ordinal};
}

auto required_transform_lengths(std::size_t maximum)
		-> std::vector<std::size_t> {
	auto result = std::vector<std::size_t>{};
	if (maximum < 2U) {
		return result;
	}
	result.reserve(static_cast<std::size_t>(std::bit_width(maximum) - 1));
	for (auto length = std::size_t{2}; length <= maximum; length <<= 1U) {
		result.push_back(length);
		if (length == maximum) {
			break;
		}
	}
	return result;
}

auto lane_request(PlanNode const& node) -> NlftLaneRequest {
	auto const serial = node.kind == NodeKind::ForwardSerial ||
	                    node.kind == NodeKind::InverseSerial ||
	                    node.kind == NodeKind::GammaSerial;
	return {.maximum_transform_length = node.fft_length,
	        .required_transform_lengths =
	            serial ? required_transform_lengths(node.fft_length)
	            : node.fft_length == 0
	                ? std::vector<std::size_t>{}
	                : std::vector<std::size_t>{node.fft_length}};
}

}  // namespace nlft_graph_implementation
}  // namespace qsp_tools::nlft::details
