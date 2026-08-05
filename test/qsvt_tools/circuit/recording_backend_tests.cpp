#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc2y-extensions"
#endif

#include <circuit/backend.hpp>
#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <circuit/recording.hpp>
#include <gates/gates.hpp>

#include "stats_test_fixture.hpp"

#include <array>
#include <boost/mp11/algorithm.hpp>
#include <boost/mp11/list.hpp>
#include <catch2/catch_test_macros.hpp>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <expected>
#include <initializer_list>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using namespace qsvt_tools::circuit;
using namespace qsvt_tools::gates;
namespace testing = qsvt_tools::circuit::detail::testing;

template <class T>
concept HasGateMember = requires(T value) { value.gate; };

template <class T>
concept HasGraphAccess = requires(T value) { value.graph; };

template <class T>
concept HasArenaAccess = requires(T value) { value.arena; };

template <class T>
concept HasSegmentAccess = requires(T value) { value.segment; };

template <class T>
concept HasNodeAccess = requires(T value) { value.node; };

template <class T>
concept HasCursorAccess = requires(T value) { value.cursor; };

template <class T>
concept HasOwnerAccess = requires(T value) { value.owner; };

template <class T>
concept HasHandleAccess = requires(T value) { value.handle; };

template <class T>
concept HasIdentityAccess = requires(T value) { value.identity; };

template <class T>
concept HasAddressAccess = requires(T value) { value.address; };

template <class T>
concept HasRepresentationAccess =
		HasGraphAccess<T> || HasArenaAccess<T> || HasSegmentAccess<T> ||
		HasNodeAccess<T> || HasCursorAccess<T> || HasOwnerAccess<T> ||
		HasHandleAccess<T> || HasIdentityAccess<T> || HasAddressAccess<T>;

template <class T>
concept Finishes = requires(T&& value) {
	{ std::forward<T>(value).finish() } -> std::same_as<Recording>;
};

struct CoverageError {};
struct DifferentCoverageError {};
struct ExtraGate {};

struct MissingErrorTypeBackend {
	using supported_gates = gate_registry;
};

struct VoidErrorTypeBackend {
	using error_type = void;
	using supported_gates = gate_registry;
};

struct IncompleteErrorTypeBackend {
	struct error_type;
	using supported_gates = gate_registry;
};

struct AbstractError {
	virtual ~AbstractError() noexcept = default;
	virtual void fail() = 0;
};

struct AbstractErrorTypeBackend {
	using error_type = AbstractError;
	using supported_gates = gate_registry;
};

struct DeletedDestructorError {
	~DeletedDestructorError() = delete;
};

struct DeletedDestructorErrorTypeBackend {
	using error_type = DeletedDestructorError;
	using supported_gates = gate_registry;
};

struct ReferenceErrorTypeBackend {
	using error_type = CoverageError&;
	using supported_gates = gate_registry;
};

struct FunctionErrorTypeBackend {
	using error_type = void();
	using supported_gates = gate_registry;
};

struct ConstErrorTypeBackend {
	using error_type = CoverageError const;
	using supported_gates = gate_registry;
};

struct ArrayErrorTypeBackend {
	using error_type = CoverageError[1];
	using supported_gates = gate_registry;
};

struct UnexpectedVoidErrorTypeBackend {
	using error_type = std::unexpected<void>;
	using supported_gates = gate_registry;
};

struct UnexpectedIncompleteErrorTypeBackend {
	struct Payload;
	using error_type = std::unexpected<Payload>;
	using supported_gates = gate_registry;
};

struct MissingSupportedGatesBackend {
	using error_type = CoverageError;
};

struct IntegerSupportedGatesBackend {
	using error_type = CoverageError;
	using supported_gates = int;
};

struct ArraySupportedGatesBackend {
	using error_type = CoverageError;
	using supported_gates = std::array<RotateX, 1>;
};

template <class Supported>
struct UniformBackend {
	using error_type = CoverageError;
	using supported_gates = Supported;

	template <UnitaryGate G>
	auto lower(OrientedGateView<G>,
	           std::span<Qubit const>,
	           std::span<Control const>) -> std::expected<void, error_type>;
};

using DuplicateGateBackend =
		UniformBackend<boost::mp11::mp_push_back<gate_registry, RotateX>>;
using MissingGateBackend =
		UniformBackend<boost::mp11::mp_pop_front<gate_registry>>;
using ExtraGateBackend =
		UniformBackend<boost::mp11::mp_push_back<gate_registry, ExtraGate>>;

struct MissingLoweringBackend {
	using error_type = CoverageError;
	using supported_gates = gate_registry;

	template <UnitaryGate G>
		requires(!std::same_as<G, RotateX>)
	auto lower(OrientedGateView<G>,
	           std::span<Qubit const>,
	           std::span<Control const>) -> std::expected<void, error_type>;
};

struct WrongValueTypeBackend {
	using error_type = CoverageError;
	using supported_gates = gate_registry;

