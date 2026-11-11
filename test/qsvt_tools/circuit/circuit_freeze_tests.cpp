#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc2y-extensions"
#endif

#include <circuit/circuit.hpp>
#include <circuit/freeze.hpp>
#include <circuit/inspection.hpp>
#include <circuit/recording.hpp>

#include "freeze_inspector.hpp"

#include <algorithm>
#include <array>
#include <barrier>
#include <boost/mp11/list.hpp>
#include <catch2/catch_test_macros.hpp>
#include <concepts>
#include <cstdint>
#include <Eigen/Core>
#include <initializer_list>
#include <limits>
#include <ranges>
#include <span>
#include <thread>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace {

using namespace qsvt_tools::circuit;
using namespace qsvt_tools::gates;
namespace testing = qsvt_tools::circuit::detail::testing;
using FrozenNodeKind = qsvt_tools::circuit::detail::NodeKind;

template <class... T>
struct alternate_list {};

template <class Caps>
concept can_form_circuit = requires { typename Circuit<Caps>; };

template <class T>
concept exposes_graph = requires(T const& value) { value.graph(); };

auto make_controls(std::initializer_list<Control> values) -> Controls {
	auto const storage = std::vector<Control>{values};
	return Controls::make(storage).value();
}

auto identity_unitary() -> UnitaryHandle {
	return make_unitary(Eigen::Matrix2cd::Identity()).value();
}

auto context(FreezeError const& error) -> std::span<std::int64_t const> {
	return {error.context.data(), error.context_size};
}

TEST_CASE("Circuit capabilities are exact unique compatible type lists",
          "[circuit][freeze]") {
	using duplicate =
			boost::mp11::mp_list<adjoint_capability, adjoint_capability>;
	using strengthened = boost::mp11::mp_list<adjoint_capability, int>;
	using alternate = alternate_list<control_capability, shift_capability>;

	STATIC_REQUIRE(can_form_circuit<unitary_capabilities>);
	STATIC_REQUIRE(can_form_circuit<alternate>);
	STATIC_REQUIRE_FALSE(can_form_circuit<duplicate>);
	STATIC_REQUIRE_FALSE(can_form_circuit<strengthened>);
	STATIC_REQUIRE_FALSE(can_form_circuit<int>);
	STATIC_REQUIRE(std::is_final_v<UnitaryCircuit>);
	STATIC_REQUIRE_FALSE(std::is_default_constructible_v<UnitaryCircuit>);
	STATIC_REQUIRE(std::is_nothrow_copy_constructible_v<UnitaryCircuit>);
	STATIC_REQUIRE(std::is_nothrow_move_constructible_v<UnitaryCircuit>);
	STATIC_REQUIRE_FALSE(exposes_graph<UnitaryCircuit>);
	STATIC_REQUIRE(
			std::same_as<typename expression_traits<UnitaryCircuit>::category,
	                 qsvt_tools::circuit::detail::frozen_expression_category>);
	STATIC_REQUIRE(
			std::is_trivially_copyable_v<qsvt_tools::circuit::detail::NodeRecord>);
	STATIC_REQUIRE(
			std::same_as<
					qsvt_tools::circuit::detail::PayloadValue,
					std::variant<UnitaryHandle, IsometryHandle, DiagonalHandle,
	                     PauliHandle, DenseProjectorHandle, ProjectorHandle>>);
}

TEST_CASE("Freeze builds empty and single-gate opaque circuits",
          "[circuit][freeze]") {
	auto empty = freeze(sequence(), RegisterShape{3U});
	REQUIRE(empty);
	CHECK(empty->shape() == RegisterShape{3U});
	CHECK(empty->empty());
	auto const empty_snapshot = testing::inspect(*empty);
	CHECK(empty_snapshot.planned_nodes == 1U);
	CHECK(empty_snapshot.node_reserve_calls == 1U);
	CHECK(empty_snapshot.import_reserve_calls == 1U);
	for (auto const& pool : empty_snapshot.pools) {
		CHECK(pool.planned == 0U);
		CHECK(pool.emitted == 0U);
		CHECK(pool.reserve_calls == 1U);
	}

	auto single = freeze(gate(PauliX{Qubit{1U}}), RegisterShape{3U});
	REQUIRE(single);
	CHECK(single->shape() == RegisterShape{3U});
	CHECK_FALSE(single->empty());
	STATIC_REQUIRE(
			std::same_as<typename decltype(single)::value_type, UnitaryCircuit>);
}

TEST_CASE("Freeze preserves an exact weakened capability container",
          "[circuit][freeze]") {
	using caps = alternate_list<control_capability, shift_capability>;
	auto expression = weaken<caps>(gate(PauliZ{Qubit{0U}}));
	auto frozen = freeze(std::move(expression), RegisterShape{1U});

	REQUIRE(frozen);
	STATIC_REQUIRE(
			std::same_as<typename decltype(frozen)::value_type, Circuit<caps>>);
	STATIC_REQUIRE(std::same_as<capabilities_t<Circuit<caps>>, caps>);
}

TEST_CASE(
		"Shared expression moves preserve both values for inspection and freeze",
		"[circuit][freeze][shared-move]") {
	auto source = share(gate(PauliX{Qubit{1U}}));
	auto const* identity = source.identity();
	REQUIRE(identity != nullptr);
	auto check_values = [&](auto const& destination) {
		// Check before dereferencing or freezing so the regression fails safely.
		REQUIRE(source.identity() == identity);
		REQUIRE(destination.identity() == identity);
		CHECK(source.expression().value().targets().front() == Qubit{1U});
		CHECK(destination.expression().value().targets().front() == Qubit{1U});
		for (auto const* expression :
		     std::array<decltype(source) const*, 2U>{&source, &destination}) {
			auto frozen = freeze(*expression, RegisterShape{2U});
			REQUIRE(frozen);
			CHECK_FALSE(frozen->empty());
			CHECK(required_qubits(*frozen) == 2U);
		}
		CHECK(source.identity() == identity);
		CHECK(destination.identity() == identity);
	};
	SECTION("move construction") {
		auto destination = decltype(source){std::move(source)};
		check_values(destination);
		check_values(destination);
	}
	SECTION("move assignment replaces a distinct existing expression") {
		auto destination = share(gate(PauliX{Qubit{0U}}));
		REQUIRE(destination.identity() != identity);
		destination = std::move(source);
		check_values(destination);
		check_values(destination);
	}
	SECTION("self-move assignment") {
		auto& alias = source;
		source = std::move(alias);
		check_values(source);
	}
	SECTION("copy construction and assignment retain shared identity") {
		auto copied = source;
		check_values(copied);
		auto assigned = share(gate(PauliX{Qubit{0U}}));
		assigned = source;
		check_values(assigned);
	}
}

