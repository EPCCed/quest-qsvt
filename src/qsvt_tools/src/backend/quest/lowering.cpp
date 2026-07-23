#include "detail/lowering.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <span>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace qsvt_tools::backend::quest::detail {
namespace {

[[nodiscard]] constexpr auto bank_index(OperandBank bank) noexcept
		-> std::size_t {
	return static_cast<std::size_t>(bank);
}

[[nodiscard]] auto checked_slice(OperandBank bank,
                                 std::size_t current_size,
                                 std::size_t append_count,
                                 std::size_t limit,
                                 std::size_t instruction,
                                 std::string_view gate)
		-> std::expected<Slice32, OperandBankOverflow> {
	auto const slice_limit =
			static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max());
	auto const size_overflow =
			append_count > std::numeric_limits<std::size_t>::max() - current_size;
	auto const slice_overflow =
			current_size > slice_limit ||
			append_count > slice_limit - std::min(current_size, slice_limit);
	auto const configured_overflow =
			current_size > limit ||
			append_count > limit - std::min(current_size, limit);
	if (size_overflow || slice_overflow || configured_overflow) {
		return std::unexpected(OperandBankOverflow{
				.bank = bank,
				.current_size = current_size,
				.append_count = append_count,
				.logical_instruction = instruction,
				.gate = gate,
		});
	}
	return Slice32{.offset = static_cast<std::uint32_t>(current_size),
	               .count = static_cast<std::uint32_t>(append_count)};
}

[[nodiscard]] auto retain_payload(circuit::detail::PayloadValue const& payload)
		-> PreparedPayloadHandle {
	return std::visit(
			[](auto const& handle) -> PreparedPayloadHandle { return handle; },
			payload);
}

struct OperandViews {
	std::span<circuit::Qubit const> targets;
	std::span<circuit::Control const> controls;
	std::span<double const> scalars;
	std::span<PreparedPayloadHandle const> payloads;
};

[[nodiscard]] auto operand_sizes(LoweredProgram const& program) noexcept
		-> std::array<std::size_t, 4> {
	return {program.targets.size(), program.controls.size(),
	        program.scalars.size(), program.payloads.size()};
}

[[nodiscard]] auto append_instruction(LoweredProgram& program,
                                      LoweringLimits const& limits,
                                      std::uint16_t gate_ordinal,
                                      gates::Orientation orientation,
                                      std::size_t instruction,
                                      std::string_view gate,
                                      OperandViews operands)
		-> std::expected<void, OperandBankOverflow> {
	auto const counts = std::array<std::size_t, 4>{
			operands.targets.size(), operands.controls.size(),
			operands.scalars.size(), operands.payloads.size()};
	auto const sizes = operand_sizes(program);
	auto slices = std::array<Slice32, 4>{};
	for (auto const bank : {OperandBank::targets, OperandBank::controls,
	                        OperandBank::scalars, OperandBank::payloads}) {
		auto const index = bank_index(bank);
		auto checked =
				checked_slice(bank, sizes[index], counts[index],
		                  limits.operand_limits[index], instruction, gate);
		if (!checked) {
			return std::unexpected(checked.error());
		}
		slices[index] = *checked;
	}

	program.targets.insert(program.targets.end(), operands.targets.begin(),
	                       operands.targets.end());
	program.controls.insert(program.controls.end(), operands.controls.begin(),
	                        operands.controls.end());
	program.scalars.insert(program.scalars.end(), operands.scalars.begin(),
	                       operands.scalars.end());
	program.payloads.insert(program.payloads.end(), operands.payloads.begin(),
	                        operands.payloads.end());
	program.instructions.push_back(LoweredInstruction{
			.gate_ordinal = gate_ordinal,
			.targets = slices[bank_index(OperandBank::targets)],
			.controls = slices[bank_index(OperandBank::controls)],
			.scalars = slices[bank_index(OperandBank::scalars)],
			.payloads = slices[bank_index(OperandBank::payloads)],
			.orientation = orientation,
	});
	return {};
}

class LoweringPolicy final {
 public:
	using error_type = LoweringError;

	explicit LoweringPolicy(LoweringLimits limits) noexcept : limits_(limits) {}

	[[nodiscard]] auto map_failure(
			circuit::detail::ExecutionFailureV1 const& failure) const
			-> LoweringError {
		return failure;
	}

	template <gates::UnitaryGate Gate>
	auto lower(circuit::detail::ExecutionEmissionV1 const& emission)
			-> std::expected<void, LoweringError> {
		return lowering_traits<Gate>::lower(*this, emission);
	}

