#include <backend/quest_executor.hpp>

#include "detail/apply_instruction.hpp"
#include "detail/execution_context.hpp"
#include "detail/lowering.hpp"
#include "detail/planning.hpp"
#include "detail/preparation_transaction.hpp"
#include "detail/prepared_stats.hpp"
#include "detail/prepared_stats_layout.hpp"
#include "detail/prepared_storage.hpp"

#include <circuit/numeric_environment.hpp>

#include <fmt/format.h>
#include <fmt/ranges.h>

#include <boost/mp11/algorithm.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <climits>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <memory>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace qsvt_tools::backend::quest {
namespace detail {

struct PreparationActivity final {
	std::size_t storage_blocks{};
	std::size_t native_matrix_compilations{};
};

auto QuestExecutionApi::apply(Qureg qureg, NativeCall const& call)
		-> std::expected<void, NativeError> {
	if (isQuESTEnvInit() == 0) {
		return std::unexpected(
				NativeError{.code = NativeErrorCode::environment_inactive,
		                .operation = NativeOperation::apply,
		                .resource = NativeResourceKind::none});
	}
	std::visit(
			[&](auto const& request) {
				using Call = std::remove_cvref_t<decltype(request)>;
				assert(request.controls.size() == request.states.size());
				if constexpr (std::same_as<Call, NativePrimitiveCall>) {
					switch (request.primitive) {
						case NativePrimitive::pauli_x:
						case NativePrimitive::pauli_y:
						case NativePrimitive::pauli_z:
						case NativePrimitive::phase_s: {
							assert(request.targets.size() == 1U);
							auto const target = request.targets.front();
							if (request.controls.empty()) {
								switch (request.primitive) {
									case NativePrimitive::pauli_x:
										applyPauliX(qureg, target);
										break;
									case NativePrimitive::pauli_y:
										applyPauliY(qureg, target);
										break;
									case NativePrimitive::pauli_z:
										applyPauliZ(qureg, target);
										break;
									case NativePrimitive::phase_s:
										applyS(qureg, target);
										break;
									default:
										std::unreachable();
								}
								break;
							}
							auto const count = static_cast<int>(request.controls.size());
							switch (request.primitive) {
								case NativePrimitive::pauli_x:
									applyMultiStateControlledPauliX(
											qureg, request.controls.data(), request.states.data(),
											count, target);
									break;
								case NativePrimitive::pauli_y:
									applyMultiStateControlledPauliY(
											qureg, request.controls.data(), request.states.data(),
											count, target);
									break;
								case NativePrimitive::pauli_z:
									applyMultiStateControlledPauliZ(
											qureg, request.controls.data(), request.states.data(),
											count, target);
									break;
								case NativePrimitive::phase_s:
									applyMultiStateControlledS(qureg, request.controls.data(),
							                               request.states.data(), count,
							                               target);
									break;
								default:
									std::unreachable();
							}
							break;
						}
						case NativePrimitive::swap:
							assert(request.targets.size() == 2U);
							if (request.controls.empty()) {
								applySwap(qureg, request.targets[0], request.targets[1]);
							} else {
								applyMultiStateControlledSwap(
										qureg, request.controls.data(), request.states.data(),
										static_cast<int>(request.controls.size()),
										request.targets[0], request.targets[1]);
							}
							break;
						case NativePrimitive::phase_gadget:
							if (request.controls.empty()) {
								applyPhaseGadget(qureg, request.targets.data(),
						                     static_cast<int>(request.targets.size()),
						                     request.angle);
							} else {
								applyMultiStateControlledPhaseGadget(
										qureg, request.controls.data(), request.states.data(),
										static_cast<int>(request.controls.size()),
										request.targets.data(),
										static_cast<int>(request.targets.size()), request.angle);
							}
							break;
						case NativePrimitive::pauli_string:
							if (request.controls.empty()) {
								applyPauliStr(qureg, request.pauli);
							} else {
								applyMultiStateControlledPauliStr(
										qureg, request.controls.data(), request.states.data(),
										static_cast<int>(request.controls.size()), request.pauli);
							}
							break;
						case NativePrimitive::pauli_gadget:
							if (request.controls.empty()) {
								applyPauliGadget(qureg, request.pauli, request.angle);
							} else {
								applyMultiStateControlledPauliGadget(
										qureg, request.controls.data(), request.states.data(),
										static_cast<int>(request.controls.size()), request.pauli,
										request.angle);
							}
							break;
					}
				} else if constexpr (std::same_as<Call, NativeCompMatr1Call>) {
					assert(request.targets.size() == 1U);
					if (request.controls.empty()) {
						applyCompMatr1(qureg, request.targets.front(), request.matrix);
					} else {
						applyMultiStateControlledCompMatr1(
								qureg, request.controls.data(), request.states.data(),
								static_cast<int>(request.controls.size()),
								request.targets.front(), request.matrix);
					}
				} else if constexpr (std::same_as<Call, NativeCompMatr2Call>) {
					assert(request.targets.size() == 2U);
					if (request.controls.empty()) {
						applyCompMatr2(qureg, request.targets[0], request.targets[1],
				                   request.matrix);
					} else {
						applyMultiStateControlledCompMatr2(
								qureg, request.controls.data(), request.states.data(),
								static_cast<int>(request.controls.size()), request.targets[0],
								request.targets[1], request.matrix);
					}
				} else if constexpr (std::same_as<Call, NativeDiagMatr1Call>) {
					if (request.controls.empty()) {
						applyDiagMatr1(qureg, request.target, request.matrix);
					} else {
						applyMultiStateControlledDiagMatr1(
								qureg, request.controls.data(), request.states.data(),
								static_cast<int>(request.controls.size()), request.target,
								request.matrix);
					}
				} else if constexpr (std::same_as<Call, NativeDiagMatrCall>) {
					if (request.controls.empty()) {
						applyDiagMatr(qureg, request.targets.data(),
				                  static_cast<int>(request.targets.size()),
				                  request.matrix.get());
					} else {
						applyMultiStateControlledDiagMatr(
								qureg, request.controls.data(), request.states.data(),
								static_cast<int>(request.controls.size()),
								request.targets.data(),
								static_cast<int>(request.targets.size()), request.matrix.get());
					}
				} else {
					static_assert(!sizeof(Call), "unsupported native execution call");
				}
			},
			call);
	return {};
}

auto QuestExecutionApi::apply_dense(Qureg qureg,
                                    std::span<int> targets,
                                    std::span<int> controls,
                                    std::span<int> states,
                                    CompMatr const& matrix)
		-> std::expected<void, NativeError> {
	if (isQuESTEnvInit() == 0) {
		return std::unexpected(
				NativeError{.code = NativeErrorCode::environment_inactive,
		                .operation = NativeOperation::apply,
		                .resource = NativeResourceKind::none});
	}
	assert(!targets.empty());
	assert(controls.size() == states.size());
	if (controls.empty()) {
		applyCompMatr(qureg, targets.data(), static_cast<int>(targets.size()),
		              matrix);
		return {};
	}
	applyMultiStateControlledCompMatr(
			qureg, controls.data(), states.data(), static_cast<int>(controls.size()),
			targets.data(), static_cast<int>(targets.size()), matrix);
	return {};
}

namespace {

[[nodiscard]] constexpr auto name(detail::InstructionIssueCode value) noexcept
		-> std::string_view {
	switch (value) {
		case detail::InstructionIssueCode::invalid:
			return "invalid";
		case detail::InstructionIssueCode::size_overflow:
			return "size_overflow";
	}
	std::unreachable();
}

[[nodiscard]] constexpr auto name(detail::InstructionField value) noexcept
		-> std::string_view {
	switch (value) {
		case detail::InstructionField::ordinal:
			return "ordinal";
		case detail::InstructionField::targets:
			return "targets";
		case detail::InstructionField::controls:
			return "controls";
		case detail::InstructionField::scalars:
			return "scalars";
		case detail::InstructionField::payloads:
			return "payloads";
		case detail::InstructionField::qubit:
			return "qubit";
		case detail::InstructionField::control_state:
			return "control_state";
		case detail::InstructionField::overlap:
			return "overlap";
		case detail::InstructionField::matrix_dimension:
			return "matrix_dimension";
		case detail::InstructionField::pauli_mask:
			return "pauli_mask";
		case detail::InstructionField::prepared_value:
			return "prepared_value";
		case detail::InstructionField::numerical_proof:
			return "numerical_proof";
		case detail::InstructionField::projector_generation:
			return "projector_generation";
		case detail::InstructionField::coefficient:
			return "coefficient";
	}
	std::unreachable();
}

[[nodiscard]] constexpr auto name(detail::PayloadIssueCode value) noexcept
		-> std::string_view {
	switch (value) {
		case detail::PayloadIssueCode::null_handle:
			return "null_handle";
		case detail::PayloadIssueCode::numeric_environment_mismatch:
			return "numeric_environment_mismatch";
	}
	std::unreachable();
}

[[nodiscard]] constexpr auto name(detail::NativeErrorCode value) noexcept
		-> std::string_view {
	switch (value) {
		case detail::NativeErrorCode::environment_inactive:
			return "environment_inactive";
		case detail::NativeErrorCode::operation_failed:
			return "operation_failed";
	}
	std::unreachable();
}

[[nodiscard]] constexpr auto name(detail::NativeOperation value) noexcept
		-> std::string_view {
	switch (value) {
		case detail::NativeOperation::create:
			return "create";
		case detail::NativeOperation::write:
			return "write";
		case detail::NativeOperation::sync:
			return "sync";
		case detail::NativeOperation::apply:
			return "apply";
		case detail::NativeOperation::probability:
			return "probability";
		case detail::NativeOperation::scale:
			return "scale";
	}
	std::unreachable();
}

[[nodiscard]] constexpr auto name(detail::NativeResourceKind value) noexcept
		-> std::string_view {
	switch (value) {
		case detail::NativeResourceKind::none:
			return "none";
		case detail::NativeResourceKind::dense:
			return "dense";
		case detail::NativeResourceKind::diagonal:
			return "diagonal";
	}
	std::unreachable();
}

[[nodiscard]] constexpr auto name(detail::NativeCacheIssueCode value) noexcept
		-> std::string_view {
	switch (value) {
		case detail::NativeCacheIssueCode::size_overflow:
			return "size_overflow";
		case detail::NativeCacheIssueCode::plan_exhausted:
			return "plan_exhausted";
	}
	std::unreachable();
}

[[nodiscard]] constexpr auto name(detail::NativeCacheBank value) noexcept
		-> std::string_view {
	switch (value) {
		case detail::NativeCacheBank::dense:
			return "dense";
		case detail::NativeCacheBank::diagonal:
			return "diagonal";
		case detail::NativeCacheBank::lookup:
			return "lookup";
	}
	std::unreachable();
}

[[nodiscard]] constexpr auto name(detail::ScratchIssueCode value) noexcept
		-> std::string_view {
	switch (value) {
		case detail::ScratchIssueCode::size_overflow:
			return "size_overflow";
		case detail::ScratchIssueCode::plan_inconsistent:
			return "plan_inconsistent";
	}
	std::unreachable();
}

[[nodiscard]] constexpr auto name(detail::ScratchField value) noexcept
		-> std::string_view {
	switch (value) {
		case detail::ScratchField::instruction:
			return "instruction";
		case detail::ScratchField::arity:
			return "arity";
		case detail::ScratchField::projector_payload:
			return "projector_payload";
		case detail::ScratchField::matrix_dimension:
			return "matrix_dimension";
		case detail::ScratchField::matrix_elements:
			return "matrix_elements";
		case detail::ScratchField::element_bytes:
			return "element_bytes";
		case detail::ScratchField::resident_bytes:
			return "resident_bytes";
		case detail::ScratchField::entries:
			return "entries";
		case detail::ScratchField::generation:
			return "generation";
		case detail::ScratchField::qubit_value:
			return "qubit_value";
		case detail::ScratchField::coordinate_basis:
			return "coordinate_basis";
		case detail::ScratchField::coordinate_controls:
			return "coordinate_controls";
		case detail::ScratchField::coordinate_states:
			return "coordinate_states";
		case detail::ScratchField::coordinate_workspace:
			return "coordinate_workspace";
		case detail::ScratchField::coordinate_cover_entries:
			return "coordinate_cover_entries";
		case detail::ScratchField::coordinate_cover_cubes:
			return "coordinate_cover_cubes";
	}
	std::unreachable();
}

[[nodiscard]] constexpr auto name(detail::OperandBank value) noexcept
		-> std::string_view {
	switch (value) {
		case detail::OperandBank::targets:
			return "targets";
		case detail::OperandBank::controls:
			return "controls";
		case detail::OperandBank::scalars:
			return "scalars";
		case detail::OperandBank::payloads:
			return "payloads";
	}
	std::unreachable();
}

[[nodiscard]] constexpr auto name(
		circuit::detail::ExecutionFailureCode value) noexcept -> std::string_view {
	switch (value) {
		case circuit::detail::ExecutionFailureCode::semantic:
			return "semantic";
		case circuit::detail::ExecutionFailureCode::cycle:
			return "cycle";
		case circuit::detail::ExecutionFailureCode::shift_overflow:
			return "shift_overflow";
		case circuit::detail::ExecutionFailureCode::qubit_out_of_range:
			return "qubit_out_of_range";
		case circuit::detail::ExecutionFailureCode::control_conflict:
			return "control_conflict";
		case circuit::detail::ExecutionFailureCode::control_target_overlap:
			return "control_target_overlap";
		case circuit::detail::ExecutionFailureCode::instruction_overflow:
			return "instruction_overflow";
	}
	std::unreachable();
}

[[nodiscard]] constexpr auto name(
		circuit::detail::SemanticFailureCode value) noexcept -> std::string_view {
	switch (value) {
		case circuit::detail::SemanticFailureCode::null_segment:
			return "null_segment";
		case circuit::detail::SemanticFailureCode::invalid_root:
			return "invalid_root";
		case circuit::detail::SemanticFailureCode::invalid_node:
			return "invalid_node";
		case circuit::detail::SemanticFailureCode::invalid_import_slot:
			return "invalid_import_slot";
		case circuit::detail::SemanticFailureCode::invalid_slice:
			return "invalid_slice";
		case circuit::detail::SemanticFailureCode::invalid_gate_ordinal:
			return "invalid_gate_ordinal";
		case circuit::detail::SemanticFailureCode::invalid_payload_index:
			return "invalid_payload_index";
		case circuit::detail::SemanticFailureCode::invalid_child_index:
			return "invalid_child_index";
		case circuit::detail::SemanticFailureCode::invalid_node_kind:
			return "invalid_node_kind";
	}
	std::unreachable();
}

[[nodiscard]] constexpr auto name(circuit::detail::SemanticField value) noexcept
		-> std::string_view {
	switch (value) {
		case circuit::detail::SemanticField::none:
			return "none";
		case circuit::detail::SemanticField::targets:
			return "targets";
		case circuit::detail::SemanticField::scalars:
			return "scalars";
		case circuit::detail::SemanticField::payload_indices:
			return "payload_indices";
		case circuit::detail::SemanticField::edges:
			return "edges";
		case circuit::detail::SemanticField::controls:
			return "controls";
	}
	std::unreachable();
}

template <class Value, std::size_t Extent>
[[nodiscard]] auto format_context(std::array<Value, Extent> const& context,
                                  std::uint8_t requested_size) -> std::string {
	auto const active_size =
			std::min(static_cast<std::size_t>(requested_size), context.size());
	return fmt::format("[{}]",
	                   fmt::join(std::span{context}.first(active_size), ", "));
}

[[nodiscard]] auto production_native_plan(
		void*,
		ValidatedLoweredProgram const& program)
		-> std::expected<NativeCachePlan, NativeCachePlanError> {
	return plan_native_cache(program);
}

[[nodiscard]] auto production_scratch_plan(
		void*,
		ValidatedLoweredProgram const& program)
		-> std::expected<ScratchPlan, ScratchIssue> {
	return plan_structured_scratch(program);
}

struct ObservedPlanners final {
	ProgramPlannerFunctions selected;
	PreparationObserverRef observer;
	bool entered{};

