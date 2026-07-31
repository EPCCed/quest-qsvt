#include "detail/structured_scratch.hpp"

#include <boost/mp11/algorithm.hpp>

#include <algorithm>
#include <climits>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <limits>
#include <ranges>
#include <span>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace qsvt_tools::backend::quest::detail {
namespace {

using testing::ScratchLimits;

template <class Handle>
inline constexpr auto prepared_payload_index =
		boost::mp11::mp_find<PreparedPayloadHandle, Handle>::value;

static_assert(prepared_payload_index<circuit::IsometryHandle> <
              std::variant_size_v<PreparedPayloadHandle>);
static_assert(prepared_payload_index<circuit::DenseProjectorHandle> <
              std::variant_size_v<PreparedPayloadHandle>);
static_assert(prepared_payload_index<circuit::ProjectorHandle> <
              std::variant_size_v<PreparedPayloadHandle>);

template <class Payload>
[[nodiscard]] auto structured_application_identity(
		Payload const& payload,
		double phase,
		gates::Orientation orientation,
		ProjectorView view,
		ProjectorTransform transform) noexcept -> ApplicationIdentity {
	return ApplicationIdentity{
			.source_identity =
					reinterpret_cast<std::uintptr_t>(std::addressof(payload)),
			.parameter_bits = std::bit_cast<std::uint64_t>(phase),
			.mode_bits = static_cast<std::uint64_t>(orientation) |
	                 (static_cast<std::uint64_t>(view) << 8U) |
	                 (static_cast<std::uint64_t>(transform) << 16U),
	};
}

[[nodiscard]] constexpr auto issue(ScratchIssueCode code,
                                   ScratchField field,
                                   std::uint32_t arity,
                                   std::size_t current,
                                   std::size_t append,
                                   std::size_t capacity) noexcept
		-> ScratchIssue {
	return ScratchIssue{code, field, arity, current, append, capacity};
}

[[nodiscard]] constexpr auto minimum_limits(ScratchLimits left,
                                            ScratchLimits const& right) noexcept
		-> ScratchLimits {
	left.max_native_arity =
			std::min(left.max_native_arity, right.max_native_arity);
	left.max_dimension_exponent =
			std::min(left.max_dimension_exponent, right.max_dimension_exponent);
	left.max_element_exponent =
			std::min(left.max_element_exponent, right.max_element_exponent);
	left.max_element_bytes =
			std::min(left.max_element_bytes, right.max_element_bytes);
	left.max_resident_bytes =
			std::min(left.max_resident_bytes, right.max_resident_bytes);
	left.max_entries = std::min(left.max_entries, right.max_entries);
	left.max_coordinate_controls =
			std::min(left.max_coordinate_controls, right.max_coordinate_controls);
	left.max_control_buffer =
			std::min(left.max_control_buffer, right.max_control_buffer);
	left.max_state_buffer =
			std::min(left.max_state_buffer, right.max_state_buffer);
	left.max_requested_control_bytes = std::min(
			left.max_requested_control_bytes, right.max_requested_control_bytes);
	left.max_requested_state_bytes =
			std::min(left.max_requested_state_bytes, right.max_requested_state_bytes);
	left.max_requested_workspace_bytes = std::min(
			left.max_requested_workspace_bytes, right.max_requested_workspace_bytes);
	left.max_entry_capacity_bytes =
			std::min(left.max_entry_capacity_bytes, right.max_entry_capacity_bytes);
	left.max_actual_control_bytes =
			std::min(left.max_actual_control_bytes, right.max_actual_control_bytes);
	left.max_actual_state_bytes =
			std::min(left.max_actual_state_bytes, right.max_actual_state_bytes);
	left.max_actual_workspace_bytes = std::min(left.max_actual_workspace_bytes,
	                                           right.max_actual_workspace_bytes);
	return left;
}

[[nodiscard]] auto effective_limits(ScratchLimits const& requested) noexcept
		-> ScratchLimits {
	return minimum_limits(testing::production_scratch_limits(), requested);
}

template <class Value>
[[nodiscard]] constexpr auto slice_valid(
		Slice32 slice,
		std::vector<Value> const& values) noexcept -> bool {
	auto const offset = static_cast<std::size_t>(slice.offset);
	auto const count = static_cast<std::size_t>(slice.count);
	return offset <= values.size() && count <= values.size() - offset;
}

template <class Value>
[[nodiscard]] auto slice_view(Slice32 slice,
                              std::vector<Value> const& values) noexcept
		-> std::span<Value const> {
	return std::span<Value const>{values}.subspan(slice.offset, slice.count);
}

[[nodiscard]] constexpr auto is_projector_ordinal(
		std::uint16_t ordinal) noexcept -> bool {
	return ordinal == lowering_traits<gates::ProjectorPhase>::gate_ordinal ||
	       ordinal == lowering_traits<gates::ProjectorReflection>::gate_ordinal;
}

[[nodiscard]] auto instruction_issue(std::uint32_t arity,
                                     std::size_t instruction,
                                     std::size_t instruction_count) noexcept
		-> ScratchIssue {
	return issue(ScratchIssueCode::plan_inconsistent, ScratchField::instruction,
	             arity, instruction, 0U, instruction_count);
}

[[nodiscard]] auto coordinate_payload(
		PreparedPayloadHandle const& payload) noexcept
		-> std::pair<circuit::ProjectorHandle const*,
                 circuit::CoordinateProjector const*> {
	auto const* handle = std::get_if<circuit::ProjectorHandle>(&payload);
	if (handle == nullptr || !*handle) {
		return {};
	}
	auto const* coordinate =
			std::get_if<circuit::CoordinateProjector>(handle->get());
	return {handle, coordinate};
}

void merge_coordinate_cubes(std::vector<CoordinateCube>& cubes,
                            std::size_t offset,
                            std::size_t arity) {
	auto merged_in_pass = false;
	do {
		merged_in_pass = false;
		for (auto const bit : std::views::iota(std::size_t{}, arity)) {
			auto const bit_mask = std::size_t{1U} << bit;
			auto const first = cubes.begin() + static_cast<std::ptrdiff_t>(offset);
			std::ranges::sort(
					std::ranges::subrange{first, cubes.end()},
					[bit_mask](CoordinateCube left, CoordinateCube right) noexcept {
						if (left.fixed_mask != right.fixed_mask) {
							return left.fixed_mask < right.fixed_mask;
						}
						auto const left_prefix = left.fixed_bits & ~bit_mask;
						auto const right_prefix = right.fixed_bits & ~bit_mask;
						if (left_prefix != right_prefix) {
							return left_prefix < right_prefix;
						}
						return (left.fixed_bits & bit_mask) < (right.fixed_bits & bit_mask);
					});

			auto read = offset;
			auto write = offset;
			auto merged_for_bit = false;
			while (read < cubes.size()) {
				if (read + 1U < cubes.size()) {
					auto const left = cubes[read];
					auto const right = cubes[read + 1U];
					auto const siblings =
							(left.fixed_mask & bit_mask) != 0U &&
							left.fixed_mask == right.fixed_mask &&
							(left.fixed_bits ^ right.fixed_bits) == bit_mask;
					if (siblings) {
						cubes[write++] = CoordinateCube{
								.fixed_mask = left.fixed_mask & ~bit_mask,
								.fixed_bits = left.fixed_bits & ~bit_mask,
						};
						read += 2U;
						merged_for_bit = true;
						continue;
					}
				}
				if (write != read) {
					cubes[write] = cubes[read];
				}
				++write;
				++read;
			}
			if (write != cubes.size()) {
				cubes.erase(cubes.begin() + static_cast<std::ptrdiff_t>(write),
				            cubes.end());
			}
			merged_in_pass = merged_in_pass || merged_for_bit;
		}
	} while (merged_in_pass);

	auto const first = cubes.begin() + static_cast<std::ptrdiff_t>(offset);
	std::ranges::sort(std::ranges::subrange{first, cubes.end()},
	                  [](CoordinateCube left, CoordinateCube right) noexcept {
											return left.fixed_mask != right.fixed_mask
		                             ? left.fixed_mask < right.fixed_mask
		                             : left.fixed_bits < right.fixed_bits;
										});
}

void append_coordinate_cover(std::vector<CoordinateCube>& cubes,
                             circuit::CoordinateProjector const& projector) {
	auto const offset = cubes.size();
	auto const full_mask = projector.dimension - 1U;
	std::ranges::transform(projector.basis_indices, std::back_inserter(cubes),
	                       [full_mask](std::size_t basis) {
													 return CoordinateCube{.fixed_mask = full_mask,
		                                             .fixed_bits = basis};
												 });
	merge_coordinate_cubes(
			cubes, offset,
			static_cast<std::size_t>(std::bit_width(projector.dimension) - 1));
}

[[nodiscard]] auto decode_projector_impl(
		LoweredProgram const& program,
		std::size_t instruction_index,
		ScratchLimits const& requested_limits) noexcept
		-> std::expected<DecodedProjector, ScratchIssue> {
	auto const limits = effective_limits(requested_limits);
	if (instruction_index >= program.instructions.size()) {
		return std::unexpected(
				instruction_issue(0U, instruction_index, program.instructions.size()));
	}
	auto const& instruction = program.instructions[instruction_index];
	auto const arity = instruction.targets.count;
	if (!is_projector_ordinal(instruction.gate_ordinal) ||
	    !slice_valid(instruction.targets, program.targets) ||
	    !slice_valid(instruction.controls, program.controls) ||
	    !slice_valid(instruction.scalars, program.scalars) ||
	    !slice_valid(instruction.payloads, program.payloads)) {
		return std::unexpected(instruction_issue(arity, instruction_index,
		                                         program.instructions.size()));
	}

	auto const transform =
			instruction.gate_ordinal ==
							lowering_traits<gates::ProjectorPhase>::gate_ordinal
					? ProjectorTransform::phase
					: ProjectorTransform::reflection;
	auto const expected_scalars = transform == ProjectorTransform::phase
	                                  ? std::uint32_t{1U}
	                                  : std::uint32_t{};
	if (instruction.scalars.count != expected_scalars) {
		return std::unexpected(instruction_issue(arity, instruction_index,
		                                         program.instructions.size()));
	}
	if (arity == 0U) {
		return std::unexpected(issue(ScratchIssueCode::plan_inconsistent,
		                             ScratchField::arity, 0U, 0U, 0U, 1U));
	}
	if (static_cast<std::size_t>(arity) > limits.max_native_arity) {
		return std::unexpected(issue(ScratchIssueCode::size_overflow,
		                             ScratchField::arity, arity, 0U, arity,
		                             limits.max_native_arity));
	}
	if (static_cast<std::size_t>(arity) > limits.max_dimension_exponent) {
		return std::unexpected(issue(ScratchIssueCode::size_overflow,
		                             ScratchField::matrix_dimension, arity, 0U,
		                             arity, limits.max_dimension_exponent));
	}
	auto const dimension = std::size_t{1} << arity;
	auto const payloads = slice_view(instruction.payloads, program.payloads);
	if (payloads.empty()) {
		return std::unexpected(issue(ScratchIssueCode::plan_inconsistent,
		                             ScratchField::projector_payload, arity, 0U, 0U,
		                             1U));
	}
	constexpr auto projector_index =
			prepared_payload_index<circuit::ProjectorHandle>;
	if (payloads[0].index() != projector_index) {
		return std::unexpected(issue(ScratchIssueCode::plan_inconsistent,
		                             ScratchField::projector_payload, arity, 0U,
		                             payloads[0].index(), projector_index));
	}
	auto const& outer = std::get<circuit::ProjectorHandle>(payloads[0]);
	if (!outer) {
		return std::unexpected(issue(ScratchIssueCode::plan_inconsistent,
		                             ScratchField::projector_payload, arity, 0U, 0U,
		                             1U));
	}

	auto const targets = slice_view(instruction.targets, program.targets);
	auto const controls = slice_view(instruction.controls, program.controls);
	auto const phase = transform == ProjectorTransform::phase
	                       ? slice_view(instruction.scalars, program.scalars)[0]
	                       : 0.0;
	auto const projector_view =
			instruction.orientation == gates::Orientation::forward
					? ProjectorView::direct
					: ProjectorView::adjoint;

	return std::visit(
			[&](auto const& projector)
					-> std::expected<DecodedProjector, ScratchIssue> {
				using Projector = std::remove_cvref_t<decltype(projector)>;
				if constexpr (std::same_as<Projector, circuit::CoordinateProjector>) {
					if (payloads.size() != 1U) {
						return std::unexpected(issue(ScratchIssueCode::plan_inconsistent,
				                                 ScratchField::projector_payload, arity,
				                                 payloads.size(), 0U, 1U));
					}
					if (projector.dimension != dimension) {
						return std::unexpected(issue(ScratchIssueCode::plan_inconsistent,
				                                 ScratchField::matrix_dimension, arity,
				                                 projector.dimension, 0U, dimension));
					}
					for (std::size_t position = 0U;
			         position < projector.basis_indices.size(); ++position) {
						auto const basis = projector.basis_indices[position];
						if (basis >= dimension) {
							return std::unexpected(issue(ScratchIssueCode::plan_inconsistent,
					                                 ScratchField::coordinate_basis,
					                                 arity, position, basis, dimension));
						}
						if (position != 0U &&
				        projector.basis_indices[position - 1U] >= basis) {
							return std::unexpected(issue(ScratchIssueCode::plan_inconsistent,
					                                 ScratchField::coordinate_basis,
					                                 arity, position - 1U, position,
					                                 dimension));
						}
					}
					for (std::size_t position = 0U; position < targets.size();
			         ++position) {
						if (targets[position].value > static_cast<std::uint32_t>(INT_MAX)) {
							return std::unexpected(issue(ScratchIssueCode::size_overflow,
					                                 ScratchField::qubit_value, arity,
					                                 position, targets[position].value,
					                                 static_cast<std::size_t>(INT_MAX)));
						}
					}
					for (std::size_t position = 0U; position < controls.size();
			         ++position) {
						if (controls[position].qubit.value >
				        static_cast<std::uint32_t>(INT_MAX)) {
							return std::unexpected(issue(ScratchIssueCode::size_overflow,
					                                 ScratchField::qubit_value, arity,
					                                 targets.size() + position,
					                                 controls[position].qubit.value,
					                                 static_cast<std::size_t>(INT_MAX)));
						}
					}
					auto const outer_controls = controls.size();
					auto const derived_controls = static_cast<std::size_t>(arity) - 1U;
					if (derived_controls > limits.max_coordinate_controls ||
			        outer_controls >
			            limits.max_coordinate_controls - derived_controls) {
						return std::unexpected(
								issue(ScratchIssueCode::size_overflow,
				              ScratchField::coordinate_controls, arity, outer_controls,
				              derived_controls, limits.max_coordinate_controls));
					}
					return DecodedProjector{
							std::in_place_type<DecodedCoordinateProjector>,
							DecodedCoordinateProjector{
									.arity = arity,
									.dimension = dimension,
									.projector_identity = outer.get(),
									.projector = projector,
									.targets = targets,
									.controls = controls,
									.transform = transform,
									.values = coordinate_projector_values(
											transform, phase, instruction.orientation),
							}};
				} else {
					if (payloads.size() != 2U) {
						return std::unexpected(issue(ScratchIssueCode::plan_inconsistent,
				                                 ScratchField::projector_payload, arity,
				                                 payloads.size(), 0U, 2U));
					}
					auto const element_exponent = static_cast<std::size_t>(arity) * 2U;
					if (element_exponent > limits.max_element_exponent) {
						return std::unexpected(issue(
								ScratchIssueCode::size_overflow, ScratchField::matrix_elements,
								arity, arity, arity, limits.max_element_exponent));
					}
					auto const elements = std::size_t{1} << element_exponent;
					auto const matrix_bytes = scratch_detail::checked_bytes(
							elements, sizeof(qcomp), limits.max_element_bytes,
							ScratchField::element_bytes, arity);
					if (!matrix_bytes) {
						return std::unexpected(matrix_bytes.error());
					}

					if constexpr (std::same_as<Projector, circuit::IsometryProjector>) {
						constexpr auto nested_index =
								prepared_payload_index<circuit::IsometryHandle>;
						if (payloads[1].index() != nested_index) {
							return std::unexpected(issue(ScratchIssueCode::plan_inconsistent,
					                                 ScratchField::projector_payload,
					                                 arity, 1U, payloads[1].index(),
					                                 nested_index));
						}
						auto const& nested = std::get<circuit::IsometryHandle>(payloads[1]);
						if (!nested || !projector.isometry ||
				        nested.get() != projector.isometry.get()) {
							return std::unexpected(issue(ScratchIssueCode::plan_inconsistent,
					                                 ScratchField::projector_payload,
					                                 arity, 1U, 0U, 1U));
						}
						auto const rows = static_cast<std::size_t>(nested->value().rows());
						if (rows != dimension) {
							return std::unexpected(issue(ScratchIssueCode::plan_inconsistent,
					                                 ScratchField::matrix_dimension,
					                                 arity, rows, 0U, dimension));
						}
						return DecodedProjector{
								std::in_place_type<DecodedStructuredProjector>,
								DecodedStructuredProjector{
										.arity = arity,
										.dimension = dimension,
										.matrix_bytes = *matrix_bytes,
										.matrix = std::cref(*nested),
										.transform = transform,
										.projector_view = projector_view,
										.coefficients = projector_coefficients(
												transform, phase, instruction.orientation),
										.application = structured_application_identity(
												*nested, phase, instruction.orientation, projector_view,
												transform),
								}};
					} else {
						constexpr auto nested_index =
								prepared_payload_index<circuit::DenseProjectorHandle>;
						if (payloads[1].index() != nested_index) {
							return std::unexpected(issue(ScratchIssueCode::plan_inconsistent,
					                                 ScratchField::projector_payload,
					                                 arity, 1U, payloads[1].index(),
					                                 nested_index));
						}
						auto const& nested =
								std::get<circuit::DenseProjectorHandle>(payloads[1]);
						if (!nested || !projector.projector ||
				        nested.get() != projector.projector.get()) {
							return std::unexpected(issue(ScratchIssueCode::plan_inconsistent,
					                                 ScratchField::projector_payload,
					                                 arity, 1U, 0U, 1U));
						}
						auto const rows = static_cast<std::size_t>(nested->value().rows());
						if (rows != dimension) {
							return std::unexpected(issue(ScratchIssueCode::plan_inconsistent,
					                                 ScratchField::matrix_dimension,
					                                 arity, rows, 0U, dimension));
						}
						return DecodedProjector{
								std::in_place_type<DecodedStructuredProjector>,
								DecodedStructuredProjector{
										.arity = arity,
										.dimension = dimension,
										.matrix_bytes = *matrix_bytes,
										.matrix = std::cref(*nested),
										.transform = transform,
										.projector_view = projector_view,
										.coefficients = projector_coefficients(
												transform, phase, instruction.orientation),
										.application = structured_application_identity(
												*nested, phase, instruction.orientation, projector_view,
												transform),
								}};
					}
				}
			},
			*outer);
}

[[nodiscard]] auto validate_scratch_plan_impl(
		ScratchPlan const& plan,
		ScratchLimits const& requested_limits)
		-> std::expected<void, ScratchIssue> {
	auto const limits = effective_limits(requested_limits);
	for (std::size_t position = 0U; position < plan.arities.size(); ++position) {
		auto const arity = plan.arities[position];
		if (arity == 0U) {
			return std::unexpected(issue(ScratchIssueCode::plan_inconsistent,
			                             ScratchField::arity, 0U, 0U, 0U, 1U));
		}
		if (position != 0U && arity <= plan.arities[position - 1U]) {
			return std::unexpected(issue(
					ScratchIssueCode::plan_inconsistent, ScratchField::entries, arity,
					plan.arities[position - 1U], arity, plan.arities.size()));
		}
	}

	auto resident = std::size_t{};
	for (auto const arity : plan.arities) {
		if (static_cast<std::size_t>(arity) > limits.max_native_arity) {
			return std::unexpected(issue(ScratchIssueCode::size_overflow,
			                             ScratchField::arity, arity, 0U, arity,
			                             limits.max_native_arity));
		}
		if (static_cast<std::size_t>(arity) > limits.max_dimension_exponent) {
			return std::unexpected(issue(ScratchIssueCode::size_overflow,
			                             ScratchField::matrix_dimension, arity, 0U,
			                             arity, limits.max_dimension_exponent));
		}
		auto const exponent = static_cast<std::size_t>(arity) * 2U;
		if (exponent > limits.max_element_exponent) {
			return std::unexpected(issue(ScratchIssueCode::size_overflow,
			                             ScratchField::matrix_elements, arity, arity,
			                             arity, limits.max_element_exponent));
		}
		auto const elements = std::size_t{1} << exponent;
		auto const bytes = scratch_detail::checked_bytes(
				elements, sizeof(qcomp), limits.max_element_bytes,
				ScratchField::element_bytes, arity);
		if (!bytes) {
			return std::unexpected(bytes.error());
		}
		auto const accumulated =
				scratch_detail::checked_sum(resident, *bytes, limits.max_resident_bytes,
		                                ScratchField::resident_bytes, arity);
		if (!accumulated) {
			return std::unexpected(accumulated.error());
		}
		resident = *accumulated;
	}
	if (plan.arities.size() > limits.max_entries) {
		return std::unexpected(issue(ScratchIssueCode::size_overflow,
		                             ScratchField::entries, 0U, 0U,
		                             plan.arities.size(), limits.max_entries));
	}
	if (plan.max_coordinate_controls > limits.max_coordinate_controls) {
		return std::unexpected(issue(
				ScratchIssueCode::size_overflow, ScratchField::coordinate_controls, 0U,
				0U, plan.max_coordinate_controls, limits.max_coordinate_controls));
	}
	if (plan.max_coordinate_controls > limits.max_control_buffer) {
		return std::unexpected(issue(
				ScratchIssueCode::size_overflow, ScratchField::coordinate_controls, 0U,
				0U, plan.max_coordinate_controls, limits.max_control_buffer));
	}
	if (plan.max_coordinate_controls > limits.max_state_buffer) {
		return std::unexpected(
				issue(ScratchIssueCode::size_overflow, ScratchField::coordinate_states,
		          0U, 0U, plan.max_coordinate_controls, limits.max_state_buffer));
	}
	auto const control_bytes = scratch_detail::checked_bytes(
			plan.max_coordinate_controls, sizeof(int),
			limits.max_requested_control_bytes, ScratchField::coordinate_controls);
	if (!control_bytes) {
		return std::unexpected(control_bytes.error());
	}
	auto const state_bytes = scratch_detail::checked_bytes(
			plan.max_coordinate_controls, sizeof(int),
			limits.max_requested_state_bytes, ScratchField::coordinate_states);
	if (!state_bytes) {
		return std::unexpected(state_bytes.error());
	}
	auto const workspace_bytes = scratch_detail::checked_sum(
			*control_bytes, *state_bytes, limits.max_requested_workspace_bytes,
			ScratchField::coordinate_workspace);
	if (!workspace_bytes) {
		return std::unexpected(workspace_bytes.error());
	}
	return {};
}

[[nodiscard]] auto plan_structured_scratch_impl(LoweredProgram const& program,
                                                ScratchLimits const& limits)
		-> std::expected<ScratchPlan, ScratchIssue> {
	auto plan = ScratchPlan{};
	for (std::size_t instruction = 0U; instruction < program.instructions.size();
	     ++instruction) {
		if (!is_projector_ordinal(program.instructions[instruction].gate_ordinal)) {
			continue;
		}
		auto decoded = decode_projector_impl(program, instruction, limits);
		if (!decoded) {
			return std::unexpected(decoded.error());
		}
		std::visit(
				[&](auto const& projector) {
					using Projector = std::remove_cvref_t<decltype(projector)>;
					if constexpr (std::same_as<Projector, DecodedStructuredProjector>) {
						plan.arities.push_back(projector.arity);
					} else {
						auto const controls =
								projector.controls.size() + projector.arity - 1U;
						plan.max_coordinate_controls =
								std::max(plan.max_coordinate_controls, controls);
					}
				},
				*decoded);
	}
	std::ranges::sort(plan.arities);
	auto const unique = std::ranges::unique(plan.arities);
	plan.arities.erase(unique.begin(), unique.end());
	if (auto valid = validate_scratch_plan_impl(plan, limits); !valid) {
		return std::unexpected(valid.error());
	}
	return plan;
}

[[nodiscard]] auto plan_coordinate_cover_impl(
		LoweredProgram const& program,
		testing::CoordinateCoverPlanWork* work)
		-> std::expected<CoordinateCoverPlan, ScratchIssue> {
	auto result = CoordinateCoverPlan{};
	if (program.payloads.size() > result.entries.max_size()) {
		return std::unexpected(issue(
				ScratchIssueCode::size_overflow, ScratchField::coordinate_cover_entries,
				0U, 0U, program.payloads.size(), result.entries.max_size()));
	}
	result.entries.reserve(program.payloads.size());
	for (auto const& payload : program.payloads) {
		if (work != nullptr) {
			++work->payloads_scanned;
		}
		auto const [handle, coordinate] = coordinate_payload(payload);
		if (coordinate == nullptr) {
			continue;
		}
		if (result.coordinate_instructions ==
		    std::numeric_limits<std::size_t>::max()) {
			return std::unexpected(issue(ScratchIssueCode::size_overflow,
			                             ScratchField::coordinate_cover_entries, 0U,
			                             result.coordinate_instructions, 1U,
			                             std::numeric_limits<std::size_t>::max()));
		}
		++result.coordinate_instructions;
		result.entries.push_back(CoordinateCoverPlanEntry{
				.projector = *handle,
		});
	}
	auto order = [&](CoordinateCoverPlanEntry const& left,
	                 CoordinateCoverPlanEntry const& right) {
		if (work != nullptr) {
			++work->identity_order_comparisons;
		}
		return std::less<void const*>{}(left.projector.get(),
		                                right.projector.get());
	};
	std::ranges::sort(result.entries, order);
	auto equal = [&](CoordinateCoverPlanEntry const& left,
	                 CoordinateCoverPlanEntry const& right) {
		if (work != nullptr) {
			++work->identity_equality_comparisons;
		}
		return left.projector.get() == right.projector.get();
	};
	auto const unique = std::ranges::unique(result.entries, equal);
	result.entries.erase(unique.begin(), unique.end());
	result.unique_entries = result.entries.size();
	if (result.unique_entries > std::numeric_limits<std::uint32_t>::max()) {
		return std::unexpected(issue(ScratchIssueCode::size_overflow,
		                             ScratchField::coordinate_cover_entries, 0U, 0U,
		                             result.unique_entries,
		                             std::numeric_limits<std::uint32_t>::max()));
	}
	result.cache_hits = result.coordinate_instructions - result.unique_entries;
	for (auto const& entry : result.entries) {
		auto const* coordinate =
				std::get_if<circuit::CoordinateProjector>(entry.projector.get());
		assert(coordinate != nullptr);
		auto const selected = coordinate->basis_indices.size();
		if (selected >
		    std::numeric_limits<std::uint32_t>::max() - result.cube_capacity) {
			return std::unexpected(issue(ScratchIssueCode::size_overflow,
			                             ScratchField::coordinate_cover_cubes, 0U,
			                             result.cube_capacity, selected,
			                             std::numeric_limits<std::uint32_t>::max()));
		}
		result.cube_capacity += selected;
		if (selected > std::numeric_limits<std::size_t>::max() -
		                   result.uncompressed_selected_count) {
			return std::unexpected(issue(ScratchIssueCode::size_overflow,
			                             ScratchField::coordinate_cover_cubes, 0U,
			                             result.uncompressed_selected_count, selected,
			                             std::numeric_limits<std::size_t>::max()));
		}
		result.uncompressed_selected_count += selected;
	}
	return result;
}

}  // namespace

