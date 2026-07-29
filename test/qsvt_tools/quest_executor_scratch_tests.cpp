#pragma clang diagnostic ignored "-Wc2y-extensions"

#include <backend/quest/detail/lowering.hpp>
#include <backend/quest/detail/structured_scratch.hpp>
#include <backend/quest/detail/unitary_certificate.hpp>

#include "support/failing_native_api.hpp"

#include <circuit/payloads.hpp>
#include <circuit/projector_test_support.hpp>
#include <circuit/values.hpp>
#include <gates/gates.hpp>
#include <gates/traits.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <Eigen/Core>

#include <algorithm>
#include <array>
#include <bit>
#include <climits>
#include <cmath>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <limits>
#include <memory>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace qsvt_tools::backend::quest::detail {

namespace testing {

struct ScratchPoolProbe final {
	template <NativeCompMatrApi Api>
	[[nodiscard]] static auto exhaust_generation(StructuredScratchPool<Api>& pool,
	                                             std::uint32_t arity) noexcept
			-> bool {
		auto const entry = std::ranges::find(
				pool.entries_, arity, &StructuredScratchPool<Api>::ScratchEntry::arity);
		if (entry == pool.entries_.end()) {
			return false;
		}
		entry->content_generation = std::numeric_limits<std::uint64_t>::max();
		entry->ready_generation = std::numeric_limits<std::uint64_t>::max();
		entry->ready = true;
		return true;
	}

	template <NativeCompMatrApi Api>
	[[nodiscard]] static auto entry_capacity(
			StructuredScratchPool<Api> const& pool) noexcept -> std::size_t {
		return pool.entries_.capacity();
	}

	template <NativeCompMatrApi Api>
	[[nodiscard]] static consteval auto entry_size() noexcept -> std::size_t {
		return sizeof(typename StructuredScratchPool<Api>::ScratchEntry);
	}

	template <class Matrix>
	[[nodiscard]] static auto matrix(
			SynchronizedScratchRef<Matrix> const& reference) noexcept
			-> Matrix const& {
		return *reference.matrix_;
	}
};

}  // namespace testing