	template <UnitaryGate G>
	auto lower(OrientedGateView<G>,
	           std::span<Qubit const>,
	           std::span<Control const>) -> std::expected<int, error_type>;
};

struct MismatchedErrorTypeBackend {
	using error_type = CoverageError;
	using supported_gates = gate_registry;

	template <UnitaryGate G>
	auto lower(OrientedGateView<G>,
	           std::span<Qubit const>,
	           std::span<Control const>)
			-> std::expected<void, DifferentCoverageError>;
};

struct GateSample {
	Gate gate;
	std::string_view name;
	std::vector<Qubit> targets;
	std::vector<double> scalars;
	std::vector<PayloadKey> payload_keys;
};

auto explicit_gate_samples() -> std::vector<GateSample> {
	auto isometry_value = Eigen::MatrixXcd{4, 2};
	isometry_value.setZero();
	isometry_value(0, 0) = 1.0;
	isometry_value(1, 1) = 1.0;
	auto isometry = make_isometry(std::move(isometry_value));
	auto pauli = make_pauli_word("XY");
	auto diagonal = make_diagonal(Eigen::VectorXcd::Ones(4));
	auto unitary = make_unitary(Eigen::MatrixXcd::Identity(4, 4));
	REQUIRE(isometry);
	REQUIRE(pauli);
	REQUIRE(diagonal);
	REQUIRE(unitary);
	auto projector = make_projector(IsometryProjector{*isometry});
	REQUIRE(projector);

	auto samples = std::vector<GateSample>{};
	samples.reserve(22U);
	samples.push_back(
			{GQSVTRotation{Qubit{2U}, Radians{0.11}, Radians{0.22}, Radians{0.33}},
	     "gqsvt_rotation",
	     {Qubit{2U}},
	     {0.11, 0.22, 0.33},
	     {}});
	samples.push_back({PauliX{Qubit{1U}}, "pauli_x", {Qubit{1U}}, {}, {}});
	samples.push_back({PauliY{Qubit{2U}}, "pauli_y", {Qubit{2U}}, {}, {}});
	samples.push_back({PauliZ{Qubit{3U}}, "pauli_z", {Qubit{3U}}, {}, {}});
	samples.push_back({Hadamard{Qubit{0U}}, "hadamard", {Qubit{0U}}, {}, {}});
	samples.push_back({Phase{Qubit{1U}}, "phase", {Qubit{1U}}, {}, {}});
	samples.push_back({TGate{Qubit{2U}}, "t_gate", {Qubit{2U}}, {}, {}});
	samples.push_back(
			{RotateX{Qubit{3U}, Radians{0.41}}, "rotate_x", {Qubit{3U}}, {0.41}, {}});
	samples.push_back(
			{RotateY{Qubit{2U}, Radians{0.42}}, "rotate_y", {Qubit{2U}}, {0.42}, {}});
	samples.push_back(
			{RotateZ{Qubit{1U}, Radians{0.43}}, "rotate_z", {Qubit{1U}}, {0.43}, {}});
	samples.push_back(
			{AxisRotation{Qubit{0U}, Radians{0.44}, Eigen::Vector3d::UnitX()},
	     "axis_rotation",
	     {Qubit{0U}},
	     {0.44, 1.0, 0.0, 0.0},
	     {}});
	samples.push_back(
			{Swap{Qubit{3U}, Qubit{1U}}, "swap", {Qubit{3U}, Qubit{1U}}, {}, {}});
	samples.push_back({SqrtSwap{Qubit{2U}, Qubit{0U}},
	                   "sqrt_swap",
	                   {Qubit{2U}, Qubit{0U}},
	                   {},
	                   {}});
	samples.push_back({MultiQubitPhaseFlip{{Qubit{3U}, Qubit{1U}}},
	                   "multi_qubit_phase_flip",
	                   {Qubit{3U}, Qubit{1U}},
	                   {},
	                   {}});
	samples.push_back(
			{MultiQubitPhaseShift{{Qubit{2U}, Qubit{0U}}, Radians{0.51}},
	     "multi_qubit_phase_shift",
	     {Qubit{2U}, Qubit{0U}},
	     {0.51},
	     {}});
	samples.push_back({PhaseGadget{{Qubit{3U}, Qubit{0U}}, Radians{0.52}},
	                   "phase_gadget",
	                   {Qubit{3U}, Qubit{0U}},
	                   {0.52},
	                   {}});
	samples.push_back({PauliString{{Qubit{2U}, Qubit{1U}}, *pauli},
	                   "pauli_string",
	                   {Qubit{2U}, Qubit{1U}},
	                   {},
	                   {PayloadKey{0U}}});
	samples.push_back({PauliGadget{{Qubit{3U}, Qubit{1U}}, *pauli, Radians{0.53}},
	                   "pauli_gadget",
	                   {Qubit{3U}, Qubit{1U}},
	                   {0.53},
	                   {PayloadKey{0U}}});
	samples.push_back({DiagonalUnitary{{Qubit{2U}, Qubit{0U}}, *diagonal},
	                   "diagonal_unitary",
	                   {Qubit{2U}, Qubit{0U}},
	                   {},
	                   {PayloadKey{0U}}});
	samples.push_back({DenseUnitary{{Qubit{3U}, Qubit{1U}}, *unitary},
	                   "dense_unitary",
	                   {Qubit{3U}, Qubit{1U}},
	                   {},
	                   {PayloadKey{0U}}});
	samples.push_back(
			{ProjectorPhase{{Qubit{2U}, Qubit{0U}}, *projector, Radians{0.54}},
	     "projector_phase",
	     {Qubit{2U}, Qubit{0U}},
	     {0.54},
	     {PayloadKey{0U}, PayloadKey{1U}}});
	samples.push_back({ProjectorReflection{{Qubit{3U}, Qubit{0U}}, *projector},
	                   "projector_reflection",
	                   {Qubit{3U}, Qubit{0U}},
	                   {},
	                   {PayloadKey{0U}, PayloadKey{1U}}});
	return samples;
}

