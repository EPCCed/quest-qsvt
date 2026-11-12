#include <backend/quest_executor.hpp>

#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <circuit/payloads.hpp>
#include <circuit/recording.hpp>
#include <circuit/stats.hpp>
#include <circuit/values.hpp>
#include <gates/gates.hpp>

#include "backend/quest/detail/numerical_proof.hpp"
#include "backend/quest/detail/preparation_transaction.hpp"
#include "backend/quest/detail/structured_scratch.hpp"
#include "circuit/freeze_inspector.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <bit>
#include <cfenv>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <functional>
#include <initializer_list>
#include <limits>
#include <memory>
#include <ranges>
#include <utility>
#include <vector>

namespace qsvt_tools::backend::quest {
namespace {

using circuit::Control;
using circuit::Controls;
using circuit::Qubit;
using circuit::Radians;
using circuit::RegisterShape;

class ScopedQureg final {
 public:
	explicit ScopedQureg(int qubits, bool density = false)
			: value_{density ? createDensityQureg(qubits) : createQureg(qubits)} {}
	~ScopedQureg() { destroyQureg(value_); }
	ScopedQureg(ScopedQureg const&) = delete;
	auto operator=(ScopedQureg const&) -> ScopedQureg& = delete;
	[[nodiscard]] auto get() noexcept -> Qureg& { return value_; }

 private:
	Qureg value_;
};

class ScopedRoundingMode final {
 public:
	explicit ScopedRoundingMode(int mode) : previous_{std::fegetround()} {
		REQUIRE(std::fesetround(mode) == 0);
	}
	~ScopedRoundingMode() { std::fesetround(previous_); }
	ScopedRoundingMode(ScopedRoundingMode const&) = delete;
	auto operator=(ScopedRoundingMode const&) -> ScopedRoundingMode& = delete;

 private:
	int previous_{};
};

class ScopedValidationEpsilon final {
 public:
	explicit ScopedValidationEpsilon(qreal epsilon)
			: previous_{getQuESTValidationEpsilon()} {
		setQuESTValidationEpsilon(epsilon);
	}
	~ScopedValidationEpsilon() { setQuESTValidationEpsilon(previous_); }
	ScopedValidationEpsilon(ScopedValidationEpsilon const&) = delete;
	auto operator=(ScopedValidationEpsilon const&)
			-> ScopedValidationEpsilon& = delete;