namespace {

using circuit::Control;
using circuit::Qubit;
using gates::Orientation;
using testing::FailingNativeApi;
using testing::NativeDestroyRecord;
using testing::NativeResourceCounts;
using testing::ScratchLimits;
using FakeScratchPool = StructuredScratchPool<FailingNativeApi>;
using RealScratchPool = StructuredScratchPool<QuestNativeApi>;

[[nodiscard]] constexpr auto permissive_limits() noexcept -> ScratchLimits {
	constexpr auto maximum = std::numeric_limits<std::size_t>::max();
	return ScratchLimits{
			.max_native_arity = static_cast<std::size_t>(INT_MAX),
			.max_dimension_exponent = static_cast<std::size_t>(
					std::numeric_limits<std::size_t>::digits - 1),
			.max_element_exponent = static_cast<std::size_t>(
					std::numeric_limits<std::size_t>::digits - 1),
			.max_element_bytes = maximum,
			.max_resident_bytes = maximum,
			.max_entries = maximum,
			.max_coordinate_controls = static_cast<std::size_t>(INT_MAX),
			.max_control_buffer = maximum,
			.max_state_buffer = maximum,
			.max_requested_control_bytes = maximum,
			.max_requested_state_bytes = maximum,
			.max_requested_workspace_bytes = maximum,
			.max_entry_capacity_bytes = maximum,
			.max_actual_control_bytes = maximum,
			.max_actual_state_bytes = maximum,
			.max_actual_workspace_bytes = maximum,
	};
}

[[nodiscard]] auto complex_isometry(std::size_t rows)
		-> circuit::IsometryHandle {
	auto value = Eigen::MatrixXcd{
			Eigen::MatrixXcd::Zero(static_cast<Eigen::Index>(rows), 1)};
	value(0, 0) = std::complex<double>{0.5, 0.5};
	value(static_cast<Eigen::Index>(rows - 1U), 0) =
			std::complex<double>{0.5, -0.5};
	auto const norm = value.col(0).norm();
	value.col(0) /= norm;
	auto result = circuit::make_isometry(std::move(value));
	REQUIRE(result);
	return *result;
}

[[nodiscard]] auto dense_projector(circuit::IsometryHandle const& isometry)
		-> circuit::DenseProjectorHandle {
	auto value = (isometry->value() * isometry->value().adjoint()).eval();
	auto result = circuit::make_dense_projector(std::move(value));
	REQUIRE(result);
	return *result;
}

[[nodiscard]] auto rounded_dense_projector() -> circuit::DenseProjectorHandle {
	auto value = Eigen::MatrixXcd{Eigen::MatrixXcd::Zero(2, 2)};
	value(0, 0) = 1.0;
	value(0, 1) = std::complex<double>{1e-6, -2e-6};
	auto result = circuit::make_dense_projector(
			std::move(value), circuit::ValidationTolerance{.relative = 1e-4});
	REQUIRE(result);
	return *result;
}

[[nodiscard]] auto coordinate_projector(std::size_t dimension,
                                        std::vector<std::size_t> basis)
		-> circuit::ProjectorHandle {
	auto result = circuit::make_projector(circuit::CoordinateProjector{
			.dimension = dimension,
			.basis_indices = std::move(basis),
	});
	REQUIRE(result);
	return *result;
}

[[nodiscard]] auto unchecked_coordinate_projector(
		std::size_t dimension,
		std::vector<std::size_t> basis) -> circuit::ProjectorHandle {
	return circuit::testing::make_projector_unchecked(
			circuit::CoordinateProjector{
					.dimension = dimension,
					.basis_indices = std::move(basis),
			});
}

[[nodiscard]] auto isometry_projector(circuit::IsometryHandle isometry)
		-> circuit::ProjectorHandle {
	auto result = circuit::make_projector(
			circuit::IsometryProjector{.isometry = std::move(isometry)});
	REQUIRE(result);
	return *result;
}

[[nodiscard]] auto dense_projector_handle(
		circuit::DenseProjectorHandle projector) -> circuit::ProjectorHandle {
	auto result = circuit::make_projector(
			circuit::DenseProjector{.projector = std::move(projector)});
	REQUIRE(result);
	return *result;
}

enum class RequestKind : std::uint8_t { phase, reflection };

[[nodiscard]] auto projector_program(
		circuit::ProjectorHandle projector,
		std::vector<Qubit> targets,
		std::vector<Control> controls = {},
		RequestKind request = RequestKind::phase,
		Orientation orientation = Orientation::forward,
		double phase = 0.37) -> LoweredProgram {
	auto program = LoweredProgram{};
	program.targets = std::move(targets);
	program.controls = std::move(controls);
	if (request == RequestKind::phase) {
		program.scalars.push_back(phase);
	}
	program.payloads.emplace_back(projector);
	if (projector) {
		std::visit(
				[&](auto const& value) {
					using Value = std::remove_cvref_t<decltype(value)>;
					if constexpr (std::same_as<Value, circuit::IsometryProjector>) {
						program.payloads.emplace_back(value.isometry);
					} else if constexpr (std::same_as<Value, circuit::DenseProjector>) {
						program.payloads.emplace_back(value.projector);
					}
				},
				*projector);
	}
	program.instructions.push_back(LoweredInstruction{
			.gate_ordinal =
					request == RequestKind::phase
							? lowering_traits<gates::ProjectorPhase>::gate_ordinal
							: lowering_traits<gates::ProjectorReflection>::gate_ordinal,
			.targets =
					Slice32{0U, static_cast<std::uint32_t>(program.targets.size())},
			.controls =
					Slice32{0U, static_cast<std::uint32_t>(program.controls.size())},
			.scalars =
					Slice32{0U, static_cast<std::uint32_t>(program.scalars.size())},
			.payloads =
					Slice32{0U, static_cast<std::uint32_t>(program.payloads.size())},
			.orientation = orientation,
	});
	std::ranges::for_each(program.targets, [&](Qubit target) {
		program.required_qubits =
				std::max(program.required_qubits, target.value + 1U);
	});
	std::ranges::for_each(program.controls, [&](Control control) {
		program.required_qubits =
				std::max(program.required_qubits, control.qubit.value + 1U);
	});
	return program;
}

void append_program(LoweredProgram& destination, LoweredProgram source) {
	auto const target_offset = destination.targets.size();
	auto const control_offset = destination.controls.size();
	auto const scalar_offset = destination.scalars.size();
	auto const payload_offset = destination.payloads.size();
	std::ranges::for_each(source.instructions, [&](LoweredInstruction& value) {
		value.targets.offset += static_cast<std::uint32_t>(target_offset);
		value.controls.offset += static_cast<std::uint32_t>(control_offset);
		value.scalars.offset += static_cast<std::uint32_t>(scalar_offset);
		value.payloads.offset += static_cast<std::uint32_t>(payload_offset);
	});
	destination.targets.insert(destination.targets.end(), source.targets.begin(),
	                           source.targets.end());
	destination.controls.insert(destination.controls.end(),
	                            source.controls.begin(), source.controls.end());
	destination.scalars.insert(destination.scalars.end(), source.scalars.begin(),
	                           source.scalars.end());
	destination.payloads.insert(destination.payloads.end(),
	                            source.payloads.begin(), source.payloads.end());
	destination.instructions.insert(destination.instructions.end(),
	                                source.instructions.begin(),
	                                source.instructions.end());
	destination.required_qubits =
			std::max(destination.required_qubits, source.required_qubits);
}

[[nodiscard]] auto validated_program(LoweredProgram const& program)
		-> ValidatedLoweredProgram {
	auto fingerprint = circuit::capture_numeric_environment();
	REQUIRE(fingerprint);
	auto validated = validate_lowered_program(program, *fingerprint);
	REQUIRE(validated);
	return std::move(*validated);
}

[[nodiscard]] auto decoded_structured(LoweredProgram const& program)
		-> DecodedStructuredProjector {
	auto decoded = decode_projector(program, 0U);
	REQUIRE(decoded);
	REQUIRE(std::holds_alternative<DecodedStructuredProjector>(*decoded));
	return std::get<DecodedStructuredProjector>(*decoded);
}

[[nodiscard]] auto decoded_coordinate(LoweredProgram const& program)
		-> DecodedCoordinateProjector {
	auto decoded = decode_projector(program, 0U);
	REQUIRE(decoded);
	REQUIRE(std::holds_alternative<DecodedCoordinateProjector>(*decoded));
	return std::get<DecodedCoordinateProjector>(*decoded);
}

void check_scratch_error(ScratchError const& error, ScratchIssue expected) {
	REQUIRE(std::holds_alternative<ScratchIssue>(error));
	CHECK(std::get<ScratchIssue>(error) == expected);
}

void check_native_error(ScratchError const& error, NativeError expected) {
	REQUIRE(std::holds_alternative<NativeError>(error));
	CHECK(std::get<NativeError>(error) == expected);
}

void check_qcomp(qcomp actual, std::complex<double> expected) {
	CHECK(actual.real() == Catch::Approx(expected.real()).margin(1e-13));
	CHECK(actual.imag() == Catch::Approx(expected.imag()).margin(1e-13));
}

[[nodiscard]] auto stored_projector_element(
		DecodedStructuredProjector const& decoded,
		std::size_t row,
		std::size_t column) -> std::complex<double> {
	return std::visit(
			[&](auto const& reference) -> std::complex<double> {
				auto const& payload = reference.get().value();
				using Payload = std::remove_cvref_t<decltype(reference.get())>;
				if constexpr (std::same_as<Payload, circuit::IsometryPayload>) {
					auto const indices = std::views::iota(
							std::size_t{}, static_cast<std::size_t>(payload.cols()));
					return std::accumulate(
							indices.begin(), indices.end(), std::complex<double>{},
							[&](std::complex<double> sum, std::size_t index) {
								return sum +
				               payload(static_cast<Eigen::Index>(row),
				                       static_cast<Eigen::Index>(index)) *
				                   std::conj(payload(static_cast<Eigen::Index>(column),
				                                     static_cast<Eigen::Index>(index)));
							});
				} else {
					return payload(static_cast<Eigen::Index>(row),
			                   static_cast<Eigen::Index>(column));
				}
			},
			decoded.matrix);
}

[[nodiscard]] auto expected_structured(
		DecodedStructuredProjector const& decoded,
		std::size_t row,
		std::size_t column) -> std::complex<double> {
	auto const p =
			decoded.projector_view == ProjectorView::direct
					? stored_projector_element(decoded, row, column)
					: std::conj(stored_projector_element(decoded, column, row));
	auto const identity = row == column ? 1.0 : 0.0;
	auto const identity_coefficient = std::complex<double>{
			static_cast<double>(decoded.coefficients.identity.real()),
			static_cast<double>(decoded.coefficients.identity.imag())};
	auto const projector_coefficient = std::complex<double>{
			static_cast<double>(decoded.coefficients.projector.real()),
			static_cast<double>(decoded.coefficients.projector.imag())};
	return identity_coefficient * identity + projector_coefficient * p;
}

template <class T>
concept RetainsRawPhase = requires(T const& value) { value.phase; };

template <class T>
concept RetainsRawOrientation = requires(T const& value) { value.orientation; };

template <class T>
concept ExposesMatrixMember = requires(T const& value) { value.matrix; };

struct RecordedCoordinateStep final {
	DiagMatr1 matrix{};
	int pivot{};
	std::vector<int> controls;
	std::vector<int> states;
};

[[nodiscard]] auto record_steps(DecodedCoordinateProjector const& decoded,
                                CoordinateWorkspace& workspace)
		-> std::expected<std::vector<RecordedCoordinateStep>, ScratchError> {
	auto records = std::vector<RecordedCoordinateStep>{};
	auto sink =
			[&](CoordinateStep const& step) -> std::expected<void, NativeError> {
		records.push_back(RecordedCoordinateStep{
				.matrix = step.matrix,
				.pivot = step.pivot,
				.controls = {step.controls.begin(), step.controls.end()},
				.states = {step.states.begin(), step.states.end()},
		});
		return {};
	};
	auto const cover = testing::compile_coordinate_cover(decoded.projector.get());
	if (auto result = emit_coordinate(decoded, cover, workspace, sink); !result) {
		return std::unexpected(result.error());
	}
	return records;
}

[[nodiscard]] auto canonical_targets(std::size_t dimension)
		-> std::vector<Qubit> {
	auto const rank =
			static_cast<std::size_t>(std::bit_width(dimension)) - 1U;
	auto targets = std::vector<Qubit>{};
	targets.reserve(rank);
	for (auto const bit : std::views::iota(std::size_t{}, rank)) {
		targets.push_back(Qubit{static_cast<std::uint32_t>(bit)});
	}
	return targets;
}

[[nodiscard]] auto selected_basis(std::size_t dimension, std::uint32_t mask)
		-> std::vector<std::size_t> {
	auto basis = std::vector<std::size_t>{};
	for (auto const index : std::views::iota(std::size_t{}, dimension)) {
		if ((mask & (std::uint32_t{1U} << index)) != 0U) {
			basis.push_back(index);
		}
	}
	return basis;
}

[[nodiscard]] auto emitted_diagonal(
		std::span<RecordedCoordinateStep const> steps,
		std::size_t dimension) -> std::vector<qcomp> {
	auto result = std::vector<qcomp>(dimension, qcomp{1.0, 0.0});
	for (auto const& step : steps) {
		for (auto const basis : std::views::iota(std::size_t{}, dimension)) {
			auto active = true;
			for (auto const position :
			     std::views::iota(std::size_t{}, step.controls.size())) {
				auto const bit = static_cast<std::size_t>(step.controls[position]);
				auto const state = static_cast<int>((basis >> bit) & 1U);
				active = active && state == step.states[position];
			}
			if (active) {
				auto const pivot = static_cast<std::size_t>(step.pivot);
				result[basis] *= step.matrix.elems[(basis >> pivot) & 1U];
			}
		}
	}
	return result;
}

TEST_CASE("Structured scratch types expose the exact private contract",
          "[quest_executor][scratch][types]") {
	STATIC_REQUIRE(
			std::same_as<std::underlying_type_t<ScratchIssueCode>, std::uint8_t>);
	STATIC_REQUIRE(
			std::same_as<std::underlying_type_t<ScratchField>, std::uint8_t>);
	STATIC_REQUIRE(static_cast<std::uint8_t>(ScratchIssueCode::size_overflow) ==
	               0U);
	STATIC_REQUIRE(
			static_cast<std::uint8_t>(ScratchIssueCode::plan_inconsistent) == 1U);
	STATIC_REQUIRE(static_cast<std::uint8_t>(ScratchField::instruction) == 0U);
	STATIC_REQUIRE(static_cast<std::uint8_t>(ScratchField::generation) == 8U);
	STATIC_REQUIRE(
			static_cast<std::uint8_t>(ScratchField::coordinate_workspace) == 13U);
	STATIC_REQUIRE(
			std::same_as<ScratchError, std::variant<NativeError, ScratchIssue>>);
	STATIC_REQUIRE(std::equality_comparable<ScratchIssue>);
	STATIC_REQUIRE(std::equality_comparable<ScratchPlan>);
	STATIC_REQUIRE(std::equality_comparable<StructuredScratchStats>);
	STATIC_REQUIRE(std::equality_comparable<ScratchUseStats>);
	STATIC_REQUIRE(std::equality_comparable<CoordinateWorkspaceStats>);
	STATIC_REQUIRE(std::equality_comparable<ProjectorCoefficients>);
	STATIC_REQUIRE(std::equality_comparable<CoordinateProjectorValues>);
	STATIC_REQUIRE(
			std::same_as<decltype(ProjectorCoefficients::identity), qcomp>);
	STATIC_REQUIRE(
			std::same_as<decltype(ProjectorCoefficients::projector), qcomp>);
	STATIC_REQUIRE(
			std::same_as<decltype(projector_coefficients(ProjectorTransform::phase,
	                                                 0.0, Orientation::forward)),
	                 ProjectorCoefficients>);
	STATIC_REQUIRE(noexcept(projector_coefficients(ProjectorTransform::phase, 0.0,
	                                               Orientation::forward)));
	STATIC_REQUIRE(
			std::same_as<decltype(coordinate_projector_values(
											 ProjectorTransform::phase, 0.0, Orientation::forward)),
	                 CoordinateProjectorValues>);
	STATIC_REQUIRE(noexcept(coordinate_projector_values(
			ProjectorTransform::phase, 0.0, Orientation::forward)));
	STATIC_REQUIRE(
			std::same_as<decltype(ScratchLimits::max_requested_control_bytes),
	                 std::size_t>);
	STATIC_REQUIRE(
			std::same_as<decltype(ScratchLimits::max_requested_state_bytes),
	                 std::size_t>);
	STATIC_REQUIRE(std::same_as<decltype(ScratchLimits::max_actual_control_bytes),
	                            std::size_t>);
	STATIC_REQUIRE(std::same_as<decltype(ScratchLimits::max_actual_state_bytes),
	                            std::size_t>);
	STATIC_REQUIRE(
			std::same_as<
					ProjectorMatrixView,
					std::variant<
							std::reference_wrapper<circuit::IsometryPayload const>,
							std::reference_wrapper<circuit::DenseProjectorPayload const>>>);
	STATIC_REQUIRE(
			std::same_as<DecodedProjector, std::variant<DecodedStructuredProjector,
	                                                DecodedCoordinateProjector>>);
	STATIC_REQUIRE(
			std::same_as<decltype(CoordinateStep::controls), std::span<int>>);
	STATIC_REQUIRE(
			std::same_as<decltype(CoordinateStep::states), std::span<int>>);
	STATIC_REQUIRE(
			std::same_as<decltype(DecodedStructuredProjector::coefficients),
	                 ProjectorCoefficients>);
	STATIC_REQUIRE(
			std::same_as<decltype(DecodedStructuredProjector::projector_view),
	                 ProjectorView>);
	STATIC_REQUIRE(std::same_as<decltype(DecodedCoordinateProjector::values),
	                            CoordinateProjectorValues>);
	STATIC_REQUIRE_FALSE(RetainsRawPhase<DecodedStructuredProjector>);
	STATIC_REQUIRE_FALSE(RetainsRawOrientation<DecodedStructuredProjector>);
	STATIC_REQUIRE_FALSE(RetainsRawPhase<DecodedCoordinateProjector>);
	STATIC_REQUIRE_FALSE(RetainsRawOrientation<DecodedCoordinateProjector>);
	STATIC_REQUIRE(
			std::same_as<gates::gate_traits<gates::ProjectorReflection>::adjoint_rule,
	                 gates::oriented_adjoint_rule>);

	using FakeScratchRef = SynchronizedScratchRef<FailingNativeApi::CompMatrix>;
	STATIC_REQUIRE_FALSE(ExposesMatrixMember<FakeScratchRef>);
	STATIC_REQUIRE(
			std::same_as<decltype(FakeScratchRef::content_generation_identity),
	                 std::uint64_t const*>);
	STATIC_REQUIRE(
			std::same_as<decltype(FakeScratchRef::ready_generation_identity),
	                 std::uint64_t const*>);
	STATIC_REQUIRE(
			std::same_as<decltype(FakeScratchRef::ready_identity), bool const*>);
	STATIC_REQUIRE(
			std::same_as<decltype(FakeScratchRef::generation), std::uint64_t>);

	STATIC_REQUIRE_FALSE(std::copy_constructible<FakeScratchPool>);
	STATIC_REQUIRE_FALSE(std::is_copy_assignable_v<FakeScratchPool>);
	STATIC_REQUIRE(std::is_nothrow_move_constructible_v<FakeScratchPool>);
	STATIC_REQUIRE_FALSE(std::is_move_assignable_v<FakeScratchPool>);
	STATIC_REQUIRE(std::is_nothrow_destructible_v<FakeScratchPool>);
	STATIC_REQUIRE_FALSE(std::copy_constructible<CoordinateWorkspace>);
	STATIC_REQUIRE_FALSE(std::is_copy_assignable_v<CoordinateWorkspace>);
	STATIC_REQUIRE(std::is_nothrow_move_constructible_v<CoordinateWorkspace>);
	STATIC_REQUIRE_FALSE(std::is_move_assignable_v<CoordinateWorkspace>);

	STATIC_REQUIRE(std::same_as<decltype(FakeScratchPool::prepare(
																	std::declval<FailingNativeApi&>(),
																	std::declval<ScratchPlan const&>())),
	                            std::expected<FakeScratchPool, ScratchError>>);
	STATIC_REQUIRE(std::same_as<decltype(RealScratchPool::prepare(
																	std::declval<QuestNativeApi&>(),
																	std::declval<ScratchPlan const&>())),
	                            std::expected<RealScratchPool, ScratchError>>);
	auto sink = [](CoordinateStep const&) -> std::expected<void, NativeError> {
		return {};
	};
	STATIC_REQUIRE(CoordinateSink<decltype(sink)>);
}

TEST_CASE(
		"Scratch planning deduplicates structured arities and bounds coordinates",
		"[quest_executor][scratch][plan]") {
	auto program = LoweredProgram{};
	auto const iso2 = complex_isometry(2U);
	auto const iso4 = complex_isometry(4U);
	append_program(program, projector_program(isometry_projector(iso4),
	                                          {Qubit{2U}, Qubit{0U}}));
	append_program(program, projector_program(coordinate_projector(8U, {0U, 5U}),
	                                          {Qubit{6U}, Qubit{3U}, Qubit{1U}},
	                                          {Control{Qubit{7U}, false},
	                                           Control{Qubit{5U}, true}}));
	append_program(
			program, projector_program(dense_projector_handle(dense_projector(iso2)),
	                               {Qubit{4U}}, {}, RequestKind::reflection));
	append_program(program, projector_program(isometry_projector(iso4),
	                                          {Qubit{2U}, Qubit{0U}}, {},
	                                          RequestKind::reflection));

	auto validated = validated_program(program);
	auto plan = plan_structured_scratch(validated);

	REQUIRE(plan);
	CHECK(plan->arities == std::vector<std::uint32_t>{1U, 2U});
	CHECK(plan->max_coordinate_controls == 4U);
}

TEST_CASE(
		"Projector decoder reports malformed lowered state with exact precedence",
		"[quest_executor][scratch][decode][failure]") {
	auto const iso = complex_isometry(4U);
	auto const outer = isometry_projector(iso);

	SECTION("instruction is checked before operand access") {
		auto program = projector_program(outer, {Qubit{1U}, Qubit{0U}});
		auto result = decode_projector(program, 1U);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::plan_inconsistent,
		                                     ScratchField::instruction, 0U, 1U, 0U,
		                                     1U});
	}

	SECTION("every slice is checked before subspan") {
		auto program = projector_program(outer, {Qubit{1U}, Qubit{0U}});
		program.instructions[0].targets.offset = 2U;
		auto result = decode_projector(program, 0U);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::plan_inconsistent,
		                                     ScratchField::instruction, 2U, 0U, 0U,
		                                     1U});
	}

	SECTION("every slice offset and count is rejected before subspan") {
		using SliceMember = Slice32 LoweredInstruction::*;
		auto const members = std::array<SliceMember, 4>{
				&LoweredInstruction::targets, &LoweredInstruction::controls,
				&LoweredInstruction::scalars, &LoweredInstruction::payloads};
		for (auto const member : members) {
			auto offset_program = projector_program(outer, {Qubit{1U}, Qubit{0U}});
			(offset_program.instructions[0].*member).offset =
					static_cast<std::uint32_t>(
							(offset_program.instructions[0].*member).count + 3U);
			auto offset_result = decode_projector(offset_program, 0U);
			REQUIRE_FALSE(offset_result);
			CHECK(offset_result.error() ==
			      ScratchIssue{ScratchIssueCode::plan_inconsistent,
			                   ScratchField::instruction, 2U, 0U, 0U, 1U});

			auto count_program = projector_program(outer, {Qubit{1U}, Qubit{0U}});
			auto& slice = count_program.instructions[0].*member;
			slice.count = static_cast<std::uint32_t>(slice.count + 3U);
			auto count_result = decode_projector(count_program, 0U);
			REQUIRE_FALSE(count_result);
			auto const expected_arity =
					member == &LoweredInstruction::targets ? 5U : 2U;
			CHECK(count_result.error() ==
			      ScratchIssue{ScratchIssueCode::plan_inconsistent,
			                   ScratchField::instruction, expected_arity, 0U, 0U,
			                   1U});
		}
	}

	SECTION("a non-projector ordinal is rejected before scalar shape") {
		auto program = projector_program(outer, {Qubit{1U}, Qubit{0U}});
		program.instructions[0].gate_ordinal =
				lowering_traits<gates::PauliX>::gate_ordinal;
		program.instructions[0].scalars.count = 0U;
		auto result = decode_projector(program, 0U);
		REQUIRE_FALSE(result);
		CHECK(result.error().field == ScratchField::instruction);
	}

	SECTION("phase scalar count is exact") {
		auto program = projector_program(outer, {Qubit{1U}, Qubit{0U}});
		program.instructions[0].scalars.count = 0U;
		auto result = decode_projector(program, 0U);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::plan_inconsistent,
		                                     ScratchField::instruction, 2U, 0U, 0U,
		                                     1U});
	}

	SECTION("zero arity precedes payload identity") {
		auto program = projector_program(circuit::ProjectorHandle{}, {});
		auto result = decode_projector(program, 0U);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::plan_inconsistent,
		                                     ScratchField::arity, 0U, 0U, 0U, 1U});
	}

	SECTION("outer payload kind is exact") {
		auto program = projector_program(outer, {Qubit{1U}, Qubit{0U}});
		program.payloads[0] = circuit::UnitaryHandle{};
		auto result = decode_projector(program, 0U);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::plan_inconsistent,
		                                     ScratchField::projector_payload, 2U,
		                                     0U, 0U, 5U});
	}

	SECTION("outer payload nullness is distinct from kind") {
		auto program = projector_program(outer, {Qubit{1U}, Qubit{0U}});
		program.payloads[0] = circuit::ProjectorHandle{};
		auto result = decode_projector(program, 0U);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::plan_inconsistent,
		                                     ScratchField::projector_payload, 2U,
		                                     0U, 0U, 1U});
	}

	SECTION("structured payload count is exact") {
		auto program = projector_program(outer, {Qubit{1U}, Qubit{0U}});
		program.instructions[0].payloads.count = 1U;
		auto result = decode_projector(program, 0U);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::plan_inconsistent,
		                                     ScratchField::projector_payload, 2U,
		                                     1U, 0U, 2U});
	}

	SECTION("nested payload kind precedes identity") {
		auto program = projector_program(outer, {Qubit{1U}, Qubit{0U}});
		program.payloads[1] = circuit::DenseProjectorHandle{};
		auto result = decode_projector(program, 0U);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::plan_inconsistent,
		                                     ScratchField::projector_payload, 2U,
		                                     1U, 4U, 1U});
	}

	SECTION("nested payload pointer identity is exact") {
		auto program = projector_program(outer, {Qubit{1U}, Qubit{0U}});
		program.payloads[1] = complex_isometry(4U);
		auto result = decode_projector(program, 0U);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::plan_inconsistent,
		                                     ScratchField::projector_payload, 2U,
		                                     1U, 0U, 1U});
	}

	SECTION("nested payload nullness is checked after its variant") {
		auto program = projector_program(outer, {Qubit{1U}, Qubit{0U}});
		program.payloads[1] = circuit::IsometryHandle{};
		auto result = decode_projector(program, 0U);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::plan_inconsistent,
		                                     ScratchField::projector_payload, 2U,
		                                     1U, 0U, 1U});
	}

	SECTION("structured rows match the decoded dimension") {
		auto program = projector_program(isometry_projector(complex_isometry(2U)),
		                                 {Qubit{1U}, Qubit{0U}});
		auto result = decode_projector(program, 0U);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::plan_inconsistent,
		                                     ScratchField::matrix_dimension, 2U, 2U,
		                                     0U, 4U});
	}

	SECTION("dense-projector rows match the decoded dimension") {
		auto const small = dense_projector(complex_isometry(2U));
		auto program = projector_program(dense_projector_handle(small),
		                                 {Qubit{1U}, Qubit{0U}});
		auto result = decode_projector(program, 0U);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::plan_inconsistent,
		                                     ScratchField::matrix_dimension, 2U, 2U,
		                                     0U, 4U});
	}
}