auto make_controls(std::initializer_list<Control> values) -> Controls {
	auto const storage = std::vector<Control>{values};
	return Controls::make(storage).value();
}

auto recording_context(RecordingError const& error)
		-> std::vector<std::int64_t> {
	if (error.context_size > error.context.size()) {
		return {};
	}
	return {error.context.begin(), error.context.begin() + error.context_size};
}

TEST_CASE("Recording public records are borrow-only and representation-free",
          "[circuit][recording][public]") {
	using View = OrientedGateView<RotateX>;
	STATIC_REQUIRE(std::is_final_v<View>);
	STATIC_REQUIRE(std::same_as<decltype(View::orientation), Orientation>);
	STATIC_REQUIRE(
			std::same_as<decltype(View::scalars), std::span<double const>>);
	STATIC_REQUIRE(
			std::same_as<decltype(View::payload_keys), std::span<PayloadKey const>>);
	STATIC_REQUIRE_FALSE(HasGateMember<View>);
	STATIC_REQUIRE_FALSE(HasRepresentationAccess<View>);

	STATIC_REQUIRE(
			std::same_as<decltype(RecordedInstruction::gate), std::string_view>);
	STATIC_REQUIRE(
			std::same_as<decltype(RecordedInstruction::orientation), Orientation>);
	STATIC_REQUIRE(
			std::same_as<decltype(RecordedInstruction::targets), std::vector<Qubit>>);
	STATIC_REQUIRE(std::same_as<decltype(RecordedInstruction::controls),
	                            std::vector<Control>>);
	STATIC_REQUIRE(std::same_as<decltype(RecordedInstruction::scalars),
	                            std::vector<double>>);
	STATIC_REQUIRE(std::same_as<decltype(RecordedInstruction::payload_keys),
	                            std::vector<PayloadKey>>);
	STATIC_REQUIRE_FALSE(std::equality_comparable<RecordedInstruction>);
	STATIC_REQUIRE_FALSE(HasRepresentationAccess<RecordedInstruction>);

	STATIC_REQUIRE(std::is_final_v<Recording>);
	STATIC_REQUIRE(
			std::same_as<decltype(std::declval<Recording const&>().instructions()),
	                 std::span<RecordedInstruction const>>);
	STATIC_REQUIRE(noexcept(std::declval<Recording const&>().instructions()));
	STATIC_REQUIRE(
			std::same_as<decltype(std::declval<Recording const&>().format()),
	                 std::string>);
	STATIC_REQUIRE_FALSE(HasRepresentationAccess<Recording>);

	STATIC_REQUIRE(std::is_final_v<RecordingBackend>);
	STATIC_REQUIRE(std::same_as<RecordingBackend::error_type, RecordingError>);
	STATIC_REQUIRE(
			std::same_as<RecordingBackend::supported_gates, gate_registry>);
	STATIC_REQUIRE(Finishes<RecordingBackend>);
	STATIC_REQUIRE_FALSE(Finishes<RecordingBackend&>);
}

TEST_CASE("Recording errors expose the exact allocation-free domain",
          "[circuit][recording][public]") {
	STATIC_REQUIRE(std::is_trivially_copyable_v<RecordingError>);
	STATIC_REQUIRE(
			std::same_as<std::underlying_type_t<RecordingErrorCode>, std::uint8_t>);
	STATIC_REQUIRE(
			static_cast<std::uint8_t>(RecordingErrorCode::invalid_node_ref) == 0U);
	STATIC_REQUIRE(static_cast<std::uint8_t>(
										 RecordingErrorCode::instruction_overflow) == 9U);
	STATIC_REQUIRE(
			std::same_as<decltype(RecordingError::code), RecordingErrorCode>);
	STATIC_REQUIRE(std::same_as<decltype(RecordingError::logical_instruction),
	                            std::optional<std::size_t>>);
	STATIC_REQUIRE(
			std::same_as<decltype(RecordingError::gate), std::string_view>);
	STATIC_REQUIRE(std::same_as<decltype(RecordingError::context),
	                            std::array<std::int64_t, 4>>);
	STATIC_REQUIRE(
			std::same_as<decltype(RecordingError::context_size), std::uint8_t>);
	STATIC_REQUIRE_FALSE(HasRepresentationAccess<RecordingError>);
}

