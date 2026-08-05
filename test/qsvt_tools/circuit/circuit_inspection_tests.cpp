#include <circuit/expression.hpp>
#include <circuit/freeze.hpp>
#include <circuit/inspection.hpp>
#include <circuit/payloads.hpp>
#include <circuit/values.hpp>
#include <gates/gates.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <Eigen/Core>
#include <initializer_list>
#include <memory>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using qsvt_tools::circuit::adjoint;
using qsvt_tools::circuit::Control;
using qsvt_tools::circuit::control;
using qsvt_tools::circuit::Controls;
using qsvt_tools::circuit::format_as;
using qsvt_tools::circuit::freeze;
using qsvt_tools::circuit::gate;
using qsvt_tools::circuit::logical_gate_count;
using qsvt_tools::circuit::make_unitary;
using qsvt_tools::circuit::NodeCategory;
using qsvt_tools::circuit::NodeKey;
using qsvt_tools::circuit::NodeView;
using qsvt_tools::circuit::PayloadKey;
using qsvt_tools::circuit::Qubit;
using qsvt_tools::circuit::QubitOffset;
using qsvt_tools::circuit::Radians;
using qsvt_tools::circuit::RegisterShape;
using qsvt_tools::circuit::required_qubits;
using qsvt_tools::circuit::sequence;
using qsvt_tools::circuit::share;
using qsvt_tools::circuit::shift;
using qsvt_tools::circuit::UnitaryCircuit;
using qsvt_tools::circuit::walk;
using qsvt_tools::gates::DenseUnitary;
using qsvt_tools::gates::PauliX;
using qsvt_tools::gates::PauliZ;
using qsvt_tools::gates::RotateX;
using qsvt_tools::gates::Swap;

struct CapturedNode {
	NodeKey id;
	NodeCategory category;
	std::size_t child_count;
	std::string gate_name;
	std::vector<Qubit> targets;
	std::vector<Control> controls;
	std::vector<double> scalars;
	std::vector<PayloadKey> payload_keys;
	std::int64_t shift_offset;
};

auto capture(UnitaryCircuit const& circuit) -> std::vector<CapturedNode> {
	auto nodes = std::vector<CapturedNode>{};
	walk(circuit, [&nodes](NodeView const& node) {
		nodes.push_back(CapturedNode{
				.id = node.id,
				.category = node.category,
				.child_count = node.child_count,
				.gate_name = std::string{node.gate_name},
				.targets = {node.targets.begin(), node.targets.end()},
				.controls = {node.controls.begin(), node.controls.end()},
				.scalars = {node.scalars.begin(), node.scalars.end()},
				.payload_keys = {node.payload_keys.begin(), node.payload_keys.end()},
				.shift_offset = node.shift_offset,
		});
	});
	return nodes;
}

auto controls(std::initializer_list<Control> values) -> Controls {
	auto made = Controls::make(values);
	REQUIRE(made);
	return std::move(*made);
}

auto identity_unitary() -> qsvt_tools::circuit::UnitaryHandle {
	auto made = make_unitary(Eigen::Matrix2cd::Identity());
	REQUIRE(made);
	return std::move(*made);
}

template <class T>
concept HasRootHandle = requires(T const& value) { value.root_handle(); };

template <class T>
concept HasNodeVariant = requires { typename T::node_type; };

template <class T>
concept HasGraphAccessor = requires(T const& value) { value.graph(); };

template <class T>
concept HasSegmentAccessor = requires(T const& value) { value.segment(); };

template <class T>
concept HasRootSegmentAccessor =
		requires(T const& value) { value.root_segment(); };

template <class T>
concept HasOwnershipHandleAccessor =
		requires(T const& value) { value.ownership_handle(); } ||
		requires(T const& value) { value.owner_handle(); } ||
		requires(T const& value) { value.segment_handle(); };

struct ValidVisitor {
	void operator()(NodeView const&) const {}
};

struct InvalidVisitor {};

static_assert(std::same_as<decltype(NodeKey{}.value), std::uint64_t>);
static_assert(std::same_as<decltype(PayloadKey{}.value), std::uint64_t>);
static_assert(!std::is_pointer_v<decltype(NodeKey{}.value)>);
static_assert(!std::is_pointer_v<decltype(PayloadKey{}.value)>);
static_assert(
		std::same_as<decltype(NodeView{}.targets), std::span<Qubit const>>);
static_assert(
		std::same_as<decltype(NodeView{}.controls), std::span<Control const>>);
static_assert(
		std::same_as<decltype(NodeView{}.scalars), std::span<double const>>);
static_assert(std::same_as<decltype(NodeView{}.payload_keys),
                           std::span<PayloadKey const>>);
