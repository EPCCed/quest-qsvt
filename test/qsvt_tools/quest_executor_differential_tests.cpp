#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc2y-extensions"
#endif

#include "support/dense_circuit_reference.hpp"

#if defined(QSVT_TEST_LEGACY_ORACLE)

#include "circuit.hpp"

#include <quest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace dense = qsvt_tools::test::dense_reference;
using qsvt_tools::circuit::Circuit;
using qsvt_tools::circuit::CoordinateProjector;
using qsvt_tools::circuit::DenseProjector;
using qsvt_tools::circuit::IsometryProjector;
using qsvt_tools::circuit::MatrixPayload;
using qsvt_tools::circuit::MatrixPayloadHandle;
using qsvt_tools::circuit::ProjectorDescriptor;
using qsvt_tools::circuit::ProjectorDescriptorHandle;
using qsvt_tools::gates::QuantumGate;

class ScopedQuESTEnvironment final {
 public:
	ScopedQuESTEnvironment() { initQuESTEnv(); }
	~ScopedQuESTEnvironment() {
		if (isQuESTEnvInit() != 0) {
			finalizeQuESTEnv();
		}
	}
};

class ScopedQureg final {
 public:
	explicit ScopedQureg(int qubits) : value_{createQureg(qubits)} {}
	~ScopedQureg() { destroyQureg(value_); }
	ScopedQureg(ScopedQureg const&) = delete;
	auto operator=(ScopedQureg const&) -> ScopedQureg& = delete;

	[[nodiscard]] auto get() noexcept -> Qureg& { return value_; }

 private:
	Qureg value_;
};

struct LegacySample final {
	dense::ReferenceKey key;
	QuantumGate gate;
};

auto matrix_payload(Eigen::MatrixXcd matrix) -> MatrixPayloadHandle {
	return std::make_shared<MatrixPayload const>(
			MatrixPayload{std::move(matrix)});
}

auto projector_descriptors() -> std::vector<ProjectorDescriptorHandle> {
	auto coordinate =
			std::make_shared<ProjectorDescriptor const>(ProjectorDescriptor{
					CoordinateProjector{.dimension = 4U, .basis_indices = {1U}}});
	auto isometry =
			std::make_shared<ProjectorDescriptor const>(ProjectorDescriptor{
					IsometryProjector{matrix_payload(dense::isometry_value())}});
	auto dense_projector =
			std::make_shared<ProjectorDescriptor const>(ProjectorDescriptor{
					DenseProjector{matrix_payload(dense::dense_projector_matrix())}});
	return {std::move(coordinate), std::move(isometry),
	        std::move(dense_projector)};
}

auto legacy_samples() -> std::vector<LegacySample> {
	using namespace qsvt_tools::gates;
	auto const targets = std::vector<int>{1, 0};
	auto result = std::vector<LegacySample>{};
	result.reserve(27U);
	auto add = [&result](std::uint32_t ordinal, std::uint32_t sample,
	                     QuantumGate gate) {
		result.push_back(
				{dense::ReferenceKey{ordinal, sample, false}, std::move(gate)});
	};
	add(0U, 0U, RGateOperation{0, dense::theta, dense::phi, dense::lambda});
	add(1U, 0U, PauliXOperation{0});
	add(2U, 0U, PauliYOperation{0});
	add(3U, 0U, PauliZOperation{0});
	add(4U, 0U, HadamardOperation{0});
	add(5U, 0U, PhaseOperation{0});
	add(6U, 0U, TGateOperation{0});
	add(7U, 0U, RotateXOperation{0, dense::rx_angle});
	add(8U, 0U, RotateYOperation{0, dense::ry_angle});
	add(9U, 0U, RotateZOperation{0, dense::rz_angle});
	add(10U, 0U, RotateAroundAxisOperation{0, dense::axis_angle, dense::axis()});
	add(11U, 0U, SwapOperation{1, 0});
	add(12U, 0U, SqrtSwapOperation{1, 0});
	add(13U, 0U, MultiQubitPhaseFlipOperation{targets});
	add(14U, 0U, MultiQubitPhaseShiftOperation{targets, dense::phase_shift});
	add(15U, 0U, PhaseGadgetOperation{targets, dense::phase_gadget});
	add(16U, 0U, PauliStringOperation{"XZ", targets});
	add(17U, 0U, PauliGadgetOperation{"XZ", targets, dense::pauli_gadget});
	add(18U, 0U, DiagonalMatrixOperation{targets, dense::diagonal_values()});
	auto const global = std::polar(1.0, dense::controlled_global_phase);
	add(18U, 1U,
	    DiagonalMatrixOperation{{0}, Eigen::VectorXcd::Constant(2, global)});
	auto unitary_payload = matrix_payload(dense::dense_unitary_matrix());
	add(19U, 0U,
	    StateControlledUnitaryOperation{{}, {}, targets, unitary_payload});
	auto descriptors = projector_descriptors();
	for (std::uint32_t sample = 0; sample < descriptors.size(); ++sample) {
		add(20U, sample,
		    ProjectorPhaseOperation{targets, descriptors[sample],
		                            dense::projector_phase});
	}
	for (std::uint32_t sample = 0; sample < descriptors.size(); ++sample) {
		add(21U, sample,
		    ProjectorReflectionOperation{targets, descriptors[sample]});
	}
	return result;
}