	void enter() noexcept {
		if (!entered) {
			observer.enter(PreparationStage::planning);
			entered = true;
		}
	}

	[[nodiscard]] auto functions() noexcept -> ProgramPlannerFunctions {
		return {
				.context = this,
				.native_cache = [](void* context,
		                       ValidatedLoweredProgram const& program)
						-> std::expected<NativeCachePlan, NativeCachePlanError> {
					auto& self = *static_cast<ObservedPlanners*>(context);
					self.enter();
					return self.selected.native_cache(self.selected.context, program);
				},
				.structured_scratch = [](void* context,
		                             ValidatedLoweredProgram const& program)
						-> std::expected<ScratchPlan, ScratchIssue> {
					auto& self = *static_cast<ObservedPlanners*>(context);
					self.enter();
					return self.selected.structured_scratch(self.selected.context,
			                                            program);
				},
		};
	}
};

[[nodiscard]] auto selected_planners(ProgramPlannerFunctions const& injected)
		-> ProgramPlannerFunctions {
	auto const has_native = injected.native_cache != nullptr;
	[[maybe_unused]] auto const has_scratch = injected.structured_scratch != nullptr;
	assert(has_native == has_scratch);
	if (has_native) {
		return injected;
	}
	return {
			.context = nullptr,
			.native_cache = &production_native_plan,
			.structured_scratch = &production_scratch_plan,
	};
}

template <class... Value>
[[nodiscard]] auto instruction_issue(InstructionIssueCode code,
                                     InstructionField field,
                                     std::size_t instruction,
                                     Value... values) noexcept
		-> InstructionIssue {
	static_assert(sizeof...(Value) <= 4U);
	auto context = std::array<std::uint64_t, 4>{};
	auto const supplied = std::array<std::uint64_t, sizeof...(Value)>{
			static_cast<std::uint64_t>(values)...};
	std::ranges::copy(supplied, context.begin());
	return InstructionIssue{
			.code = code,
			.field = field,
			.instruction_index = instruction,
			.context = context,
			.context_size = static_cast<std::uint8_t>(supplied.size())};
}

[[nodiscard]] auto proof_context(InstructionView const& view,
                                 PreparationContext const& context,
                                 ApplicationKey key = {}) noexcept
		-> ProofContext {
	return ProofContext{.fingerprint = context.fingerprint,
	                    .epsilon = context.epsilon,
	                    .instruction_index = view.instruction_index,
	                    .application = key};
}

[[nodiscard]] auto proof_failure(std::size_t instruction,
                                 ProofIssue const& issue) noexcept
		-> InstructionIssue {
	return instruction_issue(issue.code == ProofIssueCode::size_overflow
	                             ? InstructionIssueCode::size_overflow
	                             : InstructionIssueCode::invalid,
	                         InstructionField::numerical_proof, instruction,
	                         static_cast<std::uint8_t>(issue.code),
	                         static_cast<std::uint8_t>(issue.field));
}

[[nodiscard]] auto proof_failure(InstructionView const& view,
                                 ProofIssue const& issue) noexcept
		-> InstructionIssue {
	return proof_failure(view.instruction_index, issue);
}

[[nodiscard]] auto prepared_value_failure(std::size_t instruction,
                                          PreparedValueIssue issue) noexcept
		-> InstructionIssue {
	return instruction_issue(InstructionIssueCode::invalid,
	                         InstructionField::prepared_value, instruction,
	                         static_cast<std::uint8_t>(issue));
}

[[nodiscard]] auto prepared_value_failure(InstructionView const& view,
                                          PreparedValueIssue issue) noexcept
		-> InstructionIssue {
	return prepared_value_failure(view.instruction_index, issue);
}

[[nodiscard]] auto instruction_application_key(
		InstructionView const& view,
		PreparationContext& context) noexcept -> ApplicationKey {
	auto const& instruction = view.instruction.get();
	constexpr auto pauli_string_ordinal = static_cast<std::uint16_t>(
			boost::mp11::mp_find<gates::gate_registry, gates::PauliString>::value);
	constexpr auto pauli_gadget_ordinal = static_cast<std::uint16_t>(
			boost::mp11::mp_find<gates::gate_registry, gates::PauliGadget>::value);
	if (instruction.gate_ordinal == pauli_string_ordinal ||
	    instruction.gate_ordinal == pauli_gadget_ordinal) {
		auto const& handle = std::get<circuit::PauliHandle>(view.payloads[0]);
		return PauliApplicationKey{
				.content = context.cache.content_id(handle),
				.normalized_phase = view.scalars.empty()
		                            ? 0U
		                            : normalized_parameter_bits(view.scalars[0]),
				.orientation = instruction.orientation,
				.mode = instruction.gate_ordinal == pauli_string_ordinal
		                ? PauliApplicationMode::string
		                : PauliApplicationMode::gadget,
		};
	}
	auto key = InlineApplicationKey{
			.gate_ordinal = instruction.gate_ordinal,
			.orientation = instruction.orientation,
			.parameter_count = static_cast<std::uint8_t>(view.scalars.size()),
	};
	assert(view.scalars.size() <= key.normalized_parameters.size());
	std::ranges::transform(view.scalars, key.normalized_parameters.begin(),
	                       &normalized_parameter_bits);
	return key;
}

template <class Gate>
[[nodiscard]] consteval auto dense_mix_profile() -> DenseMixProfile {
	if constexpr (std::same_as<Gate, gates::GQSVTRotation> ||
	              std::same_as<Gate, gates::PauliX> ||
	              std::same_as<Gate, gates::PauliY> ||
	              std::same_as<Gate, gates::Hadamard> ||
	              std::same_as<Gate, gates::RotateX> ||
	              std::same_as<Gate, gates::RotateY> ||
	              std::same_as<Gate, gates::AxisRotation>) {
		return DenseMixProfile::one;
	} else if constexpr (std::same_as<Gate, gates::SqrtSwap>) {
		return DenseMixProfile::two;
	} else if constexpr (std::same_as<Gate, gates::DenseUnitary> ||
	                     std::same_as<Gate, gates::ProjectorPhase> ||
	                     std::same_as<Gate, gates::ProjectorReflection>) {
		return DenseMixProfile::dynamic;
	} else {
		return DenseMixProfile::none;
	}
}

[[nodiscard]] auto exact_phase_flip() noexcept -> PreparedDiagMatr1 {
	auto value = PreparedDiagMatr1{};
	value.matrix.numQubits = 1;
	value.matrix.numElems = 2;
	value.matrix.elems[0] = qcomp{1.0, 0.0};
	value.matrix.elems[1] = qcomp{-1.0, 0.0};
	return value;
}

[[nodiscard]] auto prove_coordinate(DecodedCoordinateProjector const& decoded,
                                    std::span<CoordinateCube const> cover,
                                    ProofContext const& context)
		-> std::expected<void, ProofIssue> {
	auto const identity = qcomp{1.0, 0.0};
	auto const selected = decoded.values.baseline * decoded.values.relative;
	auto certify = [&](qcomp zero, qcomp one) -> std::expected<void, ProofIssue> {
		auto const candidate = PreparedDiagMatr1{.matrix = make_diag1(zero, one)};
		if (auto proof = prove_inline(candidate, context); !proof) {
			return std::unexpected(proof.error());
		}
		return {};
	};
	if (cover.empty()) {
		return decoded.values.baseline == identity
		           ? std::expected<void, ProofIssue>{}
		           : certify(decoded.values.baseline, decoded.values.baseline);
	}
	if (cover.size() == 1U && cover.front().fixed_mask == 0U) {
		return selected == identity ? std::expected<void, ProofIssue>{}
		                            : certify(selected, selected);
	}
	if (cover.size() == 1U && std::has_single_bit(cover.front().fixed_mask)) {
		if (decoded.values.baseline == identity && selected == identity) {
			return {};
		}
		return (cover.front().fixed_bits & cover.front().fixed_mask) != 0U
		           ? certify(decoded.values.baseline, selected)
		           : certify(selected, decoded.values.baseline);
	}
	if (decoded.values.baseline != identity) {
		if (auto baseline =
		        certify(decoded.values.baseline, decoded.values.baseline);
		    !baseline) {
			return baseline;
		}
	}
	if (decoded.values.relative == identity) {
		return {};
	}
	auto needs_uniform = false;
	auto needs_selected_zero = false;
	auto needs_selected_one = false;
	auto const full_mask = decoded.dimension - 1U;
	for (auto const cube : cover) {
		if (cube.fixed_mask != full_mask) {
			needs_uniform = true;
		} else if ((cube.fixed_bits & 1U) == 0U) {
			needs_selected_zero = true;
		} else {
			needs_selected_one = true;
		}
	}
	if (needs_uniform) {
		if (auto uniform =
		        certify(decoded.values.relative, decoded.values.relative);
		    !uniform) {
			return uniform;
		}
	}
	if (needs_selected_zero) {
		if (auto zero = certify(decoded.values.relative, identity); !zero) {
			return zero;
		}
	}
	if (needs_selected_one) {
		if (auto one = certify(identity, decoded.values.relative); !one) {
			return one;
		}
	}
	return {};
}

[[nodiscard]] auto prove_structured(DecodedStructuredProjector const& decoded,
                                    ProofContext const& context)
		-> std::expected<UnitaryProof, ProofIssue> {
	return std::visit(
			[&](auto const& reference) -> std::expected<UnitaryProof, ProofIssue> {
				using Payload = std::remove_cvref_t<decltype(reference.get())>;
				if constexpr (std::same_as<Payload, circuit::IsometryPayload>) {
					return prove_isometry_projector(
							circuit::PayloadNumericsAccess::numerics(reference.get()),
							decoded.coefficients, context);
				} else {
					return prove_dense_projector(
							circuit::PayloadNumericsAccess::numerics(reference.get()),
							decoded.projector_view, decoded.coefficients, context);
				}
			},
			decoded.matrix);
}

[[nodiscard]] auto target_span(PreparedInstruction const& prepared,
                               ExecutionBuffers& buffers) noexcept
		-> std::span<int> {
	return std::span<int>{buffers.targets}.subspan(prepared.targets.offset,
	                                               prepared.targets.count);
}

[[nodiscard]] auto control_span(PreparedInstruction const& prepared,
                                ExecutionBuffers& buffers) noexcept
		-> std::span<int> {
	return std::span<int>{buffers.controls}.subspan(prepared.controls.offset,
	                                                prepared.controls.count);
}

[[nodiscard]] auto state_span(PreparedInstruction const& prepared,
                              ExecutionBuffers& buffers) noexcept
		-> std::span<int> {
	return std::span<int>{buffers.states}.subspan(prepared.controls.offset,
	                                              prepared.controls.count);
}

[[nodiscard]] auto application_failure(std::size_t instruction,
                                       NativeError const& error)
		-> ApplicationFailure {
	return ApplicationFailure{ApplicationFailureCode::native, instruction, error};
}

[[nodiscard]] auto application_failure(std::size_t instruction,
                                       ScratchError const& error)
		-> ApplicationFailure {
	return std::visit(
			[&](auto const& cause) {
				using Cause = std::remove_cvref_t<decltype(cause)>;
				return ApplicationFailure{std::same_as<Cause, NativeError>
		                                  ? ApplicationFailureCode::native
		                                  : ApplicationFailureCode::scratch,
		                              instruction, cause};
			},
			error);
}

[[nodiscard]] auto application_failure(std::size_t instruction,
                                       CertificateError const& error)
		-> ApplicationFailure {
	return std::visit(
			[&](auto const& cause) {
				using Cause = std::remove_cvref_t<decltype(cause)>;
				return ApplicationFailure{std::same_as<Cause, NativeError>
		                                  ? ApplicationFailureCode::native
		                                  : ApplicationFailureCode::certificate,
		                              instruction, cause};
			},
			error);
}

}  // namespace

template <class Gate>
auto prepare_application(InstructionView const& view,
                         PreparationContext& context,
                         PreparedInstruction& prepared)
		-> std::expected<void, InstructionIssue> {
	auto const& instruction = view.instruction.get();
	if (context.pass == PreparationPass::materialize) {
		prepared.gate_ordinal = instruction.gate_ordinal;
		prepared.instruction_index = view.instruction_index;
		prepared.targets = instruction.targets;
		prepared.controls = instruction.controls;
		prepared.orientation = instruction.orientation;
		prepared.dense_mix = dense_mix_profile<Gate>();

		if constexpr (std::same_as<Gate, gates::PauliX>) {
			prepared.operation = PreparedNamed{NamedOperation::pauli_x};
		} else if constexpr (std::same_as<Gate, gates::PauliY>) {
			prepared.operation = PreparedNamed{NamedOperation::pauli_y};
		} else if constexpr (std::same_as<Gate, gates::PauliZ>) {
			prepared.operation = PreparedNamed{NamedOperation::pauli_z};
		} else if constexpr (std::same_as<Gate, gates::Phase>) {
			prepared.operation = PreparedNamed{NamedOperation::phase_s};
		} else if constexpr (std::same_as<Gate, gates::Swap>) {
			prepared.operation = PreparedNamed{NamedOperation::swap};
		} else if constexpr (std::same_as<Gate, gates::PhaseGadget>) {
			auto const sign =
					instruction.orientation == gates::Orientation::forward ? 1.0 : -1.0;
			prepared.operation =
					PreparedNamed{NamedOperation::phase_gadget, sign * view.scalars[0]};
		} else if constexpr (std::same_as<Gate, gates::PauliString> ||
		                     std::same_as<Gate, gates::PauliGadget>) {
			auto const& handle = std::get<circuit::PauliHandle>(view.payloads[0]);
			auto indices = std::span<int>{context.buffers.targets}.subspan(
					instruction.targets.offset, instruction.targets.count);
			auto const pauli = getPauliStr(handle->value().c_str(), indices.data(),
			                               static_cast<int>(indices.size()));
			auto const sign =
					instruction.orientation == gates::Orientation::forward ? 1.0 : -1.0;
			prepared.operation = PreparedNamed{
					std::same_as<Gate, gates::PauliString> ? NamedOperation::pauli_string
																								 : NamedOperation::pauli_gadget,
					std::same_as<Gate, gates::PauliGadget> ? sign * view.scalars[0] : 0.0,
					pauli};
		} else if constexpr (std::same_as<Gate, gates::Hadamard>) {
			prepared.operation = PreparedInlineComp1{.value = prepare_hadamard(),
			                                         .proof = std::nullopt};
		} else if constexpr (std::same_as<Gate, gates::TGate>) {
			prepared.operation = PreparedInlineDiag1{
					.value = prepare_t(instruction.orientation), .proof = std::nullopt};
		} else if constexpr (std::same_as<Gate, gates::RotateX>) {
			prepared.operation = PreparedInlineComp1{
					.value = prepare_rotate_x(view.scalars[0], instruction.orientation),
					.proof = std::nullopt};
		} else if constexpr (std::same_as<Gate, gates::RotateY>) {
			prepared.operation = PreparedInlineComp1{
					.value = prepare_rotate_y(view.scalars[0], instruction.orientation),
					.proof = std::nullopt};
		} else if constexpr (std::same_as<Gate, gates::RotateZ>) {
			prepared.operation = PreparedInlineDiag1{
					.value = prepare_rotate_z(view.scalars[0], instruction.orientation),
					.proof = std::nullopt};
		} else if constexpr (std::same_as<Gate, gates::AxisRotation>) {
			auto const axis = std::array<double, 3>{view.scalars[1], view.scalars[2],
			                                        view.scalars[3]};
			auto value =
					prepare_axis_rotation(view.scalars[0], axis, instruction.orientation);
			if (!value) {
				return std::unexpected(prepared_value_failure(view, value.error()));
			}
			prepared.operation =
					PreparedInlineComp1{.value = *value, .proof = std::nullopt};
		} else if constexpr (std::same_as<Gate, gates::SqrtSwap>) {
			prepared.operation = PreparedInlineComp2{
					.value = prepare_sqrt_swap(instruction.orientation),
					.proof = std::nullopt};
		} else if constexpr (std::same_as<Gate, gates::GQSVTRotation>) {
			prepared.operation =
					PreparedInlineComp1{.value = prepare_gqsvt_rotation(
																	view.scalars[0], view.scalars[1],
																	view.scalars[2], instruction.orientation),
			                        .proof = std::nullopt};
		} else if constexpr (std::same_as<Gate, gates::MultiQubitPhaseFlip> ||
		                     std::same_as<Gate, gates::MultiQubitPhaseShift>) {
			auto value = [&] {
				if constexpr (std::same_as<Gate, gates::MultiQubitPhaseFlip>) {
					return exact_phase_flip();
				} else {
					return prepare_structural_shift(view.scalars[0],
					                                instruction.orientation);
				}
			}();
			prepared.operation =
					PreparedStructuralPhase{.value = value, .proof = std::nullopt};
		} else if constexpr (std::same_as<Gate, gates::DenseUnitary>) {
			auto const global = static_cast<std::size_t>(instruction.payloads.offset);
			auto const& handle = std::get<circuit::UnitaryHandle>(view.payloads[0]);
			auto application =
					context.cache.dense_application_key(handle, instruction.orientation);
			if (!application) {
				return std::unexpected(instruction_issue(
						InstructionIssueCode::invalid, InstructionField::payloads,
						view.instruction_index, global));
			}
			prepared.operation = PreparedCachedDense{.binding_index = global,
			                                         .application = *application,
			                                         .proof = std::nullopt};
		} else if constexpr (std::same_as<Gate, gates::DiagonalUnitary>) {
			auto const& handle = std::get<circuit::DiagonalHandle>(view.payloads[0]);
			prepared.operation = PreparedCachedDiagonal{
					.binding_index =
							static_cast<std::size_t>(instruction.payloads.offset),
					.application = diagonal_application_key(
							context.cache.content_id(handle), instruction.orientation),
					.proof = std::nullopt};
		} else if constexpr (std::same_as<Gate, gates::ProjectorPhase> ||
		                     std::same_as<Gate, gates::ProjectorReflection>) {
			auto decoded = decode_projector(context.program, view.instruction_index);
			if (!decoded) {
				return std::unexpected(instruction_issue(
						decoded.error().code == ScratchIssueCode::size_overflow
								? InstructionIssueCode::size_overflow
								: InstructionIssueCode::invalid,
						InstructionField::matrix_dimension, view.instruction_index,
						decoded.error().arity, decoded.error().current_size,
						decoded.error().append_count, decoded.error().capacity));
			}
			if (auto* coordinate =
			        std::get_if<DecodedCoordinateProjector>(&*decoded)) {
				auto const& handle =
						std::get<circuit::ProjectorHandle>(view.payloads[0]);
				auto const content = context.cache.content_id(handle);
				auto const cover_index = context.coordinate_covers.find(content);
				if (!cover_index) {
					return std::unexpected(instruction_issue(
							InstructionIssueCode::invalid, InstructionField::payloads,
							view.instruction_index));
				}
				auto const cover = context.coordinate_covers.cubes(*cover_index);
				prepared.dense_mix = DenseMixProfile::none;
				auto const phase = coordinate->transform == ProjectorTransform::phase
				                       ? view.scalars[0]
				                       : 0.0;
				prepared.operation = PreparedCoordinateProjector{
						.decoded = *coordinate,
						.application = coordinate_projector_application_key(
								content, phase, instruction.orientation, coordinate->transform),
						.cover_index = *cover_index,
						.predicted_native_calls =
								predicted_coordinate_native_calls(*coordinate, cover),
				};
			} else {
				auto& structured = std::get<DecodedStructuredProjector>(*decoded);
				auto const content = std::visit(
						[&](auto const& matrix) {
							using Payload = std::remove_cvref_t<decltype(matrix.get())>;
							if constexpr (std::same_as<Payload, circuit::IsometryPayload>) {
								return context.cache.content_id(
										std::get<circuit::IsometryHandle>(view.payloads[1]));
							} else {
								return context.cache.content_id(
										std::get<circuit::DenseProjectorHandle>(view.payloads[1]));
							}
						},
						structured.matrix);
				auto const phase = structured.transform == ProjectorTransform::phase
				                       ? view.scalars[0]
				                       : 0.0;
				prepared.operation = PreparedStructuredProjector{
						.decoded = structured,
						.application = structured_projector_application_key(
								content, phase, instruction.orientation,
								structured.projector_view, structured.transform),
						.proof = std::nullopt};
			}
		} else {
			static_assert(!sizeof(Gate), "missing executor materialization trait");
		}
		return {};
	}

	assert(prepared.gate_ordinal == instruction.gate_ordinal);
	assert(prepared.instruction_index == view.instruction_index);
	assert(prepared.orientation == instruction.orientation);
	auto const proof =
			proof_context(view, context, instruction_application_key(view, context));
	auto store_inline_proof =
			[&]<class Prepared>(
					Prepared& operation) -> std::expected<void, InstructionIssue> {
		auto certified = prove_inline(operation.value, proof);
		if (!certified) {
			return std::unexpected(proof_failure(view, certified.error()));
		}
		operation.proof.emplace(std::move(*certified));
		return {};
	};

	if constexpr (std::same_as<Gate, gates::PauliX> ||
	              std::same_as<Gate, gates::PauliY> ||
	              std::same_as<Gate, gates::PauliZ> ||
	              std::same_as<Gate, gates::Phase> ||
	              std::same_as<Gate, gates::Swap> ||
	              std::same_as<Gate, gates::PhaseGadget> ||
	              std::same_as<Gate, gates::PauliString> ||
	              std::same_as<Gate, gates::PauliGadget>) {
		return {};
	} else if constexpr (std::same_as<Gate, gates::Hadamard> ||
	                     std::same_as<Gate, gates::RotateX> ||
	                     std::same_as<Gate, gates::RotateY> ||
	                     std::same_as<Gate, gates::GQSVTRotation>) {
		return store_inline_proof(
				std::get<PreparedInlineComp1>(prepared.operation));
	} else if constexpr (std::same_as<Gate, gates::TGate> ||
	                     std::same_as<Gate, gates::RotateZ>) {
		return store_inline_proof(
				std::get<PreparedInlineDiag1>(prepared.operation));
	} else if constexpr (std::same_as<Gate, gates::AxisRotation>) {
		auto const axis = std::array<double, 3>{view.scalars[1], view.scalars[2],
		                                        view.scalars[3]};
		auto& operation = std::get<PreparedInlineComp1>(prepared.operation);
		auto certified = prove_axis_rotation(operation.value, axis, proof);
		if (!certified) {
			return std::unexpected(proof_failure(view, certified.error()));
		}
		operation.proof.emplace(std::move(*certified));
	} else if constexpr (std::same_as<Gate, gates::SqrtSwap>) {
		return store_inline_proof(
				std::get<PreparedInlineComp2>(prepared.operation));
	} else if constexpr (std::same_as<Gate, gates::MultiQubitPhaseFlip> ||
	                     std::same_as<Gate, gates::MultiQubitPhaseShift>) {
		return store_inline_proof(
				std::get<PreparedStructuralPhase>(prepared.operation));
	} else if constexpr (std::same_as<Gate, gates::DenseUnitary>) {
		auto& operation = std::get<PreparedCachedDense>(prepared.operation);
		auto const& handle = std::get<circuit::UnitaryHandle>(view.payloads[0]);
		auto certified =
				prove_dense(circuit::PayloadNumericsAccess::numerics(*handle),
		                instruction.orientation,
		                proof_context(view, context, operation.application));
		if (!certified) {
			return std::unexpected(proof_failure(view, certified.error()));
		}
		operation.proof.emplace(std::move(*certified));
	} else if constexpr (std::same_as<Gate, gates::DiagonalUnitary>) {
		auto& operation = std::get<PreparedCachedDiagonal>(prepared.operation);
		auto const& handle = std::get<circuit::DiagonalHandle>(view.payloads[0]);
		auto certified =
				prove_diagonal(circuit::PayloadNumericsAccess::numerics(*handle),
		                   proof_context(view, context, operation.application));
		if (!certified) {
			return std::unexpected(proof_failure(view, certified.error()));
		}
		operation.proof.emplace(std::move(*certified));
	} else if constexpr (std::same_as<Gate, gates::ProjectorPhase> ||
	                     std::same_as<Gate, gates::ProjectorReflection>) {
		if (auto const* coordinate =
		        std::get_if<PreparedCoordinateProjector>(&prepared.operation)) {
			auto const cover =
					context.coordinate_covers.cubes(coordinate->cover_index);
			if (auto certified = prove_coordinate(
							coordinate->decoded, cover,
							proof_context(view, context, coordinate->application));
			    !certified) {
				return std::unexpected(proof_failure(view, certified.error()));
			}
		} else {
			auto& structured =
					std::get<PreparedStructuredProjector>(prepared.operation);
			auto certified = prove_structured(
					structured.decoded,
					proof_context(view, context, structured.application));
			if (!certified) {
				return std::unexpected(proof_failure(view, certified.error()));
			}
			structured.proof.emplace(std::move(*certified));
		}
	} else {
		static_assert(!sizeof(Gate), "missing executor certification trait");
	}
	return {};
}

template <class Gate>
auto apply_application(ApplicationContext& context,
                       PreparedInstruction const& prepared)
		-> std::expected<void, ApplicationFailure> {
	auto targets = target_span(prepared, context.buffers);
	auto controls = control_span(prepared, context.buffers);
	auto states = state_span(prepared, context.buffers);
	auto const instruction = prepared.instruction_index;
	auto invoke =
			[&](NativeCall const& call) -> std::expected<void, ApplicationFailure> {
		auto result = context.execution.apply(context.qureg, call);
		if (!result) {
			return std::unexpected(application_failure(instruction, result.error()));
		}
		return {};
	};

	if constexpr (std::same_as<Gate, gates::PauliX> ||
	              std::same_as<Gate, gates::PauliY> ||
	              std::same_as<Gate, gates::PauliZ>) {
		auto constexpr primitive =
				std::same_as<Gate, gates::PauliX>   ? NativePrimitive::pauli_x
				: std::same_as<Gate, gates::PauliY> ? NativePrimitive::pauli_y
																						: NativePrimitive::pauli_z;
		if (auto result = invoke(NativePrimitiveCall{.primitive = primitive,
		                                             .targets = targets,
		                                             .controls = controls,
		                                             .states = states});
		    !result) {
			return result;
		}
	} else if constexpr (std::same_as<Gate, gates::Phase>) {
		auto const repetitions =
				prepared.orientation == gates::Orientation::forward ? 1U : 3U;
		for ([[maybe_unused]] auto const repetition :
		     std::views::iota(std::size_t{}, repetitions)) {
			if (auto result =
			        invoke(NativePrimitiveCall{.primitive = NativePrimitive::phase_s,
			                                   .targets = targets,
			                                   .controls = controls,
			                                   .states = states});
			    !result) {
				return result;
			}
		}
	} else if constexpr (std::same_as<Gate, gates::Swap>) {
		if (auto result =
		        invoke(NativePrimitiveCall{.primitive = NativePrimitive::swap,
		                                   .targets = targets,
		                                   .controls = controls,
		                                   .states = states});
		    !result) {
			return result;
		}
	} else if constexpr (std::same_as<Gate, gates::PhaseGadget>) {
		auto const& value = std::get<PreparedNamed>(prepared.operation);
		if (auto result = invoke(
						NativePrimitiveCall{.primitive = NativePrimitive::phase_gadget,
		                            .targets = targets,
		                            .controls = controls,
		                            .states = states,
		                            .angle = value.angle});
		    !result) {
			return result;
		}
	} else if constexpr (std::same_as<Gate, gates::PauliString>) {
		auto const& value = std::get<PreparedNamed>(prepared.operation);
		if (auto result = invoke(
						NativePrimitiveCall{.primitive = NativePrimitive::pauli_string,
		                            .targets = targets,
		                            .controls = controls,
		                            .states = states,
		                            .pauli = value.pauli});
		    !result) {
			return result;
		}
	} else if constexpr (std::same_as<Gate, gates::PauliGadget>) {
		auto const& value = std::get<PreparedNamed>(prepared.operation);
		if (auto result = invoke(
						NativePrimitiveCall{.primitive = NativePrimitive::pauli_gadget,
		                            .targets = targets,
		                            .controls = controls,
		                            .states = states,
		                            .angle = value.angle,
		                            .pauli = value.pauli});
		    !result) {
			return result;
		}
	} else if constexpr (std::same_as<Gate, gates::Hadamard> ||
	                     std::same_as<Gate, gates::RotateX> ||
	                     std::same_as<Gate, gates::RotateY> ||
	                     std::same_as<Gate, gates::AxisRotation> ||
	                     std::same_as<Gate, gates::GQSVTRotation>) {
		auto const& value = std::get<PreparedInlineComp1>(prepared.operation);
		assert(value.proof.has_value());
		auto result =
				with_prepared_native_value(value.value, [&](CompMatr1 const& matrix) {
					return invoke(NativeCompMatr1Call{.targets = targets,
			                                      .controls = controls,
			                                      .states = states,
			                                      .matrix = matrix});
				});
		if (!result) {
			return result;
		}
	} else if constexpr (std::same_as<Gate, gates::TGate> ||
	                     std::same_as<Gate, gates::RotateZ>) {
		auto const& value = std::get<PreparedInlineDiag1>(prepared.operation);
		assert(value.proof.has_value());
		auto result =
				with_prepared_native_value(value.value, [&](DiagMatr1 const& matrix) {
					return invoke(NativeDiagMatr1Call{.target = targets.front(),
			                                      .controls = controls,
			                                      .states = states,
			                                      .matrix = matrix});
				});
		if (!result) {
			return result;
		}
	} else if constexpr (std::same_as<Gate, gates::SqrtSwap>) {
		auto const& value = std::get<PreparedInlineComp2>(prepared.operation);
		assert(value.proof.has_value());
		auto result =
				with_prepared_native_value(value.value, [&](CompMatr2 const& matrix) {
					return invoke(NativeCompMatr2Call{.targets = targets,
			                                      .controls = controls,
			                                      .states = states,
			                                      .matrix = matrix});
				});
		if (!result) {
			return result;
		}
	} else if constexpr (std::same_as<Gate, gates::MultiQubitPhaseFlip> ||
	                     std::same_as<Gate, gates::MultiQubitPhaseShift>) {
		auto const& value = std::get<PreparedStructuralPhase>(prepared.operation);
		assert(value.proof.has_value());
		auto const derived = targets.size() - 1U;
		auto const combined = controls.size() + derived;
		assert(combined <= context.buffers.structural_controls.size());
		assert(combined <= context.buffers.structural_states.size());
		std::ranges::copy(controls, context.buffers.structural_controls.begin());
		std::ranges::copy(states, context.buffers.structural_states.begin());
		for (auto index : std::views::iota(std::size_t{1U}, targets.size())) {
			context.buffers.structural_controls[controls.size() + index - 1U] =
					targets[index];
			context.buffers.structural_states[controls.size() + index - 1U] = 1;
		}
		auto structural_controls =
				std::span<int>{context.buffers.structural_controls.data(), combined};
		auto structural_states =
				std::span<int>{context.buffers.structural_states.data(), combined};
		auto result =
				with_prepared_native_value(value.value, [&](DiagMatr1 const& matrix) {
					return invoke(NativeDiagMatr1Call{.target = targets.front(),
			                                      .controls = structural_controls,
			                                      .states = structural_states,
			                                      .matrix = matrix});
				});
		if (!result) {
			return result;
		}
	} else if constexpr (std::same_as<Gate, gates::DiagonalUnitary>) {
		auto const& value = std::get<PreparedCachedDiagonal>(prepared.operation);
		assert(value.proof.has_value());
		assert(value.binding_index < context.bindings.size());
		auto const* index = std::get_if<DiagonalNativeIndex>(
				&context.bindings[value.binding_index]);
		assert(index != nullptr);
		auto const& matrix = context.cache.diagonal_at(*index);
		if (auto result = invoke(NativeDiagMatrCall{.targets = targets,
		                                            .controls = controls,
		                                            .states = states,
		                                            .matrix = std::cref(matrix)});
		    !result) {
			return result;
		}
	} else if constexpr (std::same_as<Gate, gates::DenseUnitary>) {
		auto const& value = std::get<PreparedCachedDense>(prepared.operation);
		assert(value.proof.has_value());
		assert(value.binding_index < context.bindings.size());
		auto const* index =
				std::get_if<DenseNativeIndex>(&context.bindings[value.binding_index]);
		assert(index != nullptr);
		auto certified = context.cache.bind_dense_certificate(
				*index, ProofContext{.fingerprint = context.fingerprint,
		                         .epsilon = context.epsilon,
		                         .instruction_index = instruction});
		auto applied = with_unitary_certificate(
				std::move(certified), *value.proof,
				CertifiedDenseApplication{.execution = context.execution,
		                              .qureg = context.qureg,
		                              .targets = targets,
		                              .controls = controls,
		                              .control_states = states});
		if (!applied) {
			return std::unexpected(application_failure(instruction, applied.error()));
		}
	} else if constexpr (std::same_as<Gate, gates::ProjectorPhase> ||
	                     std::same_as<Gate, gates::ProjectorReflection>) {
		if (auto const* coordinate =
		        std::get_if<PreparedCoordinateProjector>(&prepared.operation)) {
			auto const cover =
					context.coordinate_covers.cubes(coordinate->cover_index);
			auto emitted = emit_coordinate(
					coordinate->decoded, cover, context.coordinate,
					[&](CoordinateStep const& step) -> std::expected<void, NativeError> {
						auto applied = context.execution.apply(
								context.qureg, NativeDiagMatr1Call{.target = step.pivot,
				                                           .controls = step.controls,
				                                           .states = step.states,
				                                           .matrix = step.matrix});
						if (applied) {
							++context.stats.coordinate_native_calls;
						}
						return applied;
					});
			if (!emitted) {
				return std::unexpected(
						application_failure(instruction, emitted.error()));
			}
		} else {
			auto const& structured =
					std::get<PreparedStructuredProjector>(prepared.operation);
			assert(structured.proof.has_value());
			auto use = ScratchUseStats{};
			auto synchronized = context.scratch.refill_and_sync(
					structured.decoded, structured.application, use);
			context.stats = with_scratch_use(context.stats, use);
			if (!synchronized) {
				return std::unexpected(
						application_failure(instruction, synchronized.error()));
			}
			auto certified = bind_scratch_certificate(
					*synchronized, ProofContext{.fingerprint = context.fingerprint,
			                                .epsilon = context.epsilon,
			                                .instruction_index = instruction});
			auto applied = with_unitary_certificate(
					std::move(certified), *structured.proof,
					CertifiedDenseApplication{.execution = context.execution,
			                              .qureg = context.qureg,
			                              .targets = targets,
			                              .controls = controls,
			                              .control_states = states});
			if (!applied) {
				return std::unexpected(
						application_failure(instruction, applied.error()));
			}
		}
	} else {
		static_assert(!sizeof(Gate), "missing executor application trait");
	}
	return {};
}

auto apply_prepared_program(std::span<PreparedInstruction const> instructions,
                            ApplicationContext& context)
		-> std::expected<std::size_t, ApplicationFailure> {
	auto applied = std::size_t{};
	for (auto const& instruction : instructions) {
		auto result =
				application_dispatch[instruction.gate_ordinal](context, instruction);
		if (!result) {
			return std::unexpected(result.error());
		}
		++applied;
	}
	return applied;
}

}  // namespace detail

