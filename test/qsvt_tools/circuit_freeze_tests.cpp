#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc2y-extensions"
#endif

#include <circuit/circuit.hpp>
#include <circuit/freeze.hpp>

#include "freeze_inspector.hpp"

#include <algorithm>
#include <array>
#include <boost/mp11/list.hpp>
#include <catch2/catch_test_macros.hpp>
#include <concepts>
#include <cstdint>
#include <Eigen/Core>
#include <initializer_list>
#include <limits>
#include <ranges>
#include <span>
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

TEST_CASE("Freeze retains Task 6 wrappers in local topological order",
          "[circuit][freeze]") {
	auto expression = sequence(
			gate(PauliX{Qubit{0U}}), adjoint(gate(RotateX{Qubit{1U}, Radians{0.25}})),
			shift(gate(PauliZ{Qubit{2U}}), QubitOffset{0}),
			control(gate(Hadamard{Qubit{0U}}), make_controls({})));
	auto frozen = freeze(std::move(expression), RegisterShape{3U});
	REQUIRE(frozen);

	auto const snapshot = testing::inspect(*frozen);
	CHECK(snapshot.root_node == 7U);
	CHECK(snapshot.planned_nodes == 8U);
	CHECK(snapshot.emitted_nodes == 8U);
	REQUIRE(snapshot.nodes.size() == 8U);
	CHECK(snapshot.nodes[0].kind == FrozenNodeKind::gate);
	CHECK(snapshot.nodes[1].kind == FrozenNodeKind::gate);
	CHECK(snapshot.nodes[2].kind == FrozenNodeKind::adjoint);
	CHECK(snapshot.nodes[3].kind == FrozenNodeKind::gate);
	CHECK(snapshot.nodes[4].kind == FrozenNodeKind::shift);
	CHECK(snapshot.nodes[5].kind == FrozenNodeKind::gate);
	CHECK(snapshot.nodes[6].kind == FrozenNodeKind::control);
	CHECK(snapshot.nodes[7].kind == FrozenNodeKind::sequence);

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
	CHECK(snapshot.nodes.back().references[2].node == 4U);
	CHECK(snapshot.nodes.back().references[3].node == 6U);
}

TEST_CASE("Empty normalization leaves no unreachable physical empty node",
          "[circuit][freeze]") {
	auto frozen =
			freeze(sequence(sequence(), gate(PauliX{Qubit{0U}})), RegisterShape{1U});
	REQUIRE(frozen);
	auto const snapshot = testing::inspect(*frozen);

	CHECK(snapshot.planned_nodes == 2U);
	CHECK(snapshot.nodes[0].kind == FrozenNodeKind::gate);
	CHECK(snapshot.nodes[1].kind == FrozenNodeKind::sequence);
	CHECK(std::ranges::none_of(snapshot.nodes, [](auto const& node) {
		return node.kind == FrozenNodeKind::empty;
	}));
}

TEST_CASE("Task 6 retains every nonempty structural wrapper",
          "[circuit][freeze]") {
	SECTION("singleton and nested sequences") {
		auto frozen =
				freeze(sequence(sequence(gate(PauliX{Qubit{0U}}))), RegisterShape{1U});
		REQUIRE(frozen);
		auto const snapshot = testing::inspect(*frozen);
		REQUIRE(snapshot.nodes.size() == 3U);
		CHECK(snapshot.nodes[0].kind == FrozenNodeKind::gate);
		CHECK(snapshot.nodes[1].kind == FrozenNodeKind::sequence);
		CHECK(snapshot.nodes[2].kind == FrozenNodeKind::sequence);
	}

	SECTION("double adjoints") {
		auto frozen =
				freeze(adjoint(adjoint(gate(PauliX{Qubit{0U}}))), RegisterShape{1U});
		REQUIRE(frozen);
		auto const snapshot = testing::inspect(*frozen);
		REQUIRE(snapshot.nodes.size() == 3U);
		CHECK(snapshot.nodes[1].kind == FrozenNodeKind::adjoint);
		CHECK(snapshot.nodes[2].kind == FrozenNodeKind::adjoint);
	}

	SECTION("nested shifts resolve as a whole but remain two nodes") {
		auto frozen = freeze(
				shift(shift(gate(PauliX{Qubit{0U}}), QubitOffset{-1}), QubitOffset{1}),
				RegisterShape{1U});
		REQUIRE(frozen);
		auto const snapshot = testing::inspect(*frozen);
		REQUIRE(snapshot.nodes.size() == 3U);
		CHECK(snapshot.nodes[1].kind == FrozenNodeKind::shift);
		CHECK(snapshot.nodes[2].kind == FrozenNodeKind::shift);
	}

	SECTION("zero shifts and nested empty controls") {
		auto frozen =
				freeze(control(control(shift(gate(PauliX{Qubit{0U}}), QubitOffset{0}),
		                           make_controls({})),
		                   make_controls({})),
		           RegisterShape{1U});
		REQUIRE(frozen);
		auto const snapshot = testing::inspect(*frozen);
		REQUIRE(snapshot.nodes.size() == 4U);
		CHECK(snapshot.nodes[1].kind == FrozenNodeKind::shift);
		CHECK(snapshot.nodes[2].kind == FrozenNodeKind::control);
		CHECK(snapshot.nodes[3].kind == FrozenNodeKind::control);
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

TEST_CASE("Every arena pool is reserved once with sufficient capacity",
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

TEST_CASE("Payload deduplication uses typed handle identity, not contents",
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