void set_state(Qureg& qureg, Eigen::VectorXcd const& state) {
	auto amplitudes = std::vector<qcomp>(static_cast<std::size_t>(state.size()));
	for (Eigen::Index index = 0; index < state.size(); ++index) {
		amplitudes[static_cast<std::size_t>(index)] = state(index);
	}
	setQuregAmps(qureg, 0, amplitudes);
}

auto amplitudes(Qureg const& qureg) -> std::vector<dense::complex_t> {
	auto const values = getQuregAmps(qureg, 0, qureg.numAmps);
	return {values.begin(), values.end()};
}

auto execute_shifted(Circuit circuit) -> std::vector<dense::complex_t> {
	auto shifted = circuit.shifted(dense::qubit_shift);
	ScopedQureg qureg{static_cast<int>(dense::register_qubits)};
	set_state(qureg.get(), dense::deterministic_state(dense::register_qubits));
	shifted.apply(qureg.get());
	return amplitudes(qureg.get());
}

auto execute(Circuit circuit) -> std::vector<dense::complex_t> {
	auto controlled = circuit.controlled({2, 3}, {0, 1});
	if (!controlled) {
		throw std::runtime_error{"legacy structural control construction failed"};
	}
	return execute_shifted(*controlled);
}

auto execute_structural_case() -> std::vector<dense::complex_t> {
	auto payload = matrix_payload(dense::dense_unitary_matrix());
	auto leaf =
			Circuit::from_gate(qsvt_tools::gates::StateControlledUnitaryOperation{
					{}, {}, {1, 0}, std::move(payload)});
	if (!leaf) {
		throw std::runtime_error{"legacy structural leaf construction failed"};
	}
	auto mixer = Circuit::from_gate(qsvt_tools::gates::PauliXOperation{0});
	if (!mixer) {
		throw std::runtime_error{"legacy structural mixer construction failed"};
	}
	auto sequence =
			Circuit::from_sequence(std::array{*leaf, *leaf, *mixer, leaf->adjoint()});
	if (!sequence) {
		throw std::runtime_error{"legacy structural sequence construction failed"};
	}
	auto inner = sequence->controlled({3}, {1});
	if (!inner) {
		throw std::runtime_error{"legacy inner control construction failed"};
	}
	auto outer = inner->controlled({2}, {0});
	if (!outer) {
		throw std::runtime_error{"legacy outer control construction failed"};
	}
	return execute_shifted(*outer);
}

template <class Value>
void write_value(std::ostream& output, Value const& value) {
	output.write(reinterpret_cast<char const*>(std::addressof(value)),
	             static_cast<std::streamsize>(sizeof(value)));
	if (!output) {
		throw std::runtime_error{"failed to write legacy reference data"};
	}
}

void write_records(std::filesystem::path const& path,
                   std::span<dense::ReferenceRecord const> records) {
	auto output = std::ofstream{path, std::ios::binary | std::ios::trunc};
	if (!output) {
		throw std::runtime_error{"failed to open legacy reference output"};
	}
	write_value(output, dense::reference_magic);
	write_value(output, dense::reference_version);
	if (records.size() != dense::reference_record_count) {
		throw std::runtime_error{"legacy reference has the wrong record count"};
	}
	auto const count = static_cast<std::uint32_t>(records.size());
	write_value(output, count);
	for (auto const& record : records) {
		if (record.amplitudes.size() != dense::reference_amplitude_count) {
			throw std::runtime_error{
					"legacy reference record has the wrong amplitude count"};
		}
		write_value(output, record.key.gate_ordinal);
		write_value(output, record.key.sample_index);
		auto const adjoint = static_cast<std::uint8_t>(record.key.adjoint);
		write_value(output, adjoint);
		auto const size = static_cast<std::uint32_t>(record.amplitudes.size());
		write_value(output, size);
		for (auto const amplitude : record.amplitudes) {
			auto const real = amplitude.real();
			auto const imaginary = amplitude.imag();
			write_value(output, real);
			write_value(output, imaginary);
		}
	}
}

