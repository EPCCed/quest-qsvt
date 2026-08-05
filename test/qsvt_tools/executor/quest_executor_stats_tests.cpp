#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc2y-extensions"
#endif

#include <backend/quest_executor.hpp>

#include <backend/quest/detail/preparation_transaction.hpp>
#include <backend/quest/detail/prepared_stats.hpp>

#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <circuit/payloads.hpp>
#include <circuit/values.hpp>
#include <gates/gates.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <initializer_list>
#include <limits>
#include <numeric>
#include <optional>
#include <utility>
#include <vector>

namespace qsvt_tools::backend::quest {
namespace {

using circuit::Qubit;
using circuit::Radians;
using circuit::RegisterShape;

auto controls(std::initializer_list<circuit::Control> values)
		-> circuit::Controls {
	auto result = circuit::Controls::make(std::vector<circuit::Control>{values});
	REQUIRE(result);
	return *result;
}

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

template <class Expression>
auto frozen(Expression&& expression, std::uint32_t qubits)
		-> circuit::UnitaryCircuit {
	auto result = circuit::freeze(std::forward<Expression>(expression),
	                              RegisterShape{qubits});
	REQUIRE(result);
	return *result;
}

template <std::size_t Size>
auto checked_sum(std::array<std::size_t, Size> const& values)
		-> std::optional<std::size_t> {
	return std::accumulate(
			values.begin(), values.end(), std::optional<std::size_t>{0U},
			[](std::optional<std::size_t> total,
	       std::size_t value) -> std::optional<std::size_t> {
				if (!total ||
		        value > std::numeric_limits<std::size_t>::max() - *total) {
					return std::nullopt;
				}
				return *total + value;
			});
}

template <std::size_t Size>
auto require_sum(std::array<std::size_t, Size> const& values) -> std::size_t {
	auto const result = checked_sum(values);
	REQUIRE(result);
	return *result;
}

template <class Snapshot>
auto raw_capacity_bytes(Snapshot const& snapshot) -> std::size_t {
	REQUIRE(snapshot.element_bytes > 0U);
	REQUIRE(snapshot.capacity <=
	        std::numeric_limits<std::size_t>::max() / snapshot.element_bytes);
	return snapshot.capacity * snapshot.element_bytes;
}

auto expected_modeled_host_bytes(PreparedHostCapacityBytes const& host,
                                 std::size_t native_elements,
                                 std::size_t scratch_elements)
		-> std::optional<std::size_t> {
	return checked_sum(std::array{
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
			native_elements,
			scratch_elements,
	});
}

template <class Snapshot>
[[nodiscard]] constexpr auto extent(Snapshot const& snapshot) noexcept
		-> detail::PreparedStorageExtent {
	return {.capacity_elements = snapshot.capacity,
	        .element_bytes = snapshot.element_bytes};
}

[[nodiscard]] auto all_banks_circuit() -> circuit::UnitaryCircuit {
	auto dense = circuit::make_unitary(Eigen::Matrix4cd::Identity());
	auto diagonal = circuit::make_diagonal(Eigen::Vector4cd{
			std::complex<double>{1.0, 0.0}, std::complex<double>{0.0, 1.0},
			std::complex<double>{-1.0, 0.0}, std::complex<double>{0.0, -1.0}});
	auto coordinate = circuit::make_projector(
			circuit::CoordinateProjector{.dimension = 4U, .basis_indices = {0U, 3U}});
	Eigen::MatrixXcd isometry_value = Eigen::MatrixXcd::Zero(4, 2);
	isometry_value(0, 0) = 1.0;
	isometry_value(3, 1) = 1.0;
	auto isometry = circuit::make_isometry(std::move(isometry_value));
	REQUIRE(dense);
	REQUIRE(diagonal);
	REQUIRE(coordinate);
	REQUIRE(isometry);
	auto structured = circuit::make_projector(
			circuit::IsometryProjector{.isometry = *isometry});
	REQUIRE(structured);

	auto const outer = controls({circuit::Control{Qubit{3U}, false}});
	return frozen(
			circuit::sequence(
					circuit::control(circuit::gate(gates::DenseUnitary{
															 {Qubit{1U}, Qubit{0U}}, *dense}),
	                         outer),
					circuit::gate(
							gates::DiagonalUnitary{{Qubit{1U}, Qubit{0U}}, *diagonal}),
					circuit::control(
							circuit::gate(gates::ProjectorPhase{
									{Qubit{1U}, Qubit{0U}}, *coordinate, Radians{0.23}}),
							outer),
					circuit::gate(
							gates::ProjectorReflection{{Qubit{1U}, Qubit{0U}}, *structured}),
					circuit::control(circuit::gate(gates::MultiQubitPhaseShift{
															 {Qubit{1U}, Qubit{0U}}, Radians{-0.41}}),
	                         outer)),
			4U);
}

[[nodiscard]] auto raw_storage_layout(
		detail::PreparedStorageSnapshot const& snapshot)
		-> detail::PreparedStorageLayout {
	return {
			.implementation_object =
					detail::PreparedStorageExtent{
							.capacity_elements = 1U,
							.element_bytes = snapshot.implementation_object_bytes},
			.lowered_program = {extent(snapshot.lowered_instructions),
	                        extent(snapshot.lowered_targets),
	                        extent(snapshot.lowered_controls),
	                        extent(snapshot.lowered_scalars),
	                        extent(snapshot.lowered_payloads)},
			.native_bindings = extent(snapshot.bindings),
			.application_metadata = extent(snapshot.metadata),
			.execution_workspace = {extent(snapshot.targets),
	                            extent(snapshot.controls),
	                            extent(snapshot.states),
	                            extent(snapshot.structural_controls),
	                            extent(snapshot.structural_states)},
			.native_cache_owners = {extent(snapshot.cache.dense),
	                            extent(snapshot.cache.diagonal)},
			.native_cache_lookup = extent(snapshot.cache.lookup),
			.scratch_entries = extent(snapshot.scratch.entries),
			.coordinate_workspace = {extent(snapshot.coordinate.controls),
	                             extent(snapshot.coordinate.states)},
			.coordinate_cover_cache = {extent(snapshot.coordinate_covers.entries),
	                               extent(snapshot.coordinate_covers.cubes)},
	};
}

void check_host_categories(PreparedHostCapacityBytes const& actual,
                           PreparedHostCapacityBytes const& expected) {
	CHECK(actual.implementation_object_bytes ==
	      expected.implementation_object_bytes);
	CHECK(actual.lowered_program_capacity_bytes ==
	      expected.lowered_program_capacity_bytes);
	CHECK(actual.native_binding_capacity_bytes ==
	      expected.native_binding_capacity_bytes);
	CHECK(actual.application_metadata_capacity_bytes ==
	      expected.application_metadata_capacity_bytes);
	CHECK(actual.execution_workspace_capacity_bytes ==
	      expected.execution_workspace_capacity_bytes);
	CHECK(actual.native_cache_owner_capacity_bytes ==
	      expected.native_cache_owner_capacity_bytes);
	CHECK(actual.native_cache_lookup_capacity_bytes ==
	      expected.native_cache_lookup_capacity_bytes);
	CHECK(actual.scratch_entry_capacity_bytes ==
	      expected.scratch_entry_capacity_bytes);
	CHECK(actual.coordinate_workspace_capacity_bytes ==
	      expected.coordinate_workspace_capacity_bytes);
	CHECK(actual.coordinate_cover_capacity_bytes ==
	      expected.coordinate_cover_capacity_bytes);
}

[[nodiscard]] constexpr auto host_category_values(
		PreparedHostCapacityBytes const& host) noexcept {
	return std::array{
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
	};
}

[[nodiscard]] constexpr auto overflowing_extent() noexcept
		-> detail::PreparedStorageExtent {
	return {.capacity_elements = std::numeric_limits<std::size_t>::max(),
	        .element_bytes = 2U};
}

TEST_CASE("Prepared accounting derives every host category from raw capacities",
          "[quest_executor][quest_executor_stats][host]") {
	auto source = all_banks_circuit();
	auto prepared = QuESTExecutor{}.prepare(source);
	REQUIRE(prepared);
	auto const stats = prepared->stats();
	auto const snapshot = detail::testing::storage_snapshot(*prepared);
	auto const accounted =
			detail::account_prepared_storage(raw_storage_layout(snapshot));
	auto const expected_host = PreparedHostCapacityBytes{
			.implementation_object_bytes = snapshot.implementation_object_bytes,
			.lowered_program_capacity_bytes = require_sum(std::array{
					raw_capacity_bytes(snapshot.lowered_instructions),
					raw_capacity_bytes(snapshot.lowered_targets),
					raw_capacity_bytes(snapshot.lowered_controls),
					raw_capacity_bytes(snapshot.lowered_scalars),
					raw_capacity_bytes(snapshot.lowered_payloads),
			}),
			.native_binding_capacity_bytes = raw_capacity_bytes(snapshot.bindings),
			.application_metadata_capacity_bytes =
					raw_capacity_bytes(snapshot.metadata),
			.execution_workspace_capacity_bytes = require_sum(std::array{
					raw_capacity_bytes(snapshot.targets),
					raw_capacity_bytes(snapshot.controls),
					raw_capacity_bytes(snapshot.states),
					raw_capacity_bytes(snapshot.structural_controls),
					raw_capacity_bytes(snapshot.structural_states),
			}),
			.native_cache_owner_capacity_bytes = require_sum(std::array{
					raw_capacity_bytes(snapshot.cache.dense),
					raw_capacity_bytes(snapshot.cache.diagonal),
			}),
			.native_cache_lookup_capacity_bytes =
					raw_capacity_bytes(snapshot.cache.lookup),
			.scratch_entry_capacity_bytes =
					raw_capacity_bytes(snapshot.scratch.entries),
			.coordinate_workspace_capacity_bytes = require_sum(std::array{
					raw_capacity_bytes(snapshot.coordinate.controls),
					raw_capacity_bytes(snapshot.coordinate.states),
			}),
			.coordinate_cover_capacity_bytes = require_sum(std::array{
					raw_capacity_bytes(snapshot.coordinate_covers.entries),
					raw_capacity_bytes(snapshot.coordinate_covers.cubes),
			}),
	};
	auto const backing_capacities = std::array{
			snapshot.lowered_instructions.capacity,
			snapshot.lowered_targets.capacity,
			snapshot.lowered_controls.capacity,
			snapshot.lowered_scalars.capacity,
			snapshot.lowered_payloads.capacity,
			snapshot.bindings.capacity,
			snapshot.metadata.capacity,
			snapshot.targets.capacity,
			snapshot.controls.capacity,
			snapshot.states.capacity,
			snapshot.structural_controls.capacity,
			snapshot.structural_states.capacity,
			snapshot.cache.dense.capacity,
			snapshot.cache.diagonal.capacity,
			snapshot.cache.lookup.capacity,
			snapshot.scratch.entries.capacity,
			snapshot.coordinate.controls.capacity,
			snapshot.coordinate.states.capacity,
			snapshot.coordinate_covers.entries.capacity,
			snapshot.coordinate_covers.cubes.capacity,
	};
	auto const expected_blocks =
			std::size_t{1U} + static_cast<std::size_t>(std::ranges::count_if(
														backing_capacities, [](std::size_t capacity) {
															return capacity != 0U;
														}));
	auto constexpr native_element_bytes = 20U * sizeof(qcomp);
	auto constexpr scratch_element_bytes = 16U * sizeof(qcomp);

	CHECK(stats.instruction_count == 5U);
	check_host_categories(stats.host_capacity_bytes, expected_host);
	check_host_categories(accounted.host_capacity_bytes, expected_host);
	CHECK(expected_blocks == 21U);
	CHECK(accounted.preparation_storage_blocks == expected_blocks);
	CHECK(accounted.host_model_arithmetic_complete);
	CHECK_FALSE(accounted.overflow);
	CHECK(stats.native_matrix_compilations == 2U);
	CHECK(stats.native_matrix_cache_hits == 0U);
	CHECK(stats.native_host_element_bytes == native_element_bytes);
	CHECK(stats.peak_native_host_element_bytes == native_element_bytes);
	CHECK_FALSE(stats.peak_modeled_native_device_element_bytes.has_value());
	CHECK(stats.structured_scratch_matrices == 1U);
	CHECK(stats.resident_scratch_element_bytes == scratch_element_bytes);
	CHECK(stats.largest_scratch_element_bytes == scratch_element_bytes);
	CHECK(stats.live_native_handles == 3U);
	CHECK(stats.host_capacity_bytes.native_cache_owner_capacity_bytes > 0U);
	CHECK(stats.host_capacity_bytes.native_cache_lookup_capacity_bytes > 0U);
	CHECK(stats.host_capacity_bytes.scratch_entry_capacity_bytes > 0U);
	CHECK(stats.host_capacity_bytes.coordinate_workspace_capacity_bytes > 0U);
	CHECK(stats.host_capacity_bytes.coordinate_cover_capacity_bytes > 0U);
	CHECK(stats.coordinate_projector_compilations == 1U);
	CHECK(stats.coordinate_projector_cache_hits == 0U);
	CHECK(stats.coordinate_cover_cubes == 2U);
	CHECK(stats.coordinate_cover_cube_capacity == 2U);
	CHECK(stats.coordinate_uncompressed_selected_count == 2U);
	CHECK(stats.predicted_coordinate_native_calls == 3U);
	auto const modeled_host_bytes = expected_modeled_host_bytes(
			expected_host, native_element_bytes, scratch_element_bytes);
	REQUIRE(modeled_host_bytes);
	CHECK(stats.total_modeled_prepared_host_bytes == *modeled_host_bytes);
	CHECK(stats.host_model_arithmetic_complete);
	CHECK_FALSE(stats.device_model_available);
	CHECK_FALSE(stats.modeled_native_device_element_bytes.has_value());
	CHECK_FALSE(stats.overflow);

	auto qureg = ScopedQureg{4};
	initZeroState(qureg.get());
	auto cold = QuESTExecutor{}.execute(source, qureg.get());
	REQUIRE(cold);
	CHECK(cold->preparation_storage_blocks == expected_blocks);
	CHECK(cold->application_storage_blocks == 0U);
}

TEST_CASE("Host capacity categories saturate independently",
          "[quest_executor][quest_executor_stats][overflow]") {
	using overflow_injector = void (*)(detail::PreparedStorageLayout&);
	auto constexpr cases = std::array{
			std::pair{&PreparedHostCapacityBytes::implementation_object_bytes,
	              overflow_injector{+[](detail::PreparedStorageLayout& layout) {
									layout.implementation_object = overflowing_extent();
								}}},
			std::pair{&PreparedHostCapacityBytes::lowered_program_capacity_bytes,
	              overflow_injector{+[](detail::PreparedStorageLayout& layout) {
									layout.lowered_program[0] = overflowing_extent();
								}}},
			std::pair{&PreparedHostCapacityBytes::native_binding_capacity_bytes,
	              overflow_injector{+[](detail::PreparedStorageLayout& layout) {
									layout.native_bindings = overflowing_extent();
								}}},
			std::pair{&PreparedHostCapacityBytes::application_metadata_capacity_bytes,
	              overflow_injector{+[](detail::PreparedStorageLayout& layout) {
									layout.application_metadata = overflowing_extent();
								}}},
			std::pair{&PreparedHostCapacityBytes::execution_workspace_capacity_bytes,
	              overflow_injector{+[](detail::PreparedStorageLayout& layout) {
									layout.execution_workspace[0] = overflowing_extent();
								}}},
			std::pair{&PreparedHostCapacityBytes::native_cache_owner_capacity_bytes,
	              overflow_injector{+[](detail::PreparedStorageLayout& layout) {
									layout.native_cache_owners[0] = overflowing_extent();
								}}},
			std::pair{&PreparedHostCapacityBytes::native_cache_lookup_capacity_bytes,
	              overflow_injector{+[](detail::PreparedStorageLayout& layout) {
									layout.native_cache_lookup = overflowing_extent();
								}}},
			std::pair{&PreparedHostCapacityBytes::scratch_entry_capacity_bytes,
	              overflow_injector{+[](detail::PreparedStorageLayout& layout) {
									layout.scratch_entries = overflowing_extent();
								}}},
			std::pair{&PreparedHostCapacityBytes::coordinate_workspace_capacity_bytes,
	              overflow_injector{+[](detail::PreparedStorageLayout& layout) {
									layout.coordinate_workspace[0] = overflowing_extent();
								}}},
			std::pair{&PreparedHostCapacityBytes::coordinate_cover_capacity_bytes,
	              overflow_injector{+[](detail::PreparedStorageLayout& layout) {
									layout.coordinate_cover_cache[0] = overflowing_extent();
								}}},
	};

	for (auto const& [member, inject] : cases) {
		auto layout = detail::PreparedStorageLayout{};
		inject(layout);
		auto const accounted = detail::account_prepared_storage(layout);
		CHECK(accounted.host_capacity_bytes.*member ==
		      std::numeric_limits<std::size_t>::max());
		CHECK(std::ranges::count_if(
							host_category_values(accounted.host_capacity_bytes),
							[](std::size_t bytes) { return bytes != 0U; }) == 1U);
		CHECK(accounted.preparation_storage_blocks == 1U);
		CHECK(accounted.overflow);
		CHECK_FALSE(accounted.host_model_arithmetic_complete);

		auto const completed =
				detail::complete_prepared_stats(detail::PreparedStatsInput{
						.partial =
								PreparedCircuitStats{
										.host_capacity_bytes = accounted.host_capacity_bytes,
										.host_model_arithmetic_complete =
												accounted.host_model_arithmetic_complete,
										.overflow = accounted.overflow,
								},
				});
		CHECK(completed.total_modeled_prepared_host_bytes ==
		      std::numeric_limits<std::size_t>::max());
		CHECK(completed.overflow);
		CHECK_FALSE(completed.host_model_arithmetic_complete);
	}
}

TEST_CASE("Equal independent imports do not duplicate native logical storage",
          "[quest_executor][quest_executor_stats][cache]") {
	auto first_payload = circuit::make_unitary(Eigen::Matrix2cd::Identity());
	auto second_payload = circuit::make_unitary(Eigen::Matrix2cd::Identity());
	REQUIRE(first_payload);
	REQUIRE(second_payload);
	REQUIRE(first_payload->get() != second_payload->get());
	auto first = frozen(
			circuit::gate(gates::DenseUnitary{{Qubit{0U}}, *first_payload}), 1U);
	auto second = frozen(
			circuit::gate(gates::DenseUnitary{{Qubit{0U}}, *second_payload}), 1U);
	auto source = frozen(circuit::sequence(first, second), 1U);
	auto prepared = QuESTExecutor{}.prepare(source);
	REQUIRE(prepared);
	auto const stats = prepared->stats();
	CHECK(stats.native_matrix_compilations == 1U);
	CHECK(stats.native_matrix_cache_hits == 1U);
	CHECK(stats.native_host_element_bytes == first_payload.value()->bytes());
	CHECK(stats.peak_native_host_element_bytes ==
	      stats.native_host_element_bytes);
}

TEST_CASE("Equal independent coordinate imports compile one structural cover",
          "[quest_executor][quest_executor_stats][cache][coordinate]") {
	auto first_payload = circuit::make_projector(circuit::CoordinateProjector{
			.dimension = 8U,
			.basis_indices = {0U, 1U, 4U},
	});
	auto second_payload = circuit::make_projector(circuit::CoordinateProjector{
			.dimension = 8U,
			.basis_indices = {4U, 1U, 0U},
	});
	REQUIRE(first_payload);
	REQUIRE(second_payload);
	REQUIRE(first_payload->get() != second_payload->get());
	auto const targets = std::vector<Qubit>{Qubit{0U}, Qubit{1U}, Qubit{2U}};
	auto first = frozen(
			circuit::gate(gates::ProjectorReflection{targets, *first_payload}), 3U);
	auto second = frozen(
			circuit::gate(gates::ProjectorReflection{targets, *second_payload}), 3U);
	auto source = frozen(circuit::sequence(first, second), 3U);

	auto prepared = QuESTExecutor{}.prepare(source);
	REQUIRE(prepared);
	auto const stats = prepared->stats();
	CHECK(stats.coordinate_projector_compilations == 1U);
	CHECK(stats.coordinate_projector_cache_hits == 1U);
	CHECK(stats.coordinate_cover_cubes == 2U);
	CHECK(stats.coordinate_cover_cube_capacity == 3U);
	CHECK(stats.coordinate_uncompressed_selected_count == 3U);
}

TEST_CASE(
		"Cold execution reports preparation while prepared execution does not",
		"[quest_executor][quest_executor_stats][cold]") {
	auto payload = circuit::make_unitary(Eigen::Matrix2cd::Identity());
	REQUIRE(payload);
	auto source =
			frozen(circuit::gate(gates::DenseUnitary{{Qubit{0U}}, *payload}), 1U);
	auto prepared = QuESTExecutor{}.prepare(source);
	REQUIRE(prepared);
	auto warm_register = ScopedQureg{1};
	auto cold_register = ScopedQureg{1};
	initZeroState(warm_register.get());
	initZeroState(cold_register.get());

	auto warm = prepared->execute(warm_register.get());
	auto cold = QuESTExecutor{}.execute(source, cold_register.get());
	REQUIRE(warm);
	REQUIRE(cold);
	CHECK(warm->preparation_storage_blocks == 0U);
	CHECK(warm->application_storage_blocks == 0U);
	CHECK(warm->native_matrix_compilations == 0U);
	CHECK(warm->instructions_applied == 1U);
	CHECK(warm->scratch_refills == 0U);
	CHECK(warm->scratch_syncs == 0U);
	CHECK(cold->preparation_storage_blocks > 0U);
	CHECK(cold->application_storage_blocks == 0U);
	CHECK(cold->native_matrix_compilations == 1U);
	CHECK(cold->instructions_applied == 1U);
	CHECK(cold->scratch_refills == 0U);
	CHECK(cold->scratch_syncs == 0U);
}

TEST_CASE("Counter overflow preserves complete prepared host accounting",
          "[quest_executor][quest_executor_stats][overflow]") {
	auto const partial = PreparedCircuitStats{
			.host_capacity_bytes =
					{
							.implementation_object_bytes = 1U,
							.lowered_program_capacity_bytes = 2U,
							.native_binding_capacity_bytes = 3U,
							.application_metadata_capacity_bytes = 4U,
							.execution_workspace_capacity_bytes = 5U,
							.native_cache_owner_capacity_bytes = 6U,
							.native_cache_lookup_capacity_bytes = 7U,
							.scratch_entry_capacity_bytes = 8U,
							.coordinate_workspace_capacity_bytes = 9U,
							.coordinate_cover_capacity_bytes = 10U,
					},
			.native_host_element_bytes = 11U,
			.resident_scratch_element_bytes = 12U,
			.overflow = true,
	};

	auto const stats = detail::complete_prepared_stats(
			detail::PreparedStatsInput{.partial = partial});
	CHECK(stats.overflow);
	CHECK(stats.host_model_arithmetic_complete);
	CHECK(stats.total_modeled_prepared_host_bytes == 78U);
}

TEST_CASE("Host-byte overflow invalidates prepared host accounting",
          "[quest_executor][quest_executor_stats][overflow]") {
	auto partial = PreparedCircuitStats{};
	partial.host_capacity_bytes.native_cache_owner_capacity_bytes =
			std::numeric_limits<std::size_t>::max();
	partial.host_capacity_bytes.native_cache_lookup_capacity_bytes = 1U;

	auto const stats = detail::complete_prepared_stats(
			detail::PreparedStatsInput{.partial = partial});
	CHECK(stats.overflow);
	CHECK_FALSE(stats.host_model_arithmetic_complete);
	CHECK(stats.host_capacity_bytes.native_cache_owner_capacity_bytes ==
	      std::numeric_limits<std::size_t>::max());
	CHECK(stats.total_modeled_prepared_host_bytes ==
	      std::numeric_limits<std::size_t>::max());

	auto const propagated =
			detail::complete_prepared_stats(detail::PreparedStatsInput{
					.partial = PreparedCircuitStats{},
					.cache_host_arithmetic_overflow = true,
			});
	CHECK(propagated.overflow);
	CHECK_FALSE(propagated.host_model_arithmetic_complete);
}

}  // namespace
}  // namespace qsvt_tools::backend::quest
