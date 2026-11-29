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

}  // namespace
}  // namespace qsvt_tools::backend::quest