struct PreparedCircuit::Impl final {
	detail::QuestNativeApi native_api;
	detail::QuestExecutionApi execution_api;
	detail::LoweredProgram lowered;
	std::vector<detail::NativeResourceRef> bindings;
	std::vector<detail::PreparedInstruction> prepared_instructions;
	detail::ExecutionBuffers buffers;
	std::optional<detail::NativeMatrixCache<detail::QuestNativeApi>> cache;
	std::optional<detail::CoordinateCoverCache> coordinate_covers;
	std::optional<detail::CoordinateWorkspace> coordinate;
	std::optional<detail::StructuredScratchPool<detail::QuestNativeApi>> scratch;
	circuit::NumericEnvironmentFingerprint fingerprint{};
	double validation_epsilon{};
	PreparedCircuitStats statistics{};
	detail::PreparationActivity preparation_activity{};
};

namespace {

using detail::format_context;
using detail::name;

[[nodiscard]] auto prepare_error(PrepareErrorCode code,
                                 std::string detail,
                                 std::optional<std::size_t> instruction = {})
		-> PrepareError {
	return PrepareError{code, instruction, std::move(detail)};
}

[[nodiscard]] auto map_instruction_issue(detail::InstructionIssue const& issue)
		-> PrepareError {
	auto const code = issue.code == detail::InstructionIssueCode::size_overflow
	                      ? PrepareErrorCode::size_overflow
	                  : issue.field == detail::InstructionField::coefficient
	                      ? PrepareErrorCode::quest_validation_incompatible
	                      : PrepareErrorCode::lowering_failed;
	return prepare_error(
			code,
			fmt::format("instruction validation failed: code={} field={} context={}",
	                name(issue.code), name(issue.field),
	                format_context(issue.context, issue.context_size)),
			issue.instruction_index);
}

[[nodiscard]] auto map_payload_issue(detail::PayloadIssue const& issue)
		-> PrepareError {
	auto const code =
			issue.code == detail::PayloadIssueCode::numeric_environment_mismatch
					? PrepareErrorCode::quest_validation_incompatible
					: PrepareErrorCode::lowering_failed;
	return prepare_error(
			code, fmt::format(
								"payload validation failed: code={} payload={} alternative={}",
								name(issue.code), issue.payload_index, issue.alternative));
}

[[nodiscard]] auto map_native_error(detail::NativeError const& issue)
		-> PrepareError {
	return prepare_error(
			issue.code == detail::NativeErrorCode::environment_inactive
					? PrepareErrorCode::environment_inactive
					: PrepareErrorCode::lowering_failed,
			fmt::format("native preparation failed: code={} operation={} resource={} "
	                "attempt={}",
	                name(issue.code), name(issue.operation), name(issue.resource),
	                issue.attempt_ordinal
	                    ? fmt::format("{}", *issue.attempt_ordinal)
	                    : std::string{"none"}));
}

[[nodiscard]] auto map_cache_issue(detail::NativeCacheIssue const& issue)
		-> PrepareError {
	auto const code = issue.code == detail::NativeCacheIssueCode::size_overflow
	                      ? PrepareErrorCode::size_overflow
	                      : PrepareErrorCode::lowering_failed;
	return prepare_error(
			code, fmt::format("native cache plan failed: code={} bank={} current={} "
	                      "append={} capacity={}",
	                      name(issue.code), name(issue.bank), issue.current_size,
	                      issue.append_count, issue.capacity));
}

[[nodiscard]] auto map_content_catalog_issue(
		detail::ContentCatalogIssue const& issue) -> PrepareError {
	return prepare_error(
			PrepareErrorCode::size_overflow,
			fmt::format("content catalog exhausted: current={} capacity={}",
	                issue.current_size, issue.capacity));
}

[[nodiscard]] auto map_scratch_issue(detail::ScratchIssue const& issue)
		-> PrepareError {
	auto const code = issue.code == detail::ScratchIssueCode::size_overflow
	                      ? PrepareErrorCode::size_overflow
	                      : PrepareErrorCode::lowering_failed;
	return prepare_error(
			code,
			fmt::format("structured scratch plan failed: code={} field={} arity={} "
	                "current={} append={} capacity={}",
	                name(issue.code), name(issue.field), issue.arity,
	                issue.current_size, issue.append_count, issue.capacity));
}

[[nodiscard]] auto map_prepared_storage_issue(
		detail::PreparedStorageIssue const& issue) -> PrepareError {
	return prepare_error(
			PrepareErrorCode::size_overflow,
			fmt::format("prepared storage admission failed: bank={} limit={} "
	                "requested={} element={} capacity={}",
	                static_cast<unsigned>(issue.bank),
	                static_cast<unsigned>(issue.limit), issue.requested,
	                issue.element_size, issue.capacity));
}

template <class Variant>
[[nodiscard]] auto map_preparation_variant(Variant const& error)
		-> PrepareError {
	return std::visit(
			[](auto const& issue) -> PrepareError {
				using Issue = std::remove_cvref_t<decltype(issue)>;
				if constexpr (std::same_as<Issue, detail::InstructionIssue>) {
					return map_instruction_issue(issue);
				} else if constexpr (std::same_as<Issue, detail::PayloadIssue>) {
					return map_payload_issue(issue);
				} else if constexpr (std::same_as<Issue, detail::NativeCacheIssue>) {
					return map_cache_issue(issue);
				} else if constexpr (std::same_as<Issue, detail::ScratchIssue>) {
					return map_scratch_issue(issue);
				} else {
					return map_native_error(issue);
				}
			},
			error);
}

[[nodiscard]] auto map_lowering_error(detail::LoweringError const& error)
		-> PrepareError {
	return std::visit(
			[](auto const& issue) -> PrepareError {
				using Issue = std::remove_cvref_t<decltype(issue)>;
				if constexpr (std::same_as<Issue, detail::OperandBankOverflow>) {
					return prepare_error(PrepareErrorCode::size_overflow,
			                         fmt::format("operand bank overflow: bank={} "
			                                     "current={} append={} gate=\"{}\"",
			                                     name(issue.bank), issue.current_size,
			                                     issue.append_count, issue.gate),
			                         issue.logical_instruction);
				} else {
					auto const code = issue.code ==
			                              circuit::detail::ExecutionFailureCode::
			                                  instruction_overflow
			                          ? PrepareErrorCode::size_overflow
			                          : PrepareErrorCode::lowering_failed;
					return prepare_error(
							code,
							fmt::format(
									"circuit lowering failed: code={} semantic_code={} "
									"semantic_field={} semantic_value={} gate=\"{}\" context={}",
									name(issue.code), name(issue.semantic.code),
									name(issue.semantic.field), issue.semantic.value, issue.gate,
									format_context(issue.context, issue.context_size)),
							issue.logical_instruction);
				}
			},
			error);
}

void saturating_add_to(std::size_t& destination,
                       std::size_t amount,
                       bool& overflow) noexcept {
	auto const maximum = std::numeric_limits<std::size_t>::max();
	if (amount > maximum - destination) {
		destination = maximum;
		overflow = true;
		return;
	}
	destination += amount;
}

template <class Implementation>
[[nodiscard]] auto prepared_storage_snapshot(
		Implementation const& impl) noexcept -> detail::PreparedStorageSnapshot {
	auto snapshot = []<class Value>(std::vector<Value> const& values) {
		return detail::VectorStorageSnapshot{
				.data_identity = values.data(),
				.size = values.size(),
				.capacity = values.capacity(),
				.element_bytes = sizeof(Value),
		};
	};
	return {
			.implementation_object_bytes = sizeof(Implementation),
			.lowered_instructions = snapshot(impl.lowered.instructions),
			.lowered_targets = snapshot(impl.lowered.targets),
			.lowered_controls = snapshot(impl.lowered.controls),
			.lowered_scalars = snapshot(impl.lowered.scalars),
			.lowered_payloads = snapshot(impl.lowered.payloads),
			.bindings = snapshot(impl.bindings),
			.metadata = snapshot(impl.prepared_instructions),
			.targets = snapshot(impl.buffers.targets),
			.controls = snapshot(impl.buffers.controls),
			.states = snapshot(impl.buffers.states),
			.structural_controls = snapshot(impl.buffers.structural_controls),
			.structural_states = snapshot(impl.buffers.structural_states),
			.cache = impl.cache ? detail::testing::NativeCacheProbe::storage_snapshot(
																*impl.cache)
	                        : detail::testing::NativeCacheStorageSnapshot{},
			.coordinate_covers =
					impl.coordinate_covers
							? detail::testing::StructuredStorageProbe::snapshot(
										*impl.coordinate_covers)
							: detail::testing::CoordinateCoverStorageSnapshot{},
			.coordinate = impl.coordinate
	                      ? detail::testing::StructuredStorageProbe::snapshot(
															*impl.coordinate)
	                      : detail::testing::CoordinateStorageSnapshot{},
			.scratch =
					impl.scratch
							? detail::testing::StructuredStorageProbe::snapshot(*impl.scratch)
							: detail::testing::ScratchStorageSnapshot{},
	};
}

template <class Implementation>
[[nodiscard]] auto compute_stats(
		Implementation const& impl,
		detail::PreparedStorageAccounting const& storage) -> PreparedCircuitStats {
	auto result = PreparedCircuitStats{
			.host_capacity_bytes = storage.host_capacity_bytes,
			.host_model_arithmetic_complete = storage.host_model_arithmetic_complete,
			.overflow = storage.overflow,
	};
	auto cache_host_arithmetic_overflow = false;
	result.instruction_count = impl.lowered.instructions.size();

	if (impl.cache) {
		auto const cache = impl.cache->stats();
		result.native_matrix_compilations = cache.native_matrix_compilations;
		result.native_matrix_cache_hits = cache.native_matrix_cache_hits;
		result.native_host_element_bytes = cache.native_host_element_bytes;
		result.peak_native_host_element_bytes =
				cache.peak_native_host_element_bytes;
		result.live_native_handles = cache.live_native_handles;
		result.overflow = result.overflow || cache.overflow;
		cache_host_arithmetic_overflow = cache.host_arithmetic_overflow;
	}
	if (impl.scratch) {
		auto const scratch = impl.scratch->stats();
		result.structured_scratch_matrices = scratch.allocations;
		result.resident_scratch_element_bytes = scratch.resident_qcomp_bytes;
		result.largest_scratch_element_bytes = scratch.largest_qcomp_bytes;
		auto counter_overflow = false;
		saturating_add_to(result.live_native_handles, scratch.allocations,
		                  counter_overflow);
		result.overflow = result.overflow || counter_overflow;
	}
	if (impl.coordinate_covers) {
		auto const covers = impl.coordinate_covers->stats();
		result.coordinate_projector_compilations = covers.unique_entries;
		result.coordinate_projector_cache_hits = covers.cache_hits;
		result.coordinate_cover_cubes = covers.cubes;
		result.coordinate_cover_cube_capacity = covers.cube_capacity;
		result.coordinate_uncompressed_selected_count =
				covers.uncompressed_selected_count;
		for (auto const& prepared : impl.prepared_instructions) {
			if (auto const* coordinate =
			        std::get_if<detail::PreparedCoordinateProjector>(
									&prepared.operation)) {
				auto counter_overflow = false;
				saturating_add_to(result.predicted_coordinate_native_calls,
				                  coordinate->predicted_native_calls, counter_overflow);
				result.overflow = result.overflow || counter_overflow;
			}
		}
	}
	return detail::complete_prepared_stats(detail::PreparedStatsInput{
			.partial = result,
			.cache_host_arithmetic_overflow = cache_host_arithmetic_overflow,
	});
}

[[nodiscard]] auto map_application_error(
		detail::ApplicationFailure const& error) -> ExecutionError {
	if (error.code == detail::ApplicationFailureCode::native &&
	    std::holds_alternative<detail::NativeError>(error.cause) &&
	    std::get<detail::NativeError>(error.cause).code ==
	        detail::NativeErrorCode::environment_inactive) {
		return ExecutionError{
				.code = ExecutionErrorCode::environment_inactive,
				.instruction_index = error.instruction_index,
				.detail = "QuEST environment became inactive during execution"};
	}
	return ExecutionError{.code = ExecutionErrorCode::invalid_prepared_circuit,
	                      .instruction_index = error.instruction_index,
	                      .detail = "prepared execution invariant failed"};
}

[[nodiscard]] auto scalar_error(QuregScalarInvariant invariant,
                                std::string detail) -> ExecutionError {
	return ExecutionError{.code = ExecutionErrorCode::invalid_qureg,
	                      .qureg_invariant = invariant,
	                      .detail = std::move(detail)};
}

template <class Implementation>
[[nodiscard]] auto preflight(Implementation const& impl, Qureg const& qureg)
		-> std::expected<void, ExecutionError> {
	if (!impl.native_api.environment_active()) {
		return std::unexpected(
				ExecutionError{.code = ExecutionErrorCode::environment_inactive,
		                   .detail = "QuEST environment is inactive"});
	}
	if (qureg.numQubits <= 0) {
		return std::unexpected(
				scalar_error(QuregScalarInvariant::nonpositive_num_qubits,
		                 "Qureg numQubits must be positive"));
	}
	if (qureg.isDensityMatrix != 0 && qureg.isDensityMatrix != 1) {
		return std::unexpected(
				scalar_error(QuregScalarInvariant::invalid_density_flag,
		                 "Qureg density flag must be zero or one"));
	}
	auto const multiplier = qureg.isDensityMatrix == 0 ? 1U : 2U;
	auto const qubits = static_cast<std::size_t>(qureg.numQubits);
	if (qubits > std::numeric_limits<std::size_t>::max() / multiplier) {
		return std::unexpected(
				scalar_error(QuregScalarInvariant::amplitude_exponent_overflow,
		                 "Qureg amplitude exponent overflow"));
	}
	auto const exponent = qubits * multiplier;
	if (exponent >=
	    static_cast<std::size_t>(std::numeric_limits<qindex>::digits)) {
		return std::unexpected(
				scalar_error(QuregScalarInvariant::amplitude_exponent_overflow,
		                 "Qureg amplitude exponent is not representable"));
	}
	auto const expected = qindex{1} << exponent;
	if (qureg.numAmps != expected) {
		return std::unexpected(
				scalar_error(QuregScalarInvariant::amplitude_count_mismatch,
		                 "Qureg amplitude count does not match scalar dimensions"));
	}
	if (static_cast<std::uint32_t>(qureg.numQubits) <
	    impl.lowered.required_qubits) {
		return std::unexpected(ExecutionError{
				.code = ExecutionErrorCode::insufficient_qubits,
				.detail = "Qureg has fewer qubits than the prepared circuit"});
	}
	auto fingerprint = circuit::capture_numeric_environment();
	if (!fingerprint || *fingerprint != impl.fingerprint) {
		return std::unexpected(ExecutionError{
				.code = ExecutionErrorCode::numeric_environment_changed,
				.detail = "numeric environment changed after preparation"});
	}
	auto const epsilon = getQuESTValidationEpsilon();
	if (!std::isfinite(epsilon) || epsilon < 0.0 ||
	    std::bit_cast<std::uint64_t>(epsilon) !=
	        std::bit_cast<std::uint64_t>(impl.validation_epsilon)) {
		return std::unexpected(ExecutionError{
				.code = ExecutionErrorCode::validation_epsilon_changed,
				.detail = "QuEST validation epsilon changed after preparation"});
	}
	for (auto const& instruction : impl.prepared_instructions) {
		auto const targets = detail::checked_prepared_slice(
				std::span<int const>{impl.buffers.targets}, instruction.targets);
		auto const controls = detail::checked_prepared_slice(
				std::span<int const>{impl.buffers.controls}, instruction.controls);
		auto const states = detail::checked_prepared_slice(
				std::span<int const>{impl.buffers.states}, instruction.controls);
		if (!targets || !controls || !states) {
			return std::unexpected(ExecutionError{
					.code = ExecutionErrorCode::invalid_prepared_circuit,
					.instruction_index = instruction.instruction_index,
					.detail = "prepared operand slice exceeds its backing buffer"});
		}
		if (std::ranges::any_of(
						*targets,
						[&](int value) { return value < 0 || value >= qureg.numQubits; }) ||
		    std::ranges::any_of(*controls, [&](int value) {
					return value < 0 || value >= qureg.numQubits;
				})) {
			return std::unexpected(ExecutionError{
					.code = ExecutionErrorCode::invalid_prepared_circuit,
					.instruction_index = instruction.instruction_index,
					.detail = "prepared target or control is outside the Qureg"});
		}
		if (std::ranges::any_of(*targets, [&](int target) {
					return std::ranges::find(*controls, target) != controls->end();
				})) {
			return std::unexpected(
					ExecutionError{.code = ExecutionErrorCode::invalid_prepared_circuit,
			                   .instruction_index = instruction.instruction_index,
			                   .detail = "prepared targets and controls overlap"});
		}
		if (qureg.isDistributed != 0 &&
		    instruction.dense_mix != detail::DenseMixProfile::none) {
			auto dense_targets =
					instruction.dense_mix == detail::DenseMixProfile::one ? 1U
					: instruction.dense_mix == detail::DenseMixProfile::two
							? 2U
							: targets->size();
			if (dense_targets >=
			        static_cast<std::size_t>(std::numeric_limits<qindex>::digits) ||
			    (qindex{1} << dense_targets) > qureg.numAmpsPerNode) {
				return std::unexpected(ExecutionError{
						.code = ExecutionErrorCode::distributed_matrix_too_large,
						.instruction_index = instruction.instruction_index,
						.detail = "dense operation exceeds node-local amplitudes"});
			}
		}
	}
	return {};
}

}  // namespace