TEST_CASE("Backend coverage is exhaustive and substitution-safe",
          "[circuit][recording][coverage]") {
	STATIC_REQUIRE(LowersGate<RecordingBackend, RotateX>);
	STATIC_REQUIRE(backend_covers_registry_v<RecordingBackend>);
	STATIC_REQUIRE_FALSE(backend_covers_registry_v<MissingErrorTypeBackend>);
	STATIC_REQUIRE_FALSE(backend_covers_registry_v<VoidErrorTypeBackend>);
	STATIC_REQUIRE_FALSE(backend_covers_registry_v<IncompleteErrorTypeBackend>);
	STATIC_REQUIRE_FALSE(backend_covers_registry_v<AbstractErrorTypeBackend>);
	STATIC_REQUIRE_FALSE(
			backend_covers_registry_v<DeletedDestructorErrorTypeBackend>);
	STATIC_REQUIRE_FALSE(backend_covers_registry_v<ReferenceErrorTypeBackend>);
	STATIC_REQUIRE_FALSE(backend_covers_registry_v<FunctionErrorTypeBackend>);
	STATIC_REQUIRE_FALSE(backend_covers_registry_v<ConstErrorTypeBackend>);
	STATIC_REQUIRE_FALSE(backend_covers_registry_v<ArrayErrorTypeBackend>);
	STATIC_REQUIRE_FALSE(
			backend_covers_registry_v<UnexpectedVoidErrorTypeBackend>);
	STATIC_REQUIRE_FALSE(
			backend_covers_registry_v<UnexpectedIncompleteErrorTypeBackend>);
	STATIC_REQUIRE_FALSE(backend_covers_registry_v<MissingSupportedGatesBackend>);
	STATIC_REQUIRE_FALSE(backend_covers_registry_v<IntegerSupportedGatesBackend>);
	STATIC_REQUIRE_FALSE(backend_covers_registry_v<ArraySupportedGatesBackend>);
	STATIC_REQUIRE_FALSE(backend_covers_registry_v<DuplicateGateBackend>);
	STATIC_REQUIRE_FALSE(backend_covers_registry_v<MissingGateBackend>);
	STATIC_REQUIRE_FALSE(backend_covers_registry_v<ExtraGateBackend>);
	STATIC_REQUIRE_FALSE(backend_covers_registry_v<MissingLoweringBackend>);
	STATIC_REQUIRE_FALSE(backend_covers_registry_v<WrongValueTypeBackend>);
	STATIC_REQUIRE_FALSE(backend_covers_registry_v<MismatchedErrorTypeBackend>);
}

TEST_CASE("Registry ordinal dispatch records every explicit gate sample",
          "[circuit][recording][registry]") {
	auto const samples = explicit_gate_samples();
	REQUIRE(samples.size() == boost::mp11::mp_size<gate_registry>::value);
	for (std::size_t index = 0; index < samples.size(); ++index) {
		auto const& sample = samples[index];
		CAPTURE(sample.name);
		CHECK(sample.gate.index() == index);
		std::visit(
				[&sample](auto const& gate_value) {
					auto frozen = freeze(gate(gate_value), RegisterShape{4U});
					REQUIRE(frozen);
					auto recorded = record(*frozen);
					REQUIRE(recorded);
					auto const instructions = recorded->instructions();
					REQUIRE(instructions.size() == 1U);
					auto const& instruction = instructions.front();
					CHECK(instruction.gate == sample.name);
					CHECK(instruction.orientation == Orientation::forward);
					CHECK(instruction.targets == sample.targets);
					CHECK(instruction.controls.empty());
					CHECK(instruction.scalars == sample.scalars);
					CHECK(instruction.payload_keys == sample.payload_keys);
				},
				sample.gate);
	}
}