static_assert(qsvt_tools::circuit::NodeVisitor<ValidVisitor>);
static_assert(!qsvt_tools::circuit::NodeVisitor<InvalidVisitor>);
static_assert(!HasRootHandle<UnitaryCircuit>);
static_assert(!HasNodeVariant<UnitaryCircuit>);
static_assert(!HasGraphAccessor<UnitaryCircuit>);
static_assert(!HasSegmentAccessor<UnitaryCircuit>);
static_assert(!HasRootSegmentAccessor<UnitaryCircuit>);
static_assert(!HasOwnershipHandleAccessor<UnitaryCircuit>);
static_assert(noexcept(required_qubits(std::declval<UnitaryCircuit const&>())));

TEST_CASE("Public inspection handles empty circuits and exact header contracts",
          "[circuit][inspection]") {
	auto frozen = freeze(sequence(), RegisterShape{17U});
	REQUIRE(frozen);
	CHECK(frozen->empty());
	CHECK(required_qubits(*frozen) == 0U);
	CHECK(logical_gate_count(*frozen) == 0U);
	CHECK(format_as(*frozen) == "(empty)");

	auto nodes = capture(*frozen);
	REQUIRE(nodes.size() == 1U);
	CHECK(nodes.front().id == NodeKey{0U});
	CHECK(nodes.front().category == NodeCategory::empty);
	CHECK(nodes.front().child_count == 0U);
}

TEST_CASE(
		"Logical preorder is transparent across imports and repeats identities",
		"[circuit][inspection]") {
	auto const unitary = identity_unitary();
	auto shared = share(sequence(gate(RotateX{Qubit{0U}, Radians{0.25}}),
	                             gate(DenseUnitary{{Qubit{1U}}, unitary})));
	auto base = freeze(sequence(shared, shared), RegisterShape{4U});
	REQUIRE(base);
	auto imported = freeze(sequence(*base, *base), RegisterShape{9U});
	REQUIRE(imported);

	auto const nodes = capture(*imported);
	REQUIRE(nodes.size() == 15U);
	CHECK(std::ranges::equal(
			nodes | std::views::transform(
									[](CapturedNode const& node) { return node.id.value; }),
			std::vector<std::uint64_t>{0, 1, 2, 3, 4, 2, 3, 4, 1, 2, 3, 4, 2, 3, 4}));
	CHECK(std::ranges::equal(
			nodes | std::views::transform(
									[](CapturedNode const& node) { return node.child_count; }),
			std::vector<std::size_t>{2, 2, 2, 0, 0, 2, 0, 0, 2, 2, 0, 0, 2, 0, 0}));
	CHECK(std::ranges::count_if(nodes, [](CapturedNode const& node) {
					return node.category == NodeCategory::gate;
				}) == 8);
	CHECK(logical_gate_count(*imported) == 8U);
	CHECK(required_qubits(*imported) == 2U);

	auto dense_nodes = nodes | std::views::filter([](CapturedNode const& node) {
											 return node.gate_name == "dense_unitary";
										 });
	auto payload_ordinals = std::vector<std::uint64_t>{};
	for (auto const& node : dense_nodes) {
		REQUIRE(node.payload_keys.size() == 1U);
		payload_ordinals.push_back(node.payload_keys.front().value);
	}
	CHECK(payload_ordinals == std::vector<std::uint64_t>{0, 0, 0, 0});
}

TEST_CASE("Walk pins the source graph across visitor reassignment",
          "[circuit][inspection][lifetime]") {
	auto unitary = identity_unitary();
	auto const old_payload = std::weak_ptr{unitary};
	auto source = freeze(sequence(gate(PauliX{Qubit{0U}}),
	                              gate(DenseUnitary{{Qubit{1U}}, unitary}),
	                              gate(PauliZ{Qubit{2U}})),
	                     RegisterShape{4U});
	REQUIRE(source);
	unitary.reset();
	REQUIRE_FALSE(old_payload.expired());

	auto replacement = freeze(gate(PauliX{Qubit{3U}}), RegisterShape{4U});
	REQUIRE(replacement);
	auto gate_names = std::vector<std::string>{};
	auto reassigned = false;
	walk(*source, [&](NodeView const& node) {
		if (node.category != NodeCategory::gate) {
			return;
		}
		gate_names.emplace_back(node.gate_name);
		if (node.gate_name != "dense_unitary") {
			return;
		}

		REQUIRE_FALSE(reassigned);
		*source = *replacement;
		reassigned = true;
		REQUIRE_FALSE(old_payload.expired());
		REQUIRE(node.targets.size() == 1U);
		CHECK(node.targets.front() == Qubit{1U});
		REQUIRE(node.payload_keys.size() == 1U);
		CHECK(node.payload_keys.front() == PayloadKey{0U});
		CHECK(node.scalars.empty());
	});

	CHECK(reassigned);
	CHECK(gate_names ==
	      std::vector<std::string>{"pauli_x", "dense_unitary", "pauli_z"});
	CHECK(old_payload.expired());
}