TEST_CASE("Moved nested shared expressions retain their inner expression",
          "[circuit][freeze][shared-move]") {
	auto leaf = share(gate(PauliX{Qubit{0U}}));
	auto const* leaf_identity = leaf.identity();
	auto source = share(sequence(leaf, shift(leaf, QubitOffset{1})));
	auto const* identity = source.identity();
	auto destination = decltype(source){std::move(source)};
	REQUIRE(source.identity() == identity);
	REQUIRE(destination.identity() == identity);
	REQUIRE(leaf.identity() == leaf_identity);
	for (auto const* expression :
	     std::array<decltype(source) const*, 2U>{&source, &destination}) {
		CHECK(std::get<0>(expression->expression().expressions()).identity() ==
		      leaf_identity);
		auto frozen = freeze(*expression, RegisterShape{2U});
		REQUIRE(frozen);
		auto recording = record(*frozen);
		REQUIRE(recording);
		REQUIRE(recording->instructions().size() == 2U);
		CHECK(recording->instructions()[0].gate == "pauli_x");
		CHECK(recording->instructions()[0].targets == std::vector{Qubit{0U}});
		CHECK(recording->instructions()[1].gate == "pauli_x");
		CHECK(recording->instructions()[1].targets == std::vector{Qubit{1U}});
	}
}

TEST_CASE("Canonical freeze removes identities in local topological order",
          "[circuit][canonical]") {
	auto expression = sequence(
			gate(PauliX{Qubit{0U}}), adjoint(gate(RotateX{Qubit{1U}, Radians{0.25}})),
			shift(gate(PauliZ{Qubit{2U}}), QubitOffset{0}),
			control(gate(Hadamard{Qubit{0U}}), make_controls({})));
	auto frozen = freeze(std::move(expression), RegisterShape{3U});
	REQUIRE(frozen);

	auto const snapshot = testing::inspect(*frozen);
	CHECK(snapshot.root_node == 5U);
	CHECK(snapshot.planned_nodes == 6U);
	CHECK(snapshot.emitted_nodes == 6U);
	REQUIRE(snapshot.nodes.size() == 6U);
	CHECK(snapshot.nodes[0].kind == FrozenNodeKind::gate);
	CHECK(snapshot.nodes[1].kind == FrozenNodeKind::gate);
	CHECK(snapshot.nodes[2].kind == FrozenNodeKind::adjoint);
	CHECK(snapshot.nodes[3].kind == FrozenNodeKind::gate);
	CHECK(snapshot.nodes[4].kind == FrozenNodeKind::gate);
	CHECK(snapshot.nodes[5].kind == FrozenNodeKind::sequence);

	for (auto const& node : snapshot.nodes) {
		for (auto const reference : node.references) {
			if (reference.segment == 0U) {
				CHECK(reference.node < node.id);
			}
		}
	}
	REQUIRE(snapshot.nodes.back().references.size() == 4U);
	CHECK(snapshot.nodes.back().references[0].node == 0U);
	CHECK(snapshot.nodes.back().references[1].node == 2U);
	CHECK(snapshot.nodes.back().references[2].node == 3U);
	CHECK(snapshot.nodes.back().references[3].node == 4U);
}

TEST_CASE("Empty normalization leaves no unreachable physical empty node",
          "[circuit][freeze]") {
	auto frozen =
			freeze(sequence(sequence(), gate(PauliX{Qubit{0U}})), RegisterShape{1U});
	REQUIRE(frozen);
	auto const snapshot = testing::inspect(*frozen);

	CHECK(snapshot.planned_nodes == 1U);
	REQUIRE(snapshot.nodes.size() == 1U);
	CHECK(snapshot.nodes[0].kind == FrozenNodeKind::gate);
	CHECK(std::ranges::none_of(snapshot.nodes, [](auto const& node) {
		return node.kind == FrozenNodeKind::empty;
	}));
}

TEST_CASE("Canonical freeze rewrites local sequences adjoints and shifts",
          "[circuit][canonical]") {
	SECTION("empty and singleton sequences disappear") {
		auto frozen = freeze(
				sequence(sequence(), sequence(sequence(gate(PauliX{Qubit{0U}})))),
				RegisterShape{1U});
		REQUIRE(frozen);
		auto const snapshot = testing::inspect(*frozen);
		REQUIRE(snapshot.nodes.size() == 1U);
		CHECK(snapshot.nodes.front().kind == FrozenNodeKind::gate);
	}

	SECTION("unshared nested local sequences flatten") {
		auto frozen = freeze(sequence(gate(PauliX{Qubit{0U}}),
		                              sequence(gate(PauliY{Qubit{0U}}),
		                                       sequence(gate(PauliZ{Qubit{0U}})))),
		                     RegisterShape{1U});
		REQUIRE(frozen);
		auto const snapshot = testing::inspect(*frozen);
		REQUIRE(snapshot.nodes.size() == 4U);
		CHECK(snapshot.nodes.back().kind == FrozenNodeKind::sequence);
		CHECK(
				snapshot.nodes.back().references ==
				std::vector<testing::ReferenceSnapshot>{{0U, 0U}, {0U, 1U}, {0U, 2U}});
	}

	SECTION("double adjoints cancel but adjoint of sequence stays structural") {
		auto cancelled =
				freeze(adjoint(adjoint(gate(RotateX{Qubit{0U}, Radians{0.25}}))),
		           RegisterShape{1U});
		REQUIRE(cancelled);
		CHECK(testing::inspect(*cancelled).nodes.size() == 1U);

		auto retained = freeze(
				adjoint(sequence(gate(PauliX{Qubit{0U}}), gate(PauliY{Qubit{0U}}))),
				RegisterShape{1U});
		REQUIRE(retained);
		auto const snapshot = testing::inspect(*retained);
		REQUIRE(snapshot.nodes.size() == 4U);
		CHECK(snapshot.nodes[2].kind == FrozenNodeKind::sequence);
		CHECK(snapshot.nodes[3].kind == FrozenNodeKind::adjoint);
		CHECK(snapshot.nodes[3].references ==
		      std::vector<testing::ReferenceSnapshot>{{0U, 2U}});
	}

	SECTION("zero and cancelling shifts disappear") {
		auto frozen = freeze(
				shift(shift(gate(PauliX{Qubit{0U}}), QubitOffset{-1}), QubitOffset{1}),
				RegisterShape{1U});
		REQUIRE(frozen);
		auto const snapshot = testing::inspect(*frozen);
		REQUIRE(snapshot.nodes.size() == 1U);
		CHECK(snapshot.nodes.front().kind == FrozenNodeKind::gate);
	}

	SECTION("net shifts retain a signed 64-bit canonical offset") {
		constexpr auto int32_max = std::numeric_limits<std::int32_t>::max();
		constexpr auto wide_offset = static_cast<std::int64_t>(int32_max) + 1;
		auto wide =
				freeze(shift(shift(gate(PauliX{Qubit{0U}}), QubitOffset{int32_max}),
		                 QubitOffset{1}),
		           RegisterShape{std::numeric_limits<std::uint32_t>::max()});
		REQUIRE(wide);
		auto const wide_snapshot = testing::inspect(*wide);
		REQUIRE(wide_snapshot.nodes.size() == 2U);
		CHECK(wide_snapshot.nodes.back().kind == FrozenNodeKind::shift);
		CHECK(wide_snapshot.nodes.back().offset == wide_offset);

		auto cancelled_intermediate = freeze(
				shift(shift(shift(gate(PauliX{Qubit{0U}}), QubitOffset{int32_max}),
		                QubitOffset{1}),
		          QubitOffset{-int32_max}),
				RegisterShape{2U});
		REQUIRE(cancelled_intermediate);
		auto const cancelled_snapshot = testing::inspect(*cancelled_intermediate);
		REQUIRE(cancelled_snapshot.nodes.size() == 2U);
		CHECK(cancelled_snapshot.nodes.back().kind == FrozenNodeKind::shift);
		CHECK(cancelled_snapshot.nodes.back().offset == 1);
	}
}

