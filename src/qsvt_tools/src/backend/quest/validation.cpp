#include "detail/validation.hpp"

#include "detail/structured_scratch.hpp"

#include <quest.h>
#include <boost/mp11/algorithm.hpp>
#include <boost/mp11/list.hpp>

#include <algorithm>
#include <array>
#include <climits>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <optional>
#include <ranges>
#include <span>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace qsvt_tools::backend::quest::detail {
namespace {

template <class Handle>
inline constexpr auto payload_alternative =
		boost::mp11::mp_find<PreparedPayloadHandle, Handle>::value;

template <class... Value>
[[nodiscard]] auto instruction_issue(InstructionIssueCode code,
                                     InstructionField field,
                                     std::size_t instruction,
                                     Value... value) noexcept
		-> InstructionIssue {
	static_assert(sizeof...(Value) <= 4U);
	auto context = std::array<std::uint64_t, 4>{};
	auto const supplied = std::array<std::uint64_t, sizeof...(Value)>{
			static_cast<std::uint64_t>(value)...};
	std::ranges::copy(supplied, context.begin());
	return InstructionIssue{
			.code = code,
			.field = field,
			.instruction_index = instruction,
			.context = context,
			.context_size = static_cast<std::uint8_t>(supplied.size()),
	};
}

template <class Value>
[[nodiscard]] auto checked_operand_slice(Slice32 slice,
                                         std::vector<Value> const& bank,
                                         InstructionField field,
                                         std::size_t instruction) noexcept
		-> std::expected<std::span<Value const>, InstructionIssue> {
	auto const offset = static_cast<std::size_t>(slice.offset);
	auto const count = static_cast<std::size_t>(slice.count);
	if (count > static_cast<std::size_t>(INT_MAX)) {
		return std::unexpected(instruction_issue(
				InstructionIssueCode::size_overflow, field, instruction, count,
				static_cast<std::size_t>(INT_MAX)));
	}
	if (offset > std::numeric_limits<std::size_t>::max() - count) {
		return std::unexpected(instruction_issue(
				InstructionIssueCode::size_overflow, field, instruction, offset, count,
				std::numeric_limits<std::size_t>::max()));
	}
	if (offset > bank.size() || count > bank.size() - offset) {
		return std::unexpected(instruction_issue(InstructionIssueCode::invalid,
		                                         field, instruction, offset, count,
		                                         bank.size()));
	}
	return std::span<Value const>{bank}.subspan(offset, count);
}

[[nodiscard]] auto payload_issue_as_instruction(PayloadIssue const& payload,
                                                std::size_t instruction,
                                                InstructionField field) noexcept
		-> InstructionIssue {
	return instruction_issue(InstructionIssueCode::invalid, field, instruction,
	                         payload.payload_index, payload.alternative);
}

[[nodiscard]] auto scratch_field(ScratchField field) noexcept
		-> InstructionField {
	switch (field) {
		case ScratchField::instruction:
			return InstructionField::ordinal;
		case ScratchField::projector_payload:
			return InstructionField::payloads;
		case ScratchField::qubit_value:
			return InstructionField::qubit;
		case ScratchField::coordinate_controls:
		case ScratchField::coordinate_states:
		case ScratchField::coordinate_workspace:
			return InstructionField::controls;
		case ScratchField::coordinate_basis:
			return InstructionField::matrix_dimension;
		case ScratchField::coordinate_cover_entries:
		case ScratchField::coordinate_cover_cubes:
			return InstructionField::payloads;
		case ScratchField::generation:
			return InstructionField::projector_generation;
		case ScratchField::arity:
		case ScratchField::matrix_dimension:
		case ScratchField::matrix_elements:
		case ScratchField::element_bytes:
		case ScratchField::resident_bytes:
		case ScratchField::entries:
			return InstructionField::matrix_dimension;
	}
	return InstructionField::ordinal;
}

[[nodiscard]] auto scratch_issue_as_instruction(
		ScratchIssue const& scratch,
		std::size_t instruction) noexcept -> InstructionIssue {
	return instruction_issue(scratch.code == ScratchIssueCode::size_overflow
	                             ? InstructionIssueCode::size_overflow
	                             : InstructionIssueCode::invalid,
	                         scratch_field(scratch.field), instruction,
	                         scratch.arity, scratch.current_size,
	                         scratch.append_count, scratch.capacity);
}

template <class Arity>
[[nodiscard]] constexpr auto valid_target_arity(std::size_t count) noexcept
		-> bool {
	if constexpr (requires { Arity::value; }) {
		return count == Arity::value;
	} else {
		return count >= Arity::minimum;
	}
}

template <class Handle>
[[nodiscard]] auto typed_payload(InstructionView const& view,
                                 std::size_t position)
		-> std::expected<std::reference_wrapper<Handle const>, InstructionIssue> {
	auto const global =
			static_cast<std::size_t>(view.instruction.get().payloads.offset) +
			position;
	auto const expected = payload_alternative<Handle>;
	if (view.payloads[position].index() != expected) {
		return std::unexpected(
				instruction_issue(InstructionIssueCode::invalid,
		                      InstructionField::payloads, view.instruction_index,
		                      global, view.payloads[position].index(), expected));
	}
	auto classified = classify_native_request(view.payloads[position], global);
	if (!classified) {
		return std::unexpected(
				payload_issue_as_instruction(classified.error(), view.instruction_index,
		                                 InstructionField::payloads));
	}
	return std::cref(std::get<Handle>(view.payloads[position]));
}

[[nodiscard]] auto expected_dimension(std::size_t arity,
                                      std::size_t instruction)
		-> std::expected<std::size_t, InstructionIssue> {
	if (arity >= std::numeric_limits<std::size_t>::digits) {
		return std::unexpected(instruction_issue(
				InstructionIssueCode::size_overflow, InstructionField::matrix_dimension,
				instruction, arity,
				static_cast<std::size_t>(std::numeric_limits<std::size_t>::digits -
		                             1U)));
	}
	return std::size_t{1U} << arity;
}

[[nodiscard]] auto validate_payload(InstructionView const&,
                                    LoweredProgram const&,
                                    NoPayloadValidation) noexcept
		-> std::expected<void, InstructionIssue> {
	return {};
}

[[nodiscard]] auto validate_payload(InstructionView const& view,
                                    LoweredProgram const&,
                                    PauliPayloadValidation)
		-> std::expected<void, InstructionIssue> {
	auto payload = typed_payload<circuit::PauliHandle>(view, 0U);
	if (!payload) {
		return std::unexpected(payload.error());
	}
	auto const& word = payload->get()->value();
	if (word.size() != view.targets.size()) {
		return std::unexpected(instruction_issue(
				InstructionIssueCode::invalid, InstructionField::pauli_mask,
				view.instruction_index, word.size(), view.targets.size()));
	}
	constexpr auto pauli_mask_width = sizeof(PAULI_MASK_TYPE) * CHAR_BIT;
	if (view.targets.size() > pauli_mask_width) {
		return std::unexpected(instruction_issue(
				InstructionIssueCode::invalid, InstructionField::pauli_mask,
				view.instruction_index, view.targets.size(), pauli_mask_width));
	}
	auto const invalid_target = std::ranges::find_if(
			view.targets,
			[](circuit::Qubit target) { return target.value >= pauli_mask_width; });
	if (invalid_target != view.targets.end()) {
		return std::unexpected(
				instruction_issue(InstructionIssueCode::invalid,
		                      InstructionField::pauli_mask, view.instruction_index,
		                      static_cast<std::size_t>(std::distance(
															view.targets.begin(), invalid_target)),
		                      invalid_target->value, pauli_mask_width));
	}
	auto const invalid = std::ranges::find_if(word, [](char value) {
		return value != 'I' && value != 'X' && value != 'Y' && value != 'Z';
	});
	if (invalid != word.end()) {
		return std::unexpected(instruction_issue(
				InstructionIssueCode::invalid, InstructionField::pauli_mask,
				view.instruction_index,
				static_cast<std::size_t>(std::distance(word.begin(), invalid)),
				static_cast<unsigned char>(*invalid)));
	}
	return {};
}

[[nodiscard]] auto validate_payload(InstructionView const& view,
                                    LoweredProgram const&,
                                    DiagonalPayloadValidation)
		-> std::expected<void, InstructionIssue> {
	auto payload = typed_payload<circuit::DiagonalHandle>(view, 0U);
	if (!payload) {
		return std::unexpected(payload.error());
	}
	auto dimension =
			expected_dimension(view.targets.size(), view.instruction_index);
	if (!dimension) {
		return std::unexpected(dimension.error());
	}
	auto const actual = static_cast<std::size_t>(payload->get()->value().size());
	if (actual != *dimension) {
		return std::unexpected(instruction_issue(
				InstructionIssueCode::invalid, InstructionField::matrix_dimension,
				view.instruction_index, *dimension, actual));
	}
	return {};
}

[[nodiscard]] auto validate_payload(InstructionView const& view,
                                    LoweredProgram const&,
                                    DensePayloadValidation)
		-> std::expected<void, InstructionIssue> {
	auto payload = typed_payload<circuit::UnitaryHandle>(view, 0U);
	if (!payload) {
		return std::unexpected(payload.error());
	}
	auto dimension =
			expected_dimension(view.targets.size(), view.instruction_index);
	if (!dimension) {
		return std::unexpected(dimension.error());
	}
	auto const actual = static_cast<std::size_t>(payload->get()->value().rows());
	if (actual != *dimension) {
		return std::unexpected(instruction_issue(
				InstructionIssueCode::invalid, InstructionField::matrix_dimension,
				view.instruction_index, *dimension, actual));
	}
	return {};
}

[[nodiscard]] auto validate_payload(InstructionView const& view,
                                    LoweredProgram const& program,
                                    ProjectorPayloadValidation)
		-> std::expected<void, InstructionIssue> {
	if (view.payloads.front().index() !=
	    payload_alternative<circuit::ProjectorHandle>) {
		return std::unexpected(instruction_issue(
				InstructionIssueCode::invalid, InstructionField::payloads,
				view.instruction_index,
				static_cast<std::size_t>(view.instruction.get().payloads.offset),
				view.payloads.front().index(),
				payload_alternative<circuit::ProjectorHandle>));
	}
	for (auto const position :
	     std::views::iota(std::size_t{}, view.payloads.size())) {
		auto const global =
				static_cast<std::size_t>(view.instruction.get().payloads.offset) +
				position;
		if (auto classified =
		        classify_native_request(view.payloads[position], global);
		    !classified) {
			return std::unexpected(payload_issue_as_instruction(
					classified.error(), view.instruction_index,
					InstructionField::payloads));
		}
	}
	auto decoded = decode_projector(program, view.instruction_index);
	if (!decoded) {
		return std::unexpected(
				scratch_issue_as_instruction(decoded.error(), view.instruction_index));
	}
	return {};
}

template <class Gate>
[[nodiscard]] auto validate_payload(InstructionView const& view,
                                    LoweredProgram const& program)
		-> std::expected<void, InstructionIssue> {
	using PayloadValidation =
			typename instruction_validation_traits<Gate>::payload_validation;
	return validate_payload(view, program, PayloadValidation{});
}

[[nodiscard]] auto payload_environment_issue(
		PreparedPayloadHandle const& payload,
		std::size_t payload_index,
		NumericEnvironmentFingerprint const& expected,
		bool inspect_nested_projector) noexcept -> std::optional<PayloadIssue> {
	auto mismatch = [&](auto const& value) -> std::optional<PayloadIssue> {
		using Handle = std::remove_cvref_t<decltype(value)>;
		if constexpr (std::same_as<Handle, circuit::UnitaryHandle> ||
		              std::same_as<Handle, circuit::IsometryHandle> ||
		              std::same_as<Handle, circuit::DiagonalHandle> ||
		              std::same_as<Handle, circuit::DenseProjectorHandle>) {
			if (value &&
			    circuit::PayloadNumericsAccess::fingerprint(*value) != expected) {
				return PayloadIssue{PayloadIssueCode::numeric_environment_mismatch,
				                    payload_index, payload.index()};
			}
		} else if constexpr (std::same_as<Handle, circuit::ProjectorHandle>) {
			if (!value || !inspect_nested_projector) {
				return std::nullopt;
			}
			return std::visit(
					[&](auto const& projector) -> std::optional<PayloadIssue> {
						using Projector = std::remove_cvref_t<decltype(projector)>;
						if constexpr (std::same_as<Projector, circuit::IsometryProjector>) {
							if (!projector.isometry) {
								return PayloadIssue{PayloadIssueCode::null_handle,
						                        payload_index, payload.index()};
							}
							if (circuit::PayloadNumericsAccess::fingerprint(
											*projector.isometry) != expected) {
								return PayloadIssue{
										PayloadIssueCode::numeric_environment_mismatch,
										payload_index, payload.index()};
							}
						} else if constexpr (std::same_as<Projector,
				                                      circuit::DenseProjector>) {
							if (!projector.projector) {
								return PayloadIssue{PayloadIssueCode::null_handle,
						                        payload_index, payload.index()};
							}
							if (circuit::PayloadNumericsAccess::fingerprint(
											*projector.projector) != expected) {
								return PayloadIssue{
										PayloadIssueCode::numeric_environment_mismatch,
										payload_index, payload.index()};
							}
						}
						return std::nullopt;
					},
					*value);
		}
		return std::nullopt;
	};
	return std::visit(mismatch, payload);
}

template <class Gate>
[[nodiscard]] auto validate_gate_instruction(
		InstructionView const& view,
		LoweredProgram const& program,
		NumericEnvironmentFingerprint const& fingerprint)
		-> std::expected<void, InstructionIssue> {
	using Traits = gates::gate_traits<Gate>;
	if (!valid_target_arity<typename Traits::arity>(view.targets.size())) {
		return std::unexpected(instruction_issue(
				InstructionIssueCode::invalid, InstructionField::targets,
				view.instruction_index, view.targets.size()));
	}
	if (view.scalars.size() != Traits::scalar_names.size()) {
		return std::unexpected(
				instruction_issue(InstructionIssueCode::invalid,
		                      InstructionField::scalars, view.instruction_index,
		                      view.scalars.size(), Traits::scalar_names.size()));
	}
	if (!instruction_validation_traits<Gate>::accepts_payload_count(
					view.payloads.size())) {
		return std::unexpected(instruction_issue(
				InstructionIssueCode::invalid, InstructionField::payloads,
				view.instruction_index, view.payloads.size()));
	}
	for (auto const position :
	     std::views::iota(std::size_t{}, view.scalars.size())) {
		if (!std::isfinite(view.scalars[position])) {
			return std::unexpected(instruction_issue(
					InstructionIssueCode::invalid, InstructionField::scalars,
					view.instruction_index, position));
		}
	}
	if constexpr (uses_structural_control_workspace<Gate>) {
		if (!structural_control_count(view.targets.size(), view.controls.size())) {
			return std::unexpected(instruction_issue(
					InstructionIssueCode::size_overflow, InstructionField::controls,
					view.instruction_index, view.controls.size(),
					view.targets.size() - 1U, static_cast<std::size_t>(INT_MAX)));
		}
	}
	for (auto const position :
	     std::views::iota(std::size_t{}, view.targets.size())) {
		auto const value = view.targets[position].value;
		if (value > static_cast<std::uint32_t>(INT_MAX)) {
			return std::unexpected(instruction_issue(
					InstructionIssueCode::size_overflow, InstructionField::qubit,
					view.instruction_index, position, value,
					static_cast<std::size_t>(INT_MAX)));
		}
		if (value >= program.required_qubits) {
			return std::unexpected(instruction_issue(
					InstructionIssueCode::invalid, InstructionField::qubit,
					view.instruction_index, position, value, program.required_qubits));
		}
	}
	for (auto const position :
	     std::views::iota(std::size_t{}, view.controls.size())) {
		auto const value = view.controls[position].qubit.value;
		if (value > static_cast<std::uint32_t>(INT_MAX)) {
			return std::unexpected(instruction_issue(
					InstructionIssueCode::size_overflow, InstructionField::qubit,
					view.instruction_index, view.targets.size() + position, value,
					static_cast<std::size_t>(INT_MAX)));
		}
		if (value >= program.required_qubits) {
			return std::unexpected(instruction_issue(
					InstructionIssueCode::invalid, InstructionField::qubit,
					view.instruction_index, view.targets.size() + position, value,
					program.required_qubits));
		}
	}
	for (auto const second :
	     std::views::iota(std::min(std::size_t{1U}, view.targets.size()),
	                      view.targets.size())) {
		auto const first =
				std::ranges::find(view.targets.first(second), view.targets[second]);
		if (first != view.targets.begin() + static_cast<std::ptrdiff_t>(second)) {
			return std::unexpected(instruction_issue(
					InstructionIssueCode::invalid, InstructionField::targets,
					view.instruction_index,
					static_cast<std::size_t>(std::distance(view.targets.begin(), first)),
					second, view.targets[second].value));
		}
	}
	for (auto const second :
	     std::views::iota(std::min(std::size_t{1U}, view.controls.size()),
	                      view.controls.size())) {
		auto const first = std::ranges::find(view.controls.first(second),
		                                     view.controls[second].qubit,
		                                     &circuit::Control::qubit);
		if (first != view.controls.begin() + static_cast<std::ptrdiff_t>(second)) {
			auto const first_position =
					static_cast<std::size_t>(std::distance(view.controls.begin(), first));
			return std::unexpected(instruction_issue(
					InstructionIssueCode::invalid,
					first->on == view.controls[second].on
							? InstructionField::controls
							: InstructionField::control_state,
					view.instruction_index, first_position, second,
					view.controls[second].qubit.value,
					static_cast<std::uint64_t>(first->on) << 1U |
							static_cast<std::uint64_t>(view.controls[second].on)));
		}
	}
	for (auto const control_position :
	     std::views::iota(std::size_t{}, view.controls.size())) {
		auto const target =
				std::ranges::find(view.targets, view.controls[control_position].qubit);
		if (target != view.targets.end()) {
			return std::unexpected(instruction_issue(
					InstructionIssueCode::invalid, InstructionField::overlap,
					view.instruction_index,
					static_cast<std::size_t>(std::distance(view.targets.begin(), target)),
					control_position, target->value));
		}
	}
	if (auto payload = validate_payload<Gate>(view, program); !payload) {
		return payload;
	}
	for (auto const position :
	     std::views::iota(std::size_t{}, view.payloads.size())) {
		auto const global =
				static_cast<std::size_t>(view.instruction.get().payloads.offset) +
				position;
		if (auto mismatch = payload_environment_issue(view.payloads[position],
		                                              global, fingerprint, false)) {
			return std::unexpected(payload_issue_as_instruction(
					*mismatch, view.instruction_index,
					mismatch->code == PayloadIssueCode::numeric_environment_mismatch
							? InstructionField::coefficient
							: InstructionField::payloads));
		}
	}
	return {};
}

using InstructionValidator = auto (*)(InstructionView const&,
                                      LoweredProgram const&,
                                      NumericEnvironmentFingerprint const&)
		-> std::expected<void, InstructionIssue>;

template <class... Gate>
[[nodiscard]] consteval auto make_validation_dispatch(
		boost::mp11::mp_list<Gate...>) {
	return std::array<InstructionValidator, sizeof...(Gate)>{
			&validate_gate_instruction<Gate>...};
}

inline constexpr auto validation_dispatch =
		make_validation_dispatch(gates::gate_registry{});

}  // namespace