PreparedCircuit::~PreparedCircuit() = default;

PreparedCircuit::PreparedCircuit(std::unique_ptr<Impl> implementation) noexcept
		: impl_{std::move(implementation)} {}

PreparedCircuit::PreparedCircuit(PreparedCircuit&&) noexcept = default;

auto PreparedCircuit::operator=(PreparedCircuit&&) noexcept
		-> PreparedCircuit& = default;

auto PreparedCircuit::valid() const noexcept -> bool {
	return impl_ != nullptr;
}

auto PreparedCircuit::stats() const noexcept -> PreparedCircuitStats {
	return impl_ == nullptr ? PreparedCircuitStats{} : impl_->statistics;
}

auto PreparedCircuit::required_qubits() const noexcept
		-> std::optional<std::uint32_t> {
	return impl_ == nullptr
	           ? std::nullopt
	           : std::optional<std::uint32_t>{impl_->lowered.required_qubits};
}

auto PreparedCircuit::execute(Qureg& target)
		-> std::expected<ExecutionStats, ExecutionError> {
	if (impl_ == nullptr) {
		return std::unexpected(
				ExecutionError{.code = ExecutionErrorCode::invalid_prepared_circuit,
		                   .detail = "prepared circuit is moved from"});
	}
	return detail::PreparationTransactionAccess::execute_prepared(
			*this, target, detail::NativeExecutionRef{impl_->execution_api});
}