TEST_CASE("Canonical controls preserve states and resolved diagnostics",
          "[circuit][canonical]") {
	SECTION("empty controls disappear") {
		auto frozen =
				freeze(control(control(gate(PauliX{Qubit{0U}}), make_controls({})),
		                   make_controls({})),
		           RegisterShape{1U});
		REQUIRE(frozen);
		auto const snapshot = testing::inspect(*frozen);
		REQUIRE(snapshot.nodes.size() == 1U);
		CHECK(snapshot.nodes.front().kind == FrozenNodeKind::gate);
	}

	SECTION("direct unshared nested controls merge by qubit and state") {
		auto frozen =
				freeze(control(control(gate(PauliX{Qubit{0U}}),
		                           make_controls({Control{Qubit{2U}, true},
		                                          Control{Qubit{3U}, false}})),
		                   make_controls({Control{Qubit{1U}, false},
		                                  Control{Qubit{2U}, true}})),
		           RegisterShape{4U});
		REQUIRE(frozen);
		auto const snapshot = testing::inspect(*frozen);
		REQUIRE(snapshot.nodes.size() == 2U);
		CHECK(snapshot.nodes.back().kind == FrozenNodeKind::control);
		CHECK(snapshot.nodes.back().controls ==
		      std::vector<Control>{Control{Qubit{1U}, false},
		                           Control{Qubit{2U}, true},
		                           Control{Qubit{3U}, false}});
	}

	SECTION("shifted conflicts report the resolved qubit") {
		auto frozen =
				freeze(shift(control(control(gate(PauliX{Qubit{0U}}),
		                                 make_controls({Control{Qubit{1U}, true}})),
		                         make_controls({Control{Qubit{1U}, false}})),
		                 QubitOffset{2}),
		           RegisterShape{4U});
		REQUIRE_FALSE(frozen);
		CHECK(frozen.error().code == FreezeErrorCode::conflicting_control);
		CHECK(std::ranges::equal(context(frozen.error()),
		                         std::array<std::int64_t, 1>{3}));
	}

	SECTION("shifted overlap reports the resolved qubit") {
		auto frozen =
				freeze(shift(control(gate(PauliX{Qubit{1U}}),
		                         make_controls({Control{Qubit{1U}, false}})),
		                 QubitOffset{2}),
		           RegisterShape{4U});
		REQUIRE_FALSE(frozen);
		CHECK(frozen.error().code == FreezeErrorCode::control_target_overlap);
		CHECK(std::ranges::equal(context(frozen.error()),
		                         std::array<std::int64_t, 1>{3}));
	}

	SECTION("shifted bounds failures report resolved control coordinates") {
		auto frozen =
				freeze(shift(control(gate(PauliX{Qubit{0U}}),
		                         make_controls({Control{Qubit{2U}, true}})),
		                 QubitOffset{2}),
		           RegisterShape{4U});
		REQUIRE_FALSE(frozen);
		CHECK(frozen.error().code == FreezeErrorCode::qubit_out_of_register);
		CHECK(std::ranges::equal(context(frozen.error()),
		                         std::array<std::int64_t, 2>{4, 4}));
	}
}

TEST_CASE("Canonical rewriting respects explicit share and import barriers",
          "[circuit][canonical]") {
	SECTION("a noncanonical shared expression canonicalizes before memoization") {
		auto shared = share(
				sequence(sequence(),
		             sequence(adjoint(adjoint(gate(PauliX{Qubit{0U}}))),
		                      shift(shift(gate(PauliY{Qubit{0U}}), QubitOffset{1}),
		                            QubitOffset{-1}))));
		auto frozen = freeze(sequence(shared, shared), RegisterShape{1U});
		REQUIRE(frozen);
		auto const snapshot = testing::inspect(*frozen);

		REQUIRE(snapshot.nodes.size() == 4U);
		CHECK(snapshot.nodes[0].kind == FrozenNodeKind::gate);
		CHECK(snapshot.nodes[1].kind == FrozenNodeKind::gate);
		CHECK(snapshot.nodes[2].kind == FrozenNodeKind::sequence);
		CHECK(snapshot.nodes[2].references ==
		      std::vector<testing::ReferenceSnapshot>{{0U, 0U}, {0U, 1U}});
		CHECK(snapshot.nodes[3].kind == FrozenNodeKind::sequence);
		CHECK(snapshot.nodes[3].references ==
		      std::vector<testing::ReferenceSnapshot>{{0U, 2U}, {0U, 2U}});
		CHECK(std::ranges::none_of(snapshot.nodes, [](auto const& node) {
			return node.kind == FrozenNodeKind::empty ||
			       node.kind == FrozenNodeKind::adjoint ||
			       node.kind == FrozenNodeKind::shift;
		}));
	}

	SECTION("shared sequence roots remain physical memoization barriers") {
		auto shared =
				share(sequence(gate(PauliX{Qubit{0U}}), gate(PauliY{Qubit{0U}})));
		auto frozen =
				freeze(sequence(sequence(shared, gate(PauliZ{Qubit{0U}})), shared),
		           RegisterShape{1U});
		REQUIRE(frozen);
		auto const snapshot = testing::inspect(*frozen);
		REQUIRE(snapshot.nodes.size() == 5U);
		CHECK(snapshot.nodes[2].kind == FrozenNodeKind::sequence);
		CHECK(snapshot.nodes.back().kind == FrozenNodeKind::sequence);
		CHECK(
				snapshot.nodes.back().references ==
				std::vector<testing::ReferenceSnapshot>{{0U, 2U}, {0U, 3U}, {0U, 2U}});
	}

	SECTION("shared control roots do not merge with their consumers") {
		auto shared = share(control(gate(PauliX{Qubit{0U}}),
		                            make_controls({Control{Qubit{1U}, true}})));
		auto frozen =
				freeze(control(shared, make_controls({Control{Qubit{2U}, false}})),
		           RegisterShape{3U});
		REQUIRE(frozen);
		auto const snapshot = testing::inspect(*frozen);
		REQUIRE(snapshot.nodes.size() == 3U);
		CHECK(snapshot.nodes[1].kind == FrozenNodeKind::control);
		CHECK(snapshot.nodes[2].kind == FrozenNodeKind::control);
		CHECK(snapshot.nodes[1].controls ==
		      std::vector<Control>{Control{Qubit{1U}, true}});
		CHECK(snapshot.nodes[2].controls ==
		      std::vector<Control>{Control{Qubit{2U}, false}});
	}

	SECTION("imported roots stay opaque while local sequences flatten") {
		auto base =
				freeze(sequence(gate(PauliX{Qubit{0U}}), gate(PauliY{Qubit{0U}})),
		           RegisterShape{1U});
		REQUIRE(base);
		auto frozen = freeze(sequence(sequence(*base, gate(PauliZ{Qubit{0U}}))),
		                     RegisterShape{1U});
		REQUIRE(frozen);
		auto const snapshot = testing::inspect(*frozen);
		CHECK(snapshot.planned_imports == 1U);
		REQUIRE(snapshot.nodes.size() == 2U);
		CHECK(snapshot.nodes.back().kind == FrozenNodeKind::sequence);
		CHECK(snapshot.nodes.back().references ==
		      std::vector<testing::ReferenceSnapshot>{{1U, 2U}, {0U, 0U}});
	}
}