namespace testing {

auto production_scratch_limits() noexcept -> ScratchLimits {
	constexpr auto maximum = std::numeric_limits<std::size_t>::max();
	constexpr auto maximum_exponent =
			static_cast<std::size_t>(std::numeric_limits<std::size_t>::digits - 1);
	auto const control_max = std::vector<int>{}.max_size();
	return ScratchLimits{
			.max_native_arity = static_cast<std::size_t>(INT_MAX),
			.max_dimension_exponent = maximum_exponent,
			.max_element_exponent = maximum_exponent,
			.max_element_bytes = maximum,
			.max_resident_bytes = maximum,
			.max_entries = std::vector<std::uint32_t>{}.max_size(),
			.max_coordinate_controls = static_cast<std::size_t>(INT_MAX),
			.max_control_buffer = control_max,
			.max_state_buffer = std::vector<int>{}.max_size(),
			.max_requested_control_bytes = maximum,
			.max_requested_state_bytes = maximum,
			.max_requested_workspace_bytes = maximum,
			.max_entry_capacity_bytes = maximum,
			.max_actual_control_bytes = maximum,
			.max_actual_state_bytes = maximum,
			.max_actual_workspace_bytes = maximum,
	};
}

auto decode_projector(LoweredProgram const& program,
                      std::size_t instruction,
                      ScratchLimits const& limits) noexcept
		-> std::expected<DecodedProjector, ScratchIssue> {
	return decode_projector_impl(program, instruction, limits);
}

auto plan_structured_scratch(ValidatedLoweredProgram const& validated,
                             ScratchLimits const& limits)
		-> std::expected<ScratchPlan, ScratchIssue> {
	return plan_structured_scratch_impl(validated.program(), limits);
}

auto validate_scratch_plan(ScratchPlan const& plan, ScratchLimits const& limits)
		-> std::expected<void, ScratchIssue> {
	return validate_scratch_plan_impl(plan, limits);
}

auto prepare_coordinate_workspace(ScratchPlan const& plan,
                                  ScratchLimits const& limits)
		-> std::expected<CoordinateWorkspace, ScratchIssue> {
	return CoordinateWorkspace::prepare_with_limits(plan, limits);
}

auto plan_coordinate_cover(LoweredProgram const& program,
                           CoordinateCoverPlanWork& work)
		-> std::expected<CoordinateCoverPlan, ScratchIssue> {
	return plan_coordinate_cover_impl(program, &work);
}

}  // namespace testing

