#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <circuit/inspection.hpp>
#include <circuit/payloads.hpp>
#include <circuit/stats.hpp>
#include <circuit/values.hpp>
#include <gates/gates.hpp>

#include "stats_test_fixture.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <complex>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <expected>
#include <initializer_list>
#include <limits>
#include <memory>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using qsvt_tools::circuit::adjoint;
using qsvt_tools::circuit::CircuitStorageStats;
using qsvt_tools::circuit::Control;
using qsvt_tools::circuit::control;
using qsvt_tools::circuit::Controls;
using qsvt_tools::circuit::CoordinateProjector;
using qsvt_tools::circuit::DenseProjector;
using qsvt_tools::circuit::freeze;
using qsvt_tools::circuit::gate;
using qsvt_tools::circuit::IsometryProjector;
using qsvt_tools::circuit::logical_gate_count;
using qsvt_tools::circuit::make_dense_projector;
using qsvt_tools::circuit::make_diagonal;
using qsvt_tools::circuit::make_isometry;
using qsvt_tools::circuit::make_pauli_word;
using qsvt_tools::circuit::make_projector;
using qsvt_tools::circuit::make_unitary;
using qsvt_tools::circuit::Qubit;
using qsvt_tools::circuit::QubitOffset;
using qsvt_tools::circuit::Radians;
using qsvt_tools::circuit::RegisterShape;
using qsvt_tools::circuit::sequence;
using qsvt_tools::circuit::shift;
using qsvt_tools::circuit::storage_stats;
using qsvt_tools::circuit::UnitaryCircuit;
using qsvt_tools::gates::DenseUnitary;
using qsvt_tools::gates::DiagonalUnitary;
using qsvt_tools::gates::PauliString;
using qsvt_tools::gates::PauliX;
using qsvt_tools::gates::PauliZ;
using qsvt_tools::gates::ProjectorReflection;
using qsvt_tools::gates::RotateX;

namespace testing = qsvt_tools::circuit::detail::testing;

template <class T>
concept HasArenaAccessor = requires(T const& value) { value.arena(); };

static_assert(std::same_as<decltype(CircuitStorageStats{}.overflow), bool>);
static_assert(std::same_as<decltype(CircuitStorageStats{}.complete), bool>);
static_assert(
		std::same_as<decltype(storage_stats(std::declval<UnitaryCircuit const&>())),
                 CircuitStorageStats>);
static_assert(
		std::same_as<decltype(storage_stats(
										 std::declval<std::span<UnitaryCircuit const>>())),
                 CircuitStorageStats>);
static_assert(!HasArenaAccessor<UnitaryCircuit>);
static_assert(noexcept(testing::probe_checked_stats_add(0U, 0U)));
static_assert(noexcept(testing::probe_checked_stats_add(0U, 0U, 0U, 0U)));

auto controls(std::initializer_list<Control> values) -> Controls {
	auto made = Controls::make(values);
	REQUIRE(made);
	return std::move(*made);
}

template <class T>
auto require_payload(std::expected<T, qsvt_tools::circuit::BuildError> made)
		-> T {
	REQUIRE(made);
	return std::move(*made);
}

auto identity_unitary() -> qsvt_tools::circuit::UnitaryHandle {
	return require_payload(make_unitary(Eigen::Matrix2cd::Identity()));
}

auto basis_isometry() -> qsvt_tools::circuit::IsometryHandle {
	auto value = Eigen::MatrixXcd{2, 1};
	value << std::complex<double>{1.0, 0.0}, std::complex<double>{0.0, 0.0};
	return require_payload(make_isometry(std::move(value)));
}

auto sign_diagonal() -> qsvt_tools::circuit::DiagonalHandle {
	auto value = Eigen::VectorXcd{2};
	value << std::complex<double>{1.0, 0.0}, std::complex<double>{-1.0, 0.0};
	return require_payload(make_diagonal(std::move(value)));
}

auto basis_projector() -> qsvt_tools::circuit::DenseProjectorHandle {
	auto value = Eigen::Matrix2cd::Zero().eval();
	value(0, 0) = 1.0;
	return require_payload(make_dense_projector(std::move(value)));
}