TEST_CASE("Copied shares plan one large subtree and retain repeated edges",
          "[circuit][freeze]") {
	using round = GateExpr<PauliX>;
	auto rounds = std::vector<round>(128U, gate(PauliX{Qubit{0U}}));
	auto shared = share(sequence(std::move(rounds)));
	auto frozen = freeze(sequence(shared, shared), RegisterShape{1U});
	REQUIRE(frozen);
	auto const snapshot = testing::inspect(*frozen);

	CHECK(snapshot.planned_nodes == 130U);
	CHECK(snapshot.emitted_nodes == 130U);
	REQUIRE(snapshot.nodes.back().references.size() == 2U);
	CHECK(snapshot.nodes.back().references[0] ==
	      snapshot.nodes.back().references[1]);
	CHECK(snapshot.nodes.back().references[0].node == 128U);
}

TEST_CASE("High-degree freeze retains no summaries in topology children",
          "[circuit][freeze][summary_storage][degree8105]") {
	constexpr auto degree = std::size_t{8105U};
	using Round = GateExpr<PauliX>;
	auto rounds = std::vector<Round>(degree, gate(PauliX{Qubit{0U}}));
	auto frozen = freeze(sequence(std::move(rounds)), RegisterShape{1U});
	REQUIRE(frozen);
	auto const snapshot = testing::inspect(*frozen);
	REQUIRE(snapshot.nodes.size() == degree + 1U);
	CHECK(snapshot.nodes.back().references.size() == degree);

	auto const stats = testing::freeze_planner_summary_stats();
	CHECK(stats.topology_child_references == degree);
	CHECK(stats.topology_children_with_summaries == 0U);
	CHECK(stats.topology_child_summary_traces == 0U);
	CHECK(stats.sequence_summary_trace_high_water <= 4U);
	CHECK(stats.sequence_summary_trace_copy_work == 2U * degree);
	CHECK(stats.result_summary_trace_high_water == 2U);
	CHECK(stats.memo_summary_traces == 0U);
	CHECK(stats.retained_summary_trace_high_water <= 4U);
	CHECK(stats.retained_summary_traces_before_compaction == 2U);
}

TEST_CASE("Distinct-coordinate summary union performs linear trace-copy work",
          "[circuit][freeze][summary_storage][scaling]") {
	constexpr auto degree = std::size_t{2048U};
	using Round = GateExpr<PauliX>;
	auto rounds = std::vector<Round>{};
	rounds.reserve(degree);
	for (auto index = std::size_t{}; index < degree; ++index) {
		rounds.push_back(gate(PauliX{Qubit{static_cast<std::uint32_t>(index)}}));
	}

	auto frozen = freeze(sequence(std::move(rounds)), RegisterShape{degree});
	REQUIRE(frozen);
	auto const storage = testing::freeze_planner_summary_stats();

	CHECK(storage.topology_child_references == degree);
	CHECK(storage.topology_children_with_summaries == 0U);
	CHECK(storage.topology_child_summary_traces == 0U);
	CHECK(storage.sequence_summary_trace_high_water == 2U * degree);
	CHECK(storage.sequence_summary_trace_copy_work == 2U * degree);
	CHECK(storage.result_summary_trace_high_water == 2U * degree);
	CHECK(storage.memo_summary_traces == 0U);
	CHECK(storage.retained_summary_trace_high_water == 2U * degree);
	CHECK(storage.retained_summary_traces_before_compaction == 2U * degree);
}

TEST_CASE("Nested high-degree rounds keep summary retention linear",
          "[circuit][freeze][summary_storage][nested][scaling]") {
	constexpr auto degree = std::size_t{2048U};
	auto round = sequence(
			adjoint(adjoint(control(gate(PauliX{Qubit{0U}}),
	                            make_controls({Control{Qubit{2U}, true}})))),
			shift(shift(gate(PauliY{Qubit{0U}}), QubitOffset{1}), QubitOffset{-1}));
	using Round = decltype(round);
	auto rounds = std::vector<Round>(degree, round);
	auto frozen = freeze(sequence(std::move(rounds)), RegisterShape{3U});
	REQUIRE(frozen);
	auto const storage = testing::freeze_planner_summary_stats();

	CHECK(storage.topology_child_references >= 2U * degree);
	CHECK(storage.topology_children_with_summaries == 0U);
	CHECK(storage.topology_child_summary_traces == 0U);
	CHECK(storage.sequence_summary_trace_high_water <= 12U);
	CHECK(storage.sequence_summary_trace_copy_work <= 10U * degree);
	CHECK(storage.result_summary_trace_high_water <= 4U);
	CHECK(storage.memo_summary_traces == 0U);
	CHECK(storage.retained_summary_trace_high_water <= 12U);
	CHECK(storage.retained_summary_traces_before_compaction == 3U);
}

TEST_CASE("Independent shares do not deduplicate physical nodes",
          "[circuit][freeze]") {
	auto first = share(gate(PauliX{Qubit{0U}}));
	auto second = share(gate(PauliX{Qubit{0U}}));
	auto frozen = freeze(sequence(first, second), RegisterShape{1U});
	REQUIRE(frozen);
	auto const snapshot = testing::inspect(*frozen);

	CHECK(snapshot.planned_nodes == 3U);
	REQUIRE(snapshot.nodes.back().references.size() == 2U);
	CHECK(snapshot.nodes.back().references[0].node == 0U);
	CHECK(snapshot.nodes.back().references[1].node == 1U);
}