auto decode_projector(LoweredProgram const& program,
                      std::size_t instruction) noexcept
		-> std::expected<DecodedProjector, ScratchIssue> {
	return decode_projector_impl(program, instruction,
	                             testing::production_scratch_limits());
}

auto plan_structured_scratch(ValidatedLoweredProgram const& validated)
		-> std::expected<ScratchPlan, ScratchIssue> {
	return plan_structured_scratch_impl(validated.program(),
	                                    testing::production_scratch_limits());
}

auto validate_scratch_plan(ScratchPlan const& plan)
		-> std::expected<void, ScratchIssue> {
	return validate_scratch_plan_impl(plan, testing::production_scratch_limits());
}

auto projector_coefficients(ProjectorTransform transform,
                            double phase,
                            gates::Orientation orientation) noexcept
		-> ProjectorCoefficients {
	if (transform == ProjectorTransform::reflection) {
		return ProjectorCoefficients{qcomp{-1.0, 0.0}, qcomp{2.0, 0.0}};
	}
	auto const identity = std::exp(qcomp{0.0, -phase});
	auto const projector = std::exp(qcomp{0.0, phase}) - identity;
	auto const forward = ProjectorCoefficients{identity, projector};
	return orientation == gates::Orientation::forward
	           ? forward
	           : ProjectorCoefficients{std::conj(forward.identity),
	                                   std::conj(forward.projector)};
}