TEST_CASE("Coordinate projector decoder validates dimensions basis and qubits",
          "[quest_executor][scratch][decode][coordinate][failure]") {
	SECTION("dimension equals two to the target arity") {
		auto program = projector_program(coordinate_projector(2U, {0U}),
		                                 {Qubit{1U}, Qubit{0U}});
		auto result = decode_projector(program, 0U);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::plan_inconsistent,
		                                     ScratchField::matrix_dimension, 2U, 2U,
		                                     0U, 4U});
	}

	SECTION("basis positions are range checked") {
		auto malformed = unchecked_coordinate_projector(4U, {4U});
		auto program = projector_program(malformed, {Qubit{1U}, Qubit{0U}});
		auto result = decode_projector(program, 0U);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::plan_inconsistent,
		                                     ScratchField::coordinate_basis, 2U, 0U,
		                                     4U, 4U});
	}

	SECTION("duplicate basis evidence preserves both positions") {
		auto malformed = unchecked_coordinate_projector(4U, {0U, 0U});
		auto program = projector_program(malformed, {Qubit{1U}, Qubit{0U}});
		auto result = decode_projector(program, 0U);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::plan_inconsistent,
		                                     ScratchField::coordinate_basis, 2U, 0U,
		                                     1U, 4U});
	}

	SECTION("forged noncanonical basis order is rejected in one pass") {
		auto malformed = unchecked_coordinate_projector(4U, {2U, 1U});
		auto program = projector_program(malformed, {Qubit{1U}, Qubit{0U}});
		auto result = decode_projector(program, 0U);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::plan_inconsistent,
		                                     ScratchField::coordinate_basis, 2U, 0U,
		                                     1U, 4U});
	}

	SECTION("qubits are narrowed only after projector validation") {
		auto program =
				projector_program(coordinate_projector(2U, {0U}),
		                      {Qubit{static_cast<std::uint32_t>(INT_MAX) + 1U}});
		auto result = decode_projector(program, 0U);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::size_overflow,
		                                     ScratchField::qubit_value, 1U, 0U,
		                                     static_cast<std::size_t>(INT_MAX) + 1U,
		                                     static_cast<std::size_t>(INT_MAX)});
	}

	SECTION("the final int-representable qubit is accepted") {
		auto program =
				projector_program(coordinate_projector(2U, {0U}),
		                      {Qubit{static_cast<std::uint32_t>(INT_MAX)}});
		REQUIRE(decode_projector(program, 0U));
	}

	SECTION("combined coordinate-control limit is inclusive") {
		auto program =
				projector_program(coordinate_projector(4U, {0U}),
		                      {Qubit{2U}, Qubit{0U}}, {Control{Qubit{3U}, true}});
		auto limits = permissive_limits();
		limits.max_coordinate_controls = 2U;
		REQUIRE(testing::decode_projector(program, 0U, limits));
		limits.max_coordinate_controls = 1U;
		auto result = testing::decode_projector(program, 0U, limits);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::size_overflow,
		                                     ScratchField::coordinate_controls, 2U,
		                                     1U, 1U, 1U});
	}
}