TEST_CASE("Frozen handles copy, alias, shift, and import by segment identity",
          "[circuit][freeze]") {
	auto original = freeze(gate(PauliX{Qubit{2U}}), RegisterShape{3U});
	REQUIRE(original);
	auto same_shape = freeze(*original, RegisterShape{3U});
	auto alias = freeze(*original, RegisterShape{5U});
	REQUIRE(same_shape);
	REQUIRE(alias);
	auto const original_snapshot = testing::inspect(*original);
	auto const same_snapshot = testing::inspect(*same_shape);
	auto const alias_snapshot = testing::inspect(*alias);
	CHECK(same_snapshot.graph_identity == original_snapshot.graph_identity);
	CHECK(alias_snapshot.graph_identity != original_snapshot.graph_identity);
	CHECK(alias_snapshot.segment_identity == original_snapshot.segment_identity);
	auto incompatible_alias = freeze(*original, RegisterShape{2U});
	REQUIRE_FALSE(incompatible_alias);
	CHECK(incompatible_alias.error().code ==
	      FreezeErrorCode::qubit_out_of_register);
	CHECK(std::ranges::equal(context(incompatible_alias.error()),
	                         std::array<std::int64_t, 2>{2, 2}));

	auto shifted = freeze(shift(*original, QubitOffset{-2}), RegisterShape{1U});
	REQUIRE(shifted);
	auto const shifted_snapshot = testing::inspect(*shifted);
	CHECK(shifted_snapshot.planned_nodes == 1U);
	CHECK(shifted_snapshot.planned_imports == 1U);
	CHECK(shifted_snapshot.nodes.front().kind == FrozenNodeKind::shift);

	auto combined = freeze(sequence(*original, *alias), RegisterShape{5U});
	REQUIRE(combined);
	auto const combined_snapshot = testing::inspect(*combined);
	CHECK(combined_snapshot.planned_nodes == 1U);
	CHECK(combined_snapshot.planned_imports == 1U);
	CHECK(combined_snapshot.emitted_imports == 1U);
	REQUIRE(combined_snapshot.nodes.front().references.size() == 2U);
	CHECK(combined_snapshot.nodes.front().references[0].segment == 1U);
	CHECK(combined_snapshot.nodes.front().references[1].segment == 1U);

	auto invalid_repeated_root =
			freeze(sequence(shift(*original, QubitOffset{-2}),
	                    shift(*alias, QubitOffset{-3})),
	           RegisterShape{1U});
	REQUIRE_FALSE(invalid_repeated_root);
	CHECK(invalid_repeated_root.error().code == FreezeErrorCode::negative_shift);
	CHECK(invalid_repeated_root.error().path == ExpressionPath{{1U, 0U}});
	CHECK(std::ranges::equal(context(invalid_repeated_root.error()),
	                         std::array<std::int64_t, 2>{2, -3}));

	auto shared_import = freeze(share(*original), RegisterShape{3U});
	REQUIRE(shared_import);
	auto const shared_import_snapshot = testing::inspect(*shared_import);
	CHECK(shared_import_snapshot.graph_identity ==
	      original_snapshot.graph_identity);
	CHECK(shared_import_snapshot.segment_identity ==
	      original_snapshot.segment_identity);
}

TEST_CASE("Circuit rvalue operations are noexcept copy-like total values",
          "[circuit][canonical]") {
	STATIC_REQUIRE(std::is_nothrow_move_constructible_v<UnitaryCircuit>);
	STATIC_REQUIRE(std::is_nothrow_move_assignable_v<UnitaryCircuit>);

	auto source = freeze(gate(PauliX{Qubit{0U}}), RegisterShape{1U});
	REQUIRE(source);
	auto const graph_address = testing::inspect(*source).graph_identity;

	auto moved = UnitaryCircuit{std::move(*source)};
	CHECK(testing::has_graph(*source));
	CHECK(testing::inspect(moved).graph_identity == graph_address);
	CHECK(testing::inspect(*source).graph_identity == graph_address);

	auto destination = freeze(gate(PauliY{Qubit{0U}}), RegisterShape{1U});
	REQUIRE(destination);
	*destination = std::move(*source);
	CHECK(testing::has_graph(*source));
	CHECK(testing::inspect(*destination).graph_identity == graph_address);
	CHECK(testing::inspect(*source).graph_identity == graph_address);

	auto refrozen = freeze(*source, RegisterShape{1U});
	REQUIRE(refrozen);
	CHECK(testing::inspect(*refrozen).graph_identity == graph_address);
}

TEST_CASE("Arena pools reserve their planned capacity once",
          "[circuit][freeze]") {
	auto const payload = identity_unitary();
	auto expression = control(sequence(gate(DenseUnitary{{Qubit{0U}}, payload}),
	                                   gate(DenseUnitary{{Qubit{1U}}, payload}),
	                                   gate(RotateX{Qubit{0U}, Radians{0.5}})),
	                          make_controls({Control{Qubit{2U}, false}}));
	auto frozen = freeze(std::move(expression), RegisterShape{3U});
	REQUIRE(frozen);
	auto const snapshot = testing::inspect(*frozen);

	CHECK(snapshot.node_reserve_calls == 1U);
	CHECK(snapshot.import_reserve_calls == 1U);
	CHECK(snapshot.node_capacity >= snapshot.planned_nodes);
	CHECK(snapshot.import_capacity >= snapshot.planned_imports);
	CHECK(snapshot.emitted_nodes == snapshot.planned_nodes);
	CHECK(snapshot.emitted_imports == snapshot.planned_imports);
	for (auto const& pool : snapshot.pools) {
		CHECK(pool.reserve_calls == 1U);
		CHECK(pool.capacity >= pool.planned);
		CHECK(pool.emitted == pool.planned);
	}
	CHECK(snapshot.pools[0].planned == 3U);
	CHECK(snapshot.pools[1].planned == 3U);
	CHECK(snapshot.pools[2].planned == 1U);
	CHECK(snapshot.pools[3].planned == 1U);
	CHECK(snapshot.pools[4].planned == 2U);
	CHECK(snapshot.pools[5].planned == 1U);
}

TEST_CASE("Freeze payload table retains distinct admitted descriptors",
          "[circuit][freeze]") {
	auto const first = identity_unitary();
	auto const first_copy = first;
	auto const equal_but_distinct = identity_unitary();
	auto frozen =
			freeze(sequence(gate(DenseUnitary{{Qubit{0U}}, first}),
	                    gate(DenseUnitary{{Qubit{0U}}, first_copy}),
	                    gate(DenseUnitary{{Qubit{0U}}, equal_but_distinct})),
	           RegisterShape{1U});
	REQUIRE(frozen);
	auto const snapshot = testing::inspect(*frozen);
	CHECK(snapshot.pools[4].planned == 3U);
	CHECK(snapshot.pools[5].planned == 2U);
}