void check_physical_fields(CircuitStorageStats const& actual,
                           testing::RetainedStorageSnapshot const& expected) {
	CHECK(actual.unique_segment_count == expected.unique_segment_count);
	CHECK(actual.unique_physical_node_count ==
	      expected.unique_physical_node_count);
	CHECK(actual.physical_node_bytes == expected.physical_node_bytes);
	CHECK(actual.edge_count == expected.edge_count);
	CHECK(actual.edge_bytes == expected.edge_bytes);
	CHECK(actual.qubit_operand_count == expected.qubit_operand_count);
	CHECK(actual.qubit_operand_bytes == expected.qubit_operand_bytes);
	CHECK(actual.control_count == expected.control_count);
	CHECK(actual.control_bytes == expected.control_bytes);
	CHECK(actual.scalar_count == expected.scalar_count);
	CHECK(actual.scalar_bytes == expected.scalar_bytes);
	CHECK(actual.payload_index_count == expected.payload_index_count);
	CHECK(actual.payload_index_bytes == expected.payload_index_bytes);
	CHECK(actual.payload_table_entry_count == expected.payload_table_entry_count);
	CHECK(actual.payload_table_bytes == expected.payload_table_bytes);
	CHECK(actual.import_handle_count == expected.import_handle_count);
	CHECK(actual.import_handle_bytes == expected.import_handle_bytes);
	CHECK(actual.graph_capacity_bytes == expected.graph_capacity_bytes);
}

TEST_CASE("Storage stats account every retained arena bank and import exactly",
          "[circuit][stats][physical]") {
	auto const unitary = identity_unitary();
	auto base = freeze(sequence(gate(RotateX{Qubit{0U}, Radians{0.125}}),
	                            gate(DenseUnitary{{Qubit{1U}}, unitary}),
	                            gate(PauliZ{Qubit{2U}})),
	                   RegisterShape{6U});
	REQUIRE(base);
	auto wrapped = freeze(
			shift(control(adjoint(*base), controls({Control{Qubit{3U}, false}})),
	          QubitOffset{1}),
			RegisterShape{6U});
	REQUIRE(wrapped);

	auto const stats = storage_stats(*wrapped);
	auto const retained = testing::inspect_retained_storage(*wrapped);
	check_physical_fields(stats, retained);
	CHECK(stats.unique_segment_count == 2U);
	CHECK(stats.import_handle_count == 1U);
	CHECK(stats.control_count == 1U);
	CHECK(stats.scalar_count == 1U);
	CHECK(stats.payload_index_count == 1U);
	CHECK(stats.payload_table_entry_count == 1U);
	CHECK(stats.logical_gate_count == 3U);
	CHECK(stats.complete);
	CHECK_FALSE(stats.overflow);
	CHECK(stats.total_unique_persistent_host_bytes ==
	      stats.graph_capacity_bytes +
	          stats.physically_retained_payload_content_bytes +
	          stats.payload_descriptor_evidence_bytes);
}