auto detail::PreparationTransactionAccess::execute_prepared(
		PreparedCircuit& prepared,
		Qureg& target,
		detail::NativeExecutionRef execution)
		-> std::expected<ExecutionStats, ExecutionError> {
	if (prepared.impl_ == nullptr) {
		return std::unexpected(
				ExecutionError{.code = ExecutionErrorCode::invalid_prepared_circuit,
		                   .detail = "prepared circuit is moved from"});
	}
	auto& impl = *prepared.impl_;
	if (auto checked = preflight(impl, target); !checked) {
		return std::unexpected(checked.error());
	}
	return execute_preflighted_range(
			prepared, target,
			detail::PreparedInstructionRange{
					.offset = 0U,
					.count = impl.prepared_instructions.size(),
			},
			execution);
}

auto detail::PreparationTransactionAccess::execute_preflighted_range(
		PreparedCircuit& prepared,
		Qureg& target,
		detail::PreparedInstructionRange range,
		detail::NativeExecutionRef execution)
		-> std::expected<ExecutionStats, ExecutionError> {
	if (prepared.impl_ == nullptr) {
		return std::unexpected(
				ExecutionError{.code = ExecutionErrorCode::invalid_prepared_circuit,
		                   .detail = "prepared circuit is moved from"});
	}
	auto& impl = *prepared.impl_;
	if (range.offset > impl.prepared_instructions.size() ||
	    range.count > impl.prepared_instructions.size() - range.offset) {
		return std::unexpected(ExecutionError{
				.code = ExecutionErrorCode::invalid_prepared_circuit,
				.detail = "prepared instruction range exceeds the shared program",
		});
	}
	auto stats = ExecutionStats{};
	auto context = detail::ApplicationContext{
			.qureg = target,
			.execution = execution,
			.bindings = impl.bindings,
			.cache = *impl.cache,
			.coordinate_covers = *impl.coordinate_covers,
			.scratch = *impl.scratch,
			.coordinate = *impl.coordinate,
			.buffers = impl.buffers,
			.fingerprint = impl.fingerprint,
			.epsilon = impl.validation_epsilon,
			.stats = stats,
	};
	auto const instructions =
			std::span<detail::PreparedInstruction const>{impl.prepared_instructions}
					.subspan(range.offset, range.count);
	auto applied = detail::apply_prepared_program(instructions, context);
	if (!applied) {
		return std::unexpected(map_application_error(applied.error()));
	}
	stats.instructions_applied = *applied;
	return stats;
}