TEST_CASE("Freeze errors preserve deterministic paths and gate causes",
          "[circuit][freeze]") {
	auto out_of_register =
			freeze(sequence(gate(PauliX{Qubit{0U}}), gate(PauliZ{Qubit{3U}})),
	           RegisterShape{2U});
	REQUIRE_FALSE(out_of_register);
	CHECK(out_of_register.error().code == FreezeErrorCode::qubit_out_of_register);
	CHECK(out_of_register.error().path == ExpressionPath{{1U}});
	CHECK(out_of_register.error().gate == "pauli_z");
	CHECK_FALSE(out_of_register.error().cause);
	CHECK(std::ranges::equal(context(out_of_register.error()),
	                         std::array<std::int64_t, 2>{3, 2}));

	auto invalid = share(gate(Swap{Qubit{1U}, Qubit{1U}}));
	auto frozen = freeze(sequence(gate(PauliX{Qubit{0U}}), invalid, invalid),
	                     RegisterShape{2U});
	REQUIRE_FALSE(frozen);
	CHECK(frozen.error().code == FreezeErrorCode::invalid_gate);
	CHECK(frozen.error().path == ExpressionPath{{1U, 0U}});
	CHECK(frozen.error().gate == "swap");
	REQUIRE(frozen.error().cause);
	CHECK(frozen.error().cause->code == BuildErrorCode::duplicate_target);
	CHECK(std::ranges::equal(context(frozen.error()),
	                         std::array<std::int64_t, 0>{}));
}

TEST_CASE("Root controls reject targets and genuine nested conflicts only",
          "[circuit][freeze]") {
	auto overlap = freeze(control(gate(PauliX{Qubit{1U}}),
	                              make_controls({Control{Qubit{1U}, true}})),
	                      RegisterShape{2U});
	REQUIRE_FALSE(overlap);
	CHECK(overlap.error().code == FreezeErrorCode::control_target_overlap);
	CHECK(std::ranges::equal(context(overlap.error()),
	                         std::array<std::int64_t, 1>{1}));

	auto nested =
			freeze(control(control(gate(PauliX{Qubit{0U}}),
	                           make_controls({Control{Qubit{1U}, true}})),
	                   make_controls({Control{Qubit{1U}, false}})),
	           RegisterShape{2U});
	REQUIRE_FALSE(nested);
	CHECK(nested.error().code == FreezeErrorCode::conflicting_control);

	auto uniformly_guarded =
			sequence(control(gate(PauliX{Qubit{0U}}),
	                     make_controls({Control{Qubit{1U}, true}})),
	             control(gate(PauliZ{Qubit{0U}}),
	                     make_controls({Control{Qubit{1U}, true}})));
	auto uniform_conflict =
			freeze(control(std::move(uniformly_guarded),
	                   make_controls({Control{Qubit{1U}, false}})),
	           RegisterShape{2U});
	REQUIRE_FALSE(uniform_conflict);
	CHECK(uniform_conflict.error().code == FreezeErrorCode::conflicting_control);

	auto siblings =
			freeze(sequence(control(gate(PauliX{Qubit{0U}}),
	                            make_controls({Control{Qubit{1U}, true}})),
	                    control(gate(PauliZ{Qubit{0U}}),
	                            make_controls({Control{Qubit{1U}, false}}))),
	           RegisterShape{2U});
	CHECK(siblings.has_value());

	SECTION("double-adjoint cancellation retains target summaries") {
		auto cancelled = freeze(control(adjoint(adjoint(gate(PauliX{Qubit{0U}}))),
		                                make_controls({Control{Qubit{0U}, true}})),
		                        RegisterShape{1U});
		REQUIRE_FALSE(cancelled);
		CHECK(cancelled.error().code == FreezeErrorCode::control_target_overlap);
	}

	SECTION("cancelling shifts retain target summaries") {
		auto cancelled =
				freeze(control(shift(shift(gate(PauliX{Qubit{0U}}), QubitOffset{1}),
		                         QubitOffset{-1}),
		                   make_controls({Control{Qubit{0U}, false}})),
		           RegisterShape{1U});
		REQUIRE_FALSE(cancelled);
		CHECK(cancelled.error().code == FreezeErrorCode::control_target_overlap);
	}

	SECTION("nested uniform sequence guards remain root conflicts") {
		auto nested_uniform =
				sequence(control(gate(PauliX{Qubit{0U}}),
		                     make_controls({Control{Qubit{1U}, true}})),
		             sequence(control(gate(PauliY{Qubit{0U}}),
		                              make_controls({Control{Qubit{1U}, true}})),
		                      control(gate(PauliZ{Qubit{0U}}),
		                              make_controls({Control{Qubit{1U}, true}}))));
		auto conflict = freeze(control(std::move(nested_uniform),
		                               make_controls({Control{Qubit{1U}, false}})),
		                       RegisterShape{2U});
		REQUIRE_FALSE(conflict);
		CHECK(conflict.error().code == FreezeErrorCode::conflicting_control);
	}

	SECTION("nested mixed sequence guards are not promoted to the root") {
		auto mixed =
				sequence(control(gate(PauliX{Qubit{0U}}),
		                     make_controls({Control{Qubit{1U}, true}})),
		             sequence(control(gate(PauliY{Qubit{0U}}),
		                              make_controls({Control{Qubit{1U}, true}})),
		                      gate(PauliZ{Qubit{0U}})));
		auto frozen = freeze(
				control(std::move(mixed), make_controls({Control{Qubit{1U}, false}})),
				RegisterShape{2U});
		REQUIRE(frozen);
		CHECK_FALSE(frozen->empty());
	}
}

TEST_CASE("Occurrence-specific shared validation and failed freezes are inert",
          "[circuit][freeze]") {
	auto const payload = identity_unitary();
	auto base =
			freeze(gate(DenseUnitary{{Qubit{1U}}, payload}), RegisterShape{2U});
	REQUIRE(base);
	auto const before = testing::inspect(*base);
	auto const* payload_identity = payload.get();
	auto raw = share(gate(PauliX{Qubit{0U}}));
	auto failed =
			freeze(sequence(*base, gate(DenseUnitary{{Qubit{0U}}, payload}),
	                    shift(raw, QubitOffset{1}), shift(raw, QubitOffset{-1})),
	           RegisterShape{2U});
	REQUIRE_FALSE(failed);
	CHECK(failed.error().code == FreezeErrorCode::negative_shift);
	CHECK(failed.error().path == ExpressionPath{{3U, 0U, 0U}});
	CHECK(payload.get() == payload_identity);
	CHECK(payload->value() == Eigen::Matrix2cd::Identity());
	CHECK(testing::inspect(*base).graph_identity == before.graph_identity);
	CHECK(testing::inspect(*base).segment_identity == before.segment_identity);
}