TEST_CASE("Injected scratch limits preserve exponent and capacity evidence",
          "[quest_executor][scratch][plan][boundary]") {
	auto const program = projector_program(
			isometry_projector(complex_isometry(4U)), {Qubit{1U}, Qubit{0U}});

	SECTION("native arity limit is inclusive") {
		auto limits = permissive_limits();
		limits.max_native_arity = 2U;
		REQUIRE(testing::decode_projector(program, 0U, limits));
		limits.max_native_arity = 1U;
		auto result = testing::decode_projector(program, 0U, limits);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::size_overflow,
		                                     ScratchField::arity, 2U, 0U, 2U, 1U});
	}

	SECTION("dimension exponent is checked before element exponent") {
		auto limits = permissive_limits();
		limits.max_dimension_exponent = 1U;
		limits.max_element_exponent = 0U;
		auto result = testing::decode_projector(program, 0U, limits);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::size_overflow,
		                                     ScratchField::matrix_dimension, 2U, 0U,
		                                     2U, 1U});
	}

	SECTION("native arity failure precedes a broken nested handle") {
		auto malformed = projector_program(isometry_projector(complex_isometry(2U)),
		                                   {Qubit{1U}, Qubit{0U}});
		malformed.payloads[1] = circuit::IsometryHandle{};
		auto limits = permissive_limits();
		limits.max_native_arity = 1U;
		auto result = testing::decode_projector(malformed, 0U, limits);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::size_overflow,
		                                     ScratchField::arity, 2U, 0U, 2U, 1U});
	}

	SECTION(
			"dimension exponent failure precedes nested identity and row defects") {
		auto malformed = projector_program(isometry_projector(complex_isometry(2U)),
		                                   {Qubit{1U}, Qubit{0U}});
		malformed.payloads[1] = circuit::IsometryHandle{};
		auto limits = permissive_limits();
		limits.max_dimension_exponent = 1U;
		auto result = testing::decode_projector(malformed, 0U, limits);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::size_overflow,
		                                     ScratchField::matrix_dimension, 2U, 0U,
		                                     2U, 1U});
	}

	SECTION(
			"size_t digit boundary is rejected before shifting or dereferencing") {
		constexpr auto digits =
				static_cast<std::size_t>(std::numeric_limits<std::size_t>::digits);
		auto targets = std::vector<Qubit>(digits, Qubit{0U});
		auto huge = projector_program(isometry_projector(complex_isometry(2U)),
		                              std::move(targets));
		auto limits = permissive_limits();
		limits.max_native_arity = digits;
		limits.max_dimension_exponent = digits - 1U;
		auto result = testing::decode_projector(huge, 0U, limits);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::size_overflow,
		                                     ScratchField::matrix_dimension,
		                                     static_cast<std::uint32_t>(digits), 0U,
		                                     digits, digits - 1U});
	}

	SECTION("four-to-arity overflow is rejected before nested payload access") {
		constexpr auto digits =
				static_cast<std::size_t>(std::numeric_limits<std::size_t>::digits);
		auto const arity = digits / 2U + digits % 2U;
		auto targets = std::vector<Qubit>(arity, Qubit{0U});
		auto huge = projector_program(isometry_projector(complex_isometry(2U)),
		                              std::move(targets));
		huge.payloads[1] = circuit::IsometryHandle{};
		auto limits = permissive_limits();
		limits.max_native_arity = arity;
		limits.max_dimension_exponent = digits - 1U;
		limits.max_element_exponent = digits - 1U;
		auto result = testing::decode_projector(huge, 0U, limits);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::size_overflow,
		                                     ScratchField::matrix_elements,
		                                     static_cast<std::uint32_t>(arity),
		                                     arity, arity, digits - 1U});
	}

	SECTION("element exponent is inclusive") {
		auto limits = permissive_limits();
		limits.max_element_exponent = 4U;
		REQUIRE(testing::decode_projector(program, 0U, limits));
		limits.max_element_exponent = 3U;
		auto result = testing::decode_projector(program, 0U, limits);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::size_overflow,
		                                     ScratchField::matrix_elements, 2U, 2U,
		                                     2U, 3U});
	}

	SECTION("element bytes are inclusive") {
		auto limits = permissive_limits();
		auto const bytes = 16U * sizeof(qcomp);
		limits.max_element_bytes = bytes;
		REQUIRE(testing::decode_projector(program, 0U, limits));
		limits.max_element_bytes = bytes - 1U;
		auto result = testing::decode_projector(program, 0U, limits);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::size_overflow,
		                                     ScratchField::element_bytes, 2U, 16U,
		                                     sizeof(qcomp), bytes - 1U});
	}

	SECTION("direct plan resident and entry limits are ordered") {
		auto limits = permissive_limits();
		auto const bytes = 4U * sizeof(qcomp);
		limits.max_resident_bytes = bytes - 1U;
		limits.max_entries = 0U;
		auto result = testing::validate_scratch_plan(ScratchPlan{{1U}, 0U}, limits);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::size_overflow,
		                                     ScratchField::resident_bytes, 1U, 0U,
		                                     bytes, bytes - 1U});
	}
}

TEST_CASE(
		"Scratch plan validation rejects noncanonical and workspace-invalid plans",
		"[quest_executor][scratch][plan][failure]") {
	SECTION("zero arity is never repaired") {
		auto result = validate_scratch_plan(ScratchPlan{{0U}, 0U});
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::plan_inconsistent,
		                                     ScratchField::arity, 0U, 0U, 0U, 1U});
	}

	SECTION("duplicates preserve input-order evidence") {
		auto result = validate_scratch_plan(ScratchPlan{{1U, 1U}, 0U});
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::plan_inconsistent,
		                                     ScratchField::entries, 1U, 1U, 1U,
		                                     2U});
	}

	SECTION("descending arities preserve input-order evidence") {
		auto result = validate_scratch_plan(ScratchPlan{{2U, 1U}, 0U});
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::plan_inconsistent,
		                                     ScratchField::entries, 1U, 2U, 1U,
		                                     2U});
	}

	SECTION("coordinate vector limits are checked independently") {
		auto limits = permissive_limits();
		limits.max_control_buffer = 1U;
		limits.max_state_buffer = 2U;
		auto result = testing::validate_scratch_plan(ScratchPlan{{}, 2U}, limits);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::size_overflow,
		                                     ScratchField::coordinate_controls, 0U,
		                                     0U, 2U, 1U});
	}

	SECTION("state vector limit follows a successful control-vector check") {
		auto limits = permissive_limits();
		limits.max_control_buffer = 2U;
		limits.max_state_buffer = 1U;
		auto result = testing::validate_scratch_plan(ScratchPlan{{}, 2U}, limits);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::size_overflow,
		                                     ScratchField::coordinate_states, 0U,
		                                     0U, 2U, 1U});
	}

	SECTION("requested per-vector bytes precede the combined sum") {
		auto limits = permissive_limits();
		limits.max_requested_control_bytes = 2U * sizeof(int) - 1U;
		auto result = testing::validate_scratch_plan(ScratchPlan{{}, 2U}, limits);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::size_overflow,
		                                     ScratchField::coordinate_controls, 0U,
		                                     2U, sizeof(int),
		                                     2U * sizeof(int) - 1U});
	}

	SECTION("requested state bytes follow a successful control-byte check") {
		auto limits = permissive_limits();
		limits.max_requested_state_bytes = 2U * sizeof(int) - 1U;
		auto result = testing::validate_scratch_plan(ScratchPlan{{}, 2U}, limits);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::size_overflow,
		                                     ScratchField::coordinate_states, 0U,
		                                     2U, sizeof(int),
		                                     2U * sizeof(int) - 1U});
	}

	SECTION("requested workspace byte sum is checked") {
		auto limits = permissive_limits();
		limits.max_requested_workspace_bytes = 3U * sizeof(int);
		auto result = testing::validate_scratch_plan(ScratchPlan{{}, 2U}, limits);
		REQUIRE_FALSE(result);
		CHECK(result.error() == ScratchIssue{ScratchIssueCode::size_overflow,
		                                     ScratchField::coordinate_workspace, 0U,
		                                     2U * sizeof(int), 2U * sizeof(int),
		                                     3U * sizeof(int)});
	}
}

TEST_CASE(
		"Scratch pool factory validates and observes capacity before native create",
		"[quest_executor][scratch][factory][failure]") {
	SECTION("invalid plans attempt no native operation") {
		FailingNativeApi api;
		auto result = FakeScratchPool::prepare(api, ScratchPlan{{2U, 1U}, 0U});
		REQUIRE_FALSE(result);
		check_scratch_error(result.error(),
		                    ScratchIssue{ScratchIssueCode::plan_inconsistent,
		                                 ScratchField::entries, 1U, 2U, 1U, 2U});
		CHECK(api.attempt_records().empty());
	}

	SECTION(
			"actual entry capacity fails after reserve and before native create") {
		FailingNativeApi successful_api;
		auto successful =
				FakeScratchPool::prepare(successful_api, ScratchPlan{{1U, 2U}, 0U});
		REQUIRE(successful);
		auto const actual_bytes = successful->stats().entry_capacity_bytes;
		REQUIRE(actual_bytes > 0U);

		FailingNativeApi api;
		auto limits = permissive_limits();
		limits.max_entry_capacity_bytes = actual_bytes - 1U;
		auto result =
				testing::prepare_scratch_pool(api, ScratchPlan{{1U, 2U}, 0U}, limits);
		REQUIRE_FALSE(result);
		REQUIRE(std::holds_alternative<ScratchIssue>(result.error()));
		auto const issue = std::get<ScratchIssue>(result.error());
		auto const actual_capacity =
				testing::ScratchPoolProbe::entry_capacity(*successful);
		auto const entry_size =
				testing::ScratchPoolProbe::entry_size<FailingNativeApi>();
		CHECK(issue == ScratchIssue{ScratchIssueCode::size_overflow,
		                            ScratchField::entries, 0U, actual_capacity,
		                            entry_size, actual_bytes - 1U});
		CHECK(api.attempt_records().empty());
	}
}

TEST_CASE("Both scratch factories reject invalid direct plans identically",
          "[quest_executor][scratch][factory][validation]") {
	auto const invalid = std::array{
			std::pair{ScratchPlan{{0U}, 0U},
	              ScratchIssue{ScratchIssueCode::plan_inconsistent,
	                           ScratchField::arity, 0U, 0U, 0U, 1U}},
			std::pair{ScratchPlan{{1U, 1U}, 0U},
	              ScratchIssue{ScratchIssueCode::plan_inconsistent,
	                           ScratchField::entries, 1U, 1U, 1U, 2U}},
			std::pair{ScratchPlan{{2U, 1U}, 0U},
	              ScratchIssue{ScratchIssueCode::plan_inconsistent,
	                           ScratchField::entries, 1U, 2U, 1U, 2U}},
	};
	for (auto const& [plan, expected] : invalid) {
		FailingNativeApi api;
		auto pool = FakeScratchPool::prepare(api, plan);
		REQUIRE_FALSE(pool);
		check_scratch_error(pool.error(), expected);
		CHECK(api.attempt_records().empty());
		auto workspace = CoordinateWorkspace::prepare(plan);
		REQUIRE_FALSE(workspace);
		CHECK(workspace.error() == expected);
	}

	auto limits = permissive_limits();
	limits.max_entries = 0U;
	auto const plan = ScratchPlan{{1U}, 0U};
	FailingNativeApi api;
	auto pool = testing::prepare_scratch_pool(api, plan, limits);
	REQUIRE_FALSE(pool);
	check_scratch_error(pool.error(),
	                    ScratchIssue{ScratchIssueCode::size_overflow,
	                                 ScratchField::entries, 0U, 0U, 1U, 0U});
	CHECK(api.attempt_records().empty());
	auto workspace = testing::prepare_coordinate_workspace(plan, limits);
	REQUIRE_FALSE(workspace);
	CHECK(workspace.error() == ScratchIssue{ScratchIssueCode::size_overflow,
	                                        ScratchField::entries, 0U, 0U, 1U,
	                                        0U});
}

TEST_CASE("Production and injected factories share empty and canonical paths",
          "[quest_executor][scratch][factory]") {
	SECTION("empty scratch plans create no native owners") {
		FailingNativeApi production_api;
		FailingNativeApi injected_api;
		auto production = FakeScratchPool::prepare(production_api, ScratchPlan{});
		auto injected = testing::prepare_scratch_pool(injected_api, ScratchPlan{},
		                                              permissive_limits());
		REQUIRE(production);
		REQUIRE(injected);
		CHECK(production->stats() == injected->stats());
		CHECK(production->stats() == StructuredScratchStats{});
		CHECK(production_api.attempt_records().empty());
		CHECK(injected_api.attempt_records().empty());
	}

	SECTION("canonical scratch plans expose the same capacity and create order") {
		FailingNativeApi production_api;
		FailingNativeApi injected_api;
		auto const plan = ScratchPlan{{1U, 2U}, 0U};
		auto production = FakeScratchPool::prepare(production_api, plan);
		auto injected =
				testing::prepare_scratch_pool(injected_api, plan, permissive_limits());
		REQUIRE(production);
		REQUIRE(injected);
		CHECK(production->stats() == injected->stats());
		CHECK(std::ranges::equal(production_api.attempt_records(),
		                         injected_api.attempt_records()));
	}

	SECTION("coordinate factories expose the same actual capacities") {
		auto const plan = ScratchPlan{{}, 3U};
		auto production = CoordinateWorkspace::prepare(plan);
		auto injected =
				testing::prepare_coordinate_workspace(plan, permissive_limits());
		REQUIRE(production);
		REQUIRE(injected);
		CHECK(production->stats() == injected->stats());
	}
}