TEST_CASE(
		"Inspection exposes local operands and exact deterministic formatting",
		"[circuit][inspection][format]") {
	auto base = freeze(sequence(gate(PauliX{Qubit{0U}}), gate(PauliZ{Qubit{1U}})),
	                   RegisterShape{2U});
	REQUIRE(base);
	auto wrapped = freeze(
			shift(control(adjoint(*base), controls({Control{Qubit{2U}, false}})),
	          QubitOffset{2}),
			RegisterShape{5U});
	REQUIRE(wrapped);

	auto const nodes = capture(*wrapped);
	REQUIRE(nodes.size() == 6U);
	CHECK(nodes[0].category == NodeCategory::shift);
	CHECK(nodes[0].shift_offset == 2);
	CHECK(nodes[1].category == NodeCategory::control);
	CHECK(nodes[1].controls == std::vector<Control>{Control{Qubit{2U}, false}});
	CHECK(nodes[2].category == NodeCategory::adjoint);
	CHECK(nodes[3].category == NodeCategory::sequence);
	CHECK(nodes[4].gate_name == "pauli_x");
	CHECK(nodes[4].targets == std::vector<Qubit>{Qubit{0U}});
	CHECK(nodes[5].gate_name == "pauli_z");
	CHECK(nodes[5].targets == std::vector<Qubit>{Qubit{1U}});
	CHECK(required_qubits(*wrapped) == 5U);
	CHECK(format_as(*wrapped) ==
	      "(shift offset=2 (control controls=[2=0] (adjoint (sequence "
	      "(gate pauli_x targets=[0] scalars=[] payloads=[]) "
	      "(gate pauli_z targets=[1] scalars=[] payloads=[])))))");

	auto const unitary = identity_unitary();
	auto formatted = freeze(sequence(gate(RotateX{Qubit{0U}, Radians{0.1}}),
	                                 gate(Swap{Qubit{1U}, Qubit{2U}}),
	                                 gate(DenseUnitary{{Qubit{3U}}, unitary})),
	                        RegisterShape{4U});
	REQUIRE(formatted);
	CHECK(format_as(*formatted) ==
	      "(sequence (gate rotate_x targets=[0] "
	      "scalars=[0.10000000000000001] payloads=[]) "
	      "(gate swap targets=[1,2] scalars=[] payloads=[]) "
	      "(gate dense_unitary targets=[3] scalars=[] payloads=[unitary]))");

	auto const copy = *formatted;
	auto alias = freeze(*formatted, RegisterShape{12U});
	REQUIRE(alias);
	CHECK(format_as(copy) == format_as(*formatted));
	CHECK(format_as(*alias) == format_as(*formatted));
	CHECK(required_qubits(copy) == 4U);
	CHECK(required_qubits(*alias) == 4U);
}

TEST_CASE(
		"Inspection and formatting traverse deep imported wrappers iteratively",
		"[circuit][inspection][deep][format]") {
	constexpr std::size_t depth = 100'000U;
	auto current = freeze(gate(PauliX{Qubit{0U}}), RegisterShape{1U});
	REQUIRE(current);
	for (std::size_t index = 0; index < depth; ++index) {
		auto next = freeze(adjoint(*current), RegisterShape{1U});
		if (!next) {
			FAIL("deep imported wrapper construction failed");
		}
		current = std::move(next);
	}

	auto occurrence_count = std::size_t{};
	auto first = NodeCategory::empty;
	auto last = NodeCategory::empty;
	walk(*current, [&](NodeView const& node) {
		if (occurrence_count == 0U) {
			first = node.category;
		}
		last = node.category;
		++occurrence_count;
	});
	CHECK(occurrence_count == depth + 1U);
	CHECK(first == NodeCategory::adjoint);
	CHECK(last == NodeCategory::gate);
	CHECK(logical_gate_count(*current) == 1U);

	auto const formatted = format_as(*current);
	CHECK(formatted.starts_with("(adjoint (adjoint "));
	CHECK(formatted.find("(gate pauli_x targets=[0] scalars=[] payloads=[])") !=
	      std::string::npos);
	CHECK(
			formatted.size() ==
			depth * std::string_view{"(adjoint )"}.size() +
					std::string_view{"(gate pauli_x targets=[0] scalars=[] payloads=[])"}
							.size());
}

}  // namespace