TEST_CASE(
		"Sequence children stream only after their complete wrapped expression",
		"[circuit][freeze][summary_storage][streaming]") {
	SECTION(
			"a wrapped nested sequence retains its targets through child commit") {
		auto expression = sequence(
				adjoint(sequence(gate(PauliX{Qubit{0U}}), gate(PauliY{Qubit{1U}}))),
				gate(PauliZ{Qubit{2U}}));
		auto failure = freeze(control(std::move(expression),
		                              make_controls({Control{Qubit{0U}, true}})),
		                      RegisterShape{3U});
		REQUIRE_FALSE(failure);
		CHECK(failure.error().code == FreezeErrorCode::control_target_overlap);
		CHECK(std::ranges::equal(context(failure.error()),
		                         std::array<std::int64_t, 1>{0}));
	}

	SECTION("a later failing child preserves its path after streamed siblings") {
		auto failure =
				freeze(sequence(gate(PauliX{Qubit{0U}}), gate(PauliY{Qubit{1U}}),
		                    shift(gate(PauliZ{Qubit{0U}}), QubitOffset{-1})),
		           RegisterShape{2U});
		REQUIRE_FALSE(failure);
		CHECK(failure.error().code == FreezeErrorCode::negative_shift);
		CHECK(failure.error().path == ExpressionPath{{2U, 0U}});
		CHECK(failure.error().gate == "pauli_z");
		CHECK(std::ranges::equal(context(failure.error()),
		                         std::array<std::int64_t, 2>{0, -1}));
	}

	SECTION("a reused shared sequence retains its first child provenance") {
		auto shared =
				share(sequence(gate(PauliX{Qubit{0U}}), gate(PauliY{Qubit{0U}})));
		auto failure = freeze(sequence(shared, shift(shared, QubitOffset{-1})),
		                      RegisterShape{1U});
		REQUIRE_FALSE(failure);
		CHECK(failure.error().code == FreezeErrorCode::negative_shift);
		CHECK(failure.error().path == ExpressionPath{{1U, 0U, 0U, 0U}});
		CHECK(failure.error().gate == "pauli_x");
		CHECK(std::ranges::equal(context(failure.error()),
		                         std::array<std::int64_t, 2>{0, -1}));
	}
}

TEST_CASE("Shift reports uint32 qubit overflow before register bounds",
          "[circuit][freeze]") {
	auto frozen = freeze(
			shift(gate(PauliX{Qubit{std::numeric_limits<std::uint32_t>::max()}}),
	          QubitOffset{1}),
			RegisterShape{std::numeric_limits<std::uint32_t>::max()});
	REQUIRE_FALSE(frozen);
	CHECK(frozen.error().code == FreezeErrorCode::qubit_overflow);
	CHECK(std::ranges::equal(context(frozen.error()),
	                         std::array<std::int64_t, 2>{
															 std::numeric_limits<std::uint32_t>::max(), 1}));
}

TEST_CASE("Canonical compaction applies limits to reachable storage only",
          "[circuit][canonical]") {
	SECTION("eliminated wrapper nodes do not consume node ids") {
		auto limits = testing::CheckedCountLimits{};
		limits.nodes = 1U;
		auto const scoped = testing::ScopedCheckedCountLimits{limits};
		auto frozen = freeze(sequence(adjoint(adjoint(
														 shift(gate(PauliX{Qubit{0U}}), QubitOffset{0})))),
		                     RegisterShape{1U});
		REQUIRE(frozen);
		auto const snapshot = testing::inspect(*frozen);
		CHECK(snapshot.planned_nodes == 1U);
		REQUIRE(snapshot.nodes.size() == 1U);
		CHECK(snapshot.nodes.front().kind == FrozenNodeKind::gate);
	}

	SECTION("flattened sequence edges are counted after compaction") {
		auto limits = testing::CheckedCountLimits{};
		limits.pool_elements[0] = 3U;
		auto const scoped = testing::ScopedCheckedCountLimits{limits};
		auto frozen = freeze(
				sequence(gate(PauliX{Qubit{0U}}),
		             sequence(gate(PauliY{Qubit{0U}}), gate(PauliZ{Qubit{0U}}))),
				RegisterShape{1U});
		REQUIRE(frozen);
		auto const snapshot = testing::inspect(*frozen);
		CHECK(snapshot.pools[0].planned == 3U);
		REQUIRE(snapshot.nodes.size() == 4U);
		CHECK(snapshot.nodes.back().references.size() == 3U);
	}

	SECTION("merged controls are counted once after deduplication") {
		auto limits = testing::CheckedCountLimits{};
		limits.pool_elements[2] = 3U;
		auto const scoped = testing::ScopedCheckedCountLimits{limits};
		auto frozen =
				freeze(control(control(gate(PauliX{Qubit{0U}}),
		                           make_controls({Control{Qubit{1U}, true},
		                                          Control{Qubit{3U}, false}})),
		                   make_controls({Control{Qubit{1U}, true},
		                                  Control{Qubit{2U}, false}})),
		           RegisterShape{4U});
		REQUIRE(frozen);
		auto const snapshot = testing::inspect(*frozen);
		CHECK(snapshot.pools[2].planned == 3U);
		REQUIRE(snapshot.nodes.size() == 2U);
		CHECK(snapshot.nodes.back().controls.size() == 3U);
	}
}

TEST_CASE("Segment ownership tears down deep imported graphs iteratively",
          "[circuit][deep][ownership]") {
	STATIC_REQUIRE(sizeof(qsvt_tools::circuit::detail::SegmentHandle) ==
	               sizeof(void*));
	STATIC_REQUIRE(std::is_nothrow_copy_constructible_v<
								 qsvt_tools::circuit::detail::SegmentHandle>);
	STATIC_REQUIRE(std::is_nothrow_move_constructible_v<
								 qsvt_tools::circuit::detail::SegmentHandle>);

	auto const baseline = testing::live_segment_count();
	constexpr std::size_t depth = 100'000U;
	{
		auto current = freeze(gate(PauliX{Qubit{0U}}), RegisterShape{1U});
		REQUIRE(current);
		for (std::size_t index = 0; index < depth; ++index) {
			auto next = freeze(adjoint(*current), RegisterShape{1U});
			if (!next) {
				FAIL("deep imported wrapper construction failed");
			}
			current = std::move(next);
		}
		CHECK(testing::live_segment_count() == baseline + depth + 1U);
	}
	CHECK(testing::live_segment_count() == baseline);
}

