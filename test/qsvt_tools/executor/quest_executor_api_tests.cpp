#include <backend/quest_executor.hpp>

#include <backend/quest/detail/lowering.hpp>

#include <circuit/capabilities.hpp>
#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <circuit/payloads.hpp>
#include <circuit/values.hpp>
#include <gates/gates.hpp>

#include <boost/mp11/list.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cfenv>
#include <concepts>
#include <cstdint>
#include <Eigen/Core>
#include <expected>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

namespace qsvt_tools::backend::quest {
namespace {

using circuit::Qubit;
using circuit::RegisterShape;
using WeakenedCapabilities = boost::mp11::mp_list<circuit::control_capability>;
using WeakenedCircuit = circuit::Circuit<WeakenedCapabilities>;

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

template <class T>
concept PublicDataAccess = requires(T const& value) { value.data(); };

template <class T>
concept PublicGetAccess = requires(T const& value) { value.get(); };

template <class T>
concept PublicUnwrapAccess = requires(T const& value) { value.unwrap(); };

template <class Enum>
concept HasNotImplementedEnumerator = requires { Enum::not_implemented; };

template <class Enum>
concept HasOperationFailedEnumerator = requires { Enum::operation_failed; };

auto one_x_circuit() -> circuit::UnitaryCircuit {
	auto frozen = circuit::freeze(circuit::gate(gates::PauliX{Qubit{0U}}),
	                              RegisterShape{1U});
	REQUIRE(frozen);
	return *frozen;
}

auto one_weakened_x_circuit() -> WeakenedCircuit {
	auto expression = circuit::weaken<WeakenedCapabilities>(
			circuit::gate(gates::PauliX{Qubit{0U}}));
	auto frozen = circuit::freeze(std::move(expression), RegisterShape{1U});
	REQUIRE(frozen);
	return *frozen;
}

TEST_CASE("The executor public surface is complete and strongly typed",
          "[quest_executor][quest_executor_api][types]") {
	STATIC_REQUIRE(std::is_final_v<QuESTExecutor>);
	STATIC_REQUIRE(std::is_final_v<PreparedCircuit>);
	STATIC_REQUIRE_FALSE(std::default_initializable<PreparedCircuit>);
	STATIC_REQUIRE_FALSE(std::copy_constructible<PreparedCircuit>);
	STATIC_REQUIRE_FALSE(std::is_copy_assignable_v<PreparedCircuit>);
	STATIC_REQUIRE(std::is_nothrow_move_constructible_v<PreparedCircuit>);
	STATIC_REQUIRE(std::is_nothrow_move_assignable_v<PreparedCircuit>);

	using Circuit = circuit::UnitaryCircuit;
	STATIC_REQUIRE(
			std::same_as<decltype(std::declval<QuESTExecutor const&>().prepare(
											 std::declval<Circuit const&>())),
	                 std::expected<PreparedCircuit, PrepareError>>);
	STATIC_REQUIRE(
			std::same_as<decltype(std::declval<QuESTExecutor const&>().execute(
											 std::declval<Circuit const&>(), std::declval<Qureg&>())),
	                 std::expected<ExecutionStats, ExecutionError>>);
	STATIC_REQUIRE(std::same_as<decltype(std::declval<PreparedCircuit&>().execute(
																	std::declval<Qureg&>())),
	                            std::expected<ExecutionStats, ExecutionError>>);
	STATIC_REQUIRE(
			std::same_as<decltype(std::declval<PreparedCircuit const&>().stats()),
	                 PreparedCircuitStats>);
	STATIC_REQUIRE(std::same_as<decltype(std::declval<PreparedCircuit const&>()
	                                         .required_qubits()),
	                            std::optional<std::uint32_t>>);
}

TEST_CASE("SemanticCircuitView is an opaque copy-safe owning token",
          "[quest_executor][quest_executor_api][semantic_view][lifetime]") {
	STATIC_REQUIRE_FALSE(
			std::default_initializable<circuit::SemanticCircuitView>);
	STATIC_REQUIRE(std::copy_constructible<circuit::SemanticCircuitView>);
	STATIC_REQUIRE(
			std::is_nothrow_move_constructible_v<circuit::SemanticCircuitView>);
	STATIC_REQUIRE(
			std::is_nothrow_move_assignable_v<circuit::SemanticCircuitView>);
	STATIC_REQUIRE_FALSE(
			std::constructible_from<circuit::SemanticCircuitView, void const*>);
	STATIC_REQUIRE_FALSE(PublicDataAccess<circuit::SemanticCircuitView>);
	STATIC_REQUIRE_FALSE(PublicGetAccess<circuit::SemanticCircuitView>);
	STATIC_REQUIRE_FALSE(PublicUnwrapAccess<circuit::SemanticCircuitView>);

	auto first = [] {
		auto const source = one_x_circuit();
		return circuit::semantic_view(source);
	}();
	auto second = std::move(first);
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wself-move"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wself-move"
#endif
	first = std::move(first);
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

	auto first_lowered = detail::lower_program(first);
	auto second_lowered = detail::lower_program(second);
	REQUIRE(first_lowered);
	REQUIRE(second_lowered);
	CHECK(first_lowered->instructions == second_lowered->instructions);
	CHECK(first_lowered->required_qubits == 1U);
}

TEST_CASE("Executor templates link through weakened circuit capabilities",
          "[quest_executor][quest_executor_api][capabilities][linkage]") {
	auto source = one_weakened_x_circuit();
	auto executor = QuESTExecutor{};
	auto prepared = executor.prepare(source);
	REQUIRE(prepared);

	ScopedQureg register_owner{1};
	initZeroState(register_owner.get());
	auto cold = executor.execute(source, register_owner.get());
	REQUIRE(cold);
	CHECK(cold->instructions_applied == 1U);

	initZeroState(register_owner.get());
	auto warm = prepared->execute(register_owner.get());
	REQUIRE(warm);
	CHECK(warm->instructions_applied == 1U);
	CHECK(getQuregAmps(register_owner.get(), 0, 2) ==
	      std::vector<qcomp>{qcomp{0.0, 0.0}, qcomp{1.0, 0.0}});
}

TEST_CASE("Prepared circuits retain payload lifetime after lowering",
          "[quest_executor][quest_executor_api][lifetime]") {
	auto prepared = std::optional<PreparedCircuit>{};
	auto payload_lifetime = std::weak_ptr<circuit::UnitaryPayload const>{};
	{
		auto payload = circuit::make_unitary(Eigen::Matrix2cd::Identity());
		REQUIRE(payload);
		payload_lifetime = *payload;
		auto frozen = circuit::freeze(
				circuit::gate(gates::DenseUnitary{{Qubit{0U}}, *payload}),
				RegisterShape{1U});
		REQUIRE(frozen);
		auto source = std::move(*frozen);
		auto result = QuESTExecutor{}.prepare(source);
		REQUIRE(result);
		prepared.emplace(std::move(*result));
	}
	CHECK_FALSE(payload_lifetime.expired());

	ScopedQureg register_owner{1};
	initZeroState(register_owner.get());
	auto executed = prepared->execute(register_owner.get());
	REQUIRE(executed);
	CHECK(executed->instructions_applied == 1U);

	prepared.reset();
	CHECK(payload_lifetime.expired());
}

TEST_CASE("PreparedCircuit move state is deterministic and register inert",
          "[quest_executor][quest_executor_api][move]") {
	auto source = one_x_circuit();
	auto result = QuESTExecutor{}.prepare(source);
	REQUIRE(result);
	auto destination = std::move(*result);

	CHECK_FALSE(result->valid());
	auto const stats = result->stats();
	CHECK(stats.instruction_count == 0U);
	CHECK(stats.host_capacity_bytes.implementation_object_bytes == 0U);
	CHECK(stats.host_capacity_bytes.lowered_program_capacity_bytes == 0U);
	CHECK(stats.host_capacity_bytes.native_binding_capacity_bytes == 0U);
	CHECK(stats.host_capacity_bytes.application_metadata_capacity_bytes == 0U);
	CHECK(stats.host_capacity_bytes.execution_workspace_capacity_bytes == 0U);
	CHECK(stats.host_capacity_bytes.native_cache_owner_capacity_bytes == 0U);
	CHECK(stats.host_capacity_bytes.native_cache_lookup_capacity_bytes == 0U);
	CHECK(stats.host_capacity_bytes.scratch_entry_capacity_bytes == 0U);
	CHECK(stats.host_capacity_bytes.coordinate_workspace_capacity_bytes == 0U);
	CHECK(stats.native_matrix_compilations == 0U);
	CHECK(stats.native_matrix_cache_hits == 0U);
	CHECK(stats.native_host_element_bytes == 0U);
	CHECK_FALSE(stats.modeled_native_device_element_bytes.has_value());
	CHECK(stats.peak_native_host_element_bytes == 0U);
	CHECK_FALSE(stats.peak_modeled_native_device_element_bytes.has_value());
	CHECK(stats.structured_scratch_matrices == 0U);
	CHECK(stats.resident_scratch_element_bytes == 0U);
	CHECK(stats.largest_scratch_element_bytes == 0U);
	CHECK(stats.live_native_handles == 0U);
	CHECK(stats.total_modeled_prepared_host_bytes == 0U);
	CHECK(stats.host_model_arithmetic_complete);
	CHECK_FALSE(stats.device_model_available);
	CHECK_FALSE(stats.overflow);
	CHECK_FALSE(result->required_qubits().has_value());

	ScopedQureg register_owner{1};
	initPlusState(register_owner.get());
	auto const before = getQuregAmps(register_owner.get(), 0, 2);
	auto failed = result->execute(register_owner.get());
	REQUIRE_FALSE(failed);
	CHECK(failed.error().code == ExecutionErrorCode::invalid_prepared_circuit);
	CHECK(getQuregAmps(register_owner.get(), 0, 2) == before);

	CHECK(destination.valid());
	CHECK(destination.required_qubits() == 1U);

	auto replacement = QuESTExecutor{}.prepare(source);
	REQUIRE(replacement);
	destination = std::move(*replacement);
	CHECK_FALSE(replacement->valid());
	CHECK(destination.valid());
	CHECK(destination.required_qubits() == 1U);
}

TEST_CASE("Cold preparation failures retain the cause and register bits",
          "[quest_executor][quest_executor_api][error][cold]") {
	auto source = one_x_circuit();
	ScopedQureg register_owner{1};
	initPlusState(register_owner.get());
	auto const before = getQuregAmps(register_owner.get(), 0, 2);

	auto result = std::optional<std::expected<ExecutionStats, ExecutionError>>{};
	{
		auto rounding = ScopedRoundingMode{FE_DOWNWARD};
		result.emplace(QuESTExecutor{}.execute(source, register_owner.get()));
	}

	REQUIRE(result);
	REQUIRE_FALSE(*result);
	CHECK(result->error().code == ExecutionErrorCode::preparation_failed);
	REQUIRE(result->error().preparation_cause);
	CHECK(result->error().preparation_cause->code ==
	      PrepareErrorCode::quest_validation_incompatible);
	CHECK(getQuregAmps(register_owner.get(), 0, 2) == before);
}

TEST_CASE("Public error enums exclude placeholder and fake-native states",
          "[quest_executor][quest_executor_api][error][taxonomy]") {
	STATIC_REQUIRE_FALSE(HasNotImplementedEnumerator<PrepareErrorCode>);
	STATIC_REQUIRE_FALSE(HasNotImplementedEnumerator<ExecutionErrorCode>);
	STATIC_REQUIRE_FALSE(HasOperationFailedEnumerator<PrepareErrorCode>);
	STATIC_REQUIRE_FALSE(HasOperationFailedEnumerator<ExecutionErrorCode>);
}

}  // namespace
}  // namespace qsvt_tools::backend::quest