TEST_CASE("Recording follows forward and adjoint execution order",
          "[circuit][recording][execution]") {
	auto forward = freeze(
			sequence(gate(PauliX{Qubit{0U}}), gate(RotateX{Qubit{1U}, Radians{0.25}}),
	             gate(TGate{Qubit{2U}})),
			RegisterShape{3U});
	REQUIRE(forward);
	auto forward_recording = record(*forward);
	REQUIRE(forward_recording);
	auto const forward_instructions = forward_recording->instructions();
	REQUIRE(forward_instructions.size() == 3U);
	CHECK(forward_instructions[0].gate == "pauli_x");
	CHECK(forward_instructions[0].orientation == Orientation::forward);
	CHECK(forward_instructions[1].gate == "rotate_x");
	CHECK(forward_instructions[1].orientation == Orientation::forward);
	CHECK(forward_instructions[2].gate == "t_gate");
	CHECK(forward_instructions[2].orientation == Orientation::forward);

	auto reversed = freeze(adjoint(*forward), RegisterShape{3U});
	REQUIRE(reversed);
	auto reversed_recording = record(*reversed);
	REQUIRE(reversed_recording);
	auto const reversed_instructions = reversed_recording->instructions();
	REQUIRE(reversed_instructions.size() == 3U);
	CHECK(reversed_instructions[0].gate == "t_gate");
	CHECK(reversed_instructions[0].orientation == Orientation::adjoint);
	CHECK(reversed_instructions[1].gate == "rotate_x");
	CHECK(reversed_instructions[1].orientation == Orientation::adjoint);
	CHECK(reversed_instructions[2].gate == "pauli_x");
	CHECK(reversed_instructions[2].orientation == Orientation::forward);
}

TEST_CASE("Recording preserves projector reflection adjoint orientation",
          "[circuit][recording][execution]") {
	auto projector = make_projector(
			CoordinateProjector{.dimension = 2U, .basis_indices = {0U}});
	REQUIRE(projector);
	auto reflected =
			freeze(adjoint(gate(ProjectorReflection{{Qubit{0U}}, *projector})),
	           RegisterShape{1U});
	REQUIRE(reflected);
	auto recorded = record(*reflected);
	REQUIRE(recorded);
	auto const instructions = recorded->instructions();
	REQUIRE(instructions.size() == 1U);
	CHECK(instructions.front().gate == "projector_reflection");
	CHECK(instructions.front().orientation == Orientation::adjoint);
}

TEST_CASE("Recording resolves shift and control nesting by active scope",
          "[circuit][recording][execution]") {
	auto base = freeze(gate(RotateX{Qubit{0U}, Radians{0.5}}), RegisterShape{1U});
	REQUIRE(base);
	auto control_then_shift =
			freeze(shift(control(*base, make_controls({Control{Qubit{1U}, false}})),
	                 QubitOffset{2}),
	           RegisterShape{4U});
	REQUIRE(control_then_shift);
	auto shift_then_control =
			freeze(control(shift(*base, QubitOffset{2}),
	                   make_controls({Control{Qubit{3U}, false}})),
	           RegisterShape{4U});
	REQUIRE(shift_then_control);

	for (auto const* circuit : {&*control_then_shift, &*shift_then_control}) {
		auto recorded = record(*circuit);
		REQUIRE(recorded);
		auto const instructions = recorded->instructions();
		REQUIRE(instructions.size() == 1U);
		CHECK(instructions.front().targets == std::vector<Qubit>{Qubit{2U}});
		CHECK(instructions.front().controls ==
		      std::vector<Control>{Control{Qubit{3U}, false}});
	}
}

TEST_CASE("Recording normalizes nested controls and compatible duplicates",
          "[circuit][recording][execution]") {
	auto inner = freeze(control(gate(RotateY{Qubit{0U}, Radians{0.75}}),
	                            make_controls({Control{Qubit{2U}, false},
	                                           Control{Qubit{1U}, true}})),
	                    RegisterShape{4U});
	REQUIRE(inner);
	auto outer =
			freeze(control(*inner, make_controls({Control{Qubit{3U}, true},
	                                          Control{Qubit{2U}, false}})),
	           RegisterShape{4U});
	REQUIRE(outer);

	auto recorded = record(*outer);
	REQUIRE(recorded);
	auto const instructions = recorded->instructions();
	REQUIRE(instructions.size() == 1U);
	CHECK(instructions.front().controls ==
	      std::vector<Control>{Control{Qubit{1U}, true},
	                           Control{Qubit{2U}, false},
	                           Control{Qubit{3U}, true}});
}

TEST_CASE("Recording retains controlled one-target phase-shift semantics",
          "[circuit][recording][execution]") {
	auto frozen =
			freeze(control(gate(MultiQubitPhaseShift{{Qubit{0U}}, Radians{0.625}}),
	                   make_controls({Control{Qubit{1U}, true}})),
	           RegisterShape{2U});
	REQUIRE(frozen);
	auto recorded = record(*frozen);
	REQUIRE(recorded);
	auto const instructions = recorded->instructions();
	REQUIRE(instructions.size() == 1U);
	CHECK(instructions.front().gate == "multi_qubit_phase_shift");
	CHECK(instructions.front().orientation == Orientation::forward);
	CHECK(instructions.front().targets == std::vector<Qubit>{Qubit{0U}});
	CHECK(instructions.front().controls ==
	      std::vector<Control>{Control{Qubit{1U}, true}});
	CHECK(instructions.front().scalars == std::vector<double>{0.625});
}