TEST_CASE("Segment ownership handles fan-in and diamond release cascades",
          "[circuit][deep][ownership]") {
	auto const baseline = testing::live_segment_count();

	SECTION("independent alias graphs release one segment concurrently") {
		constexpr std::size_t worker_count = 8U;
		constexpr std::size_t alias_count = 4'096U;
		auto owners = std::vector<std::vector<UnitaryCircuit>>(worker_count);
		for (auto& owner : owners) {
			owner.reserve(alias_count / worker_count);
		}
		auto graph_identities = std::vector<testing::GraphToken>{};
		graph_identities.reserve(alias_count);
		auto all_share_segment = true;
		{
			auto base = freeze(gate(PauliX{Qubit{0U}}), RegisterShape{1U});
			REQUIRE(base);
			auto const base_snapshot = testing::inspect(*base);
			for (std::size_t index = 0; index < alias_count; ++index) {
				auto alias = freeze(
						*base, RegisterShape{2U + static_cast<std::uint32_t>(index % 31U)});
				if (!alias) {
					FAIL("shape alias construction failed");
				}
				auto const snapshot = testing::inspect(*alias);
				graph_identities.push_back(snapshot.graph_identity);
				all_share_segment =
						all_share_segment &&
						snapshot.segment_identity == base_snapshot.segment_identity;
				owners[index % worker_count].push_back(*alias);
			}
		}

		CHECK(all_share_segment);
		std::ranges::sort(graph_identities);
		CHECK(std::ranges::adjacent_find(graph_identities) ==
		      graph_identities.end());
		CHECK(testing::live_segment_count() == baseline + 1U);

		auto release = std::barrier{static_cast<std::ptrdiff_t>(worker_count + 1U)};
		auto threads = std::vector<std::jthread>{};
		threads.reserve(worker_count);
		for (std::size_t index = 0; index < worker_count; ++index) {
			threads.emplace_back(
					[owned = std::move(owners[index]), &release]() mutable {
						release.arrive_and_wait();
						owned.clear();
					});
		}
		release.arrive_and_wait();
		threads.clear();
		CHECK(testing::live_segment_count() == baseline);
	}

	SECTION("move assignment may steal an import from the released segment") {
		{
			auto outer = qsvt_tools::circuit::detail::SegmentHandle{
					new qsvt_tools::circuit::detail::ArenaSegment{}};
			outer->imports.emplace_back(
					new qsvt_tools::circuit::detail::ArenaSegment{});
			REQUIRE(testing::live_segment_count() == baseline + 2U);
			outer = std::move(outer->imports.front());
			CHECK(static_cast<bool>(outer));
			CHECK(testing::live_segment_count() == baseline + 1U);
		}
		CHECK(testing::live_segment_count() == baseline);
	}

	SECTION("repeated imported edges retain one deduplicated segment") {
		{
			auto root = [&] {
				auto leaf = freeze(gate(PauliX{Qubit{0U}}), RegisterShape{1U});
				REQUIRE(leaf);
				auto combined = freeze(sequence(*leaf, *leaf), RegisterShape{1U});
				REQUIRE(combined);
				CHECK(testing::inspect(*combined).planned_imports == 1U);
				return UnitaryCircuit{*combined};
			}();
			CHECK(testing::live_segment_count() == baseline + 2U);
			CHECK_FALSE(root.empty());
		}
		CHECK(testing::live_segment_count() == baseline);
	}

	SECTION("diamond leaves only the newest root externally retained") {
		{
			auto root = [&] {
				auto leaf = freeze(gate(PauliX{Qubit{0U}}), RegisterShape{2U});
				REQUIRE(leaf);
				auto left = freeze(adjoint(*leaf), RegisterShape{2U});
				REQUIRE(left);
				auto right =
						freeze(control(*leaf, make_controls({Control{Qubit{1U}, true}})),
				           RegisterShape{2U});
				REQUIRE(right);
				auto combined = freeze(sequence(*left, *right), RegisterShape{2U});
				REQUIRE(combined);
				CHECK(testing::inspect(*combined).planned_imports == 2U);
				return UnitaryCircuit{*combined};
			}();
			CHECK(testing::live_segment_count() == baseline + 4U);
			CHECK_FALSE(root.empty());
		}
		CHECK(testing::live_segment_count() == baseline);
	}
}

TEST_CASE("Artificial count limits report every fixed-width overflow context",
          "[circuit][freeze]") {
	SECTION("nested scopes restore the previous limits") {
		auto outer_limits = testing::CheckedCountLimits{};
		outer_limits.nodes = 0U;
		auto const outer = testing::ScopedCheckedCountLimits{outer_limits};
		{
			auto inner_limits = testing::CheckedCountLimits{};
			inner_limits.nodes = 1U;
			auto const inner = testing::ScopedCheckedCountLimits{inner_limits};
			CHECK(freeze(gate(PauliX{Qubit{0U}}), RegisterShape{1U}).has_value());
		}
		auto frozen = freeze(gate(PauliX{Qubit{0U}}), RegisterShape{1U});
		REQUIRE_FALSE(frozen);
		CHECK(frozen.error().code == FreezeErrorCode::node_id_overflow);
	}

	SECTION("node ids") {
		auto limits = testing::CheckedCountLimits{};
		limits.nodes = 0U;
		auto const scoped = testing::ScopedCheckedCountLimits{limits};
		auto frozen = freeze(gate(PauliX{Qubit{0U}}), RegisterShape{1U});
		REQUIRE_FALSE(frozen);
		CHECK(frozen.error().code == FreezeErrorCode::node_id_overflow);
		CHECK(std::ranges::equal(context(frozen.error()),
		                         std::array<std::int64_t, 1>{1}));
	}

	SECTION("import slots") {
		auto base = freeze(gate(PauliX{Qubit{0U}}), RegisterShape{1U});
		REQUIRE(base);
		auto limits = testing::CheckedCountLimits{};
		limits.imports = 0U;
		auto const scoped = testing::ScopedCheckedCountLimits{limits};
		auto frozen = freeze(sequence(*base, *base), RegisterShape{1U});
		REQUIRE_FALSE(frozen);
		CHECK(frozen.error().code == FreezeErrorCode::segment_slot_overflow);
		CHECK(std::ranges::equal(context(frozen.error()),
		                         std::array<std::int64_t, 1>{1}));
	}

	auto const payload = identity_unitary();
	constexpr auto expected_counts =
			std::array<std::int64_t, 6>{2, 2, 1, 1, 1, 1};
	for (std::size_t ordinal = 0; ordinal < 6U; ++ordinal) {
		CAPTURE(ordinal);
		auto limits = testing::CheckedCountLimits{};
		limits.pool_elements[ordinal] = 0U;
		auto const scoped = testing::ScopedCheckedCountLimits{limits};
		auto expression = control(sequence(gate(DenseUnitary{{Qubit{0U}}, payload}),
		                                   gate(RotateX{Qubit{0U}, Radians{0.5}})),
		                          make_controls({Control{Qubit{1U}, true}}));
		auto frozen = freeze(std::move(expression), RegisterShape{2U});
		REQUIRE_FALSE(frozen);
		CHECK(frozen.error().code == FreezeErrorCode::pool_offset_overflow);
		REQUIRE(context(frozen.error()).size() == 2U);
		CHECK(context(frozen.error())[0] == static_cast<std::int64_t>(ordinal));
		CHECK(context(frozen.error())[1] == expected_counts[ordinal]);
	}

	for (std::size_t ordinal = 0; ordinal < 6U; ++ordinal) {
		CAPTURE(ordinal);
		auto limits = testing::CheckedCountLimits{};
		limits.pool_bytes[ordinal] = 0U;
		auto const scoped = testing::ScopedCheckedCountLimits{limits};
		auto expression = control(sequence(gate(DenseUnitary{{Qubit{0U}}, payload}),
		                                   gate(RotateX{Qubit{0U}, Radians{0.5}})),
		                          make_controls({Control{Qubit{1U}, true}}));
		auto frozen = freeze(std::move(expression), RegisterShape{2U});
		REQUIRE_FALSE(frozen);
		CHECK(frozen.error().code == FreezeErrorCode::byte_count_overflow);
		REQUIRE(context(frozen.error()).size() == 3U);
		CHECK(context(frozen.error())[0] == static_cast<std::int64_t>(ordinal));
		CHECK(context(frozen.error())[1] == expected_counts[ordinal]);
		CHECK(context(frozen.error())[2] ==
		      static_cast<std::int64_t>(testing::pool_element_size(ordinal)));
	}
}

}  // namespace