 private:
	qreal previous_{};
};

auto controls(std::initializer_list<Control> values) -> Controls {
	auto result = Controls::make(std::vector<Control>{values});
	REQUIRE(result);
	return *result;
}

template <class Expression>
auto frozen(Expression&& expression, std::uint32_t qubits)
		-> circuit::UnitaryCircuit {
	auto result = circuit::freeze(std::forward<Expression>(expression),
	                              RegisterShape{qubits});
	REQUIRE(result);
	return *result;
}

void check_complex(qcomp actual, qcomp expected, double margin = 1e-12) {
	CHECK(actual.real() == Catch::Approx(expected.real()).margin(margin));
	CHECK(actual.imag() == Catch::Approx(expected.imag()).margin(margin));
}

[[nodiscard]] auto storage_stats_snapshot(PreparedCircuitStats const& stats)
		-> std::array<std::size_t, 24U> {
	auto const& host = stats.host_capacity_bytes;
	return {
			host.implementation_object_bytes,
			host.lowered_program_capacity_bytes,
			host.native_binding_capacity_bytes,
			host.application_metadata_capacity_bytes,
			host.execution_workspace_capacity_bytes,
			host.native_cache_owner_capacity_bytes,
			host.native_cache_lookup_capacity_bytes,
			host.scratch_entry_capacity_bytes,
			host.coordinate_workspace_capacity_bytes,
			host.coordinate_cover_capacity_bytes,
			stats.native_matrix_compilations,
			stats.native_matrix_cache_hits,
			stats.native_host_element_bytes,
			stats.structured_scratch_matrices,
			stats.resident_scratch_element_bytes,
			stats.largest_scratch_element_bytes,
			stats.coordinate_projector_compilations,
			stats.coordinate_projector_cache_hits,
			stats.coordinate_cover_cubes,
			stats.coordinate_cover_cube_capacity,
			stats.coordinate_uncompressed_selected_count,
			stats.predicted_coordinate_native_calls,
			stats.live_native_handles,
			stats.total_modeled_prepared_host_bytes,
	};
}

struct ScalarPreflightCase final {
	QuregScalarInvariant invariant;
	void (*mutate)(Qureg&);
};

template <class Snapshot>
void check_scalar_preflight(PreparedCircuit& prepared,
                            Qureg& live_register,
                            Snapshot snapshot,
                            ScalarPreflightCase test) {
	auto const sentinel = std::invoke(snapshot, live_register);
	auto malformed = live_register;
	std::invoke(test.mutate, malformed);
	auto result = prepared.execute(malformed);
	REQUIRE_FALSE(result);
	CHECK(result.error().code == ExecutionErrorCode::invalid_qureg);
	CHECK(result.error().qureg_invariant == test.invariant);
	CHECK(std::invoke(snapshot, live_register) == sentinel);
}

TEST_CASE("Frozen dense circuit action survives caller descriptor operations",
          "[quest_executor][quest_executor_execution][payload-immutability]") {
	auto const identity = circuit::make_unitary(Eigen::Matrix2cd::Identity());
	auto const pauli_x = circuit::make_unitary(
			(Eigen::Matrix2cd{} << 0.0, 1.0, 1.0, 0.0).finished());
	REQUIRE(identity);
	REQUIRE(pauli_x);
	// Caller-side descriptor operations must preserve the action of a frozen
	// circuit. The payload type-contract tests reject descriptor assignment.
	auto const check_operations = [&](circuit::UnitaryHandle const& initial,
	                                  circuit::UnitaryHandle const& replacement,
	                                  bool expected_one) {
		auto owner = std::make_shared<circuit::UnitaryPayload>(*initial);
		auto const source =
				frozen(circuit::gate(gates::DenseUnitary{{Qubit{0U}}, owner}), 1U);
		auto const check_action = [&](circuit::UnitaryCircuit const& candidate) {
			ScopedQureg state{1};
			initZeroState(state.get());
			// Each check owns a new preparation, so a native cache cannot mask
			// changes to the descriptor retained by the frozen circuit.
			auto prepared = QuESTExecutor{}.prepare(candidate);
			REQUIRE(prepared);
			REQUIRE(prepared->execute(state.get()));
			check_complex(getQuregAmp(state.get(), 0),
			              qcomp{expected_one ? 0.0 : 1.0, 0.0});
			check_complex(getQuregAmp(state.get(), 1),
			              qcomp{expected_one ? 1.0 : 0.0, 0.0});
		};
		check_action(source);
		auto copied = *owner;
		auto const copied_owner =
				std::make_shared<circuit::UnitaryPayload>(std::move(copied));
		auto const rvalue_owner =
				std::make_shared<circuit::UnitaryPayload>(std::move(*owner));
		check_action(source);
		check_action(frozen(
				circuit::gate(gates::DenseUnitary{{Qubit{0U}}, copied_owner}), 1U));
		check_action(frozen(
				circuit::gate(gates::DenseUnitary{{Qubit{0U}}, rvalue_owner}), 1U));
		owner = std::make_shared<circuit::UnitaryPayload>(*replacement);
		check_action(source);
	};
	SECTION("identity") {
		check_operations(*identity, *pauli_x, false);
	}
	SECTION("Pauli X") {
		check_operations(*pauli_x, *identity, true);
	}
}

TEST_CASE("Shared expression moves preserve the action of both frozen values",
          "[quest_executor][quest_executor_execution][shared-move]") {
	// Columns of the two-qubit Pauli-X permutation matrices, in basis order.
	auto const x_on_zero = std::array{1U, 0U, 3U, 2U};
	auto const x_on_one = std::array{2U, 3U, 0U, 1U};
	auto check_action = [](auto const& expression, auto const& expected_rows) {
		REQUIRE(expression.identity() != nullptr);
		auto const candidate = frozen(expression, 2U);
		ScopedQureg state{2};
		auto prepared = QuESTExecutor{}.prepare(candidate);
		REQUIRE(prepared);
		for (std::size_t column = 0; column < expected_rows.size(); ++column) {
			auto input = std::vector<qcomp>(4U, qcomp{0.0, 0.0});
			input[column] = qcomp{1.0, 0.0};
			setQuregAmps(state.get(), 0, input);
			REQUIRE(prepared->execute(state.get()));
			auto const output = getQuregAmps(state.get(), 0, 4);
			for (std::size_t row = 0; row < expected_rows.size(); ++row) {
				check_complex(output[row],
				              qcomp{row == expected_rows[column] ? 1.0 : 0.0, 0.0});
			}
		}
	};
	auto source = circuit::share(circuit::gate(gates::PauliX{Qubit{1U}}));
	auto const* identity = source.identity();
	SECTION("move construction") {
		auto destination = decltype(source){std::move(source)};
		REQUIRE(source.identity() == identity);
		REQUIRE(destination.identity() == identity);
		check_action(source, x_on_one);
		check_action(destination, x_on_one);
	}
	SECTION("move assignment replaces the destination action") {
		auto destination = circuit::share(circuit::gate(gates::PauliX{Qubit{0U}}));
		check_action(destination, x_on_zero);
		destination = std::move(source);
		REQUIRE(source.identity() == identity);
		REQUIRE(destination.identity() == identity);
		check_action(source, x_on_one);
		check_action(destination, x_on_one);
	}
	SECTION("self-move assignment") {
		auto& alias = source;
		source = std::move(alias);
		REQUIRE(source.identity() == identity);
		check_action(source, x_on_one);
	}
}

TEST_CASE("Cold and prepared execution agree on state and density registers",
          "[quest_executor][quest_executor_execution][state][density]") {
	auto source =
			frozen(circuit::sequence(
								 circuit::gate(gates::Hadamard{Qubit{0U}}),
								 circuit::gate(gates::RotateZ{Qubit{0U}, Radians{0.37}})),
	           1U);

	ScopedQureg cold_state{1};
	ScopedQureg warm_state{1};
	initZeroState(cold_state.get());
	initZeroState(warm_state.get());
	auto prepared = QuESTExecutor{}.prepare(source);
	REQUIRE(prepared);
	REQUIRE(QuESTExecutor{}.execute(source, cold_state.get()));
	REQUIRE(prepared->execute(warm_state.get()));
	auto const cold_state_values = getQuregAmps(cold_state.get(), 0, 2);
	auto const warm_state_values = getQuregAmps(warm_state.get(), 0, 2);
	REQUIRE(cold_state_values.size() == warm_state_values.size());
	for (std::size_t index = 0; index < cold_state_values.size(); ++index) {
		check_complex(cold_state_values[index], warm_state_values[index]);
	}

	ScopedQureg cold_density{1, true};
	ScopedQureg warm_density{1, true};
	initZeroState(cold_density.get());
	initZeroState(warm_density.get());
	REQUIRE(QuESTExecutor{}.execute(source, cold_density.get()));
	REQUIRE(prepared->execute(warm_density.get()));
	auto const cold_density_values =
			getDensityQuregAmps(cold_density.get(), 0, 0, 2, 2);
	auto const warm_density_values =
			getDensityQuregAmps(warm_density.get(), 0, 0, 2, 2);
	REQUIRE(cold_density_values.size() == warm_density_values.size());
	auto const inverse_sqrt_two = 1.0 / std::sqrt(2.0);
	auto hadamard = Eigen::Matrix2cd{};
	hadamard << inverse_sqrt_two, inverse_sqrt_two, inverse_sqrt_two,
			-inverse_sqrt_two;
	Eigen::Matrix2cd rotate_z = Eigen::Matrix2cd::Zero();
	rotate_z(0, 0) = std::exp(std::complex<double>{0.0, -0.37 / 2.0});
	rotate_z(1, 1) = std::exp(std::complex<double>{0.0, 0.37 / 2.0});
	Eigen::Matrix2cd initial_density = Eigen::Matrix2cd::Zero();
	initial_density(0, 0) = 1.0;
	auto const unitary = (rotate_z * hadamard).eval();
	auto const expected_density =
			(unitary * initial_density * unitary.adjoint()).eval();
	for (std::size_t row = 0; row < cold_density_values.size(); ++row) {
		REQUIRE(cold_density_values[row].size() == warm_density_values[row].size());
		for (std::size_t column = 0; column < cold_density_values[row].size();
		     ++column) {
			check_complex(cold_density_values[row][column],
			              warm_density_values[row][column]);
			check_complex(warm_density_values[row][column],
			              expected_density(static_cast<Eigen::Index>(row),
			                               static_cast<Eigen::Index>(column)));
		}
	}
	CHECK(std::abs(expected_density(0, 1)) > 0.0);
}

TEST_CASE("Arbitrary-state structural controls preserve zero and one states",
          "[quest_executor][quest_executor_execution][controls]") {
	auto zero_controlled =
			frozen(circuit::control(circuit::gate(gates::PauliX{Qubit{0U}}),
	                            controls({Control{Qubit{1U}, false}})),
	           2U);
	auto one_controlled =
			frozen(circuit::control(circuit::gate(gates::PauliX{Qubit{0U}}),
	                            controls({Control{Qubit{1U}, true}})),
	           2U);

	ScopedQureg register_owner{2};
	initZeroState(register_owner.get());
	REQUIRE(QuESTExecutor{}.execute(zero_controlled, register_owner.get()));
	auto values = getQuregAmps(register_owner.get(), 0, 4);
	check_complex(values[1], qcomp{1.0, 0.0});

	initZeroState(register_owner.get());
	REQUIRE(QuESTExecutor{}.execute(one_controlled, register_owner.get()));
	values = getQuregAmps(register_owner.get(), 0, 4);
	check_complex(values[0], qcomp{1.0, 0.0});
}

TEST_CASE("Dynamic dense targets preserve least-significant-first order",
          "[quest_executor][quest_executor_execution][target_order]") {
	Eigen::MatrixXcd permutation = Eigen::MatrixXcd::Zero(4, 4);
	permutation(1, 0) = 1.0;
	permutation(3, 1) = 1.0;
	permutation(0, 2) = 1.0;
	permutation(2, 3) = 1.0;
	auto payload = circuit::make_unitary(std::move(permutation));
	REQUIRE(payload);
	auto source = frozen(
			circuit::gate(gates::DenseUnitary{{Qubit{1U}, Qubit{0U}}, *payload}), 2U);

	ScopedQureg register_owner{2};
	initZeroState(register_owner.get());
	auto executed = QuESTExecutor{}.execute(source, register_owner.get());
	REQUIRE(executed);
	auto values = getQuregAmps(register_owner.get(), 0, 4);
	check_complex(values[2], qcomp{1.0, 0.0});
}

TEST_CASE("Qureg scalar preflight is ordered and bit-identical on failure",
          "[quest_executor][quest_executor_execution][preflight]") {
	constexpr auto state_exponent_overflow_qubits =
			static_cast<int>(std::numeric_limits<qindex>::digits);
	constexpr auto density_exponent_overflow_qubits =
			(std::numeric_limits<qindex>::digits + 1) / 2;
	auto const state_snapshot = [](Qureg const& value) {
		return getQuregAmps(value, 0, 2);
	};
	auto const density_snapshot = [](Qureg const& value) {
		return getDensityQuregAmps(value, 0, 0, 2, 2);
	};

	auto source = frozen(circuit::gate(gates::PauliX{Qubit{0U}}), 1U);
	auto prepared = QuESTExecutor{}.prepare(source);
	REQUIRE(prepared);
	ScopedQureg state_register{1};
	ScopedQureg density_register{1, true};
	initPlusState(state_register.get());
	initPlusState(density_register.get());

	auto const state_cases = std::array{
			ScalarPreflightCase{QuregScalarInvariant::nonpositive_num_qubits,
	                        +[](Qureg& value) { value.numQubits = 0; }},
			ScalarPreflightCase{QuregScalarInvariant::nonpositive_num_qubits,
	                        +[](Qureg& value) { value.numQubits = -1; }},
			ScalarPreflightCase{QuregScalarInvariant::invalid_density_flag,
	                        +[](Qureg& value) { value.isDensityMatrix = -1; }},
			ScalarPreflightCase{QuregScalarInvariant::invalid_density_flag,
	                        +[](Qureg& value) { value.isDensityMatrix = 2; }},
			ScalarPreflightCase{QuregScalarInvariant::amplitude_exponent_overflow,
	                        +[](Qureg& value) {
														value.numQubits = state_exponent_overflow_qubits;
													}},
			ScalarPreflightCase{QuregScalarInvariant::amplitude_count_mismatch,
	                        +[](Qureg& value) { value.numAmps += qindex{1}; }},
	};
	for (auto const test : state_cases) {
		check_scalar_preflight(*prepared, state_register.get(), state_snapshot,
		                       test);
	}

	auto const density_cases = std::array{
			ScalarPreflightCase{QuregScalarInvariant::nonpositive_num_qubits,
	                        +[](Qureg& value) { value.numQubits = 0; }},
			ScalarPreflightCase{QuregScalarInvariant::nonpositive_num_qubits,
	                        +[](Qureg& value) { value.numQubits = -1; }},
			ScalarPreflightCase{QuregScalarInvariant::invalid_density_flag,
	                        +[](Qureg& value) { value.isDensityMatrix = -1; }},
			ScalarPreflightCase{QuregScalarInvariant::invalid_density_flag,
	                        +[](Qureg& value) { value.isDensityMatrix = 2; }},
			ScalarPreflightCase{QuregScalarInvariant::amplitude_exponent_overflow,
	                        +[](Qureg& value) {
														value.numQubits = density_exponent_overflow_qubits;
													}},
			ScalarPreflightCase{QuregScalarInvariant::amplitude_count_mismatch,
	                        +[](Qureg& value) { value.numAmps += qindex{1}; }},
	};
	for (auto const test : density_cases) {
		check_scalar_preflight(*prepared, density_register.get(), density_snapshot,
		                       test);
	}

	auto const precedence_cases = std::array{
			ScalarPreflightCase{QuregScalarInvariant::nonpositive_num_qubits,
	                        +[](Qureg& value) {
														value.numQubits = 0;
														value.isDensityMatrix = 2;
														value.numAmps += qindex{1};
													}},
			ScalarPreflightCase{QuregScalarInvariant::invalid_density_flag,
	                        +[](Qureg& value) {
														value.numQubits = state_exponent_overflow_qubits;
														value.isDensityMatrix = -1;
														value.numAmps += qindex{1};
													}},
			ScalarPreflightCase{QuregScalarInvariant::amplitude_exponent_overflow,
	                        +[](Qureg& value) {
														value.numQubits = state_exponent_overflow_qubits;
														value.numAmps += qindex{1};
													}},
	};
	for (auto const test : precedence_cases) {
		check_scalar_preflight(*prepared, state_register.get(), state_snapshot,
		                       test);
	}
	check_scalar_preflight(
			*prepared, density_register.get(), density_snapshot,
			ScalarPreflightCase{QuregScalarInvariant::amplitude_exponent_overflow,
	                        +[](Qureg& value) {
														value.numQubits = density_exponent_overflow_qubits;
														value.numAmps += qindex{1};
													}});
}

TEST_CASE(
		"Execution rejects qubit epsilon and distributed dense changes before "
		"mutation",
		"[quest_executor][quest_executor_execution][preflight][configuration]") {
	auto source = frozen(circuit::gate(gates::Hadamard{Qubit{1U}}), 2U);
	auto prepared = QuESTExecutor{}.prepare(source);
	REQUIRE(prepared);
	ScopedQureg register_owner{2};
	initZeroState(register_owner.get());
	auto const sentinel = getQuregAmps(register_owner.get(), 0, 4);

	auto too_small = register_owner.get();
	too_small.numQubits = 1;
	too_small.numAmps = 2;
	auto insufficient = prepared->execute(too_small);
	REQUIRE_FALSE(insufficient);
	CHECK(insufficient.error().code == ExecutionErrorCode::insufficient_qubits);

	{
		auto rounding = ScopedRoundingMode{FE_DOWNWARD};
		auto changed = prepared->execute(register_owner.get());
		REQUIRE_FALSE(changed);
		CHECK(changed.error().code ==
		      ExecutionErrorCode::numeric_environment_changed);
	}

	auto const epsilon = getQuESTValidationEpsilon();
	setQuESTValidationEpsilon(
			std::nextafter(epsilon, std::numeric_limits<qreal>::infinity()));
	auto changed = prepared->execute(register_owner.get());
	setQuESTValidationEpsilon(epsilon);
	REQUIRE_FALSE(changed);
	CHECK(changed.error().code == ExecutionErrorCode::validation_epsilon_changed);

	auto distributed = register_owner.get();
	distributed.isDistributed = 1;
	distributed.numAmpsPerNode = 1;
	auto oversized = prepared->execute(distributed);
	REQUIRE_FALSE(oversized);
	CHECK(oversized.error().code ==
	      ExecutionErrorCode::distributed_matrix_too_large);
	CHECK(getQuregAmps(register_owner.get(), 0, 4) == sentinel);
}

TEST_CASE(
		"Repeated warm execution publishes no application storage or compilation",
		"[quest_executor][quest_executor_execution][warm]") {
	auto source =
			frozen(circuit::sequence(circuit::gate(gates::PauliX{Qubit{0U}}),
	                             circuit::gate(gates::PauliZ{Qubit{0U}})),
	           1U);
	auto prepared = QuESTExecutor{}.prepare(source);
	REQUIRE(prepared);
	ScopedQureg register_owner{1};
	initZeroState(register_owner.get());

	auto first = prepared->execute(register_owner.get());
	auto second = prepared->execute(register_owner.get());
	REQUIRE(first);
	REQUIRE(second);
	CHECK(first->application_storage_blocks == 0U);
	CHECK(second->application_storage_blocks == 0U);
	CHECK(first->native_matrix_compilations == 0U);
	CHECK(second->native_matrix_compilations == 0U);
	CHECK(first->instructions_applied == 2U);
	CHECK(second->instructions_applied == 2U);
}

TEST_CASE(
		"Coordinate covers compile once and publish predicted and actual calls",
		"[quest_executor][quest_executor_execution][coordinate][cover]") {
	auto projector = circuit::make_projector(circuit::CoordinateProjector{
			.dimension = 8U, .basis_indices = {0U, 1U, 4U}});
	REQUIRE(projector);
	auto source = frozen(
			circuit::sequence(
					circuit::gate(gates::ProjectorPhase{
							{Qubit{2U}, Qubit{0U}, Qubit{1U}}, *projector, Radians{0.23}}),
					circuit::gate(gates::ProjectorReflection{
							{Qubit{2U}, Qubit{0U}, Qubit{1U}}, *projector})),
			3U);
	auto prepared = QuESTExecutor{}.prepare(source);
	REQUIRE(prepared);
	auto const stats = prepared->stats();
	CHECK(stats.coordinate_projector_compilations == 1U);
	CHECK(stats.coordinate_projector_cache_hits == 1U);
	CHECK(stats.coordinate_cover_cubes == 2U);
	CHECK(stats.coordinate_cover_cube_capacity == 3U);
	CHECK(stats.coordinate_uncompressed_selected_count == 3U);
	CHECK(stats.predicted_coordinate_native_calls == 6U);
	auto const storage_before = detail::testing::storage_snapshot(*prepared);

	auto register_owner = ScopedQureg{3};
	initPlusState(register_owner.get());
	auto first = prepared->execute(register_owner.get());
	REQUIRE(first);
	CHECK(first->coordinate_native_calls ==
	      stats.predicted_coordinate_native_calls);
	CHECK(detail::testing::storage_snapshot(*prepared) == storage_before);
	initPlusState(register_owner.get());
	auto second = prepared->execute(register_owner.get());
	REQUIRE(second);
	CHECK(second->coordinate_native_calls ==
	      stats.predicted_coordinate_native_calls);
	CHECK(detail::testing::storage_snapshot(*prepared) == storage_before);
}

TEST_CASE(
		"Degree 8105 coordinate schedules freeze record and prepare one cover",
		"[quest_executor][quest_executor_execution][coordinate][degree8105]") {
	constexpr auto degree = std::size_t{8105U};
	auto basis = std::vector<std::size_t>{};
	basis.reserve(256U);
	for (auto const index : std::views::iota(std::size_t{}, std::size_t{256U})) {
		basis.push_back(index);
	}
	auto projector = circuit::make_projector(circuit::CoordinateProjector{
			.dimension = 512U,
			.basis_indices = std::move(basis),
	});
	REQUIRE(projector);
	auto const targets = std::vector<Qubit>{
			Qubit{0U}, Qubit{1U}, Qubit{2U}, Qubit{3U}, Qubit{4U},
			Qubit{5U}, Qubit{6U}, Qubit{7U}, Qubit{8U},
	};
	auto make_reflection = [&] {
		return circuit::gate(gates::ProjectorReflection{targets, *projector});
	};
	using Reflection = decltype(make_reflection());
	auto reflections = std::vector<Reflection>{};
	reflections.reserve(degree);
	for ([[maybe_unused]] auto const index :
	     std::views::iota(std::size_t{}, degree)) {
		reflections.push_back(make_reflection());
	}

	auto source = frozen(circuit::sequence(std::move(reflections)), 9U);
	auto recording = circuit::record(source);
	REQUIRE(recording);
	CHECK(recording->instructions().size() == degree);
	auto const storage = circuit::storage_stats(source);
	CHECK(storage.logical_gate_count == degree);
	CHECK(storage.unique_projector_payload_count == 1U);

	auto prepared = QuESTExecutor{}.prepare(source);
	REQUIRE(prepared);
	auto const stats = prepared->stats();
	CHECK(stats.coordinate_projector_compilations == 1U);
	CHECK(stats.coordinate_projector_cache_hits == degree - 1U);
	CHECK(stats.coordinate_cover_cubes == 1U);
	CHECK(stats.coordinate_cover_cube_capacity == 256U);
	CHECK(stats.coordinate_uncompressed_selected_count == 256U);
	CHECK(stats.predicted_coordinate_native_calls == degree);
}

TEST_CASE(
		"Deep imported wrappers prepare and release iteratively",
		"[quest_executor][quest_executor_execution][deep][prepare][destruction]") {
	constexpr auto depth = std::size_t{100'000U};
	auto const segment_baseline = circuit::detail::testing::live_segment_count();
	auto payload = circuit::make_unitary(Eigen::Matrix2cd::Identity());
	REQUIRE(payload);

	{
		auto current = circuit::freeze(
				circuit::gate(gates::DenseUnitary{{Qubit{0U}}, *payload}),
				RegisterShape{1U});
		REQUIRE(current);
		for ([[maybe_unused]] auto const index :
		     std::views::iota(std::size_t{}, depth)) {
			auto next =
					circuit::freeze(circuit::adjoint(*current), RegisterShape{1U});
			if (!next) {
				FAIL("deep imported wrapper construction failed");
			}
			current = std::move(next);
		}
		CHECK(circuit::detail::testing::live_segment_count() ==
		      segment_baseline + depth + 1U);

		{
			auto prepared = QuESTExecutor{}.prepare(*current);
			REQUIRE(prepared);
			auto const stats = prepared->stats();
			CHECK(stats.instruction_count == 1U);
			CHECK(stats.native_matrix_compilations == 1U);
			CHECK(stats.live_native_handles == 1U);
		}

		CHECK(circuit::detail::testing::live_segment_count() ==
		      segment_baseline + depth + 1U);
	}
	CHECK(circuit::detail::testing::live_segment_count() == segment_baseline);
}

TEST_CASE("Coordinate admission proves only matrices on the emitted path",
          "[quest_executor][quest_executor_execution][coordinate][proof]") {
	struct SeparatedCandidate final {
		double phase{};
		double baseline_required{};
		double unused_selected_required{};
	};
	auto fingerprint = circuit::capture_numeric_environment();
	REQUIRE(fingerprint);
	auto candidate = std::optional<SeparatedCandidate>{};
	for (std::size_t index = 1U; index < 4096U && !candidate; ++index) {
		auto const phase = static_cast<double>(index) * 0.001;
		auto const values = detail::coordinate_projector_values(
				detail::ProjectorTransform::phase, phase, gates::Orientation::forward);
		auto const context = detail::ProofContext{
				.fingerprint = *fingerprint,
				.epsilon = 1.0,
		};
		auto const baseline = detail::prove_inline(
				detail::PreparedDiagMatr1{
						.matrix = detail::make_diag1(values.baseline, values.baseline)},
				context);
		auto const selected_value = values.baseline * values.relative;
		auto const selected = detail::prove_inline(
				detail::PreparedDiagMatr1{
						.matrix = detail::make_diag1(selected_value, selected_value)},
				context);
		REQUIRE(baseline);
		REQUIRE(selected);
		if (baseline->required_epsilon() < selected->required_epsilon()) {
			candidate = SeparatedCandidate{
					.phase = phase,
					.baseline_required = baseline->required_epsilon(),
					.unused_selected_required = selected->required_epsilon(),
			};
		}
	}
	REQUIRE(candidate);
	CAPTURE(candidate->phase, candidate->baseline_required,
	        candidate->unused_selected_required);

	auto const values = detail::coordinate_projector_values(
			detail::ProjectorTransform::phase, candidate->phase,
			gates::Orientation::forward);
	auto const tight_context = detail::ProofContext{
			.fingerprint = *fingerprint,
			.epsilon = candidate->baseline_required,
	};
	REQUIRE(detail::prove_inline(
			detail::PreparedDiagMatr1{
					.matrix = detail::make_diag1(values.baseline, values.baseline)},
			tight_context));
	auto const selected_value = values.baseline * values.relative;
	CHECK_FALSE(detail::prove_inline(
			detail::PreparedDiagMatr1{
					.matrix = detail::make_diag1(selected_value, selected_value)},
			tight_context));

	auto projector = circuit::make_projector(circuit::CoordinateProjector{
			.dimension = 2U,
			.basis_indices = {},
	});
	REQUIRE(projector);
	auto source = frozen(circuit::gate(gates::ProjectorPhase{
													 {Qubit{0U}}, *projector, Radians{candidate->phase}}),
	                     1U);
	auto epsilon =
			ScopedValidationEpsilon{static_cast<qreal>(candidate->baseline_required)};
	auto prepared = QuESTExecutor{}.prepare(source);
	REQUIRE(prepared);
	CHECK(prepared->stats().coordinate_cover_cubes == 0U);
	CHECK(prepared->stats().predicted_coordinate_native_calls == 1U);
}

TEST_CASE(
		"A prepared coordinate halfspace predicts and performs one native call",
		"[quest_executor][quest_executor_execution][coordinate][halfspace]") {
	auto basis = std::vector<std::size_t>{};
	basis.reserve(256U);
	for (std::size_t index = 0U; index < 256U; ++index) {
		basis.push_back(index);
	}
	auto projector = circuit::make_projector(circuit::CoordinateProjector{
			.dimension = 512U, .basis_indices = std::move(basis)});
	REQUIRE(projector);
	auto source =
			frozen(circuit::gate(gates::ProjectorReflection{
								 {Qubit{6U}, Qubit{2U}, Qubit{8U}, Qubit{4U}, Qubit{7U},
	                Qubit{0U}, Qubit{5U}, Qubit{3U}, Qubit{1U}},
								 *projector}),
	           9U);
	auto prepared = QuESTExecutor{}.prepare(source);
	REQUIRE(prepared);
	CHECK(prepared->stats().coordinate_cover_cubes == 1U);
	CHECK(prepared->stats().predicted_coordinate_native_calls == 1U);
	auto register_owner = ScopedQureg{9};
	initPlusState(register_owner.get());
	auto execution = prepared->execute(register_owner.get());
	REQUIRE(execution);
	CHECK(execution->coordinate_native_calls == 1U);
}

TEST_CASE(
		"Repeated structured execution reuses stable prepared storage and scratch",
		"[quest_executor][quest_executor_execution][warm][structured]") {
	Eigen::MatrixXcd isometry_value = Eigen::MatrixXcd::Zero(4, 2);
	isometry_value(0, 0) = 1.0;
	isometry_value(3, 1) = 1.0;
	auto isometry = circuit::make_isometry(std::move(isometry_value));
	REQUIRE(isometry);
	auto projector = circuit::make_projector(
			circuit::IsometryProjector{.isometry = *isometry});
	REQUIRE(projector);
	auto source = frozen(
			circuit::sequence(circuit::gate(gates::ProjectorPhase{
														{Qubit{0U}, Qubit{1U}}, *projector, Radians{0.37}}),
	                      circuit::gate(gates::PauliX{Qubit{0U}}),
	                      circuit::gate(gates::ProjectorReflection{
														{Qubit{0U}, Qubit{1U}}, *projector})),
			2U);
	auto prepared = QuESTExecutor{}.prepare(source);
	REQUIRE(prepared);
	auto const prepared_before = prepared->stats();
	CHECK(prepared_before.instruction_count == 3U);
	CHECK(prepared_before.native_matrix_compilations == 0U);
	CHECK(prepared_before.structured_scratch_matrices == 1U);
	CHECK(prepared_before.resident_scratch_element_bytes == 16U * sizeof(qcomp));
	CHECK(prepared_before.largest_scratch_element_bytes == 16U * sizeof(qcomp));
	CHECK(prepared_before.live_native_handles == 1U);
	ScopedQureg register_owner{2};
	initPlusState(register_owner.get());

	auto first = prepared->execute(register_owner.get());
	REQUIRE(first);
	auto const prepared_after_first = prepared->stats();
	auto second = prepared->execute(register_owner.get());
	REQUIRE(second);
	auto const prepared_after_second = prepared->stats();

	for (auto const& execution :
	     std::array{std::cref(*first), std::cref(*second)}) {
		CHECK(execution.get().instructions_applied == 3U);
		CHECK(execution.get().preparation_storage_blocks == 0U);
		CHECK(execution.get().application_storage_blocks == 0U);
		CHECK(execution.get().native_matrix_compilations == 0U);
		CHECK(execution.get().scratch_refills == 2U);
		CHECK(execution.get().scratch_syncs == 2U);
	}
	CHECK(storage_stats_snapshot(prepared_after_first) ==
	      storage_stats_snapshot(prepared_before));
	CHECK(storage_stats_snapshot(prepared_after_second) ==
	      storage_stats_snapshot(prepared_before));
}

}  // namespace
}  // namespace qsvt_tools::backend::quest