auto testing::projector_issue_as_instruction(ScratchIssue const& issue,
                                             std::size_t instruction) noexcept
		-> InstructionIssue {
	return scratch_issue_as_instruction(issue, instruction);
}

auto checked_instruction(LoweredProgram const& program,
                         std::size_t instruction_index) noexcept
		-> std::expected<InstructionView, InstructionIssue> {
	if (instruction_index >= program.instructions.size()) {
		return std::unexpected(instruction_issue(
				InstructionIssueCode::invalid, InstructionField::ordinal,
				instruction_index, instruction_index, program.instructions.size()));
	}
	auto const& instruction = program.instructions[instruction_index];
	if (instruction.gate_ordinal >= validation_dispatch.size()) {
		return std::unexpected(instruction_issue(
				InstructionIssueCode::invalid, InstructionField::ordinal,
				instruction_index, instruction.gate_ordinal,
				validation_dispatch.size()));
	}
	auto targets =
			checked_operand_slice(instruction.targets, program.targets,
	                          InstructionField::targets, instruction_index);
	if (!targets) {
		return std::unexpected(targets.error());
	}
	auto controls =
			checked_operand_slice(instruction.controls, program.controls,
	                          InstructionField::controls, instruction_index);
	if (!controls) {
		return std::unexpected(controls.error());
	}
	auto scalars =
			checked_operand_slice(instruction.scalars, program.scalars,
	                          InstructionField::scalars, instruction_index);
	if (!scalars) {
		return std::unexpected(scalars.error());
	}
	auto payloads =
			checked_operand_slice(instruction.payloads, program.payloads,
	                          InstructionField::payloads, instruction_index);
	if (!payloads) {
		return std::unexpected(payloads.error());
	}
	if (instruction.orientation != gates::Orientation::forward &&
	    instruction.orientation != gates::Orientation::adjoint) {
		return std::unexpected(instruction_issue(
				InstructionIssueCode::invalid, InstructionField::ordinal,
				instruction_index,
				static_cast<std::underlying_type_t<gates::Orientation>>(
						instruction.orientation),
				2U));
	}
	return InstructionView{
			.instruction_index = instruction_index,
			.instruction = std::cref(instruction),
			.targets = *targets,
			.controls = *controls,
			.scalars = *scalars,
			.payloads = *payloads,
	};
}