TEST_CASE("Scratch pool allocates once per arity with exact logical statistics",
          "[quest_executor][scratch][pool][stats]") {
	FailingNativeApi api;
	auto pool = FakeScratchPool::prepare(api, ScratchPlan{{1U, 2U, 3U}, 0U});
	REQUIRE(pool);
	auto const expected_resident = (4U + 16U + 64U) * sizeof(qcomp);
	auto const expected_largest = 64U * sizeof(qcomp);
	CHECK(pool->stats().allocations == 3U);
	CHECK(pool->stats().resident_qcomp_bytes == expected_resident);
	CHECK(pool->stats().largest_qcomp_bytes == expected_largest);
	CHECK(pool->stats().resident_qcomp_bytes * 3U < expected_largest * 4U);
	CHECK(pool->stats().entry_capacity_bytes > 0U);
	CHECK(api.counts(NativeResourceKind::dense) ==
	      NativeResourceCounts{3U, 0U, 3U});
}

TEST_CASE("Scratch pool creation and movement preserve transactional ownership",
          "[quest_executor][scratch][pool][lifetime]") {
	SECTION("every create failure destroys all earlier owners") {
		for (auto const failure :
		     std::views::iota(std::size_t{}, std::size_t{3U})) {
			CAPTURE(failure);
			FailingNativeApi api{failure};
			{
				auto result =
						FakeScratchPool::prepare(api, ScratchPlan{{1U, 2U, 3U}, 0U});
				REQUIRE_FALSE(result);
				check_native_error(result.error(),
				                   NativeError{NativeErrorCode::operation_failed,
				                               NativeOperation::create,
				                               NativeResourceKind::dense, failure});
			}
			CHECK(api.counts(NativeResourceKind::dense).live == 0U);
			CHECK(api.counts(NativeResourceKind::dense).destroys == failure);
		}
	}

	SECTION("successful destruction is reverse storage order") {
		FailingNativeApi api;
		{
			auto pool = FakeScratchPool::prepare(api, ScratchPlan{{1U, 2U, 3U}, 0U});
			REQUIRE(pool);
		}
		CHECK(std::ranges::equal(
				api.destroy_records(),
				std::array{NativeDestroyRecord{NativeResourceKind::dense, 3U},
		               NativeDestroyRecord{NativeResourceKind::dense, 2U},
		               NativeDestroyRecord{NativeResourceKind::dense, 1U}}));
	}

	SECTION("move construction empties the source") {
		FailingNativeApi api;
		{
			auto prepared = FakeScratchPool::prepare(api, ScratchPlan{{1U, 2U}, 0U});
			REQUIRE(prepared);
			FakeScratchPool moved{std::move(*prepared)};
			CHECK(moved.stats().allocations == 2U);
		}
		CHECK(api.counts(NativeResourceKind::dense) ==
		      NativeResourceCounts{2U, 2U, 0U});
	}
}

TEST_CASE(
		"Projector coefficients and coordinate values derive exact adjoints once",
		"[quest_executor][scratch][generator][coefficients]") {
	constexpr auto phase = 0.43;
	auto const minus = std::exp(std::complex<double>{0.0, -phase});
	auto const plus = std::exp(std::complex<double>{0.0, phase});
	auto const forward = projector_coefficients(ProjectorTransform::phase, phase,
	                                            Orientation::forward);
	auto const adjoint = projector_coefficients(ProjectorTransform::phase, phase,
	                                            Orientation::adjoint);
	auto const reflection_forward = projector_coefficients(
			ProjectorTransform::reflection, phase, Orientation::forward);
	auto const reflection_adjoint = projector_coefficients(
			ProjectorTransform::reflection, -9.0, Orientation::adjoint);
	auto const coordinate_forward = coordinate_projector_values(
			ProjectorTransform::phase, phase, Orientation::forward);
	auto const coordinate_adjoint = coordinate_projector_values(
			ProjectorTransform::phase, phase, Orientation::adjoint);
	auto const coordinate_reflection_forward = coordinate_projector_values(
			ProjectorTransform::reflection, phase, Orientation::forward);
	auto const coordinate_reflection_adjoint = coordinate_projector_values(
			ProjectorTransform::reflection, -9.0, Orientation::adjoint);

	check_qcomp(forward.identity, minus);
	check_qcomp(forward.projector, plus - minus);
	CHECK(adjoint.identity == std::conj(forward.identity));
	CHECK(adjoint.projector == std::conj(forward.projector));
	check_qcomp(reflection_forward.identity, {-1.0, 0.0});
	check_qcomp(reflection_forward.projector, {2.0, 0.0});
	CHECK(reflection_adjoint == reflection_forward);
	check_qcomp(coordinate_forward.baseline, minus);
	check_qcomp(coordinate_forward.relative,
	            std::exp(std::complex<double>{0.0, 2.0 * phase}));
	CHECK(coordinate_adjoint.baseline == std::conj(coordinate_forward.baseline));
	CHECK(coordinate_adjoint.relative == std::conj(coordinate_forward.relative));
	CHECK(coordinate_reflection_forward ==
	      CoordinateProjectorValues{qcomp{-1.0, 0.0}, qcomp{-1.0, 0.0}});
	CHECK(coordinate_reflection_adjoint == coordinate_reflection_forward);
}

TEST_CASE("Decoded requests retain named views and precomputed values only",
          "[quest_executor][scratch][decode][generator][coefficients]") {
	auto const structured_program =
			projector_program(isometry_projector(complex_isometry(2U)), {Qubit{0U}},
	                      {}, RequestKind::phase, Orientation::adjoint, 0.37);
	auto decoded = decoded_structured(structured_program);
	auto const expected = projector_coefficients(ProjectorTransform::phase, 0.37,
	                                             Orientation::adjoint);
	CHECK(decoded.coefficients == expected);
	CHECK(decoded.projector_view == ProjectorView::adjoint);

	decoded.transform = ProjectorTransform::reflection;
	decoded.coefficients = ProjectorCoefficients{
			.identity = qcomp{0.25, 0.5},
			.projector = qcomp{-0.75, 0.125},
	};
	for (auto const row : std::views::iota(std::size_t{}, decoded.dimension)) {
		for (auto const column :
		     std::views::iota(std::size_t{}, decoded.dimension)) {
			check_qcomp(structured_element(decoded, row, column),
			            expected_structured(decoded, row, column));
		}
	}

	auto const coordinate_program =
			projector_program(coordinate_projector(2U, {1U}), {Qubit{0U}}, {},
	                      RequestKind::phase, Orientation::adjoint, 0.37);
	auto const coordinate = decoded_coordinate(coordinate_program);
	CHECK(coordinate.values ==
	      coordinate_projector_values(ProjectorTransform::phase, 0.37,
	                                  Orientation::adjoint));
}

TEST_CASE(
		"Structured generator matches direct phase reflection and adjoint math",
		"[quest_executor][scratch][generator]") {
	auto const iso = complex_isometry(4U);
	auto const requests = std::array{
			projector_program(isometry_projector(iso), {Qubit{1U}, Qubit{0U}}, {},
	                      RequestKind::phase, Orientation::forward, 0.43),
			projector_program(isometry_projector(iso), {Qubit{1U}, Qubit{0U}}, {},
	                      RequestKind::phase, Orientation::adjoint, 0.43),
			projector_program(isometry_projector(iso), {Qubit{1U}, Qubit{0U}}, {},
	                      RequestKind::reflection, Orientation::forward),
			projector_program(isometry_projector(iso), {Qubit{1U}, Qubit{0U}}, {},
	                      RequestKind::reflection, Orientation::adjoint),
			projector_program(dense_projector_handle(dense_projector(iso)),
	                      {Qubit{1U}, Qubit{0U}}, {}, RequestKind::phase,
	                      Orientation::forward, 0.43),
			projector_program(dense_projector_handle(dense_projector(iso)),
	                      {Qubit{1U}, Qubit{0U}}, {}, RequestKind::phase,
	                      Orientation::adjoint, 0.43),
			projector_program(dense_projector_handle(dense_projector(iso)),
	                      {Qubit{1U}, Qubit{0U}}, {}, RequestKind::reflection,
	                      Orientation::forward),
			projector_program(dense_projector_handle(dense_projector(iso)),
	                      {Qubit{1U}, Qubit{0U}}, {}, RequestKind::reflection,
	                      Orientation::adjoint),
	};
	for (auto const& program : requests) {
		auto const decoded = decoded_structured(program);
		for (auto const row : std::views::iota(std::size_t{}, decoded.dimension)) {
			for (auto const column :
			     std::views::iota(std::size_t{}, decoded.dimension)) {
				check_qcomp(structured_element(decoded, row, column),
				            expected_structured(decoded, row, column));
			}
		}
	}
}

TEST_CASE(
		"Structured adjoints are exact conjugate transposes of rounded forward "
		"matrices",
		"[quest_executor][scratch][generator][adjoint]") {
	auto const projector = rounded_dense_projector();
	for (auto const request :
	     std::array{RequestKind::phase, RequestKind::reflection}) {
		CAPTURE(request);
		auto const forward_program =
				projector_program(dense_projector_handle(projector), {Qubit{0U}}, {},
		                      request, Orientation::forward, 0.43);
		auto const adjoint_program =
				projector_program(dense_projector_handle(projector), {Qubit{0U}}, {},
		                      request, Orientation::adjoint, 0.43);
		auto const forward = decoded_structured(forward_program);
		auto const adjoint = decoded_structured(adjoint_program);
		CHECK(forward.projector_view == ProjectorView::direct);
		CHECK(adjoint.projector_view == ProjectorView::adjoint);

		for (auto const row : std::views::iota(std::size_t{}, forward.dimension)) {
			for (auto const column :
			     std::views::iota(std::size_t{}, forward.dimension)) {
				CHECK(structured_element(adjoint, row, column) ==
				      std::conj(structured_element(forward, column, row)));
			}
		}
	}

	auto const forward_reflection = decoded_structured(
			projector_program(dense_projector_handle(projector), {Qubit{0U}}, {},
	                      RequestKind::reflection, Orientation::forward));
	auto const adjoint_reflection = decoded_structured(
			projector_program(dense_projector_handle(projector), {Qubit{0U}}, {},
	                      RequestKind::reflection, Orientation::adjoint));
	CHECK(structured_element(forward_reflection, 0U, 1U) !=
	      structured_element(adjoint_reflection, 0U, 1U));
}

TEST_CASE(
		"Structured scratch refill preserves rounded forward and adjoint matrices",
		"[quest_executor][scratch][generator][refill][adjoint]") {
	auto const projector = rounded_dense_projector();
	for (auto const request :
	     std::array{RequestKind::phase, RequestKind::reflection}) {
		FailingNativeApi api;
		auto pool = FakeScratchPool::prepare(api, ScratchPlan{{1U}, 0U});
		REQUIRE(pool);
		auto const forward_program =
				projector_program(dense_projector_handle(projector), {Qubit{0U}}, {},
		                      request, Orientation::forward, 0.43);
		auto const adjoint_program =
				projector_program(dense_projector_handle(projector), {Qubit{0U}}, {},
		                      request, Orientation::adjoint, 0.43);
		auto stats = ScratchUseStats{};
		auto forward_ref = pool->refill_and_sync(forward_program, 0U, stats);
		REQUIRE(forward_ref);
		auto const& forward_matrix =
				testing::ScratchPoolProbe::matrix(*forward_ref);
		auto const forward_values =
				std::vector<qcomp>{api.comp_values(forward_matrix).begin(),
		                       api.comp_values(forward_matrix).end()};
		auto const forward = decoded_structured(forward_program);
		for (auto const row : std::views::iota(std::size_t{}, std::size_t{2U})) {
			for (auto const column :
			     std::views::iota(std::size_t{}, std::size_t{2U})) {
				CHECK(forward_values[row * 2U + column] ==
				      structured_element(forward, row, column));
			}
		}

		auto adjoint_ref = pool->refill_and_sync(adjoint_program, 0U, stats);
		REQUIRE(adjoint_ref);
		auto const adjoint_values =
				api.comp_values(testing::ScratchPoolProbe::matrix(*adjoint_ref));
		for (auto const row : std::views::iota(std::size_t{}, std::size_t{2U})) {
			for (auto const column :
			     std::views::iota(std::size_t{}, std::size_t{2U})) {
				CHECK(adjoint_values[row * 2U + column] ==
				      std::conj(forward_values[column * 2U + row]));
			}
		}
		CHECK(stats == ScratchUseStats{2U, 2U});
	}
}