	template <gates::UnitaryGate Gate>
	auto append(circuit::detail::ExecutionEmissionV1 const& emission)
			-> std::expected<void, LoweringError> {
		payload_scratch_.clear();
		payload_scratch_.reserve(emission.node.payload_indices.size());
		for (std::size_t index = 0; index < emission.node.payload_indices.size();
		     ++index) {
			auto payload = emission.view->payload(emission.cursor, index);
			if (!payload) {
				return std::unexpected(
						LoweringError{circuit::detail::ExecutionFailureV1{
								.code = circuit::detail::ExecutionFailureCodeV1::semantic,
								.semantic = payload.error(),
								.logical_instruction = emission.instruction,
								.gate = gates::gate_traits<Gate>::name,
						}});
			}
			payload_scratch_.push_back(retain_payload(payload->get()));
		}

		auto appended = append_instruction(
				program_, limits_, lowering_traits<Gate>::gate_ordinal,
				emission.orientation, emission.instruction,
				gates::gate_traits<Gate>::name,
				OperandViews{.targets = emission.targets,
		                 .controls = emission.controls,
		                 .scalars = emission.node.scalars,
		                 .payloads = payload_scratch_});
		if (!appended) {
			return std::unexpected(LoweringError{appended.error()});
		}
		return {};
	}

	[[nodiscard]] auto finish() && -> LoweredProgram {
		return std::move(program_);
	}

 private:
	LoweringLimits limits_;
	LoweredProgram program_;
	std::vector<PreparedPayloadHandle> payload_scratch_;
};

}  // namespace

auto lower_program_semantic_v1(circuit::detail::FrozenGraph const& graph,
                               LoweringLimits limits)
		-> std::expected<LoweredProgram, LoweringError> {
	auto policy = LoweringPolicy{limits};
	auto walked = circuit::detail::execution_walk_v1(
			graph, policy,
			circuit::detail::ExecutionWalkOptionsV1{
					.instruction_limit = limits.instruction_limit,
			});
	if (!walked) {
		return std::unexpected(walked.error());
	}
	return std::move(policy).finish();
}

auto lower_program(circuit::SemanticCircuitViewV1 const& view)
		-> std::expected<LoweredProgram, LoweringError> {
	auto const& graph = circuit::detail::SemanticCircuitViewAccessV1::graph(view);
	auto lowered = lower_program_semantic_v1(graph, LoweringLimits{});
	if (lowered) {
		lowered->required_qubits = graph.shape().qubits;
	}
	return lowered;
}

namespace testing {

auto retain_traversal_failure(TraversalLoweringError failure) noexcept
		-> LoweringError {
	return failure;
}

auto probe_checked_slice(OperandBank bank,
                         std::size_t current_size,
                         std::size_t append_count,
                         std::size_t limit,
                         std::size_t instruction,
                         std::string_view gate)
		-> std::expected<Slice32, OperandBankOverflow> {
	return checked_slice(bank, current_size, append_count, limit, instruction,
	                     gate);
}

auto probe_atomic_operand_append(OperandBank failing_bank)
		-> AtomicOperandAppendProbe {
	auto program = LoweredProgram{};
	program.targets.assign(2U, circuit::Qubit{});
	program.controls.assign(2U, circuit::Control{});
	program.scalars.assign(2U, 0.0);
	program.payloads.assign(2U, circuit::UnitaryHandle{});
	auto const targets = std::array<circuit::Qubit, 3>{};
	auto const controls = std::array<circuit::Control, 3>{};
	auto const scalars = std::array<double, 3>{};
	auto const payloads = std::array<PreparedPayloadHandle, 3>{
			circuit::UnitaryHandle{}, circuit::UnitaryHandle{},
			circuit::UnitaryHandle{}};
	auto limits = LoweringLimits{};
	limits.operand_limits[bank_index(failing_bank)] = 4U;
	auto before = operand_sizes(program);
	auto result = append_instruction(
			program, limits, 0U, gates::Orientation::forward, 7U, "probe_gate",
			OperandViews{.targets = targets,
	                 .controls = controls,
	                 .scalars = scalars,
	                 .payloads = payloads});
	return AtomicOperandAppendProbe{
			.result = std::move(result),
			.before = before,
			.after = operand_sizes(program),
			.instructions_before = 0U,
			.instructions_after = program.instructions.size(),
	};
}

}  // namespace testing

}  // namespace qsvt_tools::backend::quest::detail