auto ValidatedLoweredProgram::instruction(
		std::size_t instruction_index) const noexcept -> InstructionView {
	auto const& selected_program = program();
	assert(instruction_index < selected_program.instructions.size());
	auto const& selected = selected_program.instructions[instruction_index];
	return InstructionView{
			.instruction_index = instruction_index,
			.instruction = std::cref(selected),
			.targets = std::span{selected_program.targets}.subspan(
					selected.targets.offset, selected.targets.count),
			.controls = std::span{selected_program.controls}.subspan(
					selected.controls.offset, selected.controls.count),
			.scalars = std::span{selected_program.scalars}.subspan(
					selected.scalars.offset, selected.scalars.count),
			.payloads = std::span{selected_program.payloads}.subspan(
					selected.payloads.offset, selected.payloads.count),
	};
}

auto classify_native_request(PreparedPayloadHandle const& payload,
                             std::size_t payload_index) noexcept
		-> std::expected<std::optional<NativeRequest>, PayloadIssue> {
	return std::visit(
			[&](auto const& handle)
					-> std::expected<std::optional<NativeRequest>, PayloadIssue> {
				using Handle = std::remove_cvref_t<decltype(handle)>;
				if (!handle) {
					return std::unexpected(PayloadIssue{
							.code = PayloadIssueCode::null_handle,
							.payload_index = payload_index,
							.alternative = payload.index(),
					});
				}
				if constexpr (std::same_as<Handle, circuit::UnitaryHandle>) {
					return NativeRequest{
							.representation = NativeRepresentation::dense,
							.identity = PayloadIdentity{reinterpret_cast<std::uintptr_t>(
									handle.get())},
					};
				} else if constexpr (std::same_as<Handle, circuit::DiagonalHandle>) {
					return NativeRequest{
							.representation = NativeRepresentation::diagonal,
							.identity = PayloadIdentity{reinterpret_cast<std::uintptr_t>(
									handle.get())},
					};
				}
				return std::optional<NativeRequest>{};
			},
			payload);
}