auto generate_records() -> std::vector<dense::ReferenceRecord> {
	auto result = std::vector<dense::ReferenceRecord>{};
	for (auto& sample : legacy_samples()) {
		auto leaf = Circuit::from_gate(std::move(sample.gate));
		if (!leaf) {
			throw std::runtime_error{"legacy gate construction failed"};
		}
		for (auto const adjoint : {false, true}) {
			auto circuit = adjoint ? leaf->adjoint() : *leaf;
			auto key = sample.key;
			key.adjoint = adjoint;
			result.push_back({key, execute(std::move(circuit))});
		}
	}
	result.push_back(
			{dense::ReferenceKey{dense::structural_reference_ordinal, 0U, false},
	     execute_structural_case()});
	return result;
}

}  // namespace

int main(int argc, char** argv) {
	if (argc != 2) {
		std::cerr << "usage: quest_executor_legacy_oracle OUTPUT\n";
		return 2;
	}
	try {
		auto const environment = ScopedQuESTEnvironment{};
		auto const records = generate_records();
		write_records(argv[1], records);
		return 0;
	} catch (std::exception const& error) {
		std::cerr << error.what() << '\n';
		return 1;
	}
}

#else

#include "support/gate_samples.hpp"

#include <backend/quest/detail/preparation_transaction.hpp>
#include <backend/quest_executor.hpp>

#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <circuit/recording.hpp>
#include <circuit/values.hpp>
#include <gates/registry.hpp>
#include <gates/traits.hpp>

#include <boost/mp11/algorithm.hpp>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <expected>
#include <filesystem>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#if !defined(QSVT_TEST_LEGACY_REFERENCE_PATH)
#error "The isolated legacy reference artifact path is required"
#endif

namespace qsvt_tools::backend::quest {
namespace {

namespace dense = test::dense_reference;
using circuit::Control;
using circuit::Controls;
using circuit::PayloadKey;
using circuit::Qubit;
using circuit::QubitOffset;
using circuit::RegisterShape;

using gate_sample_registry =
		boost::mp11::mp_transform<boost::mp11::mp_identity, gates::gate_registry>;

class ScopedQureg final {
 public:
	explicit ScopedQureg(int qubits) : value_{createQureg(qubits)} {}
	~ScopedQureg() { destroyQureg(value_); }
	ScopedQureg(ScopedQureg const&) = delete;
	auto operator=(ScopedQureg const&) -> ScopedQureg& = delete;

	[[nodiscard]] auto get() noexcept -> Qureg& { return value_; }