TEST_CASE("All six typed payload categories deduplicate recursive identities",
          "[circuit][stats][payload]") {
	auto const unitary = identity_unitary();
	auto const isometry = basis_isometry();
	auto const diagonal = sign_diagonal();
	auto const pauli = require_payload(make_pauli_word("X"));
	auto const dense = basis_projector();
	auto const coordinate = require_payload(make_projector(
			CoordinateProjector{.dimension = 2U, .basis_indices = {0U}}));
	auto const by_isometry_first =
			require_payload(make_projector(IsometryProjector{isometry}));
	auto const by_isometry_second =
			require_payload(make_projector(IsometryProjector{isometry}));
	auto const by_dense_first =
			require_payload(make_projector(DenseProjector{dense}));
	auto const by_dense_second =
			require_payload(make_projector(DenseProjector{dense}));
	REQUIRE(by_isometry_first != by_isometry_second);
	REQUIRE(by_dense_first != by_dense_second);

	auto frozen = freeze(
			sequence(gate(DenseUnitary{{Qubit{0U}}, unitary}),
	             gate(DenseUnitary{{Qubit{0U}}, unitary}),
	             gate(DiagonalUnitary{{Qubit{0U}}, diagonal}),
	             gate(PauliString{{Qubit{0U}}, pauli}),
	             gate(ProjectorReflection{{Qubit{0U}}, coordinate}),
	             gate(ProjectorReflection{{Qubit{0U}}, by_isometry_first}),
	             gate(ProjectorReflection{{Qubit{0U}}, by_dense_first}),
	             gate(ProjectorReflection{{Qubit{0U}}, by_isometry_second}),
	             gate(ProjectorReflection{{Qubit{0U}}, by_dense_second})),
			RegisterShape{1U});
	REQUIRE(frozen);
	auto const stats = storage_stats(*frozen);
	auto const retained = testing::inspect_retained_storage(*frozen);
	constexpr std::size_t direct_gate_payload_count = 8U;
	constexpr std::size_t nested_projector_dependency_count = 2U;
	CHECK(retained.payload_table_entry_count ==
	      direct_gate_payload_count + nested_projector_dependency_count);
	CHECK(stats.payload_table_entry_count == retained.payload_table_entry_count);
	CHECK(stats.payload_descriptor_evidence_count ==
	      retained.payload_table_entry_count);

	CHECK(stats.unique_unitary_payload_count == 1U);
	CHECK(stats.unique_unitary_payload_bytes == unitary->bytes());
	CHECK(stats.unique_isometry_payload_count == 1U);
	CHECK(stats.unique_isometry_payload_bytes == isometry->bytes());
	CHECK(stats.unique_diagonal_payload_count == 1U);
	CHECK(stats.unique_diagonal_payload_bytes == diagonal->bytes());
	CHECK(stats.unique_pauli_payload_count == 1U);
	CHECK(stats.unique_pauli_payload_bytes == pauli->bytes());
	CHECK(stats.unique_dense_projector_payload_count == 1U);
	CHECK(stats.unique_dense_projector_payload_bytes == dense->bytes());
	CHECK(stats.unique_projector_payload_count == 3U);
	CHECK(stats.unique_projector_payload_bytes == sizeof(std::size_t));
	CHECK(stats.total_unique_payload_bytes ==
	      unitary->bytes() + isometry->bytes() + diagonal->bytes() +
	          pauli->bytes() + dense->bytes() + sizeof(std::size_t));
	CHECK(stats.complete);
	CHECK_FALSE(stats.overflow);
}

TEST_CASE("Independent equal numerical handles have one exact content identity",
          "[circuit][stats][payload][content-identity]") {
	auto const first = identity_unitary();
	auto const second = identity_unitary();
	REQUIRE(first.get() != second.get());

	auto frozen = freeze(sequence(gate(DenseUnitary{{Qubit{0U}}, first}),
	                              gate(DenseUnitary{{Qubit{0U}}, second})),
	                     RegisterShape{1U});
	REQUIRE(frozen);

	auto const stats = storage_stats(*frozen);
	CHECK(stats.unique_unitary_payload_count == 1U);
	CHECK(stats.unique_unitary_payload_bytes == first->bytes());
}

TEST_CASE("Copies aliases and wrappers preserve identity-deduplicated backing",
          "[circuit][stats][identity]") {
	auto const unitary = identity_unitary();
	auto base = freeze(sequence(gate(DenseUnitary{{Qubit{0U}}, unitary}),
	                            gate(DenseUnitary{{Qubit{0U}}, unitary})),
	                   RegisterShape{1U});
	REQUIRE(base);
	auto const copied = *base;
	auto alias = freeze(*base, RegisterShape{8U});
	REQUIRE(alias);
	auto wrapper = freeze(adjoint(*base), RegisterShape{1U});
	REQUIRE(wrapper);

	auto const original_stats = storage_stats(*base);
	auto const copy_stats = storage_stats(copied);
	auto const alias_stats = storage_stats(*alias);
	auto const wrapper_stats = storage_stats(*wrapper);
	CHECK(copy_stats.total_unique_persistent_host_bytes ==
	      original_stats.total_unique_persistent_host_bytes);
	CHECK(alias_stats.total_unique_persistent_host_bytes ==
	      original_stats.total_unique_persistent_host_bytes);
	CHECK(alias_stats.unique_segment_count ==
	      original_stats.unique_segment_count);
	CHECK(wrapper_stats.unique_segment_count ==
	      original_stats.unique_segment_count + 1U);
	CHECK(wrapper_stats.unique_unitary_payload_count == 1U);
	CHECK(wrapper_stats.unique_unitary_payload_bytes == unitary->bytes());
	CHECK(wrapper_stats.total_unique_payload_bytes ==
	      original_stats.total_unique_payload_bytes);
	CHECK(wrapper_stats.logical_gate_count == original_stats.logical_gate_count);
}