TEST_CASE("Recording retains controlled one-target global diagonal phase",
          "[circuit][recording][execution][payload]") {
	auto const phase = std::exp(std::complex<double>{0.0, 0.625});
	auto diagonal_values = Eigen::VectorXcd{2};
	diagonal_values << phase, phase;
	auto diagonal = make_diagonal(std::move(diagonal_values));
	REQUIRE(diagonal);

	auto frozen = freeze(control(gate(DiagonalUnitary{{Qubit{0U}}, *diagonal}),
	                             make_controls({Control{Qubit{1U}, false}})),
	                     RegisterShape{2U});
	REQUIRE(frozen);
	auto recorded = record(*frozen);
	REQUIRE(recorded);
	auto const instructions = recorded->instructions();
	REQUIRE(instructions.size() == 1U);
	CHECK(instructions.front().gate == "diagonal_unitary");
	CHECK(instructions.front().orientation == Orientation::forward);
	CHECK(instructions.front().targets == std::vector<Qubit>{Qubit{0U}});
	CHECK(instructions.front().controls ==
	      std::vector<Control>{Control{Qubit{1U}, false}});
	CHECK(instructions.front().scalars.empty());
	CHECK(instructions.front().payload_keys ==
	      std::vector<PayloadKey>{PayloadKey{0U}});
}

TEST_CASE("Recording payload keys follow semantic identity and emission order",
          "[circuit][recording][payload]") {
	auto repeated = make_unitary(Eigen::Matrix2cd::Identity()).value();
	auto equal_but_distinct = make_unitary(Eigen::Matrix2cd::Identity()).value();
	auto isometry_value = Eigen::MatrixXcd{4, 2};
	isometry_value.setZero();
	isometry_value(0, 0) = 1.0;
	isometry_value(1, 1) = 1.0;
	auto isometry = make_isometry(std::move(isometry_value)).value();
	auto projector = make_projector(IsometryProjector{isometry}).value();

	auto imported =
			freeze(gate(DenseUnitary{{Qubit{0U}}, repeated}), RegisterShape{2U});
	REQUIRE(imported);
	auto frozen = freeze(
			sequence(*imported, *imported, gate(DenseUnitary{{Qubit{1U}}, repeated}),
	             gate(DenseUnitary{{Qubit{1U}}, equal_but_distinct}),
	             gate(ProjectorReflection{{Qubit{1U}, Qubit{0U}}, projector}),
	             gate(ProjectorPhase{
									 {Qubit{1U}, Qubit{0U}}, projector, Radians{0.25}})),
			RegisterShape{2U});
	REQUIRE(frozen);
	auto recorded = record(*frozen);
	REQUIRE(recorded);
	auto const instructions = recorded->instructions();
	REQUIRE(instructions.size() == 6U);
	CHECK(instructions[0].payload_keys ==
	      std::vector<PayloadKey>{PayloadKey{0U}});
	CHECK(instructions[1].payload_keys ==
	      std::vector<PayloadKey>{PayloadKey{0U}});
	CHECK(instructions[2].payload_keys ==
	      std::vector<PayloadKey>{PayloadKey{0U}});
	CHECK(instructions[3].payload_keys ==
	      std::vector<PayloadKey>{PayloadKey{1U}});
	CHECK(instructions[4].payload_keys ==
	      std::vector<PayloadKey>{PayloadKey{2U}, PayloadKey{3U}});
	CHECK(instructions[5].payload_keys ==
	      std::vector<PayloadKey>{PayloadKey{2U}, PayloadKey{3U}});
}

TEST_CASE("Recording discovers payload keys in adjointed execution order",
          "[circuit][recording][payload]") {
	auto structural_first = make_unitary(Eigen::Matrix2cd::Identity()).value();
	auto structural_second = make_unitary(Eigen::Matrix2cd::Identity()).value();
	auto frozen = freeze(
			adjoint(sequence(gate(DenseUnitary{{Qubit{0U}}, structural_first}),
	                     gate(DenseUnitary{{Qubit{1U}}, structural_second}))),
			RegisterShape{2U});
	REQUIRE(frozen);
	auto recorded = record(*frozen);
	REQUIRE(recorded);
	auto const instructions = recorded->instructions();
	REQUIRE(instructions.size() == 2U);
	CHECK(instructions[0].targets == std::vector<Qubit>{Qubit{1U}});
	CHECK(instructions[0].payload_keys ==
	      std::vector<PayloadKey>{PayloadKey{0U}});
	CHECK(instructions[1].targets == std::vector<Qubit>{Qubit{0U}});
	CHECK(instructions[1].payload_keys ==
	      std::vector<PayloadKey>{PayloadKey{1U}});
}