auto coordinate_projector_values(ProjectorTransform transform,
                                 double phase,
                                 gates::Orientation orientation) noexcept
		-> CoordinateProjectorValues {
	if (transform == ProjectorTransform::reflection) {
		return CoordinateProjectorValues{qcomp{-1.0, 0.0}, qcomp{-1.0, 0.0}};
	}
	auto const forward = CoordinateProjectorValues{
			std::exp(qcomp{0.0, -phase}), std::exp(qcomp{0.0, 2.0 * phase})};
	return orientation == gates::Orientation::forward
	           ? forward
	           : CoordinateProjectorValues{std::conj(forward.baseline),
	                                       std::conj(forward.relative)};
}

auto structured_element(DecodedStructuredProjector const& decoded,
                        std::size_t row,
                        std::size_t column) noexcept -> qcomp {
	auto projector_element = [&](std::size_t requested_row,
	                             std::size_t requested_column) noexcept -> qcomp {
		return std::visit(
				[&](auto const& reference) noexcept -> qcomp {
					auto const& matrix = reference.get().value();
					using Payload = std::remove_cvref_t<decltype(reference.get())>;
					if constexpr (std::same_as<Payload, circuit::IsometryPayload>) {
						auto value = qcomp{};
						for (Eigen::Index inner = 0; inner < matrix.cols(); ++inner) {
							value += matrix(static_cast<Eigen::Index>(requested_row), inner) *
					             std::conj(matrix(
													 static_cast<Eigen::Index>(requested_column), inner));
						}
						return value;
					} else {
						return matrix(static_cast<Eigen::Index>(requested_row),
				                  static_cast<Eigen::Index>(requested_column));
					}
				},
				decoded.matrix);
	};
	auto const projector = decoded.projector_view == ProjectorView::direct
	                           ? projector_element(row, column)
	                           : std::conj(projector_element(column, row));
	auto const identity = row == column ? qcomp{1.0, 0.0} : qcomp{};
	return decoded.coefficients.identity * identity +
	       decoded.coefficients.projector * projector;
}