auto detail::PreparationTransactionAccess::execute_preflighted_range(
		PreparedCircuit& prepared,
		Qureg& target,
		detail::PreparedInstructionRange range)
		-> std::expected<ExecutionStats, ExecutionError> {
	if (prepared.impl_ == nullptr) {
		return std::unexpected(
				ExecutionError{.code = ExecutionErrorCode::invalid_prepared_circuit,
		                   .detail = "prepared circuit is moved from"});
	}
	return execute_preflighted_range(
			prepared, target, range,
			detail::NativeExecutionRef{prepared.impl_->execution_api});
}

auto detail::PreparationTransactionAccess::preflight_prepared(
		PreparedCircuit const& prepared,
		Qureg const& target) -> std::expected<void, ExecutionError> {
	if (prepared.impl_ == nullptr) {
		return std::unexpected(
				ExecutionError{.code = ExecutionErrorCode::invalid_prepared_circuit,
		                   .detail = "prepared circuit is moved from"});
	}
	return preflight(*prepared.impl_, target);
}

auto detail::PreparationTransactionAccess::prepare(
		circuit::SemanticCircuitView circuit,
		detail::PreparationControls controls)
		-> std::expected<PreparedCircuit, PrepareError> {
	auto const observer = controls.observer;
	observer.enter(detail::PreparationStage::environment_and_epsilon);
	auto impl = std::make_unique<PreparedCircuit::Impl>();
	impl->native_api.set_lifetime_observer(controls.native_lifetime);
	if (!impl->native_api.environment_active()) {
		return std::unexpected(prepare_error(PrepareErrorCode::environment_inactive,
		                                     "QuEST environment is inactive"));
	}
	auto fingerprint = circuit::capture_numeric_environment();
	if (!fingerprint) {
		return std::unexpected(
				prepare_error(PrepareErrorCode::quest_validation_incompatible,
		                  "current numeric environment is unsupported"));
	}
	auto const epsilon = getQuESTValidationEpsilon();
	if (!std::isfinite(epsilon) || epsilon < 0.0) {
		return std::unexpected(prepare_error(
				PrepareErrorCode::quest_validation_incompatible,
				"QuEST validation epsilon must be finite and nonnegative"));
	}
	impl->fingerprint = *fingerprint;
	impl->validation_epsilon = epsilon;

	observer.enter(detail::PreparationStage::lowering);
	auto lowered = detail::lower_program(circuit);
	if (!lowered) {
		return std::unexpected(map_lowering_error(lowered.error()));
	}
	impl->lowered = std::move(*lowered);
	observer.enter(detail::PreparationStage::validation);
	auto observed_planners = detail::ObservedPlanners{
			.selected = detail::selected_planners(controls.planners),
			.observer = observer,
	};
	auto planner_functions = observed_planners.functions();
	auto scratch_plan =
			[&]() -> std::expected<detail::ScratchPlan, PrepareError> {
		auto planned = detail::plan_validated_program(
				impl->lowered, *fingerprint, planner_functions,
				observer.validation_observer());
		if (!planned) {
			return std::unexpected(map_preparation_variant(planned.error()));
		}

		observer.enter(detail::PreparationStage::storage_and_reserve_factories);
		auto cache = detail::NativeMatrixCache<detail::QuestNativeApi>::create(
				impl->native_api, planned->native_cache,
				controls.content_catalog_limits);
		if (!cache) {
			return std::unexpected(map_preparation_variant(cache.error()));
		}
		impl->cache.emplace(std::move(*cache));
		if (auto cataloged = impl->cache->catalog_payloads(impl->lowered.payloads);
		    !cataloged) {
			return std::unexpected(map_content_catalog_issue(cataloged.error()));
		}
		auto cover_plan = detail::CoordinateCoverCache::plan(
				impl->lowered, impl->cache->active_content_catalog());
		if (!cover_plan) {
			return std::unexpected(map_scratch_issue(cover_plan.error()));
		}
		auto max_structural = std::size_t{};
		for (auto const& instruction : impl->lowered.instructions) {
			if (!detail::structural_workspace_dispatch[instruction.gate_ordinal]) {
				continue;
			}
			auto const combined = detail::structural_control_count(
					static_cast<std::size_t>(instruction.targets.count),
					static_cast<std::size_t>(instruction.controls.count));
			assert(combined.has_value());
			max_structural = std::max(max_structural, *combined);
		}
		auto const storage_requests = detail::make_prepared_storage_requests(
				detail::PreparedStorageCounts{
						.bindings = impl->lowered.payloads.size(),
						.metadata = impl->lowered.instructions.size(),
						.targets = impl->lowered.targets.size(),
						.controls = impl->lowered.controls.size(),
						.states = impl->lowered.controls.size(),
						.structural_controls = max_structural,
						.structural_states = max_structural,
						.coordinate_cover_entries = cover_plan->unique_entries,
						.coordinate_cover_cubes = cover_plan->cube_capacity,
				},
				impl->bindings, impl->prepared_instructions, impl->buffers.targets,
				impl->buffers.controls, impl->buffers.states,
				impl->buffers.structural_controls, impl->buffers.structural_states,
				std::vector<detail::CoordinateCoverEntry>{},
				std::vector<detail::CoordinateCube>{});
		if (auto admitted = detail::admit_prepared_storage(storage_requests,
		                                                   controls.storage_limits);
		    !admitted) {
			observer.reject_storage(admitted.error());
			return std::unexpected(map_prepared_storage_issue(admitted.error()));
		}
		impl->bindings.resize(impl->lowered.payloads.size());
		impl->prepared_instructions.resize(impl->lowered.instructions.size());
		impl->buffers.targets.resize(impl->lowered.targets.size());
		impl->buffers.controls.resize(impl->lowered.controls.size());
		impl->buffers.states.resize(impl->lowered.controls.size());
		impl->buffers.structural_controls.resize(max_structural);
		impl->buffers.structural_states.resize(max_structural);
		std::ranges::transform(
				impl->lowered.targets, impl->buffers.targets.begin(),
				[](circuit::Qubit target) { return static_cast<int>(target.value); });
		std::ranges::transform(impl->lowered.controls,
		                       impl->buffers.controls.begin(),
		                       [](circuit::Control control) {
														 return static_cast<int>(control.qubit.value);
													 });
		std::ranges::transform(
				impl->lowered.controls, impl->buffers.states.begin(),
				[](circuit::Control control) { return control.on ? 1 : 0; });

		auto coordinate_covers = detail::CoordinateCoverCache::prepare(*cover_plan);
		if (!coordinate_covers) {
			return std::unexpected(map_scratch_issue(coordinate_covers.error()));
		}
		impl->coordinate_covers.emplace(std::move(*coordinate_covers));
		auto coordinate =
				detail::CoordinateWorkspace::prepare(planned->structured_scratch);
		if (!coordinate) {
			return std::unexpected(map_scratch_issue(coordinate.error()));
		}
		impl->coordinate.emplace(std::move(*coordinate));
		observer.finalize_storage(prepared_storage_snapshot(*impl));

		auto preparation = detail::PreparationContext{
				.program = impl->lowered,
				.cache = *impl->cache,
				.coordinate_covers = *impl->coordinate_covers,
				.buffers = impl->buffers,
				.fingerprint = *fingerprint,
				.epsilon = epsilon,
				.pass = detail::PreparationPass::materialize,
		};
		observer.enter(detail::PreparationStage::materialize_metadata);
		for (auto const index :
		     std::views::iota(std::size_t{}, impl->lowered.instructions.size())) {
			auto view = planned->validated.instruction(index);
			auto prepared =
					detail::preparation_dispatch[view.instruction.get().gate_ordinal](
							view, preparation, impl->prepared_instructions[index]);
			if (!prepared) {
				return std::unexpected(map_instruction_issue(prepared.error()));
			}
		}

		observer.enter(detail::PreparationStage::prove_materialized_values);
		preparation.pass = detail::PreparationPass::certify;
		for (auto const index :
		     std::views::iota(std::size_t{}, impl->lowered.instructions.size())) {
			auto view = planned->validated.instruction(index);
			auto certified =
					detail::preparation_dispatch[view.instruction.get().gate_ordinal](
							view, preparation, impl->prepared_instructions[index]);
			if (!certified) {
				return std::unexpected(map_instruction_issue(certified.error()));
			}
		}
		return std::move(planned->structured_scratch);
	}();
	if (!scratch_plan) {
		return std::unexpected(std::move(scratch_plan.error()));
	}
	auto const lease_active = detail::validation_lease_active(impl->lowered);
	observer.release_validation(lease_active);
	assert(!lease_active);

	observer.enter(detail::PreparationStage::publish_native_owners_and_scratch);
	observer.start_native_publication();
	for (auto const& prepared : impl->prepared_instructions) {
		if (auto const* dense =
		        std::get_if<detail::PreparedCachedDense>(&prepared.operation)) {
			assert(dense->binding_index < impl->lowered.payloads.size());
			auto const& handle = std::get<circuit::UnitaryHandle>(
					impl->lowered.payloads[dense->binding_index]);
			auto compiled = impl->cache->get_or_compile(handle, prepared.orientation);
			if (!compiled) {
				return std::unexpected(map_preparation_variant(compiled.error()));
			}
			impl->bindings[dense->binding_index] = *compiled;
		} else if (auto const* diagonal =
		               std::get_if<detail::PreparedCachedDiagonal>(
											 &prepared.operation)) {
			assert(diagonal->binding_index < impl->lowered.payloads.size());
			auto const& handle = std::get<circuit::DiagonalHandle>(
					impl->lowered.payloads[diagonal->binding_index]);
			auto compiled = impl->cache->get_or_compile(handle, prepared.orientation);
			if (!compiled) {
				return std::unexpected(map_preparation_variant(compiled.error()));
			}
			impl->bindings[diagonal->binding_index] = *compiled;
		}
	}
	impl->cache->release_content_catalog();

	auto scratch = detail::StructuredScratchPool<detail::QuestNativeApi>::prepare(
			impl->native_api, *scratch_plan, controls.scratch_factory);
	if (!scratch) {
		return std::unexpected(map_preparation_variant(scratch.error()));
	}
	impl->scratch.emplace(std::move(*scratch));
	auto const storage = detail::account_prepared_storage(
			detail::prepared_storage_layout(prepared_storage_snapshot(*impl)));
	impl->statistics = compute_stats(*impl, storage);
	impl->preparation_activity = detail::PreparationActivity{
			.storage_blocks = storage.preparation_storage_blocks,
			.native_matrix_compilations =
					impl->statistics.native_matrix_compilations};
	return PreparedCircuit{std::move(impl)};
}

