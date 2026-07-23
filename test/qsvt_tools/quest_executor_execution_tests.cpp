#include <backend/quest_executor.hpp>

#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <circuit/payloads.hpp>
#include <circuit/values.hpp>
#include <gates/gates.hpp>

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
		-> std::array<std::size_t, 17U> {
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
			stats.native_matrix_compilations,
			stats.native_matrix_cache_hits,
			stats.native_host_element_bytes,
			stats.structured_scratch_matrices,
			stats.resident_scratch_element_bytes,
			stats.largest_scratch_element_bytes,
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
			static_cast<int>((std::numeric_limits<qindex>::digits + 1) / 2);
	auto const state_snapshot = [](Qureg& value) {
		return getQuregAmps(value, 0, 2);
	};
	auto const density_snapshot = [](Qureg& value) {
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