auto CoordinateCoverCache::plan(LoweredProgram const& program)
		-> std::expected<CoordinateCoverPlan, ScratchIssue> {
	return plan_coordinate_cover_impl(program, nullptr);
}

auto CoordinateCoverCache::prepare(CoordinateCoverPlan const& expected)
		-> std::expected<CoordinateCoverCache, ScratchIssue> {
	if (expected.entries.size() != expected.unique_entries ||
	    expected.coordinate_instructions < expected.unique_entries ||
	    expected.cache_hits !=
	        expected.coordinate_instructions - expected.unique_entries) {
		return std::unexpected(issue(
				ScratchIssueCode::plan_inconsistent,
				ScratchField::coordinate_cover_entries, 0U, expected.unique_entries,
				expected.entries.size(), expected.cube_capacity));
	}
	auto selected_capacity = std::size_t{};
	for (auto const index :
	     std::views::iota(std::size_t{}, expected.entries.size())) {
		auto const& entry = expected.entries[index];
		auto const* coordinate =
				entry.projector
						? std::get_if<circuit::CoordinateProjector>(entry.projector.get())
						: nullptr;
		if (coordinate == nullptr ||
		    (index != 0U &&
		     !std::less<void const*>{}(expected.entries[index - 1U].projector.get(),
		                               entry.projector.get()))) {
			return std::unexpected(issue(ScratchIssueCode::plan_inconsistent,
			                             ScratchField::coordinate_cover_entries, 0U,
			                             index, 1U, expected.unique_entries));
		}
		auto const selected = coordinate->basis_indices.size();
		if (selected_capacity > expected.cube_capacity ||
		    selected > expected.cube_capacity - selected_capacity) {
			return std::unexpected(issue(ScratchIssueCode::plan_inconsistent,
			                             ScratchField::coordinate_cover_cubes, 0U,
			                             selected_capacity, selected,
			                             expected.cube_capacity));
		}
		selected_capacity += selected;
	}
	if (selected_capacity != expected.cube_capacity ||
	    selected_capacity != expected.uncompressed_selected_count) {
		return std::unexpected(
				issue(ScratchIssueCode::plan_inconsistent,
		          ScratchField::coordinate_cover_cubes, 0U, selected_capacity,
		          expected.uncompressed_selected_count, expected.cube_capacity));
	}
	auto entries = std::vector<CoordinateCoverEntry>{};
	auto cubes = std::vector<CoordinateCube>{};
	if (expected.unique_entries > entries.max_size()) {
		return std::unexpected(issue(ScratchIssueCode::size_overflow,
		                             ScratchField::coordinate_cover_entries, 0U, 0U,
		                             expected.unique_entries, entries.max_size()));
	}
	if (expected.cube_capacity > cubes.max_size()) {
		return std::unexpected(issue(ScratchIssueCode::size_overflow,
		                             ScratchField::coordinate_cover_cubes, 0U, 0U,
		                             expected.cube_capacity, cubes.max_size()));
	}
	entries.reserve(expected.unique_entries);
	cubes.reserve(expected.cube_capacity);
	for (auto const& planned : expected.entries) {
		auto const* coordinate =
				std::get_if<circuit::CoordinateProjector>(planned.projector.get());
		assert(coordinate != nullptr);
		auto const offset = cubes.size();
		append_coordinate_cover(cubes, *coordinate);
		auto const count = cubes.size() - offset;
		assert(offset <= std::numeric_limits<std::uint32_t>::max());
		assert(count <= std::numeric_limits<std::uint32_t>::max());
		entries.push_back(CoordinateCoverEntry{
				.projector = planned.projector,
				.cubes = {.offset = static_cast<std::uint32_t>(offset),
		              .count = static_cast<std::uint32_t>(count)},
				.dimension = coordinate->dimension,
				.selected_count = coordinate->basis_indices.size(),
		});
	}
	assert(entries.size() == expected.unique_entries);
	assert(cubes.size() <= expected.cube_capacity);
	return CoordinateCoverCache{std::move(entries), std::move(cubes),
	                            expected.cache_hits,
	                            expected.uncompressed_selected_count};
}