TEST_CASE("Multi-root stats deduplicate storage shared across execution stages",
          "[circuit][stats][identity][multi-root]") {
	auto const unitary = identity_unitary();
	auto base =
			freeze(gate(DenseUnitary{{Qubit{0U}}, unitary}), RegisterShape{2U});
	REQUIRE(base);
	auto first = freeze(adjoint(*base), RegisterShape{2U});
	REQUIRE(first);
	auto second = freeze(control(*base, controls({Control{Qubit{1U}, true}})),
	                     RegisterShape{2U});
	REQUIRE(second);

	auto const roots = std::array{*first, *second};
	auto const aggregate = storage_stats(std::span<UnitaryCircuit const>{roots});
	auto const first_stats = storage_stats(*first);
	auto const second_stats = storage_stats(*second);

	CHECK(aggregate.unique_segment_count == 3U);
	CHECK(aggregate.unique_unitary_payload_count == 1U);
	CHECK(aggregate.unique_unitary_payload_bytes == unitary->bytes());
	CHECK(aggregate.logical_gate_count == 2U);
	CHECK(aggregate.total_unique_persistent_host_bytes <
	      first_stats.total_unique_persistent_host_bytes +
	          second_stats.total_unique_persistent_host_bytes);
	CHECK(aggregate.complete);
	CHECK_FALSE(aggregate.overflow);
}

TEST_CASE(
		"Physical closure includes retained storage outside the selected root",
		"[circuit][stats][closure]") {
	auto selected = testing::make_selected_subroot_circuit();
	auto const stats = storage_stats(selected);
	auto const retained = testing::inspect_retained_storage(selected);
	check_physical_fields(stats, retained);
	CHECK(stats.unique_segment_count == 1U);
	CHECK(stats.unique_physical_node_count == 3U);
	CHECK(stats.edge_count == 2U);
	CHECK(stats.logical_gate_count == 1U);
	CHECK(logical_gate_count(selected) == 1U);
	CHECK(stats.complete);
}

TEST_CASE(
		"Matrix backing is constant while scalar and logical counts are linear",
		"[circuit][stats][linear]") {
	auto const unitary = identity_unitary();
	for (auto const degree :
	     std::array<std::size_t, 5>{1U, 16U, 64U, 128U, 8105U}) {
		auto rounds = std::vector<decltype(sequence(
				gate(RotateX{Qubit{0U}, Radians{0.0}}),
				gate(DenseUnitary{{Qubit{0U}}, unitary})))>{};
		rounds.reserve(degree);
		for (std::size_t index = 0; index < degree; ++index) {
			rounds.push_back(sequence(
					gate(RotateX{Qubit{0U}, Radians{static_cast<double>(index)}}),
					gate(DenseUnitary{{Qubit{0U}}, unitary})));
		}
		auto frozen = freeze(sequence(std::move(rounds)), RegisterShape{1U});
		REQUIRE(frozen);
		auto const stats = storage_stats(*frozen);
		CHECK(stats.scalar_count == degree);
		CHECK(stats.payload_index_count == degree);
		CHECK(stats.logical_gate_count == 2U * degree);
		CHECK(stats.unique_unitary_payload_count == 1U);
		CHECK(stats.unique_unitary_payload_bytes == unitary->bytes());
		CHECK(stats.complete);
	}
}