TEST_CASE("Structured refill stages counters and overwrites every element",
          "[quest_executor][scratch][refill][failure]") {
	auto program =
			projector_program(isometry_projector(complex_isometry(2U)), {Qubit{0U}},
	                      {}, RequestKind::phase, Orientation::forward, 0.21);
	constexpr auto final_attempt = std::size_t{5U};
	for (auto const failure :
	     std::views::iota(std::size_t{1U}, final_attempt + 1U)) {
		CAPTURE(failure);
		FailingNativeApi api{failure};
		auto pool = FakeScratchPool::prepare(api, ScratchPlan{{1U}, 0U});
		REQUIRE(pool);
		auto stats = ScratchUseStats{};
		auto failed = pool->refill_and_sync(program, 0U, stats);
		REQUIRE_FALSE(failed);
		check_native_error(
				failed.error(),
				NativeError{NativeErrorCode::operation_failed,
		                failure == final_attempt ? NativeOperation::sync
		                                         : NativeOperation::write,
		                NativeResourceKind::dense, failure});
		CHECK(stats.refills == (failure == final_attempt ? 1U : 0U));
		CHECK(stats.syncs == 0U);
		CHECK(api.counts(NativeResourceKind::dense) ==
		      NativeResourceCounts{1U, 0U, 1U});

		program.scalars[0] = -0.67;
		auto retried = pool->refill_and_sync(program, 0U, stats);
		REQUIRE(retried);
		CHECK(stats.refills == (failure == final_attempt ? 2U : 1U));
		CHECK(stats.syncs == 1U);
		auto const decoded = decoded_structured(program);
		auto const values =
				api.comp_values(testing::ScratchPoolProbe::matrix(*retried));
		REQUIRE(values.size() == 4U);
		for (auto const row : std::views::iota(std::size_t{}, std::size_t{2U})) {
			for (auto const column :
			     std::views::iota(std::size_t{}, std::size_t{2U})) {
				check_qcomp(values[row * 2U + column],
				            expected_structured(decoded, row, column));
			}
		}
	}
}

TEST_CASE(
		"Structured refill invalidates stale readiness before its first write",
		"[quest_executor][scratch][refill][generation]") {
	FailingNativeApi api{6U};
	auto pool = FakeScratchPool::prepare(api, ScratchPlan{{1U}, 0U});
	REQUIRE(pool);
	auto program =
			projector_program(isometry_projector(complex_isometry(2U)), {Qubit{0U}},
	                      {}, RequestKind::phase, Orientation::forward, 0.21);
	auto stats = ScratchUseStats{};
	auto first = pool->refill_and_sync(program, 0U, stats);
	REQUIRE(first);
	REQUIRE(first->content_generation_identity != nullptr);
	REQUIRE(first->ready_generation_identity != nullptr);
	REQUIRE(first->ready_identity != nullptr);
	CHECK(*first->ready_identity);
	CHECK(*first->content_generation_identity == first->generation);
	CHECK(*first->ready_generation_identity == first->generation);
	CHECK(stats == ScratchUseStats{1U, 1U});
	auto const first_application = first->application;

	program.scalars[0] = -0.67;
	auto failed = pool->refill_and_sync(program, 0U, stats);
	REQUIRE_FALSE(failed);
	check_native_error(
			failed.error(),
			NativeError{NativeErrorCode::operation_failed, NativeOperation::write,
	                NativeResourceKind::dense, 6U});
	CHECK_FALSE(*first->ready_identity);
	CHECK(*first->content_generation_identity == first->generation + 1U);
	CHECK(*first->ready_generation_identity == first->generation);
	CHECK(stats == ScratchUseStats{1U, 1U});

	auto recovered = pool->refill_and_sync(program, 0U, stats);
	REQUIRE(recovered);
	CHECK(recovered->content_generation_identity ==
	      first->content_generation_identity);
	CHECK(recovered->ready_generation_identity ==
	      first->ready_generation_identity);
	CHECK(recovered->ready_identity == first->ready_identity);
	CHECK(recovered->generation == first->generation + 2U);
	CHECK(*recovered->ready_identity);
	CHECK(*recovered->content_generation_identity == recovered->generation);
	CHECK(*recovered->ready_generation_identity == recovered->generation);
	CHECK(recovered->application.source_identity ==
	      first_application.source_identity);
	CHECK(recovered->application.mode_bits == first_application.mode_bits);
	CHECK(recovered->application.parameter_bits !=
	      first_application.parameter_bits);
	CHECK(stats == ScratchUseStats{2U, 2U});
}

TEST_CASE("Structured refill rejects an exhausted generation before mutation",
          "[quest_executor][scratch][refill][generation][failure]") {
	FailingNativeApi api;
	auto pool = FakeScratchPool::prepare(api, ScratchPlan{{1U}, 0U});
	REQUIRE(pool);
	auto program =
			projector_program(isometry_projector(complex_isometry(2U)), {Qubit{0U}},
	                      {}, RequestKind::phase, Orientation::forward, 0.21);
	auto stats = ScratchUseStats{};
	auto ready = pool->refill_and_sync(program, 0U, stats);
	REQUIRE(ready);
	REQUIRE(testing::ScratchPoolProbe::exhaust_generation(*pool, 1U));
	REQUIRE(*ready->ready_identity);
	REQUIRE(*ready->content_generation_identity ==
	        std::numeric_limits<std::uint64_t>::max());
	REQUIRE(*ready->ready_generation_identity ==
	        std::numeric_limits<std::uint64_t>::max());
	auto const attempts_before = api.attempt_records().size();
	auto const invalidations_before =
			api.comp_invalidations(testing::ScratchPoolProbe::matrix(*ready));

	auto exhausted = pool->refill_and_sync(program, 0U, stats);

	REQUIRE_FALSE(exhausted);
	check_scratch_error(
			exhausted.error(),
			ScratchIssue{ScratchIssueCode::size_overflow, ScratchField::generation,
	                 1U, std::numeric_limits<std::uint64_t>::max(), 1U,
	                 std::numeric_limits<std::uint64_t>::max()});
	CHECK(api.attempt_records().size() == attempts_before);
	CHECK(api.comp_invalidations(testing::ScratchPoolProbe::matrix(*ready)) ==
	      invalidations_before);
	CHECK(*ready->ready_identity);
	CHECK(*ready->content_generation_identity ==
	      std::numeric_limits<std::uint64_t>::max());
	CHECK(*ready->ready_generation_identity ==
	      std::numeric_limits<std::uint64_t>::max());
	CHECK(stats == ScratchUseStats{1U, 1U});
}

TEST_CASE("Structured sync failure leaves new content unpublished",
          "[quest_executor][scratch][refill][generation][sync]") {
	FailingNativeApi api{10U};
	auto pool = FakeScratchPool::prepare(api, ScratchPlan{{1U}, 0U});
	REQUIRE(pool);
	auto program =
			projector_program(isometry_projector(complex_isometry(2U)), {Qubit{0U}},
	                      {}, RequestKind::phase, Orientation::forward, 0.21);
	auto stats = ScratchUseStats{};
	auto first = pool->refill_and_sync(program, 0U, stats);
	REQUIRE(first);
	auto const first_generation = first->generation;
	program.scalars[0] = -0.67;

	auto failed = pool->refill_and_sync(program, 0U, stats);

	REQUIRE_FALSE(failed);
	check_native_error(
			failed.error(),
			NativeError{NativeErrorCode::operation_failed, NativeOperation::sync,
	                NativeResourceKind::dense, 10U});
	CHECK_FALSE(*first->ready_identity);
	CHECK(*first->content_generation_identity == first_generation + 1U);
	CHECK(*first->ready_generation_identity == first_generation);
	CHECK(stats == ScratchUseStats{2U, 1U});
}

TEST_CASE(
		"Structured refill rejects unplanned or coordinate requests before writes",
		"[quest_executor][scratch][refill][failure]") {
	FailingNativeApi api;
	auto pool = FakeScratchPool::prepare(api, ScratchPlan{{1U}, 0U});
	REQUIRE(pool);
	auto stats = ScratchUseStats{};
	auto unplanned = projector_program(isometry_projector(complex_isometry(4U)),
	                                   {Qubit{1U}, Qubit{0U}});
	auto result = pool->refill_and_sync(unplanned, 0U, stats);
	REQUIRE_FALSE(result);
	check_scratch_error(result.error(),
	                    ScratchIssue{ScratchIssueCode::plan_inconsistent,
	                                 ScratchField::entries, 2U, 0U, 1U, 1U});
	CHECK(stats == ScratchUseStats{});
	CHECK(api.attempt_records().size() == 1U);

	auto coordinate =
			projector_program(coordinate_projector(2U, {0U}), {Qubit{0U}});
	result = pool->refill_and_sync(coordinate, 0U, stats);
	REQUIRE_FALSE(result);
	check_scratch_error(
			result.error(),
			ScratchIssue{ScratchIssueCode::plan_inconsistent,
	                 ScratchField::projector_payload, 1U, 0U, 1U, 0U});
	CHECK(stats == ScratchUseStats{});
	CHECK(api.attempt_records().size() == 1U);
}

TEST_CASE(
		"Coordinate workspace reports actual capacities and exact limit failures",
		"[quest_executor][scratch][coordinate][workspace]") {
	auto workspace = CoordinateWorkspace::prepare(ScratchPlan{{}, 5U});
	REQUIRE(workspace);
	auto const stats = workspace->stats();
	CHECK(stats.control_capacity >= 5U);
	CHECK(stats.state_capacity >= 5U);
	CHECK(stats.capacity_bytes ==
	      (stats.control_capacity + stats.state_capacity) * sizeof(int));

	auto limits = permissive_limits();
	limits.max_actual_control_bytes = stats.control_capacity * sizeof(int) - 1U;
	auto failed =
			testing::prepare_coordinate_workspace(ScratchPlan{{}, 5U}, limits);
	REQUIRE_FALSE(failed);
	CHECK(failed.error() ==
	      ScratchIssue{ScratchIssueCode::size_overflow,
	                   ScratchField::coordinate_controls, 0U,
	                   stats.control_capacity, sizeof(int),
	                   stats.control_capacity * sizeof(int) - 1U});

	limits = permissive_limits();
	limits.max_actual_state_bytes = stats.state_capacity * sizeof(int) - 1U;
	auto state_failed =
			testing::prepare_coordinate_workspace(ScratchPlan{{}, 5U}, limits);
	REQUIRE_FALSE(state_failed);
	CHECK(state_failed.error() ==
	      ScratchIssue{ScratchIssueCode::size_overflow,
	                   ScratchField::coordinate_states, 0U, stats.state_capacity,
	                   sizeof(int), stats.state_capacity * sizeof(int) - 1U});

	limits = permissive_limits();
	limits.max_actual_workspace_bytes = stats.capacity_bytes - 1U;
	auto sum_failed =
			testing::prepare_coordinate_workspace(ScratchPlan{{}, 5U}, limits);
	REQUIRE_FALSE(sum_failed);
	CHECK(sum_failed.error() ==
	      ScratchIssue{
						ScratchIssueCode::size_overflow, ScratchField::coordinate_workspace,
						0U, stats.control_capacity * sizeof(int),
						stats.state_capacity * sizeof(int), stats.capacity_bytes - 1U});
}

TEST_CASE("Inline one-qubit diagonals initialize every QuEST field",
          "[quest_executor][scratch][coordinate][matrix]") {
	auto const zero = qcomp{1.25, -0.5};
	auto const one = qcomp{-0.75, 0.125};
	auto const matrix = make_diag1(zero, one);
	CHECK(matrix.numQubits == 1);
	CHECK(matrix.numElems == 2);
	CHECK(matrix.elems[0] == zero);
	CHECK(matrix.elems[1] == one);
}

