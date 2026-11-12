#if defined(__clang__)
#pragma clang diagnostic ignored "-Wc2y-extensions"
#endif

#include <circuit/expression.hpp>

#include <algorithm>
#include <array>
#include <boost/mp11/algorithm.hpp>
#include <boost/mp11/list.hpp>
#include <boost/mp11/set.hpp>
#include <catch2/catch_test_macros.hpp>
#include <concepts>
#include <cstddef>
#include <span>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

namespace {

using namespace qsvt_tools::circuit;
using namespace qsvt_tools::gates;

using no_capabilities = boost::mp11::mp_list<>;
using adjoint_capabilities = boost::mp11::mp_list<adjoint_capability>;
using control_capabilities = boost::mp11::mp_list<control_capability>;
using shift_capabilities = boost::mp11::mp_list<shift_capability>;
using adjoint_shift_capabilities =
		boost::mp11::mp_list<adjoint_capability, shift_capability>;
using control_shift_capabilities =
		boost::mp11::mp_list<control_capability, shift_capability>;

struct not_an_expression final {};

template <class E>
concept can_adjoint =
		requires(E&& expression) { adjoint(std::forward<E>(expression)); };

template <class E>
concept can_control = requires(E&& expression, Controls controls) {
	control(std::forward<E>(expression), std::move(controls));
};

template <class E>
concept can_shift = requires(E&& expression) {
	shift(std::forward<E>(expression), QubitOffset{1});
};

template <class Caps, class E>
concept can_weaken =
		requires(E&& expression) { weaken<Caps>(std::forward<E>(expression)); };

template <class E>
concept exposes_execution = requires(E& expression) { expression.execute(); } ||
                            requires(E& expression) { expression.apply(); } ||
                            requires(E& expression) { expression.prepare(); };

template <class E>
concept exposes_backend = requires(E& expression) { expression.backend(); } ||
                          requires(E& expression) { expression.qureg(); };

template <class E>
concept temporary_value_access = requires { std::declval<E>().value(); };

template <class E>
concept const_temporary_value_access =
		requires { std::declval<E const>().value(); };

template <class E>
concept temporary_expressions_access =
		requires { std::declval<E>().expressions(); };

template <class E>
concept const_temporary_expressions_access =
		requires { std::declval<E const>().expressions(); };

template <class E>
concept temporary_expression_access =
		requires { std::declval<E>().expression(); };

template <class E>
concept const_temporary_expression_access =
		requires { std::declval<E const>().expression(); };

template <class E>
concept temporary_controls_access = requires { std::declval<E>().controls(); };

template <class E>
concept const_temporary_controls_access =
		requires { std::declval<E const>().controls(); };

template <class E>
concept temporary_identity_access = requires { std::declval<E>().identity(); };

template <class E>
concept const_temporary_identity_access =
		requires { std::declval<E const>().identity(); };

template <class E>
concept temporary_offset_access = requires { std::declval<E>().offset(); };

template <class E>
inline constexpr bool unique_capabilities_v =
		std::same_as<capabilities_t<E>, boost::mp11::mp_unique<capabilities_t<E>>>;

template <class... E>
consteval auto all_are_final_without_backends(boost::mp11::mp_list<E...>)
		-> bool {
	return (
			(!exposes_execution<E> && !exposes_backend<E> && std::is_final_v<E>) &&
			...);
}

TEST_CASE("Expression traits are explicit and capability sets are type-safe",
          "[circuit][expression]") {
	using gate_expression = GateExpr<PauliX>;
	using adjoint_only = WeakenedExpr<adjoint_capabilities, gate_expression>;
	using control_only = WeakenedExpr<control_capabilities, gate_expression>;
	using shift_only = WeakenedExpr<shift_capabilities, gate_expression>;
	using no_capability = WeakenedExpr<no_capabilities, gate_expression>;
	using attempted_strengthening =
			WeakenedExpr<unitary_capabilities, control_only>;

	STATIC_REQUIRE_FALSE(Expression<not_an_expression>);
	STATIC_REQUIRE(Expression<gate_expression const&>);
	STATIC_REQUIRE(Adjointable<gate_expression>);
	STATIC_REQUIRE(Controllable<gate_expression>);
	STATIC_REQUIRE(Relocatable<gate_expression>);
	STATIC_REQUIRE(has_capability_v<gate_expression, adjoint_capability>);
	STATIC_REQUIRE(has_capability_v<gate_expression, control_capability>);
	STATIC_REQUIRE(has_capability_v<gate_expression, shift_capability>);

	STATIC_REQUIRE(CapabilitySubset<no_capabilities, unitary_capabilities>);
	STATIC_REQUIRE(CapabilitySubset<control_capabilities, unitary_capabilities>);
	STATIC_REQUIRE_FALSE(
			CapabilitySubset<unitary_capabilities, control_capabilities>);

	STATIC_REQUIRE(can_adjoint<adjoint_only>);
	STATIC_REQUIRE_FALSE(can_control<adjoint_only>);
	STATIC_REQUIRE_FALSE(can_shift<adjoint_only>);
	STATIC_REQUIRE_FALSE(can_adjoint<control_only>);
	STATIC_REQUIRE(can_control<control_only>);
	STATIC_REQUIRE_FALSE(can_shift<control_only>);
	STATIC_REQUIRE_FALSE(can_adjoint<shift_only>);
	STATIC_REQUIRE_FALSE(can_control<shift_only>);
	STATIC_REQUIRE(can_shift<shift_only>);
	STATIC_REQUIRE_FALSE(can_adjoint<no_capability>);
	STATIC_REQUIRE_FALSE(can_control<no_capability>);
	STATIC_REQUIRE_FALSE(can_shift<no_capability>);

	STATIC_REQUIRE(can_weaken<control_capabilities, gate_expression>);
	STATIC_REQUIRE_FALSE(can_weaken<unitary_capabilities, control_only>);
	STATIC_REQUIRE_FALSE(can_weaken<adjoint_capabilities, control_only>);
	STATIC_REQUIRE_FALSE(Expression<attempted_strengthening>);

	STATIC_REQUIRE(unique_capabilities_v<gate_expression>);
	STATIC_REQUIRE(unique_capabilities_v<adjoint_only>);
	STATIC_REQUIRE(unique_capabilities_v<control_only>);
	STATIC_REQUIRE(unique_capabilities_v<shift_only>);
	STATIC_REQUIRE(unique_capabilities_v<no_capability>);
}

TEST_CASE("Expression combinators expose their categories and capabilities",
          "[circuit][expression]") {
	using gate_expression = GateExpr<PauliX>;
	using adjoint_shift =
			WeakenedExpr<adjoint_shift_capabilities, gate_expression>;
	using control_shift =
			WeakenedExpr<control_shift_capabilities, gate_expression>;
	using static_sequence = StaticSequence<adjoint_shift, control_shift>;
	using dynamic_sequence = DynSeq<control_shift>;
	using adjoint_expression = AdjointExpr<adjoint_shift>;
	using control_expression = ControlExpr<control_shift>;
	using shift_expression = ShiftExpr<control_shift>;
	using shared_expression = SharedExpr<control_shift>;
	using gate_result = decltype(gate(std::declval<PauliX>()));
	using static_sequence_result = decltype(sequence(
			std::declval<gate_expression>(), std::declval<gate_expression>()));
	using dynamic_sequence_result =
			decltype(sequence(std::declval<std::vector<gate_expression>>()));
	using adjoint_result = decltype(adjoint(std::declval<gate_expression>()));
	using control_result = decltype(control(std::declval<gate_expression>(),
	                                        std::declval<Controls>()));
	using shift_result =
			decltype(shift(std::declval<gate_expression>(), QubitOffset{1}));
	using shared_result = decltype(share(std::declval<gate_expression>()));
	using weakened_result =
			decltype(weaken<control_capabilities>(std::declval<gate_expression>()));

	STATIC_REQUIRE(std::same_as<gate_result, gate_expression>);
	STATIC_REQUIRE(
			std::same_as<static_sequence_result,
	                 StaticSequence<gate_expression, gate_expression>>);
	STATIC_REQUIRE(
			std::same_as<dynamic_sequence_result, DynSeq<gate_expression>>);
	STATIC_REQUIRE(std::same_as<adjoint_result, AdjointExpr<gate_expression>>);
	STATIC_REQUIRE(std::same_as<control_result, ControlExpr<gate_expression>>);
	STATIC_REQUIRE(std::same_as<shift_result, ShiftExpr<gate_expression>>);
	STATIC_REQUIRE(std::same_as<shared_result, SharedExpr<gate_expression>>);
	STATIC_REQUIRE(
			std::same_as<weakened_result,
	                 WeakenedExpr<control_capabilities, gate_expression>>);

	STATIC_REQUIRE(
			std::same_as<typename expression_traits<gate_expression>::category,
	                 qsvt_tools::circuit::detail::gate_category>);
	STATIC_REQUIRE(
			std::same_as<typename expression_traits<StaticSequence<>>::category,
	                 qsvt_tools::circuit::detail::static_sequence_category>);
	STATIC_REQUIRE(
			std::same_as<typename expression_traits<dynamic_sequence>::category,
	                 qsvt_tools::circuit::detail::dynamic_sequence_category>);
	STATIC_REQUIRE(
			std::same_as<typename expression_traits<adjoint_expression>::category,
	                 qsvt_tools::circuit::detail::adjoint_category>);
	STATIC_REQUIRE(
			std::same_as<typename expression_traits<control_expression>::category,
	                 qsvt_tools::circuit::detail::control_category>);
	STATIC_REQUIRE(
			std::same_as<typename expression_traits<shift_expression>::category,
	                 qsvt_tools::circuit::detail::shift_category>);
	STATIC_REQUIRE(
			std::same_as<typename expression_traits<shared_expression>::category,
	                 qsvt_tools::circuit::detail::shared_category>);
	STATIC_REQUIRE(
			std::same_as<typename expression_traits<control_shift>::category,
	                 qsvt_tools::circuit::detail::weakened_category>);

	STATIC_REQUIRE(
			std::same_as<capabilities_t<gate_expression>, unitary_capabilities>);
	STATIC_REQUIRE(
			std::same_as<capabilities_t<StaticSequence<>>, unitary_capabilities>);
	STATIC_REQUIRE(
			std::same_as<capabilities_t<static_sequence>, shift_capabilities>);
	STATIC_REQUIRE(std::same_as<capabilities_t<dynamic_sequence>,
	                            control_shift_capabilities>);
	STATIC_REQUIRE(std::same_as<capabilities_t<adjoint_expression>,
	                            adjoint_shift_capabilities>);
	STATIC_REQUIRE(std::same_as<capabilities_t<control_expression>,
	                            control_shift_capabilities>);
	STATIC_REQUIRE(std::same_as<capabilities_t<shift_expression>,
	                            control_shift_capabilities>);
	STATIC_REQUIRE(std::same_as<capabilities_t<shared_expression>,
	                            control_shift_capabilities>);
	STATIC_REQUIRE(
			std::same_as<capabilities_t<control_shift>, control_shift_capabilities>);

	STATIC_REQUIRE(unique_capabilities_v<StaticSequence<>>);
	STATIC_REQUIRE(unique_capabilities_v<static_sequence>);
	STATIC_REQUIRE(unique_capabilities_v<dynamic_sequence>);
	STATIC_REQUIRE(unique_capabilities_v<adjoint_expression>);
	STATIC_REQUIRE(unique_capabilities_v<control_expression>);
	STATIC_REQUIRE(unique_capabilities_v<shift_expression>);
	STATIC_REQUIRE(unique_capabilities_v<shared_expression>);
}

TEST_CASE("Expression combinators own values and expose const-only access",
          "[circuit][expression]") {
	auto const gate_expression = gate(PauliX{Qubit{4U}});
	using gate_expression_type = decltype(gate_expression);
	STATIC_REQUIRE(std::same_as<std::remove_cvref_t<gate_expression_type>,
	                            GateExpr<PauliX>>);
	STATIC_REQUIRE(
			std::same_as<decltype(std::declval<GateExpr<PauliX>&>().value()),
	                 PauliX const&>);
	CHECK(gate_expression.value().targets().front() == Qubit{4U});

	constexpr auto empty = sequence();
	STATIC_REQUIRE(empty.expressions() == std::tuple{});
	constexpr auto empty_adjoint = adjoint(empty);
	using empty_adjoint_type = std::remove_cvref_t<decltype(empty_adjoint)>;
	STATIC_REQUIRE(
			std::same_as<decltype(std::declval<empty_adjoint_type&>().expression()),
	                 StaticSequence<> const&>);
	constexpr auto empty_shifted = shift(empty_adjoint, QubitOffset{7});
	constexpr auto empty_weakened = weaken<no_capabilities>(empty_shifted);
	STATIC_REQUIRE(empty_shifted.offset() == QubitOffset{7});
	STATIC_REQUIRE(empty_weakened.expression().offset() == QubitOffset{7});

	auto static_sequence =
			sequence(gate(PauliX{Qubit{1U}}), gate(PauliY{Qubit{2U}}));
	using static_sequence_type = decltype(static_sequence);
	using static_storage = std::tuple<GateExpr<PauliX>, GateExpr<PauliY>>;
	STATIC_REQUIRE(std::same_as<
								 decltype(std::declval<static_sequence_type&>().expressions()),
								 static_storage const&>);
	CHECK(std::get<0>(static_sequence.expressions()).value().targets().front() ==
	      Qubit{1U});
	CHECK(std::get<1>(static_sequence.expressions()).value().targets().front() ==
	      Qubit{2U});

	using round_type = GateExpr<PauliX>;
	auto input = std::vector<round_type>(3U, gate(PauliX{Qubit{9U}}));
	auto dynamic_sequence = sequence(input);
	using dynamic_sequence_type = decltype(dynamic_sequence);
	STATIC_REQUIRE(std::same_as<dynamic_sequence_type, DynSeq<round_type>>);
	STATIC_REQUIRE(std::same_as<
								 decltype(std::declval<dynamic_sequence_type&>().expressions()),
								 std::span<round_type const>>);
	input.clear();
	CHECK(dynamic_sequence.expressions().size() == 3U);
	CHECK(dynamic_sequence.expressions().front().value().targets().front() ==
	      Qubit{9U});

	auto const controls_value =
			std::array{Control{Qubit{2U}, false}, Control{Qubit{5U}, true}};
	auto controls = Controls::make(controls_value);
	REQUIRE(controls);
	auto controlled = control(gate(PauliZ{Qubit{7U}}), std::move(*controls));
	using controlled_type = decltype(controlled);
	STATIC_REQUIRE(
			std::same_as<decltype(std::declval<controlled_type&>().expression()),
	                 GateExpr<PauliZ> const&>);
	STATIC_REQUIRE(
			std::same_as<decltype(std::declval<controlled_type&>().controls()),
	                 Controls const&>);
	CHECK(std::ranges::equal(controlled.controls().values(), controls_value));

	auto shifted = shift(gate(Hadamard{Qubit{3U}}), QubitOffset{-2});
	using shifted_type = decltype(shifted);
	STATIC_REQUIRE(
			std::same_as<decltype(std::declval<shifted_type&>().expression()),
	                 GateExpr<Hadamard> const&>);
	STATIC_REQUIRE(std::same_as<decltype(std::declval<shifted_type&>().offset()),
	                            QubitOffset>);
	CHECK(shifted.offset() == QubitOffset{-2});

	auto weakened = weaken<control_capabilities>(gate(TGate{Qubit{6U}}));
	using weakened_type = decltype(weakened);
	STATIC_REQUIRE(
			std::same_as<decltype(std::declval<weakened_type&>().expression()),
	                 GateExpr<TGate> const&>);
	CHECK(weakened.expression().value().targets().front() == Qubit{6U});
}

TEST_CASE("Dynamic sequence type and template depth do not depend on degree",
          "[circuit][expression]") {
	using round_type = GateExpr<RotateZ>;
	auto const round = gate(RotateZ{Qubit{0U}, Radians{0.25}});
	auto degree_1 = sequence(std::vector<round_type>(1U, round));
	auto degree_128 = sequence(std::vector<round_type>(128U, round));
	auto degree_8105 = sequence(std::vector<round_type>(8105U, round));

	STATIC_REQUIRE(std::same_as<decltype(degree_1), DynSeq<round_type>>);
	STATIC_REQUIRE(std::same_as<decltype(degree_1), decltype(degree_128)>);
	STATIC_REQUIRE(std::same_as<decltype(degree_128), decltype(degree_8105)>);
	CHECK(degree_1.expressions().size() == 1U);
	CHECK(degree_128.expressions().size() == 128U);
	CHECK(degree_8105.expressions().size() == 8105U);
}

TEST_CASE(
		"Range sequence preserves borrowed sources and transfers owned vectors",
		"[circuit][expression]") {
	using dynamic_gate = GateExpr<MultiQubitPhaseFlip>;
	auto source = std::vector<dynamic_gate>{};
	source.emplace_back(gate(MultiQubitPhaseFlip{{Qubit{3U}, Qubit{7U}}}));
	source.emplace_back(gate(MultiQubitPhaseFlip{{Qubit{11U}}}));

	auto copied = sequence(std::views::all(source));
	CHECK(std::ranges::equal(source[0].value().targets(),
	                         std::array{Qubit{3U}, Qubit{7U}}));
	CHECK(
			std::ranges::equal(source[1].value().targets(), std::array{Qubit{11U}}));
	CHECK(std::ranges::equal(copied.expressions()[0].value().targets(),
	                         source[0].value().targets()));
	CHECK(std::ranges::equal(copied.expressions()[1].value().targets(),
	                         source[1].value().targets()));

	using fixed_gate = GateExpr<PauliX>;
	auto owned = std::vector<fixed_gate>(4U, gate(PauliX{Qubit{13U}}));
	auto const* owned_storage = owned.data();
	auto transferred = sequence(std::move(owned));
	CHECK(transferred.expressions().data() == owned_storage);
}

TEST_CASE(
		"Shared expressions preserve explicit identity without exposing ownership",
		"[circuit][expression]") {
	auto const first = share(gate(PauliX{Qubit{1U}}));
	auto const first_copy = first;
	auto const second = share(gate(PauliX{Qubit{1U}}));
	using shared_type = decltype(first);
	using mutable_shared_type = std::remove_const_t<shared_type>;

	STATIC_REQUIRE(std::is_nothrow_copy_constructible_v<mutable_shared_type>);
	STATIC_REQUIRE(std::is_nothrow_move_constructible_v<mutable_shared_type>);
	STATIC_REQUIRE(std::is_nothrow_copy_assignable_v<mutable_shared_type>);
	STATIC_REQUIRE(std::is_nothrow_move_assignable_v<mutable_shared_type>);
	STATIC_REQUIRE(
			std::same_as<decltype(std::declval<shared_type&>().expression()),
	                 GateExpr<PauliX> const&>);
	STATIC_REQUIRE(std::same_as<decltype(std::declval<shared_type&>().identity()),
	                            GateExpr<PauliX> const*>);
	CHECK(first.identity() == first_copy.identity());
	CHECK(first.identity() != second.identity());
	CHECK(&first.expression() == first.identity());
}

TEST_CASE("Expression values expose neither mutation nor backend operations",
          "[circuit][expression]") {
	using gate_expression = GateExpr<PauliX>;
	using static_sequence = StaticSequence<gate_expression>;
	using dynamic_sequence = DynSeq<gate_expression>;
	using adjoint_expression = AdjointExpr<gate_expression>;
	using control_expression = ControlExpr<gate_expression>;
	using shift_expression = ShiftExpr<gate_expression>;
	using shared_expression = SharedExpr<gate_expression>;
	using weakened_expression =
			WeakenedExpr<control_capabilities, gate_expression>;
	using expression_types =
			boost::mp11::mp_list<gate_expression, static_sequence, dynamic_sequence,
	                         adjoint_expression, control_expression,
	                         shift_expression, shared_expression,
	                         weakened_expression>;

	STATIC_REQUIRE(all_are_final_without_backends(expression_types{}));
	STATIC_REQUIRE_FALSE(temporary_value_access<gate_expression>);
	STATIC_REQUIRE_FALSE(const_temporary_value_access<gate_expression>);
	STATIC_REQUIRE_FALSE(temporary_expressions_access<static_sequence>);
	STATIC_REQUIRE_FALSE(const_temporary_expressions_access<static_sequence>);
	STATIC_REQUIRE_FALSE(temporary_expressions_access<dynamic_sequence>);
	STATIC_REQUIRE_FALSE(const_temporary_expressions_access<dynamic_sequence>);
	STATIC_REQUIRE_FALSE(temporary_expression_access<adjoint_expression>);
	STATIC_REQUIRE_FALSE(const_temporary_expression_access<adjoint_expression>);
	STATIC_REQUIRE_FALSE(temporary_expression_access<control_expression>);
	STATIC_REQUIRE_FALSE(const_temporary_expression_access<control_expression>);
	STATIC_REQUIRE_FALSE(temporary_controls_access<control_expression>);
	STATIC_REQUIRE_FALSE(const_temporary_controls_access<control_expression>);
	STATIC_REQUIRE_FALSE(temporary_expression_access<shift_expression>);
	STATIC_REQUIRE_FALSE(const_temporary_expression_access<shift_expression>);
	STATIC_REQUIRE(temporary_offset_access<shift_expression>);
	STATIC_REQUIRE_FALSE(temporary_expression_access<shared_expression>);
	STATIC_REQUIRE_FALSE(const_temporary_expression_access<shared_expression>);
	STATIC_REQUIRE_FALSE(temporary_identity_access<shared_expression>);
	STATIC_REQUIRE_FALSE(const_temporary_identity_access<shared_expression>);
	STATIC_REQUIRE_FALSE(temporary_expression_access<weakened_expression>);
	STATIC_REQUIRE_FALSE(const_temporary_expression_access<weakened_expression>);
}

}  // namespace