auto detail::PreparationTransactionAccess::storage_snapshot(
		PreparedCircuit const& prepared) noexcept
		-> detail::PreparedStorageSnapshot {
	if (prepared.impl_ == nullptr) {
		return {};
	}
	auto const& impl = *prepared.impl_;
	assert(impl.cache.has_value());
	return prepared_storage_snapshot(impl);
}

auto detail::PreparationTransactionAccess::content_catalog_active(
		PreparedCircuit const& prepared) noexcept -> bool {
	assert(prepared.impl_ != nullptr);
	assert(prepared.impl_->cache.has_value());
	assert(prepared.impl_->scratch.has_value());
	return detail::testing::NativeCacheProbe::content_catalog_active(
						 *prepared.impl_->cache) ||
	       detail::testing::StructuredStorageProbe::content_catalog_active(
						 *prepared.impl_->scratch);
}

auto detail::PreparationTransactionAccess::content_catalog_backing_blocks(
		PreparedCircuit const& prepared) noexcept -> std::size_t {
	assert(prepared.impl_ != nullptr);
	assert(prepared.impl_->cache.has_value());
	assert(prepared.impl_->scratch.has_value());
	auto const cache =
			detail::testing::NativeCacheProbe::content_catalog_backing_blocks(
					*prepared.impl_->cache);
	auto const scratch =
			detail::testing::StructuredStorageProbe::content_catalog_backing_blocks(
					*prepared.impl_->scratch);
	return detail::saturating_add(cache, scratch).value;
}