auto CoordinateCoverCache::find(void const* projector_identity) const noexcept
		-> std::optional<std::size_t> {
	auto const found = std::lower_bound(
			entries_.begin(), entries_.end(), projector_identity,
			[](CoordinateCoverEntry const& entry, void const* identity) {
				return std::less<void const*>{}(entry.projector.get(), identity);
			});
	if (found == entries_.end() || found->projector.get() != projector_identity) {
		return std::nullopt;
	}
	return static_cast<std::size_t>(std::distance(entries_.begin(), found));
}

auto CoordinateCoverCache::entry(std::size_t index) const noexcept
		-> CoordinateCoverEntry const& {
	assert(index < entries_.size());
	return entries_[index];
}

auto CoordinateCoverCache::cubes(std::size_t index) const noexcept
		-> std::span<CoordinateCube const> {
	auto const& selected = entry(index);
	assert(static_cast<std::size_t>(selected.cubes.offset) <= cubes_.size());
	assert(static_cast<std::size_t>(selected.cubes.count) <=
	       cubes_.size() - selected.cubes.offset);
	return std::span<CoordinateCube const>{cubes_}.subspan(selected.cubes.offset,
	                                                       selected.cubes.count);
}

auto CoordinateCoverCache::stats() const noexcept -> CoordinateCoverCacheStats {
	return {
			.unique_entries = entries_.size(),
			.cubes = cubes_.size(),
			.cube_capacity = cubes_.capacity(),
			.cache_hits = cache_hits_,
			.uncompressed_selected_count = uncompressed_selected_count_,
	};
}