TEST_CASE("Degree-100 model shares one payload across 201 oracle occurrences",
          "[circuit][stats][identity][model]") {
	constexpr auto kibibyte = std::uint64_t{1024U};
	constexpr auto mebibyte = kibibyte * kibibyte;
	constexpr auto gibibyte = mebibyte * kibibyte;
	constexpr auto expanded_occurrences = std::uint64_t{201U};
	constexpr auto block_encoding_dimension = std::uint64_t{2048U};
	constexpr auto complex_bytes = sizeof(std::complex<double>);
	constexpr auto uint64_max = std::numeric_limits<std::uint64_t>::max();
	static_assert(block_encoding_dimension <=
	              uint64_max / block_encoding_dimension);
	constexpr auto block_encoding_entries =
			block_encoding_dimension * block_encoding_dimension;
	static_assert(complex_bytes <= uint64_max / block_encoding_entries);
	constexpr auto unique_model_bytes = block_encoding_entries * complex_bytes;
	static_assert(expanded_occurrences <= uint64_max / unique_model_bytes);
	static_assert(unique_model_bytes == 64U * mebibyte);
	static_assert(expanded_occurrences * unique_model_bytes ==
	              12U * gibibyte + 576U * mebibyte);

	auto const unitary = identity_unitary();
	auto occurrences =
			std::vector<decltype(gate(DenseUnitary{{Qubit{0U}}, unitary}))>{};
	constexpr auto fixture_occurrences = std::size_t{201U};
	static_assert(fixture_occurrences == expanded_occurrences);
	occurrences.reserve(fixture_occurrences);
	for (std::size_t index = 0U; index < fixture_occurrences; ++index) {
		occurrences.push_back(gate(DenseUnitary{{Qubit{0U}}, unitary}));
	}

	auto frozen = freeze(sequence(std::move(occurrences)), RegisterShape{1U});
	REQUIRE(frozen);
	auto const stats = storage_stats(*frozen);
	CHECK(stats.logical_gate_count == fixture_occurrences);
	CHECK(stats.payload_index_count == fixture_occurrences);
	CHECK(stats.unique_unitary_payload_count == 1U);
	CHECK(stats.unique_unitary_payload_bytes == unitary->bytes());
	CHECK(stats.complete);
	CHECK_FALSE(stats.overflow);
}

TEST_CASE("Synthetic limits saturate affected fields and certify overflow",
          "[circuit][stats][overflow]") {
	auto frozen =
			freeze(sequence(gate(PauliX{Qubit{0U}}), gate(PauliZ{Qubit{0U}})),
	           RegisterShape{1U});
	REQUIRE(frozen);

	SECTION("logical occurrence addition") {
		auto limits = testing::StatsCheckedLimits{};
		limits.logical_gate_limit = 1U;
		auto const scoped = testing::ScopedStatsCheckedLimits{limits};
		auto const stats = storage_stats(*frozen);
		CHECK(stats.logical_gate_count == std::numeric_limits<std::size_t>::max());
		CHECK(logical_gate_count(*frozen) ==
		      std::numeric_limits<std::size_t>::max());
		CHECK(stats.overflow);
		CHECK_FALSE(stats.complete);
	}

	SECTION("physical counts and capacity multiplication") {
		auto limits = testing::StatsCheckedLimits{};
		limits.count_limit = 0U;
		limits.byte_limit = 0U;
		auto const scoped = testing::ScopedStatsCheckedLimits{limits};
		auto const stats = storage_stats(*frozen);
		CHECK(stats.unique_segment_count ==
		      std::numeric_limits<std::size_t>::max());
		CHECK(stats.unique_physical_node_count ==
		      std::numeric_limits<std::size_t>::max());
		CHECK(stats.physical_node_bytes == std::numeric_limits<std::size_t>::max());
		CHECK(stats.graph_capacity_bytes ==
		      std::numeric_limits<std::size_t>::max());
		CHECK(stats.total_unique_persistent_host_bytes ==
		      std::numeric_limits<std::size_t>::max());
		CHECK(stats.overflow);
		CHECK_FALSE(stats.complete);
	}
}