TEST_CASE("Recording copies operands without retaining source payloads",
          "[circuit][recording][payload][lifetime]") {
	auto retained_recording = std::optional<Recording>{};
	auto weak_payload = std::weak_ptr<UnitaryPayload const>{};
	{
		auto payload = make_unitary(Eigen::Matrix2cd::Identity()).value();
		weak_payload = payload;
		auto frozen = freeze(sequence(gate(DenseUnitary{{Qubit{0U}}, payload}),
		                              gate(DenseUnitary{{Qubit{1U}}, payload})),
		                     RegisterShape{2U});
		REQUIRE(frozen);
		payload.reset();
		REQUIRE_FALSE(weak_payload.expired());
		auto recorded = record(*frozen);
		REQUIRE(recorded);
		retained_recording.emplace(std::move(*recorded));
		REQUIRE_FALSE(weak_payload.expired());
	}

	CHECK(weak_payload.expired());
	REQUIRE(retained_recording);
	auto const instructions = retained_recording->instructions();
	REQUIRE(instructions.size() == 2U);
	CHECK(instructions[0].targets == std::vector<Qubit>{Qubit{0U}});
	CHECK(instructions[1].targets == std::vector<Qubit>{Qubit{1U}});
	CHECK(instructions[0].payload_keys ==
	      std::vector<PayloadKey>{PayloadKey{0U}});
	CHECK(instructions[1].payload_keys ==
	      std::vector<PayloadKey>{PayloadKey{0U}});
}

TEST_CASE("Recording format is exact deterministic and address-free",
          "[circuit][recording][format]") {
	auto empty = freeze(sequence(), RegisterShape{3U});
	REQUIRE(empty);
	auto empty_recording = record(*empty);
	REQUIRE(empty_recording);
	CHECK(empty_recording->format() == "(recording)");

	auto payload = make_unitary(Eigen::Matrix2cd::Identity()).value();
	auto frozen =
			freeze(sequence(gate(RotateX{Qubit{1U}, Radians{0.1}}),
	                    control(adjoint(gate(DenseUnitary{{Qubit{2U}}, payload})),
	                            make_controls({Control{Qubit{0U}, false}}))),
	           RegisterShape{3U});
	REQUIRE(frozen);
	auto recorded = record(*frozen);
	REQUIRE(recorded);
	auto const formatted = recorded->format();
	CHECK(formatted ==
	      "(recording (instruction index=0 gate=rotate_x "
	      "orientation=forward targets=[1] controls=[] "
	      "scalars=[0.10000000000000001] payloads=[]) "
	      "(instruction index=1 gate=dense_unitary orientation=adjoint "
	      "targets=[2] controls=[0=0] scalars=[] "
	      "payloads=[payload#0]))");
	CHECK(formatted.find("0x") == std::string::npos);
	CHECK(formatted.find("owner") == std::string::npos);
	CHECK(formatted.find("segment") == std::string::npos);
	CHECK(formatted.find("cursor") == std::string::npos);
}

TEST_CASE("Recording maps malformed semantic graphs to exact errors",
          "[circuit][recording][error]") {
	struct Expectation {
		testing::RecordingMalformedGraph malformed;
		RecordingErrorCode code;
		std::optional<std::size_t> instruction;
		std::string_view gate;
		std::vector<std::int64_t> context;
	};
	auto const expectations = std::vector<Expectation>{
			{testing::RecordingMalformedGraph::null_segment,
	     RecordingErrorCode::invalid_node_ref,
	     std::nullopt,
	     {},
	     {0}},
			{testing::RecordingMalformedGraph::invalid_root,
	     RecordingErrorCode::invalid_node_ref,
	     std::nullopt,
	     {},
	     {1}},
			{testing::RecordingMalformedGraph::invalid_node,
	     RecordingErrorCode::invalid_node_ref,
	     std::nullopt,
	     {},
	     {1}},
			{testing::RecordingMalformedGraph::invalid_import_slot,
	     RecordingErrorCode::invalid_node_ref,
	     std::nullopt,
	     {},
	     {2}},
			{testing::RecordingMalformedGraph::null_import,
	     RecordingErrorCode::invalid_node_ref,
	     std::nullopt,
	     {},
	     {1}},
			{testing::RecordingMalformedGraph::invalid_node_kind,
	     RecordingErrorCode::invalid_node_ref,
	     std::nullopt,
	     {},
	     {255}},
			{testing::RecordingMalformedGraph::invalid_targets_slice,
	     RecordingErrorCode::invalid_slice,
	     std::nullopt,
	     {},
	     {0, 1}},
			{testing::RecordingMalformedGraph::invalid_scalars_slice,
	     RecordingErrorCode::invalid_slice,
	     std::nullopt,
	     {},
	     {1, 1}},
			{testing::RecordingMalformedGraph::invalid_payload_indices_slice,
	     RecordingErrorCode::invalid_slice,
	     std::nullopt,
	     {},
	     {2, 1}},
			{testing::RecordingMalformedGraph::invalid_edges_slice,
	     RecordingErrorCode::invalid_slice,
	     std::nullopt,
	     {},
	     {3, 1}},
			{testing::RecordingMalformedGraph::invalid_controls_slice,
	     RecordingErrorCode::invalid_slice,
	     std::nullopt,
	     {},
	     {4, 1}},
			{testing::RecordingMalformedGraph::invalid_gate_ordinal,
	     RecordingErrorCode::invalid_gate_ordinal,
	     std::nullopt,
	     {},
	     {22}},
			{testing::RecordingMalformedGraph::invalid_payload_index,
	     RecordingErrorCode::invalid_payload_index,
	     std::nullopt,
	     {},
	     {7}},
			{testing::RecordingMalformedGraph::local_cycle,
	     RecordingErrorCode::cycle,
	     std::nullopt,
	     {},
	     {}},
			{testing::RecordingMalformedGraph::shift_overflow,
	     RecordingErrorCode::shift_overflow,
	     std::nullopt,
	     {},
	     {std::numeric_limits<std::int64_t>::max(), 1}},
			{testing::RecordingMalformedGraph::target_out_of_range,
	     RecordingErrorCode::qubit_out_of_range,
	     0U,
	     "pauli_x",
	     {1, 2, 3}},
			{testing::RecordingMalformedGraph::control_out_of_range,
	     RecordingErrorCode::qubit_out_of_range,
	     std::nullopt,
	     {},
	     {1, 2, 3}},
			{testing::RecordingMalformedGraph::control_conflict,
	     RecordingErrorCode::control_conflict,
	     std::nullopt,
	     {},
	     {3, 1, 0}},
			{testing::RecordingMalformedGraph::control_target_overlap,
	     RecordingErrorCode::control_target_overlap,
	     0U,
	     "pauli_x",
	     {2}},
	};

	for (auto const& expected : expectations) {
		CAPTURE(static_cast<std::uint8_t>(expected.malformed));
		auto circuit =
				testing::make_recording_malformed_circuit(expected.malformed);
		auto recorded = record(circuit);
		REQUIRE_FALSE(recorded);
		CHECK(recorded.error().code == expected.code);
		CHECK(recorded.error().logical_instruction == expected.instruction);
		CHECK(recorded.error().gate == expected.gate);
		CHECK(recorded.error().context_size == expected.context.size());
		CHECK(recording_context(recorded.error()) == expected.context);
	}

	auto const invalid_child = testing::probe_invalid_child_recording_error();
	CHECK(invalid_child.code == RecordingErrorCode::invalid_node_ref);
	CHECK_FALSE(invalid_child.logical_instruction);
	CHECK(invalid_child.gate.empty());
	CHECK(recording_context(invalid_child) == std::vector<std::int64_t>{1});
}