TEST_CASE("Coordinate emission is exact for every subset through dimension sixteen",
          "[quest_executor][scratch][coordinate][exhaustive]") {
	for (auto const dimension : {std::size_t{2U}, std::size_t{4U},
	                             std::size_t{8U}, std::size_t{16U}}) {
		auto const targets = canonical_targets(dimension);
		auto const maximum_controls =
				static_cast<std::size_t>(std::bit_width(dimension)) - 2U;
		auto workspace = CoordinateWorkspace::prepare(
				ScratchPlan{{}, maximum_controls});
		REQUIRE(workspace);
		auto semantics_match = true;
		for (auto const mask :
		     std::views::iota(std::uint32_t{},
		                      std::uint32_t{1U} << dimension)) {
			auto program = projector_program(
					coordinate_projector(dimension, selected_basis(dimension, mask)),
					targets, {}, RequestKind::phase, Orientation::forward, 0.31);
			auto const decoded = decoded_coordinate(program);
			auto const steps = record_steps(decoded, *workspace);
			REQUIRE(steps);
			auto const diagonal = emitted_diagonal(*steps, dimension);
			for (auto const index : std::views::iota(std::size_t{}, dimension)) {
				auto const selected =
						(mask & (std::uint32_t{1U} << index)) != 0U;
				auto const expected = selected
								? decoded.values.baseline * decoded.values.relative
								: decoded.values.baseline;
				semantics_match =
						semantics_match && std::abs(diagonal[index] - expected) < 1e-14;
			}
		}
		CAPTURE(dimension);
		CHECK(semantics_match);
	}
}

TEST_CASE("Coordinate cube covers are deterministic disjoint and locally maximal",
          "[quest_executor][scratch][coordinate][cover][exhaustive]") {
	for (auto const dimension : {std::size_t{2U}, std::size_t{4U},
	                             std::size_t{8U}, std::size_t{16U}}) {
		auto all_valid = true;
		for (auto const mask :
		     std::views::iota(std::uint32_t{},
		                      std::uint32_t{1U} << dimension)) {
			auto const projector = circuit::CoordinateProjector{
					.dimension = dimension,
					.basis_indices = selected_basis(dimension, mask),
			};
			auto const first = testing::compile_coordinate_cover(projector);
			auto const second = testing::compile_coordinate_cover(projector);
			all_valid = all_valid && first == second &&
			            first.size() <= projector.basis_indices.size();
			for (auto const cube : first) {
				all_valid = all_valid && cube.fixed_mask < dimension &&
				            (cube.fixed_bits & ~cube.fixed_mask) == 0U;
			}
			for (auto const basis : std::views::iota(std::size_t{}, dimension)) {
				auto const represented = static_cast<std::size_t>(std::ranges::count_if(
						first, [basis](CoordinateCube cube) {
							return (basis & cube.fixed_mask) == cube.fixed_bits;
						}));
				auto const selected =
						(mask & (std::uint32_t{1U} << basis)) != 0U;
				all_valid = all_valid && represented == (selected ? 1U : 0U);
			}
			for (auto const left :
			     std::views::iota(std::size_t{}, first.size())) {
				for (auto const right :
				     std::views::iota(left + 1U, first.size())) {
					auto const& lhs = first[left];
					auto const& rhs = first[right];
					auto const overlap =
							((lhs.fixed_bits ^ rhs.fixed_bits) &
							 (lhs.fixed_mask & rhs.fixed_mask)) == 0U;
					auto const siblings = lhs.fixed_mask == rhs.fixed_mask &&
						std::has_single_bit(lhs.fixed_bits ^ rhs.fixed_bits);
					all_valid = all_valid && !overlap && !siblings;
				}
			}
		}
		CAPTURE(dimension);
		CHECK(all_valid);
	}
}

TEST_CASE("Coordinate cube merging finds non-prefix logical halfspaces",
          "[quest_executor][scratch][coordinate][cover][hermitianized]") {
	auto hermitianized = std::vector<std::size_t>{};
	hermitianized.reserve(512U);
	for (auto const high : {std::size_t{0U}, std::size_t{512U}}) {
		for (auto const low :
		     std::views::iota(std::size_t{}, std::size_t{256U})) {
			hermitianized.push_back(high + low);
		}
	}
	auto const cover = testing::compile_coordinate_cover(
			circuit::CoordinateProjector{.dimension = 1024U,
			                             .basis_indices = hermitianized});
	CHECK(cover == std::vector<CoordinateCube>{
			               CoordinateCube{.fixed_mask = 256U, .fixed_bits = 0U}});

	auto even = std::vector<std::size_t>{};
	for (auto const index :
	     std::views::iota(std::size_t{}, std::size_t{16U})) {
		if ((index & 1U) == 0U) {
			even.push_back(index);
		}
	}
	CHECK(testing::compile_coordinate_cover(circuit::CoordinateProjector{
				.dimension = 16U, .basis_indices = even}) ==
	      std::vector<CoordinateCube>{
					CoordinateCube{.fixed_mask = 1U, .fixed_bits = 0U}});
}

TEST_CASE("Coordinate cover cache deduplicates identity but not equal values",
          "[quest_executor][scratch][coordinate][cover][cache]") {
	auto first = coordinate_projector(8U, {0U, 1U, 4U});
	auto equal_but_distinct = coordinate_projector(8U, {0U, 1U, 4U});
	auto program = LoweredProgram{};
	program.payloads = {first, first, equal_but_distinct};
	auto plan = CoordinateCoverCache::plan(program);
	REQUIRE(plan);
	CHECK(plan->unique_entries == 2U);
	CHECK(plan->cube_capacity == 6U);
	CHECK(plan->coordinate_instructions == 3U);
	CHECK(plan->cache_hits == 1U);
	CHECK(plan->uncompressed_selected_count == 6U);
	REQUIRE(plan->entries.size() == 2U);
	CHECK(plan->entries[0U].projector.get() !=
	      plan->entries[1U].projector.get());
	auto cache = CoordinateCoverCache::prepare(*plan);
	REQUIRE(cache);
	CHECK(cache->stats() == CoordinateCoverCacheStats{
			                        .unique_entries = 2U,
			                        .cubes = 4U,
			                        .cube_capacity = 6U,
			                        .cache_hits = 1U,
			                        .uncompressed_selected_count = 6U});
	REQUIRE(cache->find(first.get()));
	REQUIRE(cache->find(equal_but_distinct.get()));
	CHECK(*cache->find(first.get()) != *cache->find(equal_but_distinct.get()));
}

TEST_CASE("Coordinate cover plans own projector identities through preparation",
          "[quest_executor][scratch][coordinate][cover][lifetime]") {
	auto identity = static_cast<void const*>(nullptr);
	auto cache = [&]() -> std::expected<CoordinateCoverCache, ScratchIssue> {
		auto plan = [] {
			auto program = LoweredProgram{};
			program.payloads.emplace_back(coordinate_projector(8U, {0U, 1U, 4U}));
			return CoordinateCoverCache::plan(program);
		}();
		REQUIRE(plan);
		REQUIRE(plan->entries.size() == 1U);
		identity = plan->entries.front().projector.get();
		return CoordinateCoverCache::prepare(*plan);
	}();
	REQUIRE(cache);
	REQUIRE(identity != nullptr);
	REQUIRE(cache->find(identity));
	CHECK(cache->entry(*cache->find(identity)).projector.get() == identity);
	CHECK(cache->stats().unique_entries == 1U);
	CHECK(cache->stats().cubes == 2U);
}

TEST_CASE("Coordinate cover planning scales logarithmically in distinct identities",
          "[quest_executor][scratch][coordinate][cover][scaling]") {
	constexpr auto count = std::size_t{2048U};
	auto program = LoweredProgram{};
	program.payloads.reserve(count);
	for ([[maybe_unused]] auto const index :
	     std::views::iota(std::size_t{}, count)) {
		program.payloads.emplace_back(coordinate_projector(2U, {0U}));
	}
	auto work = testing::CoordinateCoverPlanWork{};
	auto plan = testing::plan_coordinate_cover(program, work);
	REQUIRE(plan);
	CHECK(plan->unique_entries == count);
	CHECK(plan->coordinate_instructions == count);
	CHECK(plan->cache_hits == 0U);
	CHECK(plan->cube_capacity == count);
	CHECK(work.payloads_scanned == count);
	CHECK(work.identity_equality_comparisons == count - 1U);
	auto const logarithm = static_cast<std::size_t>(std::bit_width(count));
	CHECK(work.identity_order_comparisons <= 4U * count * logarithm);

	auto cache = CoordinateCoverCache::prepare(*plan);
	REQUIRE(cache);
	CHECK(cache->stats().unique_entries == count);
	CHECK(cache->stats().cubes == count);
}

TEST_CASE("A coordinate halfspace compiles to one outer-controlled native call",
          "[quest_executor][scratch][coordinate][cover][halfspace]") {
	auto const basis = [] {
		auto result = std::vector<std::size_t>{};
		result.reserve(256U);
		for (auto const index : std::views::iota(std::size_t{}, std::size_t{256U})) {
			result.push_back(index);
		}
		return result;
	}();
	auto const targets = std::vector<Qubit>{Qubit{6U}, Qubit{2U}, Qubit{9U},
	                                        Qubit{4U}, Qubit{8U}, Qubit{0U},
	                                        Qubit{7U}, Qubit{3U}, Qubit{5U}};
	auto workspace = CoordinateWorkspace::prepare(ScratchPlan{{}, 9U});
	REQUIRE(workspace);
	for (auto const request : {RequestKind::phase, RequestKind::reflection}) {
		for (auto const orientation :
		     {Orientation::forward, Orientation::adjoint}) {
			auto program = projector_program(
					coordinate_projector(512U, basis), targets,
					{Control{Qubit{10U}, false}}, request, orientation, 0.31);
			auto const decoded = decoded_coordinate(program);
			auto const steps = record_steps(decoded, *workspace);
			CAPTURE(static_cast<int>(request), static_cast<int>(orientation));
			REQUIRE(steps);
			REQUIRE(steps->size() == 1U);
			CHECK((*steps)[0].pivot == 5);
			CHECK((*steps)[0].controls == std::vector<int>{10});
			CHECK((*steps)[0].states == std::vector<int>{0});
			check_qcomp((*steps)[0].matrix.elems[0],
			            decoded.values.baseline * decoded.values.relative);
			check_qcomp((*steps)[0].matrix.elems[1], decoded.values.baseline);
		}
	}
}

TEST_CASE(
		"Coordinate emission preserves target order controls states and phase sign",
		"[quest_executor][scratch][coordinate][emit]") {
	auto program = projector_program(
			coordinate_projector(8U, {2U, 5U}), {Qubit{6U}, Qubit{2U}, Qubit{4U}},
			{Control{Qubit{7U}, false}, Control{Qubit{1U}, true}}, RequestKind::phase,
			Orientation::forward, 0.31);
	auto const decoded = decoded_coordinate(program);
	CHECK(decoded.values == coordinate_projector_values(ProjectorTransform::phase,
	                                                    0.31,
	                                                    Orientation::forward));
	auto plan = [&program] {
		auto validated = validated_program(program);
		return plan_structured_scratch(validated);
	}();
	REQUIRE(plan);
	auto workspace = CoordinateWorkspace::prepare(*plan);
	REQUIRE(workspace);
	auto steps = record_steps(decoded, *workspace);
	REQUIRE(steps);
	REQUIRE(steps->size() == 3U);

	auto const baseline = std::exp(std::complex<double>{0.0, -0.31});
	auto const relative = std::exp(std::complex<double>{0.0, 0.62});
	CHECK((*steps)[0].pivot == 6);
	CHECK((*steps)[0].controls == std::vector<int>{7, 1});
	CHECK((*steps)[0].states == std::vector<int>{0, 1});
	CHECK((*steps)[0].matrix.numQubits == 1);
	CHECK((*steps)[0].matrix.numElems == 2);
	check_qcomp((*steps)[0].matrix.elems[0], baseline);
	check_qcomp((*steps)[0].matrix.elems[1], baseline);

	CHECK((*steps)[1].controls == std::vector<int>{7, 1, 2, 4});
	CHECK((*steps)[1].states == std::vector<int>{0, 1, 1, 0});
	check_qcomp((*steps)[1].matrix.elems[0], relative);
	check_qcomp((*steps)[1].matrix.elems[1], {1.0, 0.0});
	CHECK((*steps)[2].states == std::vector<int>{0, 1, 0, 1});
	check_qcomp((*steps)[2].matrix.elems[0], {1.0, 0.0});
	check_qcomp((*steps)[2].matrix.elems[1], relative);

	auto adjoint_program = program;
	adjoint_program.instructions[0].orientation = Orientation::adjoint;
	auto const adjoint_decoded = decoded_coordinate(adjoint_program);
	CHECK(adjoint_decoded.values.baseline == std::conj(decoded.values.baseline));
	CHECK(adjoint_decoded.values.relative == std::conj(decoded.values.relative));
	auto adjoint_steps = record_steps(adjoint_decoded, *workspace);
	REQUIRE(adjoint_steps);
	check_qcomp((*adjoint_steps)[0].matrix.elems[0], std::conj(baseline));
	check_qcomp((*adjoint_steps)[1].matrix.elems[0], std::conj(relative));
}