 private:
	Qureg value_;
};

auto controls(std::initializer_list<Control> values) -> Controls {
	auto result = Controls::make(std::vector<Control>{values});
	REQUIRE(result);
	return *result;
}

auto structural_controls() -> Controls {
	return controls({Control{Qubit{2U}, false}, Control{Qubit{3U}, true}});
}

template <class Expression>
auto frozen(Expression&& expression, std::uint32_t qubits)
		-> circuit::UnitaryCircuit {
	auto result = circuit::freeze(std::forward<Expression>(expression),
	                              RegisterShape{qubits});
	REQUIRE(result);
	return *result;
}

void set_state(Qureg& qureg, Eigen::VectorXcd const& state) {
	auto amplitudes = std::vector<qcomp>(static_cast<std::size_t>(state.size()));
	for (Eigen::Index index = 0; index < state.size(); ++index) {
		amplitudes[static_cast<std::size_t>(index)] = state(index);
	}
	setQuregAmps(qureg, 0, amplitudes);
}

auto amplitudes(Qureg const& qureg) -> std::vector<dense::complex_t> {
	auto const values = getQuregAmps(qureg, 0, qureg.numAmps);
	return {values.begin(), values.end()};
}

void check_complex(dense::complex_t actual,
                   dense::complex_t expected,
                   double margin = 2e-11) {
	CHECK(actual.real() == Catch::Approx(expected.real()).margin(margin));
	CHECK(actual.imag() == Catch::Approx(expected.imag()).margin(margin));
}

void check_state(std::span<dense::complex_t const> actual,
                 Eigen::VectorXcd const& expected) {
	REQUIRE(actual.size() == static_cast<std::size_t>(expected.size()));
	for (Eigen::Index index = 0; index < expected.size(); ++index) {
		CAPTURE(index);
		check_complex(actual[static_cast<std::size_t>(index)], expected(index));
	}
}

void check_state(std::span<dense::complex_t const> actual,
                 std::span<dense::complex_t const> expected) {
	REQUIRE(actual.size() == expected.size());
	for (std::size_t index = 0; index < expected.size(); ++index) {
		CAPTURE(index);
		check_complex(actual[index], expected[index]);
	}
}

template <class Value>
auto read_value(std::istream& input) -> std::optional<Value> {
	auto result = Value{};
	input.read(reinterpret_cast<char*>(std::addressof(result)),
	           static_cast<std::streamsize>(sizeof(result)));
	if (!input) {
		return std::nullopt;
	}
	return result;
}

auto expected_legacy_keys() -> std::vector<dense::ReferenceKey> {
	auto result = std::vector<dense::ReferenceKey>{};
	auto ordinal = std::uint32_t{};
	boost::mp11::mp_for_each<gate_sample_registry>([&](auto type) {
		using Gate = typename decltype(type)::type;
		auto const samples = test::gate_samples<Gate>::make();
		for (std::uint32_t sample = 0; sample < samples.size(); ++sample) {
			result.push_back({ordinal, sample, false});
			result.push_back({ordinal, sample, true});
		}
		++ordinal;
	});
	result.push_back({dense::structural_reference_ordinal, 0U, false});
	return result;
}

auto load_legacy_records(std::filesystem::path const& path)
		-> std::expected<std::vector<dense::ReferenceRecord>, std::string> {
	auto input = std::ifstream{path, std::ios::binary};
	if (!input) {
		return std::unexpected{"cannot open isolated legacy reference artifact"};
	}
	auto const magic = read_value<std::uint64_t>(input);
	auto const version = read_value<std::uint32_t>(input);
	auto const count = read_value<std::uint32_t>(input);
	if (!magic || !version || !count || *magic != dense::reference_magic ||
	    *version != dense::reference_version) {
		return std::unexpected{"invalid isolated legacy reference header"};
	}
	auto const expected_keys = expected_legacy_keys();
	if (expected_keys.size() != dense::reference_record_count ||
	    *count != dense::reference_record_count) {
		return std::unexpected{
				"isolated legacy reference has the wrong record count"};
	}
	auto result = std::vector<dense::ReferenceRecord>{};
	result.reserve(expected_keys.size());
	for (std::uint32_t record_index = 0; record_index < *count; ++record_index) {
		auto const ordinal = read_value<std::uint32_t>(input);
		auto const sample = read_value<std::uint32_t>(input);
		auto const adjoint = read_value<std::uint8_t>(input);
		auto const size = read_value<std::uint32_t>(input);
		if (!ordinal || !sample || !adjoint || !size || *adjoint > 1U) {
			return std::unexpected{"truncated isolated legacy reference record"};
		}
		auto const key = dense::ReferenceKey{*ordinal, *sample, *adjoint != 0U};
		if (*size != dense::reference_amplitude_count) {
			return std::unexpected{
					"isolated legacy reference has the wrong amplitude count"};
		}
		if (std::ranges::find(expected_keys, key) == expected_keys.end()) {
			return std::unexpected{"isolated legacy reference has an unknown key"};
		}
		if (std::ranges::find(result, key, &dense::ReferenceRecord::key) !=
		    result.end()) {
			return std::unexpected{"isolated legacy reference has a duplicate key"};
		}
		auto values = std::vector<dense::complex_t>{};
		values.reserve(dense::reference_amplitude_count);
		for (std::uint32_t index = 0; index < *size; ++index) {
			auto const real = read_value<double>(input);
			auto const imaginary = read_value<double>(input);
			if (!real || !imaginary) {
				return std::unexpected{
						"truncated isolated legacy reference amplitudes"};
			}
			values.emplace_back(*real, *imaginary);
		}
		result.push_back({key, std::move(values)});
	}
	for (auto const& key : expected_keys) {
		if (std::ranges::find(result, key, &dense::ReferenceRecord::key) ==
		    result.end()) {
			return std::unexpected{"isolated legacy reference is missing a key"};
		}
	}
	if (input.peek() != std::char_traits<char>::eof()) {
		return std::unexpected{"isolated legacy reference has trailing data"};
	}
	return result;
}

auto legacy_records() -> std::vector<dense::ReferenceRecord> const& {
	static auto const records = [] {
		auto loaded = load_legacy_records(QSVT_TEST_LEGACY_REFERENCE_PATH);
		if (!loaded) {
			throw std::runtime_error{loaded.error()};
		}
		return *std::move(loaded);
	}();
	return records;
}

auto legacy_amplitudes(dense::ReferenceKey key)
		-> std::span<dense::complex_t const> {
	auto const& records = legacy_records();
	for (auto const& record : records) {
		if (record.key == key) {
			return record.amplitudes;
		}
	}
	FAIL("isolated legacy reference record is missing");
	return {};
}

template <gates::Orientation Orientation, gates::UnitaryGate Gate>
auto oriented_gate(Gate gate) {
	if constexpr (Orientation == gates::Orientation::adjoint) {
		return circuit::adjoint(circuit::gate(std::move(gate)));
	} else {
		return circuit::gate(std::move(gate));
	}
}

auto expected_targets(std::span<int const> targets) -> std::vector<Qubit> {
	auto result = std::vector<Qubit>{};
	result.reserve(targets.size());
	for (auto const target : targets) {
		result.push_back(
				Qubit{static_cast<std::uint32_t>(target + dense::qubit_shift)});
	}
	return result;
}

auto expected_payload_keys(std::size_t count) -> std::vector<PayloadKey> {
	auto result = std::vector<PayloadKey>{};
	result.reserve(count);
	for (std::size_t index = 0; index < count; ++index) {
		result.push_back(PayloadKey{static_cast<std::uint64_t>(index)});
	}
	return result;
}

template <class Gate>
inline constexpr bool independently_self_adjoint =
		std::same_as<Gate, gates::PauliX> || std::same_as<Gate, gates::PauliY> ||
		std::same_as<Gate, gates::PauliZ> || std::same_as<Gate, gates::Hadamard> ||
		std::same_as<Gate, gates::Swap> ||
		std::same_as<Gate, gates::MultiQubitPhaseFlip> ||
		std::same_as<Gate, gates::PauliString>;

template <gates::Orientation Orientation, gates::UnitaryGate Gate>
void compare_sample(test::GateSample<Gate> const& sample,
                    std::uint32_t ordinal,
                    std::uint32_t sample_index) {
	CAPTURE(sample.recorded_name, sample.label, ordinal, sample_index,
	        Orientation);
	auto source = frozen(
			circuit::shift(circuit::control(oriented_gate<Orientation>(sample.gate),
	                                    structural_controls()),
	                   QubitOffset{dense::qubit_shift}),
			dense::register_qubits);

	auto recording = circuit::record(source);
	REQUIRE(recording);
	auto const instructions = recording->instructions();
	REQUIRE(instructions.size() == 1U);
	auto const& instruction = instructions.front();
	CHECK(instruction.gate == sample.recorded_name);
	auto constexpr expected_orientation = independently_self_adjoint<Gate>
	                                          ? gates::Orientation::forward
	                                          : Orientation;
	CHECK(instruction.orientation == expected_orientation);
	CHECK(instruction.targets == expected_targets(sample.targets));
	CHECK(instruction.controls == std::vector<Control>{Control{Qubit{3U}, false},
	                                                   Control{Qubit{4U}, true}});
	CHECK(instruction.scalars == sample.recorded_scalars);
	CHECK(instruction.payload_keys ==
	      expected_payload_keys(sample.recorded_payload_keys));

	auto local = sample.local_matrix;
	if constexpr (Orientation == gates::Orientation::adjoint) {
		local = local.adjoint().eval();
	}
	auto const targets = dense::shifted_targets(sample.targets);
	auto const selected_controls = dense::shifted_controls();
	auto const full = dense::full_reference_matrix(
			local, targets, selected_controls, dense::register_qubits);
	auto const input = dense::deterministic_state(dense::register_qubits);
	auto const expected = (full * input).eval();

	auto prepared = QuESTExecutor{}.prepare(source);
	REQUIRE(prepared);
	CHECK(prepared->stats().native_matrix_compilations <= 1U);
	ScopedQureg register_owner{static_cast<int>(dense::register_qubits)};
	set_state(register_owner.get(), input);
	auto executed = prepared->execute(register_owner.get());
	REQUIRE(executed);
	CHECK(executed->instructions_applied == 1U);
	CHECK(executed->preparation_storage_blocks == 0U);
	CHECK(executed->application_storage_blocks == 0U);
	CHECK(executed->native_matrix_compilations == 0U);
	auto const actual = amplitudes(register_owner.get());
	check_state(actual, expected);
	auto const legacy = legacy_amplitudes(dense::ReferenceKey{
			ordinal, sample_index, Orientation == gates::Orientation::adjoint});
	check_state(legacy, expected);
	check_state(actual, legacy);
}

TEST_CASE(
		"Every registered gate matches recording dense and isolated legacy "
		"references in both shifted controlled orientations",
		"[quest_executor][quest_executor_differential][registry]") {
	auto ordinal = std::uint32_t{};
	boost::mp11::mp_for_each<gate_sample_registry>([&ordinal](auto type) {
		using Gate = typename decltype(type)::type;
		auto const samples = test::gate_samples<Gate>::make();
		REQUIRE_FALSE(samples.empty());
		for (std::uint32_t sample_index = 0; sample_index < samples.size();
		     ++sample_index) {
			compare_sample<gates::Orientation::forward>(samples[sample_index],
			                                            ordinal, sample_index);
			compare_sample<gates::Orientation::adjoint>(samples[sample_index],
			                                            ordinal, sample_index);
		}
		++ordinal;
	});
	CHECK(ordinal == boost::mp11::mp_size<gates::gate_registry>::value);
}

TEST_CASE(
		"A controlled global phase preserves relative complex amplitudes across "
		"controlled and uncontrolled branches",
		"[quest_executor][quest_executor_differential][global_phase]") {
	auto const sample = test::gate_samples<gates::DiagonalUnitary>::make().at(1);
	auto source = frozen(circuit::control(circuit::gate(sample.gate),
	                                      controls({Control{Qubit{1U}, true}})),
	                     2U);
	auto recording = circuit::record(source);
	REQUIRE(recording);
	REQUIRE(recording->instructions().size() == 1U);
	CHECK(recording->instructions().front().controls ==
	      std::vector<Control>{Control{Qubit{1U}, true}});

	auto input = Eigen::Vector4cd{};
	input << dense::complex_t{0.5, 0.0}, dense::complex_t{0.0, 0.5},
			dense::complex_t{-0.5, 0.0}, dense::complex_t{0.0, -0.5};
	auto const full =
			dense::full_reference_matrix(sample.local_matrix, std::array{0},
	                                 std::array{dense::Control{1, true}}, 2U);
	auto const expected = (full * input).eval();
	check_complex(expected(0), input(0));
	check_complex(expected(1), input(1));
	check_complex(expected(2),
	              std::polar(1.0, dense::controlled_global_phase) * input(2));
	check_complex(expected(3),
	              std::polar(1.0, dense::controlled_global_phase) * input(3));
	CHECK(std::abs(expected(2) - input(2)) > 1e-6);

	ScopedQureg register_owner{2};
	set_state(register_owner.get(), input);
	auto executed = QuESTExecutor{}.execute(source, register_owner.get());
	REQUIRE(executed);
	check_state(amplitudes(register_owner.get()), expected);
}

TEST_CASE(
		"Imported nested structure preserves order identity cache bounds and warm "
		"allocation freedom",
		"[quest_executor][quest_executor_differential][structure]") {
	auto payload = circuit::make_unitary(dense::dense_unitary_matrix()).value();
	auto leaf = frozen(
			circuit::gate(gates::DenseUnitary{{Qubit{1U}, Qubit{0U}}, payload}), 2U);
	auto mixer = frozen(circuit::gate(gates::PauliX{Qubit{0U}}), 2U);
	auto source = frozen(
			circuit::shift(
					circuit::control(
							circuit::control(
									circuit::sequence(leaf, leaf, mixer, circuit::adjoint(leaf)),
									controls({Control{Qubit{3U}, true}})),
							controls({Control{Qubit{2U}, false}})),
					QubitOffset{dense::qubit_shift}),
			dense::register_qubits);
	auto recording = circuit::record(source);
	REQUIRE(recording);
	auto const instructions = recording->instructions();
	REQUIRE(instructions.size() == 4U);
	for (auto const index : std::array{0U, 1U, 3U}) {
		auto const& instruction = instructions[index];
		CHECK(instruction.gate == "dense_unitary");
		CHECK(instruction.targets == std::vector<Qubit>{Qubit{2U}, Qubit{1U}});
		CHECK(instruction.controls ==
		      std::vector<Control>{Control{Qubit{3U}, false},
		                           Control{Qubit{4U}, true}});
		CHECK(instruction.payload_keys == std::vector<PayloadKey>{PayloadKey{0U}});
	}
	CHECK(instructions[2].gate == "pauli_x");
	CHECK(instructions[2].targets == std::vector<Qubit>{Qubit{1U}});
	CHECK(instructions[2].controls ==
	      std::vector<Control>{Control{Qubit{3U}, false},
	                           Control{Qubit{4U}, true}});
	CHECK(instructions[2].payload_keys.empty());
	CHECK(instructions[0].orientation == gates::Orientation::forward);
	CHECK(instructions[1].orientation == gates::Orientation::forward);
	CHECK(instructions[2].orientation == gates::Orientation::forward);
	CHECK(instructions[3].orientation == gates::Orientation::adjoint);

	auto prepared = QuESTExecutor{}.prepare(source);
	REQUIRE(prepared);
	auto const before = prepared->stats();
	CHECK(before.native_matrix_compilations == 2U);
	CHECK(before.native_matrix_cache_hits == 1U);
	CHECK(before.live_native_handles == 2U);
	auto const storage_before = detail::testing::storage_snapshot(*prepared);

	auto const input = dense::deterministic_state(dense::register_qubits);
	auto const targets = std::vector<int>{2, 1};
	auto const selected_controls = dense::shifted_controls();
	auto const forward =
			dense::full_reference_matrix(dense::dense_unitary_matrix(), targets,
	                                 selected_controls, dense::register_qubits);
	auto const mixer_reference =
			dense::full_reference_matrix(dense::pauli_matrix('X'), std::array{1},
	                                 selected_controls, dense::register_qubits);
	REQUIRE((forward * mixer_reference - mixer_reference * forward).norm() >
	        1e-6);
	auto const expected =
			(forward.adjoint() * mixer_reference * forward * forward * input).eval();
	auto const reversed_expected =
			(forward * forward * mixer_reference * forward.adjoint() * input).eval();
	REQUIRE((expected - reversed_expected).norm() > 1e-6);
	ScopedQureg first_register{static_cast<int>(dense::register_qubits)};
	ScopedQureg second_register{static_cast<int>(dense::register_qubits)};
	set_state(first_register.get(), input);
	set_state(second_register.get(), input);
	auto first = prepared->execute(first_register.get());
	REQUIRE(first);
	CHECK(detail::testing::storage_snapshot(*prepared) == storage_before);
	auto second = prepared->execute(second_register.get());
	REQUIRE(second);
	CHECK(detail::testing::storage_snapshot(*prepared) == storage_before);
	for (auto const& execution :
	     std::array{std::cref(*first), std::cref(*second)}) {
		CHECK(execution.get().instructions_applied == 4U);
		CHECK(execution.get().preparation_storage_blocks == 0U);
		CHECK(execution.get().application_storage_blocks == 0U);
		CHECK(execution.get().native_matrix_compilations == 0U);
	}
	auto const first_actual = amplitudes(first_register.get());
	auto const second_actual = amplitudes(second_register.get());
	check_state(first_actual, expected);
	check_state(second_actual, expected);
	auto const legacy = legacy_amplitudes(
			dense::ReferenceKey{dense::structural_reference_ordinal, 0U, false});
	check_state(legacy, expected);
	check_state(first_actual, legacy);

	auto const after = prepared->stats();
	CHECK(after.native_matrix_compilations == before.native_matrix_compilations);
	CHECK(after.native_matrix_cache_hits == before.native_matrix_cache_hits);
	CHECK(after.live_native_handles == before.live_native_handles);
	CHECK(after.total_modeled_prepared_host_bytes ==
	      before.total_modeled_prepared_host_bytes);
}

}  // namespace
}  // namespace qsvt_tools::backend::quest

#endif