TEST_CASE("Logical counts distinguish exact SIZE_MAX from saturation",
          "[circuit][stats][overflow][boundary]") {
	auto powers = std::vector<UnitaryCircuit>{};
	powers.reserve(std::numeric_limits<std::size_t>::digits);
	auto current = freeze(gate(PauliX{Qubit{0U}}), RegisterShape{1U});
	REQUIRE(current);
	for (std::size_t bit = 0; bit < std::numeric_limits<std::size_t>::digits;
	     ++bit) {
		powers.push_back(*current);
		if (bit + 1U == std::numeric_limits<std::size_t>::digits) {
			continue;
		}
		auto doubled = freeze(sequence(*current, *current), RegisterShape{1U});
		REQUIRE(doubled);
		current = std::move(doubled);
	}

	auto exact = freeze(sequence(std::move(powers)), RegisterShape{1U});
	REQUIRE(exact);
	auto const maximum = std::numeric_limits<std::size_t>::max();
	CHECK(logical_gate_count(*exact) == maximum);
	auto const exact_stats = storage_stats(*exact);
	CHECK(exact_stats.logical_gate_count == maximum);
	CHECK_FALSE(exact_stats.overflow);
	CHECK(exact_stats.complete);

	auto saturated =
			freeze(sequence(*exact, gate(PauliZ{Qubit{0U}})), RegisterShape{1U});
	REQUIRE(saturated);
	CHECK(logical_gate_count(*saturated) == maximum);
	auto const saturated_stats = storage_stats(*saturated);
	CHECK(saturated_stats.logical_gate_count == maximum);
	CHECK(saturated_stats.overflow);
	CHECK_FALSE(saturated_stats.complete);
}

TEST_CASE("Generic stats additions distinguish exact SIZE_MAX from saturation",
          "[circuit][stats][overflow][checked-add]") {
	auto const maximum = std::numeric_limits<std::size_t>::max();
	auto const exact = testing::probe_checked_stats_add(maximum, 0U);
	CHECK(exact.count_value == maximum);
	CHECK(exact.byte_value == maximum);
	CHECK_FALSE(exact.overflow);
	CHECK(exact.complete);

	auto const saturated = testing::probe_checked_stats_add(maximum, 1U);
	CHECK(saturated.count_value == maximum);
	CHECK(saturated.byte_value == maximum);
	CHECK(saturated.overflow);
	CHECK_FALSE(saturated.complete);

	auto const per_field = testing::probe_checked_stats_add(maximum, 1U, 0U, 1U);
	CHECK(per_field.count_value == maximum);
	CHECK(per_field.byte_value == 1U);
	CHECK(per_field.overflow);
	CHECK_FALSE(per_field.complete);
}

TEST_CASE(
		"Memoized logical counting saturates a doubling DAG without expansion",
		"[circuit][stats][overflow][deep]") {
	constexpr std::size_t depth = std::numeric_limits<std::size_t>::digits;
	auto current = freeze(gate(PauliX{Qubit{0U}}), RegisterShape{1U});
	REQUIRE(current);
	for (std::size_t level = 0; level < depth; ++level) {
		auto next = freeze(sequence(*current, *current), RegisterShape{1U});
		if (!next) {
			FAIL("doubling DAG construction failed");
		}
		current = std::move(next);
	}

	CHECK(logical_gate_count(*current) ==
	      std::numeric_limits<std::size_t>::max());
	auto const stats = storage_stats(*current);
	CHECK(stats.logical_gate_count == std::numeric_limits<std::size_t>::max());
	CHECK(stats.unique_segment_count == depth + 1U);
	CHECK(stats.unique_physical_node_count == depth + 1U);
	CHECK(stats.import_handle_count == depth);
	CHECK(stats.overflow);
	CHECK_FALSE(stats.complete);
}

TEST_CASE(
		"Malformed references and local cycles are incomplete without overflow",
		"[circuit][stats][malformed]") {
	SECTION("invalid local node reference") {
		auto malformed = testing::make_invalid_reference_circuit();
		auto const stats = storage_stats(malformed);
		CHECK_FALSE(stats.complete);
		CHECK_FALSE(stats.overflow);
		CHECK(stats.logical_gate_count == 0U);
		CHECK(logical_gate_count(malformed) == 0U);
	}

	SECTION("local non-owning self edge") {
		auto cyclic = testing::make_local_cycle_circuit();
		auto const stats = storage_stats(cyclic);
		CHECK_FALSE(stats.complete);
		CHECK_FALSE(stats.overflow);
		CHECK(stats.logical_gate_count == 0U);
		CHECK(logical_gate_count(cyclic) == 0U);
	}
}

}  // namespace