TEST_CASE(
		"Coordinate emission covers reflection empty full and arity-one cases",
		"[quest_executor][scratch][coordinate][edge]") {
	SECTION(
			"empty coordinate set emits only the baseline and permits no controls") {
		auto program = projector_program(coordinate_projector(2U, {}), {Qubit{3U}},
		                                 {}, RequestKind::reflection);
		auto workspace = CoordinateWorkspace::prepare(ScratchPlan{{}, 0U});
		REQUIRE(workspace);
		auto steps = record_steps(decoded_coordinate(program), *workspace);
		REQUIRE(steps);
		REQUIRE(steps->size() == 1U);
		CHECK((*steps)[0].controls.empty());
		CHECK((*steps)[0].states.empty());
		check_qcomp((*steps)[0].matrix.elems[0], {-1.0, 0.0});
		check_qcomp((*steps)[0].matrix.elems[1], {-1.0, 0.0});
	}

	SECTION("complete reflection simplifies to exact identity") {
		auto program =
				projector_program(coordinate_projector(2U, {0U, 1U}), {Qubit{0U}}, {},
		                      RequestKind::reflection, Orientation::adjoint);
		auto workspace = CoordinateWorkspace::prepare(ScratchPlan{{}, 0U});
		REQUIRE(workspace);
		auto steps = record_steps(decoded_coordinate(program), *workspace);
		REQUIRE(steps);
		CHECK(steps->empty());
	}
}

TEST_CASE("Coordinate emission short-circuits before later sink calls",
          "[quest_executor][scratch][coordinate][failure]") {
	auto program = projector_program(coordinate_projector(4U, {0U, 1U, 2U}),
	                                 {Qubit{1U}, Qubit{0U}});
	auto validated = validated_program(program);
	auto plan = plan_structured_scratch(validated);
	REQUIRE(plan);
	for (auto const failure : std::views::iota(std::size_t{}, std::size_t{3U})) {
		auto workspace = CoordinateWorkspace::prepare(*plan);
		REQUIRE(workspace);
		auto calls = std::size_t{};
		auto sink = [&](CoordinateStep const&) -> std::expected<void, NativeError> {
			auto const ordinal = calls++;
			if (ordinal == failure) {
				return std::unexpected(NativeError{
						.code = NativeErrorCode::operation_failed,
						.operation = NativeOperation::apply,
						.resource = NativeResourceKind::diagonal,
						.attempt_ordinal = ordinal,
				});
			}
			return {};
		};
		auto const decoded = decoded_coordinate(program);
		auto const cover = testing::compile_coordinate_cover(decoded.projector.get());
		auto result = emit_coordinate(decoded, cover, *workspace, sink);
		REQUIRE_FALSE(result);
		check_native_error(
				result.error(),
				NativeError{NativeErrorCode::operation_failed, NativeOperation::apply,
		                NativeResourceKind::diagonal, failure});
		CHECK(calls == failure + 1U);
	}

	auto too_small = CoordinateWorkspace::prepare(ScratchPlan{{}, 0U});
	REQUIRE(too_small);
	auto calls = std::size_t{};
	auto sink = [&](CoordinateStep const&) -> std::expected<void, NativeError> {
		++calls;
		return {};
	};
	auto const decoded = decoded_coordinate(program);
	auto const cover = testing::compile_coordinate_cover(decoded.projector.get());
	auto result = emit_coordinate(decoded, cover, *too_small, sink);
	REQUIRE_FALSE(result);
	REQUIRE(std::holds_alternative<ScratchIssue>(result.error()));
	CHECK(calls == 0U);
}

TEST_CASE("Quest scratch refill and coordinate steps use live native resources",
          "[quest_executor][scratch][real]") {
	QuestNativeApi api;
	REQUIRE(api.environment_active());
	auto program = projector_program(isometry_projector(complex_isometry(2U)),
	                                 {Qubit{0U}}, {}, RequestKind::reflection);
	{
		auto pool = RealScratchPool::prepare(api, ScratchPlan{{1U}, 0U});
		REQUIRE(pool);
		auto stats = ScratchUseStats{};
		auto matrix = pool->refill_and_sync(program, 0U, stats);
		REQUIRE(matrix);
		auto const decoded = decoded_structured(program);
		for (auto const row : std::views::iota(std::size_t{}, std::size_t{2U})) {
			for (auto const column :
			     std::views::iota(std::size_t{}, std::size_t{2U})) {
				check_qcomp(
						testing::ScratchPoolProbe::matrix(*matrix).cpuElems[row][column],
						expected_structured(decoded, row, column));
			}
		}
		auto fingerprint = circuit::capture_numeric_environment();
		REQUIRE(fingerprint);
		auto context = ProofContext{
				.fingerprint = *fingerprint,
				.epsilon = std::numeric_limits<double>::max(),
				.instruction_index = 0U,
				.application = matrix->application,
		};
		auto const& payload =
				std::get<std::reference_wrapper<circuit::IsometryPayload const>>(
						decoded.matrix)
						.get();
		auto proof = prove_isometry_projector(
				circuit::PayloadNumericsAccess::numerics(payload), decoded.coefficients,
				context);
		REQUIRE(proof);
		auto stale_capability = bind_scratch_certificate(*matrix, context);
		auto capability = bind_scratch_certificate(*matrix, context);
		auto calls = 0U;
		REQUIRE(testing::with_unitary_certificate(
				std::move(capability), std::move(*proof),
				[&](CompMatr const&) -> std::expected<void, NativeError> {
					++calls;
					return {};
				}));
		CHECK(calls == 1U);
		auto const& certified_matrix = testing::ScratchPoolProbe::matrix(*matrix);
		auto* original_flag = certified_matrix.isApproxUnitary;
		REQUIRE(original_flag != nullptr);
		int replacement_flag = -1;
		const_cast<CompMatr&>(certified_matrix).isApproxUnitary =
				std::addressof(replacement_flag);
		auto corruption_proof = prove_isometry_projector(
				circuit::PayloadNumericsAccess::numerics(payload), decoded.coefficients,
				context);
		REQUIRE(corruption_proof);
		auto prebind_corruption = testing::with_unitary_certificate(
				bind_scratch_certificate(*matrix, context),
				std::move(*corruption_proof),
				[&](CompMatr const&) -> std::expected<void, NativeError> {
					++calls;
					return {};
				});
		const_cast<CompMatr&>(certified_matrix).isApproxUnitary = original_flag;
		REQUIRE_FALSE(prebind_corruption);
		REQUIRE(
				std::holds_alternative<CertificateIssue>(prebind_corruption.error()));
		CHECK(std::get<CertificateIssue>(prebind_corruption.error()).code ==
		      CertificateIssueCode::flag_identity_mismatch);
		CHECK(calls == 1U);
		auto refilled = pool->refill_and_sync(program, 0U, stats);
		REQUIRE(refilled);
		auto stale_proof = prove_isometry_projector(
				circuit::PayloadNumericsAccess::numerics(payload), decoded.coefficients,
				context);
		REQUIRE(stale_proof);
		auto stale = testing::with_unitary_certificate(
				std::move(stale_capability), std::move(*stale_proof),
				[&](CompMatr const&) -> std::expected<void, NativeError> {
					++calls;
					return {};
				});
		REQUIRE_FALSE(stale);
		REQUIRE(std::holds_alternative<CertificateIssue>(stale.error()));
		CHECK(std::get<CertificateIssue>(stale.error()).code ==
		      CertificateIssueCode::generation_mismatch);
		CHECK(calls == 1U);
		CHECK(stats == ScratchUseStats{2U, 2U});
	}

	auto const rounded = rounded_dense_projector();
	{
		auto pool = RealScratchPool::prepare(api, ScratchPlan{{1U}, 0U});
		REQUIRE(pool);
		auto stats = ScratchUseStats{};
		for (auto const request :
		     std::array{RequestKind::phase, RequestKind::reflection}) {
			auto const forward_program =
					projector_program(dense_projector_handle(rounded), {Qubit{0U}}, {},
			                      request, Orientation::forward, 0.43);
			auto const adjoint_program =
					projector_program(dense_projector_handle(rounded), {Qubit{0U}}, {},
			                      request, Orientation::adjoint, 0.43);
			auto forward = pool->refill_and_sync(forward_program, 0U, stats);
			REQUIRE(forward);
			auto const& forward_matrix = testing::ScratchPoolProbe::matrix(*forward);
			auto const forward_values = std::array{
					forward_matrix.cpuElems[0][0], forward_matrix.cpuElems[0][1],
					forward_matrix.cpuElems[1][0], forward_matrix.cpuElems[1][1]};
			auto adjoint = pool->refill_and_sync(adjoint_program, 0U, stats);
			REQUIRE(adjoint);
			for (auto const row : std::views::iota(std::size_t{}, std::size_t{2U})) {
				for (auto const column :
				     std::views::iota(std::size_t{}, std::size_t{2U})) {
					CHECK(testing::ScratchPoolProbe::matrix(*adjoint)
					          .cpuElems[row][column] ==
					      std::conj(forward_values[column * 2U + row]));
				}
			}
		}
		CHECK(stats == ScratchUseStats{4U, 4U});
	}

	auto coordinate =
			projector_program(coordinate_projector(2U, {1U}), {Qubit{0U}},
	                      {Control{Qubit{1U}, true}}, RequestKind::reflection);
	auto workspace = CoordinateWorkspace::prepare(ScratchPlan{{}, 1U});
	REQUIRE(workspace);
	auto qureg = createQureg(2);
	initZeroState(qureg);
	applyPauliX(qureg, 1);
	auto used_controlled_path = false;
	auto sink =
			[&](CoordinateStep const& step) -> std::expected<void, NativeError> {
		if (step.controls.empty()) {
			applyDiagMatr1(qureg, step.pivot, step.matrix);
		} else {
			used_controlled_path = true;
			applyMultiStateControlledDiagMatr1(
					qureg, step.controls.data(), step.states.data(),
					static_cast<int>(step.controls.size()), step.pivot, step.matrix);
		}
		return {};
	};
	auto const decoded = decoded_coordinate(coordinate);
	auto const cover = testing::compile_coordinate_cover(decoded.projector.get());
	auto emitted = emit_coordinate(decoded, cover, *workspace, sink);
	REQUIRE(emitted);
	CHECK(used_controlled_path);
	auto const amplitudes = getQuregAmps(qureg, 0, 4);
	check_qcomp(amplitudes[0], {0.0, 0.0});
	check_qcomp(amplitudes[1], {0.0, 0.0});
	check_qcomp(amplitudes[2], {-1.0, 0.0});
	check_qcomp(amplitudes[3], {0.0, 0.0});
	destroyQureg(qureg);
}

}  // namespace
}  // namespace qsvt_tools::backend::quest::detail