auto validate_lowered_program(LoweredProgram const& program,
                              NumericEnvironmentFingerprint const& fingerprint)
		-> std::expected<ValidatedLoweredProgram, ProgramIssue> {
	return validate_lowered_program(program, fingerprint, {});
}

auto validate_lowered_program(LoweredProgram const& program,
                              NumericEnvironmentFingerprint const& fingerprint,
                              ValidationObserverRef observer)
		-> std::expected<ValidatedLoweredProgram, ProgramIssue> {
	if (program.required_qubits > static_cast<std::uint32_t>(INT_MAX)) {
		return std::unexpected(ProgramIssue{instruction_issue(
				InstructionIssueCode::size_overflow, InstructionField::qubit, 0U,
				program.required_qubits, static_cast<std::size_t>(INT_MAX))});
	}
	auto validated_payloads = std::vector<bool>(program.payloads.size(), false);
	for (auto const instruction_index :
	     std::views::iota(std::size_t{}, program.instructions.size())) {
		auto view = checked_instruction(program, instruction_index);
		if (!view) {
			return std::unexpected(ProgramIssue{view.error()});
		}
		auto validated = validation_dispatch[view->instruction.get().gate_ordinal](
				*view, program, fingerprint);
		if (!validated) {
			return std::unexpected(ProgramIssue{validated.error()});
		}
		for (auto const position :
		     std::views::iota(std::size_t{}, view->payloads.size())) {
			auto const payload_index =
					static_cast<std::size_t>(view->instruction.get().payloads.offset) +
					position;
			validated_payloads[payload_index] = true;
		}
		observer.observe(instruction_index);
	}
	for (auto const payload_index :
	     std::views::iota(std::size_t{}, program.payloads.size())) {
		if (validated_payloads[payload_index]) {
			continue;
		}
		if (auto classified = classify_native_request(
						program.payloads[payload_index], payload_index);
		    !classified) {
			return std::unexpected(ProgramIssue{classified.error()});
		}
		if (auto mismatch =
		        payload_environment_issue(program.payloads[payload_index],
		                                  payload_index, fingerprint, true)) {
			return std::unexpected(ProgramIssue{*mismatch});
		}
	}
	return ValidatedLoweredProgram{program};
}

}  // namespace qsvt_tools::backend::quest::detail