auto detail::PreparationTransactionAccess::scratch_pristine(
		PreparedCircuit const& prepared) noexcept -> bool {
	return prepared.impl_ != nullptr && prepared.impl_->scratch.has_value() &&
	       detail::testing::StructuredStorageProbe::pristine(
						 *prepared.impl_->scratch);
}

auto detail::PreparationTransactionAccess::inject_preflight_fault(
		PreparedCircuit& prepared,
		detail::testing::PreparedPreflightFault fault) noexcept -> bool {
	if (prepared.impl_ == nullptr ||
	    prepared.impl_->prepared_instructions.empty()) {
		return false;
	}
	auto& impl = *prepared.impl_;
	auto& instruction = impl.prepared_instructions.front();
	switch (fault) {
		case detail::testing::PreparedPreflightFault::malformed_target_slice:
			instruction.targets = detail::Slice32{
					.offset = std::numeric_limits<std::uint32_t>::max(),
					.count = 2U,
			};
			return true;
		case detail::testing::PreparedPreflightFault::target_out_of_range:
			if (instruction.targets.count == 0U || impl.buffers.targets.empty()) {
				return false;
			}
			impl.buffers.targets[instruction.targets.offset] = -1;
			return true;
		case detail::testing::PreparedPreflightFault::control_out_of_range:
			if (instruction.controls.count == 0U || impl.buffers.controls.empty()) {
				return false;
			}
			impl.buffers.controls[instruction.controls.offset] = -1;
			return true;
		case detail::testing::PreparedPreflightFault::target_control_overlap:
			if (instruction.targets.count == 0U || instruction.controls.count == 0U ||
			    impl.buffers.targets.empty() || impl.buffers.controls.empty()) {
				return false;
			}
			impl.buffers.controls[instruction.controls.offset] =
					impl.buffers.targets[instruction.targets.offset];
			return true;
	}
	std::unreachable();
}

auto QuESTExecutor::prepare_erased(circuit::SemanticCircuitView circuit) const
		-> std::expected<PreparedCircuit, PrepareError> {
	return detail::PreparationTransactionAccess::prepare(std::move(circuit));
}

auto detail::PreparationTransactionAccess::execute_cold(
		circuit::SemanticCircuitView circuit,
		Qureg& target,
		detail::PreparationControls controls,
		detail::NativeExecutionRef const* application_api)
		-> std::expected<ExecutionStats, ExecutionError> {
	auto prepared = detail::PreparationTransactionAccess::prepare(
			std::move(circuit), controls);
	if (!prepared) {
		return std::unexpected(
				ExecutionError{.code = ExecutionErrorCode::preparation_failed,
		                   .preparation_cause = prepared.error(),
		                   .detail = "cold execution preparation failed"});
	}
	auto const preparation = prepared->impl_->preparation_activity;
	auto application =
			application_api == nullptr
					? prepared->execute(target)
					: detail::PreparationTransactionAccess::execute_prepared(
								*prepared, target, *application_api);
	if (!application) {
		return std::unexpected(std::move(application.error()));
	}
	application->preparation_storage_blocks = preparation.storage_blocks;
	auto const added =
			detail::saturating_add(preparation.native_matrix_compilations,
	                           application->native_matrix_compilations);
	application->native_matrix_compilations = added.value;
	return application;
}

auto QuESTExecutor::execute_erased(circuit::SemanticCircuitView circuit,
                                   Qureg& target) const
		-> std::expected<ExecutionStats, ExecutionError> {
	return detail::PreparationTransactionAccess::execute_cold(std::move(circuit),
	                                                          target);
}

}  // namespace qsvt_tools::backend::quest