TEST_CASE("Recording failure precedence is stable before instruction limits",
          "[circuit][recording][error][precedence]") {
	auto const scoped = testing::ScopedRecordingCheckedLimits{
			testing::RecordingCheckedLimits{.instruction_limit = 0U}};
	for (auto const& [malformed, expected_code] :
	     {std::pair{testing::RecordingMalformedGraph::target_out_of_range,
	                RecordingErrorCode::qubit_out_of_range},
	      std::pair{testing::RecordingMalformedGraph::control_target_overlap,
	                RecordingErrorCode::control_target_overlap}}) {
		auto circuit = testing::make_recording_malformed_circuit(malformed);
		auto recorded = record(circuit);
		REQUIRE_FALSE(recorded);
		CHECK(recorded.error().code == expected_code);
	}
}

TEST_CASE("Recording reports an artificial instruction overflow exactly",
          "[circuit][recording][error][overflow]") {
	auto const scoped = testing::ScopedRecordingCheckedLimits{
			testing::RecordingCheckedLimits{.instruction_limit = 1U}};
	auto frozen =
			freeze(sequence(gate(PauliX{Qubit{0U}}), gate(PauliZ{Qubit{1U}})),
	           RegisterShape{2U});
	REQUIRE(frozen);
	auto recorded = record(*frozen);
	REQUIRE_FALSE(recorded);
	CHECK(recorded.error().code == RecordingErrorCode::instruction_overflow);
	CHECK(recorded.error().logical_instruction == 1U);
	CHECK(recorded.error().gate == "pauli_z");
	CHECK(recording_context(recorded.error()).empty());
}

TEST_CASE(
		"Recording traverses one hundred thousand imported wrappers iteratively",
		"[circuit][recording][deep]") {
	constexpr std::size_t depth = 100'000U;
	auto current =
			freeze(gate(RotateX{Qubit{0U}, Radians{0.375}}), RegisterShape{1U});
	REQUIRE(current);
	for (std::size_t index = 0; index < depth; ++index) {
		auto next = freeze(adjoint(*current), RegisterShape{1U});
		if (!next) {
			FAIL("deep imported wrapper construction failed");
		}
		current = std::move(next);
	}

	auto recorded = record(*current);
	REQUIRE(recorded);
	auto const instructions = recorded->instructions();
	REQUIRE(instructions.size() == 1U);
	CHECK(instructions.front().gate == "rotate_x");
	CHECK(instructions.front().orientation == Orientation::forward);
	CHECK(instructions.front().targets == std::vector<Qubit>{Qubit{0U}});
	CHECK(instructions.front().scalars == std::vector<double>{0.375});
}

}  // namespace