auto CoordinateWorkspace::prepare(ScratchPlan const& plan)
		-> std::expected<CoordinateWorkspace, ScratchIssue> {
	return prepare_with_limits(plan, testing::production_scratch_limits());
}

auto CoordinateWorkspace::prepare_with_limits(
		ScratchPlan const& plan,
		ScratchLimits const& requested_limits)
		-> std::expected<CoordinateWorkspace, ScratchIssue> {
	auto const limits = effective_limits(requested_limits);
	if (auto valid = validate_scratch_plan_impl(plan, limits); !valid) {
		return std::unexpected(valid.error());
	}
	auto controls = std::vector<int>{};
	auto states = std::vector<int>{};
	controls.resize(plan.max_coordinate_controls);
	states.resize(plan.max_coordinate_controls);
	auto const control_capacity = controls.capacity();
	auto const state_capacity = states.capacity();
	auto const control_bytes = scratch_detail::checked_bytes(
			control_capacity, sizeof(int), limits.max_actual_control_bytes,
			ScratchField::coordinate_controls);
	if (!control_bytes) {
		return std::unexpected(control_bytes.error());
	}
	auto const state_bytes = scratch_detail::checked_bytes(
			state_capacity, sizeof(int), limits.max_actual_state_bytes,
			ScratchField::coordinate_states);
	if (!state_bytes) {
		return std::unexpected(state_bytes.error());
	}
	auto const capacity_bytes = scratch_detail::checked_sum(
			*control_bytes, *state_bytes, limits.max_actual_workspace_bytes,
			ScratchField::coordinate_workspace);
	if (!capacity_bytes) {
		return std::unexpected(capacity_bytes.error());
	}
	return CoordinateWorkspace{std::move(controls), std::move(states),
	                           CoordinateWorkspaceStats{
																 .control_capacity = control_capacity,
																 .state_capacity = state_capacity,
																 .capacity_bytes = *capacity_bytes,
														 }};
}

auto make_diag1(qcomp zero, qcomp one) noexcept -> DiagMatr1 {
	auto matrix = DiagMatr1{};
	matrix.numQubits = 1;
	matrix.numElems = 2;
	matrix.elems[0] = zero;
	matrix.elems[1] = one;
	return matrix;
}

auto predicted_coordinate_native_calls(
		DecodedCoordinateProjector const& decoded,
		std::span<CoordinateCube const> cover) noexcept -> std::size_t {
	auto const identity = qcomp{1.0, 0.0};
	if (cover.empty()) {
		return decoded.values.baseline == identity ? 0U : 1U;
	}
	auto const selected = decoded.values.baseline * decoded.values.relative;
	if (cover.size() == 1U && cover.front().fixed_mask == 0U) {
		return selected == identity ? 0U : 1U;
	}
	if (cover.size() == 1U && std::has_single_bit(cover.front().fixed_mask)) {
		return decoded.values.baseline == identity && selected == identity ? 0U
		                                                                   : 1U;
	}
	return (decoded.values.baseline == identity ? 0U : 1U) +
	       (decoded.values.relative == identity ? 0U : cover.size());
}

namespace testing {

auto compile_coordinate_cover(circuit::CoordinateProjector const& projector)
		-> std::vector<CoordinateCube> {
	auto cubes = std::vector<CoordinateCube>{};
	cubes.reserve(projector.basis_indices.size());
	append_coordinate_cover(cubes, projector);
	return cubes;
}

}  // namespace testing

}  // namespace qsvt_tools::backend::quest::detail
