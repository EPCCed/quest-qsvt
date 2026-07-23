# Review package: cc70cf5..ce33b42

## Commits
ce33b42 feat(circuit): add typed expression composition

## Files changed
 src/qsvt_tools/CMakeLists.txt                      |   2 +
 src/qsvt_tools/include/circuit/capabilities.hpp    |  33 ++
 .../include/circuit/detail/expression_traits.hpp   |  99 +++++
 src/qsvt_tools/include/circuit/expression.hpp      | 264 +++++++++++++
 test/qsvt_tools/CMakeLists.txt                     |   1 +
 test/qsvt_tools/circuit_expression_tests.cpp       | 438 +++++++++++++++++++++
 6 files changed, 837 insertions(+)

## Diff
diff --git a/src/qsvt_tools/CMakeLists.txt b/src/qsvt_tools/CMakeLists.txt
index f9d116d..a8c1bbd 100644
--- a/src/qsvt_tools/CMakeLists.txt
+++ b/src/qsvt_tools/CMakeLists.txt
@@ -17,21 +17,23 @@ set_target_properties(qsvt_circuit_core PROPERTIES EXPORT_NAME circuit_core)
 target_sources(
 	qsvt_circuit_core
 	PUBLIC FILE_SET
 				 qsvt_headers
 				 TYPE
 				 HEADERS
 				 BASE_DIRS
 				 include
 				 FILES
 				 include/circuit/capabilities.hpp
+				 include/circuit/detail/expression_traits.hpp
 				 include/circuit/errors.hpp
+				 include/circuit/expression.hpp
 				 include/circuit/payloads.hpp
 				 include/circuit/values.hpp
 				 include/gates/gates.hpp
 				 include/gates/registry.hpp
 				 include/gates/traits.hpp
 	PRIVATE src/circuit/gates.cpp
 				src/circuit/payloads.cpp
 				src/circuit/values.cpp
 )
 
diff --git a/src/qsvt_tools/include/circuit/capabilities.hpp b/src/qsvt_tools/include/circuit/capabilities.hpp
index 97cb936..c53245c 100644
--- a/src/qsvt_tools/include/circuit/capabilities.hpp
+++ b/src/qsvt_tools/include/circuit/capabilities.hpp
@@ -1,14 +1,47 @@
 #pragma once
 
+#include <boost/mp11/algorithm.hpp>
 #include <boost/mp11/list.hpp>
+#include <boost/mp11/set.hpp>
+#include <type_traits>
 
 namespace qsvt_tools::circuit {
 
 struct adjoint_capability {};
 struct control_capability {};
 struct shift_capability {};
 
 using unitary_capabilities = boost::mp11::
 		mp_list<adjoint_capability, control_capability, shift_capability>;
 
+template <class>
+struct expression_traits;
+
+template <class T>
+using capabilities_t =
+		typename expression_traits<std::remove_cvref_t<T>>::capabilities;
+
+template <class T, class Capability>
+inline constexpr bool has_capability_v =
+		boost::mp11::mp_contains<capabilities_t<T>, Capability>::value;
+
+template <class Subset, class Superset>
+concept CapabilitySubset = boost::mp11::mp_empty<
+		boost::mp11::mp_set_difference<Subset, Superset>>::value;
+
+template <class T>
+concept Expression = requires {
+	typename expression_traits<std::remove_cvref_t<T>>::capabilities;
+	typename expression_traits<std::remove_cvref_t<T>>::category;
+};
+
+template <class T>
+concept Adjointable = Expression<T> && has_capability_v<T, adjoint_capability>;
+
+template <class T>
+concept Controllable = Expression<T> && has_capability_v<T, control_capability>;
+
+template <class T>
+concept Relocatable = Expression<T> && has_capability_v<T, shift_capability>;
+
 }  // namespace qsvt_tools::circuit
diff --git a/src/qsvt_tools/include/circuit/detail/expression_traits.hpp b/src/qsvt_tools/include/circuit/detail/expression_traits.hpp
new file mode 100644
index 0000000..7057cee
--- /dev/null
+++ b/src/qsvt_tools/include/circuit/detail/expression_traits.hpp
@@ -0,0 +1,99 @@
+#pragma once
+
+#include <circuit/capabilities.hpp>
+#include <gates/registry.hpp>
+
+#include <boost/mp11/algorithm.hpp>
+#include <boost/mp11/set.hpp>
+
+namespace qsvt_tools::circuit {
+
+template <gates::UnitaryGate G>
+class GateExpr;
+template <Expression... E>
+class StaticSequence;
+template <Expression Round>
+class DynSeq;
+template <Adjointable E>
+class AdjointExpr;
+template <Controllable E>
+class ControlExpr;
+template <Relocatable E>
+class ShiftExpr;
+template <Expression E>
+class SharedExpr;
+template <class Caps, Expression E>
+class WeakenedExpr;
+
+namespace detail {
+
+struct gate_category {};
+struct static_sequence_category {};
+struct dynamic_sequence_category {};
+struct adjoint_category {};
+struct control_category {};
+struct shift_category {};
+struct shared_category {};
+struct weakened_category {};
+
+template <class Caps>
+using unique_capabilities = boost::mp11::mp_unique<Caps>;
+
+template <class... E>
+using sequence_capabilities =
+		boost::mp11::mp_set_intersection<unitary_capabilities,
+                                     capabilities_t<E>...>;
+
+}  // namespace detail
+
+template <gates::UnitaryGate G>
+struct expression_traits<GateExpr<G>> {
+	using capabilities =
+			detail::unique_capabilities<typename gates::gate_traits<G>::capabilities>;
+	using category = detail::gate_category;
+};
+
+template <Expression... E>
+struct expression_traits<StaticSequence<E...>> {
+	using capabilities = detail::sequence_capabilities<E...>;
+	using category = detail::static_sequence_category;
+};
+
+template <Expression Round>
+struct expression_traits<DynSeq<Round>> {
+	using capabilities = detail::unique_capabilities<capabilities_t<Round>>;
+	using category = detail::dynamic_sequence_category;
+};
+
+template <Adjointable E>
+struct expression_traits<AdjointExpr<E>> {
+	using capabilities = detail::unique_capabilities<capabilities_t<E>>;
+	using category = detail::adjoint_category;
+};
+
+template <Controllable E>
+struct expression_traits<ControlExpr<E>> {
+	using capabilities = detail::unique_capabilities<capabilities_t<E>>;
+	using category = detail::control_category;
+};
+
+template <Relocatable E>
+struct expression_traits<ShiftExpr<E>> {
+	using capabilities = detail::unique_capabilities<capabilities_t<E>>;
+	using category = detail::shift_category;
+};
+
+template <Expression E>
+struct expression_traits<SharedExpr<E>> {
+	using capabilities = detail::unique_capabilities<capabilities_t<E>>;
+	using category = detail::shared_category;
+};
+
+template <class Caps, Expression E>
+	requires CapabilitySubset<Caps, capabilities_t<E>>
+struct expression_traits<WeakenedExpr<Caps, E>> {
+	using capabilities = detail::unique_capabilities<Caps>;
+	using category = detail::weakened_category;
+};
+
+}  // namespace qsvt_tools::circuit
diff --git a/src/qsvt_tools/include/circuit/expression.hpp b/src/qsvt_tools/include/circuit/expression.hpp
new file mode 100644
index 0000000..02c5a76
--- /dev/null
+++ b/src/qsvt_tools/include/circuit/expression.hpp
@@ -0,0 +1,264 @@
+#pragma once
+
+#include <circuit/detail/expression_traits.hpp>
+#include <circuit/values.hpp>
+
+#include <concepts>
+#include <cstddef>
+#include <memory>
+#include <ranges>
+#include <span>
+#include <tuple>
+#include <type_traits>
+#include <utility>
+#include <vector>
+
+namespace qsvt_tools::circuit {
+
+template <gates::UnitaryGate G>
+class GateExpr final {
+	static_assert(std::same_as<G, std::remove_cvref_t<G>>);
+
+ public:
+	explicit constexpr GateExpr(G value) noexcept(
+			std::is_nothrow_move_constructible_v<G>)
+			: value_(std::move(value)) {}
+
+	[[nodiscard]] constexpr auto value() const& noexcept -> G const& {
+		return value_;
+	}
+	[[nodiscard]] auto value() && -> G const& = delete;
+	[[nodiscard]] auto value() const&& -> G const& = delete;
+
+ private:
+	G value_;
+};
+
+template <Expression... E>
+class StaticSequence final {
+	static_assert((std::same_as<E, std::remove_cvref_t<E>> && ...));
+
+ public:
+	explicit constexpr StaticSequence(E... expressions) noexcept(
+			(std::is_nothrow_move_constructible_v<E> && ...))
+			: expressions_(std::move(expressions)...) {}
+
+	[[nodiscard]] constexpr auto expressions() const& noexcept
+			-> std::tuple<E...> const& {
+		return expressions_;
+	}
+	[[nodiscard]] auto expressions() && -> std::tuple<E...> const& = delete;
+	[[nodiscard]] auto expressions() const&& -> std::tuple<E...> const& = delete;
+
+ private:
+	std::tuple<E...> expressions_;
+};
+
+template <Expression Round>
+class DynSeq final {
+	static_assert(std::same_as<Round, std::remove_cvref_t<Round>>);
+
+ public:
+	explicit DynSeq(std::vector<Round> expressions) noexcept
+			: expressions_(std::move(expressions)) {}
+
+	[[nodiscard]] auto expressions() const& noexcept -> std::span<Round const> {
+		return expressions_;
+	}
+	[[nodiscard]] auto expressions() && -> std::span<Round const> = delete;
+	[[nodiscard]] auto expressions() const&& -> std::span<Round const> = delete;
+
+ private:
+	std::vector<Round> expressions_;
+};
+
+template <Adjointable E>
+class AdjointExpr final {
+	static_assert(std::same_as<E, std::remove_cvref_t<E>>);
+
+ public:
+	explicit constexpr AdjointExpr(E expression) noexcept(
+			std::is_nothrow_move_constructible_v<E>)
+			: expression_(std::move(expression)) {}
+
+	[[nodiscard]] constexpr auto expression() const& noexcept -> E const& {
+		return expression_;
+	}
+	[[nodiscard]] auto expression() && -> E const& = delete;
+	[[nodiscard]] auto expression() const&& -> E const& = delete;
+
+ private:
+	E expression_;
+};
+
+template <Controllable E>
+class ControlExpr final {
+	static_assert(std::same_as<E, std::remove_cvref_t<E>>);
+
+ public:
+	ControlExpr(E expression, Controls controls) noexcept(
+			std::is_nothrow_move_constructible_v<E>)
+			: expression_(std::move(expression)), controls_(std::move(controls)) {}
+
+	[[nodiscard]] auto expression() const& noexcept -> E const& {
+		return expression_;
+	}
+	[[nodiscard]] auto expression() && -> E const& = delete;
+	[[nodiscard]] auto expression() const&& -> E const& = delete;
+
+	[[nodiscard]] auto controls() const& noexcept -> Controls const& {
+		return controls_;
+	}
+	[[nodiscard]] auto controls() && -> Controls const& = delete;
+	[[nodiscard]] auto controls() const&& -> Controls const& = delete;
+
+ private:
+	E expression_;
+	Controls controls_;
+};
+
+template <Relocatable E>
+class ShiftExpr final {
+	static_assert(std::same_as<E, std::remove_cvref_t<E>>);
+
+ public:
+	constexpr ShiftExpr(E expression, QubitOffset offset) noexcept(
+			std::is_nothrow_move_constructible_v<E>)
+			: expression_(std::move(expression)), offset_(offset) {}
+
+	[[nodiscard]] constexpr auto expression() const& noexcept -> E const& {
+		return expression_;
+	}
+	[[nodiscard]] auto expression() && -> E const& = delete;
+	[[nodiscard]] auto expression() const&& -> E const& = delete;
+
+	[[nodiscard]] constexpr auto offset() const noexcept -> QubitOffset {
+		return offset_;
+	}
+
+ private:
+	E expression_;
+	QubitOffset offset_;
+};
+
+template <Expression E>
+class SharedExpr final {
+	static_assert(std::same_as<E, std::remove_cvref_t<E>>);
+
+ public:
+	explicit SharedExpr(E expression)
+			: expression_(std::make_shared<E const>(std::move(expression))) {}
+
+	[[nodiscard]] auto expression() const& noexcept -> E const& {
+		return *expression_;
+	}
+	[[nodiscard]] auto expression() && -> E const& = delete;
+	[[nodiscard]] auto expression() const&& -> E const& = delete;
+
+	[[nodiscard]] auto identity() const& noexcept -> E const* {
+		return expression_.get();
+	}
+	[[nodiscard]] auto identity() && -> E const* = delete;
+	[[nodiscard]] auto identity() const&& -> E const* = delete;
+
+ private:
+	std::shared_ptr<E const> expression_;
+};
+
+template <class Caps, Expression E>
+class WeakenedExpr final {
+	static_assert(std::same_as<E, std::remove_cvref_t<E>>);
+
+ public:
+	explicit constexpr WeakenedExpr(E expression) noexcept(
+			std::is_nothrow_move_constructible_v<E>)
+			: expression_(std::move(expression)) {}
+
+	[[nodiscard]] constexpr auto expression() const& noexcept -> E const& {
+		return expression_;
+	}
+	[[nodiscard]] auto expression() && -> E const& = delete;
+	[[nodiscard]] auto expression() const&& -> E const& = delete;
+
+ private:
+	E expression_;
+};
+
+namespace detail {
+
+template <class Round, std::ranges::input_range R>
+[[nodiscard]] auto materialize_expressions(R&& range) -> std::vector<Round> {
+	auto expressions = std::vector<Round>{};
+	if constexpr (std::ranges::sized_range<R>) {
+		expressions.reserve(static_cast<std::size_t>(std::ranges::size(range)));
+	} else if constexpr (std::ranges::forward_range<R>) {
+		expressions.reserve(static_cast<std::size_t>(std::ranges::distance(range)));
+	}
+
+	for (auto&& expression : range) {
+		expressions.emplace_back(std::forward<decltype(expression)>(expression));
+	}
+	return expressions;
+}
+
+}  // namespace detail
+
+template <gates::UnitaryGate G>
+[[nodiscard]] constexpr auto gate(G&& value)
+		-> GateExpr<std::remove_cvref_t<G>> {
+	return GateExpr<std::remove_cvref_t<G>>{std::forward<G>(value)};
+}
+
+template <Expression... E>
+[[nodiscard]] constexpr auto sequence(E&&... expressions)
+		-> StaticSequence<std::remove_cvref_t<E>...> {
+	return StaticSequence<std::remove_cvref_t<E>...>{
+			std::forward<E>(expressions)...};
+}
+
+template <std::ranges::input_range R>
+	requires Expression<std::remove_cvref_t<std::ranges::range_value_t<R>>>
+[[nodiscard]] auto sequence(R&& expressions)
+		-> DynSeq<std::remove_cvref_t<std::ranges::range_value_t<R>>> {
+	using round_type = std::remove_cvref_t<std::ranges::range_value_t<R>>;
+	if constexpr (std::same_as<R, std::vector<round_type>>) {
+		return DynSeq<round_type>{std::forward<R>(expressions)};
+	} else {
+		return DynSeq<round_type>{detail::materialize_expressions<round_type>(
+				std::forward<R>(expressions))};
+	}
+}
+
+template <Adjointable E>
+[[nodiscard]] constexpr auto adjoint(E&& expression)
+		-> AdjointExpr<std::remove_cvref_t<E>> {
+	return AdjointExpr<std::remove_cvref_t<E>>{std::forward<E>(expression)};
+}
+
+template <Controllable E>
+[[nodiscard]] auto control(E&& expression, Controls controls)
+		-> ControlExpr<std::remove_cvref_t<E>> {
+	return ControlExpr<std::remove_cvref_t<E>>{std::forward<E>(expression),
+	                                           std::move(controls)};
+}
+
+template <Relocatable E>
+[[nodiscard]] constexpr auto shift(E&& expression, QubitOffset offset)
+		-> ShiftExpr<std::remove_cvref_t<E>> {
+	return ShiftExpr<std::remove_cvref_t<E>>{std::forward<E>(expression), offset};
+}
+
+template <Expression E>
+[[nodiscard]] auto share(E&& expression) -> SharedExpr<std::remove_cvref_t<E>> {
+	return SharedExpr<std::remove_cvref_t<E>>{std::forward<E>(expression)};
+}
+
+template <class Caps, Expression E>
+	requires CapabilitySubset<Caps, capabilities_t<E>>
+[[nodiscard]] constexpr auto weaken(E&& expression)
+		-> WeakenedExpr<Caps, std::remove_cvref_t<E>> {
+	return WeakenedExpr<Caps, std::remove_cvref_t<E>>{
+			std::forward<E>(expression)};
+}
+
+}  // namespace qsvt_tools::circuit
diff --git a/test/qsvt_tools/CMakeLists.txt b/test/qsvt_tools/CMakeLists.txt
index d809780..9da3bd4 100644
--- a/test/qsvt_tools/CMakeLists.txt
+++ b/test/qsvt_tools/CMakeLists.txt
@@ -1,15 +1,16 @@
 add_executable(unit_tests_circuit_core)
 target_sources(
 	unit_tests_circuit_core
 	PRIVATE circuit_values_tests.cpp
 				circuit_payload_tests.cpp
+				circuit_expression_tests.cpp
 				gate_registry_tests.cpp
 )
 target_link_libraries(
 	unit_tests_circuit_core
 	PRIVATE quest_qsvt::quest_qsvt_warnings
 					quest_qsvt::quest_qsvt_options
 					Catch2::Catch2WithMain
 					quest_qsvt::circuit_core
 )
 
diff --git a/test/qsvt_tools/circuit_expression_tests.cpp b/test/qsvt_tools/circuit_expression_tests.cpp
new file mode 100644
index 0000000..5e36c00
--- /dev/null
+++ b/test/qsvt_tools/circuit_expression_tests.cpp
@@ -0,0 +1,438 @@
+#if defined(__clang__)
+#pragma clang diagnostic ignored "-Wc2y-extensions"
+#endif
+
+#include <circuit/expression.hpp>
+
+#include <algorithm>
+#include <array>
+#include <boost/mp11/algorithm.hpp>
+#include <boost/mp11/list.hpp>
+#include <boost/mp11/set.hpp>
+#include <catch2/catch_test_macros.hpp>
+#include <concepts>
+#include <cstddef>
+#include <span>
+#include <tuple>
+#include <type_traits>
+#include <utility>
+#include <vector>
+
+namespace {
+
+using namespace qsvt_tools::circuit;
+using namespace qsvt_tools::gates;
+
+using no_capabilities = boost::mp11::mp_list<>;
+using adjoint_capabilities = boost::mp11::mp_list<adjoint_capability>;
+using control_capabilities = boost::mp11::mp_list<control_capability>;
+using shift_capabilities = boost::mp11::mp_list<shift_capability>;
+using adjoint_shift_capabilities =
+		boost::mp11::mp_list<adjoint_capability, shift_capability>;
+using control_shift_capabilities =
+		boost::mp11::mp_list<control_capability, shift_capability>;
+
+struct not_an_expression final {};
+
+template <class E>
+concept can_adjoint =
+		requires(E&& expression) { adjoint(std::forward<E>(expression)); };
+
+template <class E>
+concept can_control = requires(E&& expression, Controls controls) {
+	control(std::forward<E>(expression), std::move(controls));
+};
+
+template <class E>
+concept can_shift = requires(E&& expression) {
+	shift(std::forward<E>(expression), QubitOffset{1});
+};
+
+template <class Caps, class E>
+concept can_weaken =
+		requires(E&& expression) { weaken<Caps>(std::forward<E>(expression)); };
+
+template <class E>
+concept exposes_execution = requires(E& expression) { expression.execute(); } ||
+                            requires(E& expression) { expression.apply(); } ||
+                            requires(E& expression) { expression.prepare(); };
+
+template <class E>
+concept exposes_backend = requires(E& expression) { expression.backend(); } ||
+                          requires(E& expression) { expression.qureg(); };
+
+template <class E>
+concept temporary_value_access = requires { std::declval<E>().value(); };
+
+template <class E>
+concept const_temporary_value_access =
+		requires { std::declval<E const>().value(); };
+
+template <class E>
+concept temporary_expressions_access =
+		requires { std::declval<E>().expressions(); };
+
+template <class E>
+concept const_temporary_expressions_access =
+		requires { std::declval<E const>().expressions(); };
+
+template <class E>
+concept temporary_expression_access =
+		requires { std::declval<E>().expression(); };
+
+template <class E>
+concept const_temporary_expression_access =
+		requires { std::declval<E const>().expression(); };
+
+template <class E>
+concept temporary_controls_access = requires { std::declval<E>().controls(); };
+
+template <class E>
+concept const_temporary_controls_access =
+		requires { std::declval<E const>().controls(); };
+
+template <class E>
+concept temporary_identity_access = requires { std::declval<E>().identity(); };
+
+template <class E>
+concept const_temporary_identity_access =
+		requires { std::declval<E const>().identity(); };
+
+template <class E>
+concept temporary_offset_access = requires { std::declval<E>().offset(); };
+
+template <class E>
+inline constexpr bool unique_capabilities_v =
+		std::same_as<capabilities_t<E>, boost::mp11::mp_unique<capabilities_t<E>>>;
+
+template <class... E>
+consteval auto all_are_final_without_backends(boost::mp11::mp_list<E...>)
+		-> bool {
+	return (
+			(!exposes_execution<E> && !exposes_backend<E> && std::is_final_v<E>) &&
+			...);
+}
+
+TEST_CASE("Expression traits are explicit and capability sets are type-safe",
+          "[circuit][expression]") {
+	using gate_expression = GateExpr<PauliX>;
+	using adjoint_only = WeakenedExpr<adjoint_capabilities, gate_expression>;
+	using control_only = WeakenedExpr<control_capabilities, gate_expression>;
+	using shift_only = WeakenedExpr<shift_capabilities, gate_expression>;
+	using no_capability = WeakenedExpr<no_capabilities, gate_expression>;
+	using attempted_strengthening =
+			WeakenedExpr<unitary_capabilities, control_only>;
+
+	STATIC_REQUIRE_FALSE(Expression<not_an_expression>);
+	STATIC_REQUIRE(Expression<gate_expression const&>);
+	STATIC_REQUIRE(Adjointable<gate_expression>);
+	STATIC_REQUIRE(Controllable<gate_expression>);
+	STATIC_REQUIRE(Relocatable<gate_expression>);
+	STATIC_REQUIRE(has_capability_v<gate_expression, adjoint_capability>);
+	STATIC_REQUIRE(has_capability_v<gate_expression, control_capability>);
+	STATIC_REQUIRE(has_capability_v<gate_expression, shift_capability>);
+
+	STATIC_REQUIRE(CapabilitySubset<no_capabilities, unitary_capabilities>);
+	STATIC_REQUIRE(CapabilitySubset<control_capabilities, unitary_capabilities>);
+	STATIC_REQUIRE_FALSE(
+			CapabilitySubset<unitary_capabilities, control_capabilities>);
+
+	STATIC_REQUIRE(can_adjoint<adjoint_only>);
+	STATIC_REQUIRE_FALSE(can_control<adjoint_only>);
+	STATIC_REQUIRE_FALSE(can_shift<adjoint_only>);
+	STATIC_REQUIRE_FALSE(can_adjoint<control_only>);
+	STATIC_REQUIRE(can_control<control_only>);
+	STATIC_REQUIRE_FALSE(can_shift<control_only>);
+	STATIC_REQUIRE_FALSE(can_adjoint<shift_only>);
+	STATIC_REQUIRE_FALSE(can_control<shift_only>);
+	STATIC_REQUIRE(can_shift<shift_only>);
+	STATIC_REQUIRE_FALSE(can_adjoint<no_capability>);
+	STATIC_REQUIRE_FALSE(can_control<no_capability>);
+	STATIC_REQUIRE_FALSE(can_shift<no_capability>);
+
+	STATIC_REQUIRE(can_weaken<control_capabilities, gate_expression>);
+	STATIC_REQUIRE_FALSE(can_weaken<unitary_capabilities, control_only>);
+	STATIC_REQUIRE_FALSE(can_weaken<adjoint_capabilities, control_only>);
+	STATIC_REQUIRE_FALSE(Expression<attempted_strengthening>);
+
+	STATIC_REQUIRE(unique_capabilities_v<gate_expression>);
+	STATIC_REQUIRE(unique_capabilities_v<adjoint_only>);
+	STATIC_REQUIRE(unique_capabilities_v<control_only>);
+	STATIC_REQUIRE(unique_capabilities_v<shift_only>);
+	STATIC_REQUIRE(unique_capabilities_v<no_capability>);
+}
+
+TEST_CASE("Every expression combinator has the exact category and capabilities",
+          "[circuit][expression]") {
+	using gate_expression = GateExpr<PauliX>;
+	using adjoint_shift =
+			WeakenedExpr<adjoint_shift_capabilities, gate_expression>;
+	using control_shift =
+			WeakenedExpr<control_shift_capabilities, gate_expression>;
+	using static_sequence = StaticSequence<adjoint_shift, control_shift>;
+	using dynamic_sequence = DynSeq<control_shift>;
+	using adjoint_expression = AdjointExpr<adjoint_shift>;
+	using control_expression = ControlExpr<control_shift>;
+	using shift_expression = ShiftExpr<control_shift>;
+	using shared_expression = SharedExpr<control_shift>;
+	using gate_result = decltype(gate(std::declval<PauliX>()));
+	using static_sequence_result = decltype(sequence(
+			std::declval<gate_expression>(), std::declval<gate_expression>()));
+	using dynamic_sequence_result =
+			decltype(sequence(std::declval<std::vector<gate_expression>>()));
+	using adjoint_result = decltype(adjoint(std::declval<gate_expression>()));
+	using control_result = decltype(control(std::declval<gate_expression>(),
+	                                        std::declval<Controls>()));
+	using shift_result =
+			decltype(shift(std::declval<gate_expression>(), QubitOffset{1}));
+	using shared_result = decltype(share(std::declval<gate_expression>()));
+	using weakened_result =
+			decltype(weaken<control_capabilities>(std::declval<gate_expression>()));
+
+	STATIC_REQUIRE(std::same_as<gate_result, gate_expression>);
+	STATIC_REQUIRE(
+			std::same_as<static_sequence_result,
+	                 StaticSequence<gate_expression, gate_expression>>);
+	STATIC_REQUIRE(
+			std::same_as<dynamic_sequence_result, DynSeq<gate_expression>>);
+	STATIC_REQUIRE(std::same_as<adjoint_result, AdjointExpr<gate_expression>>);
+	STATIC_REQUIRE(std::same_as<control_result, ControlExpr<gate_expression>>);
+	STATIC_REQUIRE(std::same_as<shift_result, ShiftExpr<gate_expression>>);
+	STATIC_REQUIRE(std::same_as<shared_result, SharedExpr<gate_expression>>);
+	STATIC_REQUIRE(
+			std::same_as<weakened_result,
+	                 WeakenedExpr<control_capabilities, gate_expression>>);
+
+	STATIC_REQUIRE(
+			std::same_as<typename expression_traits<gate_expression>::category,
+	                 qsvt_tools::circuit::detail::gate_category>);
+	STATIC_REQUIRE(
+			std::same_as<typename expression_traits<StaticSequence<>>::category,
+	                 qsvt_tools::circuit::detail::static_sequence_category>);
+	STATIC_REQUIRE(
+			std::same_as<typename expression_traits<dynamic_sequence>::category,
+	                 qsvt_tools::circuit::detail::dynamic_sequence_category>);
+	STATIC_REQUIRE(
+			std::same_as<typename expression_traits<adjoint_expression>::category,
+	                 qsvt_tools::circuit::detail::adjoint_category>);
+	STATIC_REQUIRE(
+			std::same_as<typename expression_traits<control_expression>::category,
+	                 qsvt_tools::circuit::detail::control_category>);
+	STATIC_REQUIRE(
+			std::same_as<typename expression_traits<shift_expression>::category,
+	                 qsvt_tools::circuit::detail::shift_category>);
+	STATIC_REQUIRE(
+			std::same_as<typename expression_traits<shared_expression>::category,
+	                 qsvt_tools::circuit::detail::shared_category>);
+	STATIC_REQUIRE(
+			std::same_as<typename expression_traits<control_shift>::category,
+	                 qsvt_tools::circuit::detail::weakened_category>);
+
+	STATIC_REQUIRE(
+			std::same_as<capabilities_t<gate_expression>, unitary_capabilities>);
+	STATIC_REQUIRE(
+			std::same_as<capabilities_t<StaticSequence<>>, unitary_capabilities>);
+	STATIC_REQUIRE(
+			std::same_as<capabilities_t<static_sequence>, shift_capabilities>);
+	STATIC_REQUIRE(std::same_as<capabilities_t<dynamic_sequence>,
+	                            control_shift_capabilities>);
+	STATIC_REQUIRE(std::same_as<capabilities_t<adjoint_expression>,
+	                            adjoint_shift_capabilities>);
+	STATIC_REQUIRE(std::same_as<capabilities_t<control_expression>,
+	                            control_shift_capabilities>);
+	STATIC_REQUIRE(std::same_as<capabilities_t<shift_expression>,
+	                            control_shift_capabilities>);
+	STATIC_REQUIRE(std::same_as<capabilities_t<shared_expression>,
+	                            control_shift_capabilities>);
+	STATIC_REQUIRE(
+			std::same_as<capabilities_t<control_shift>, control_shift_capabilities>);
+
+	STATIC_REQUIRE(unique_capabilities_v<StaticSequence<>>);
+	STATIC_REQUIRE(unique_capabilities_v<static_sequence>);
+	STATIC_REQUIRE(unique_capabilities_v<dynamic_sequence>);
+	STATIC_REQUIRE(unique_capabilities_v<adjoint_expression>);
+	STATIC_REQUIRE(unique_capabilities_v<control_expression>);
+	STATIC_REQUIRE(unique_capabilities_v<shift_expression>);
+	STATIC_REQUIRE(unique_capabilities_v<shared_expression>);
+}
+
+TEST_CASE("Expression combinators own values and expose const-only access",
+          "[circuit][expression]") {
+	auto const gate_expression = gate(PauliX{Qubit{4U}});
+	using gate_expression_type = decltype(gate_expression);
+	STATIC_REQUIRE(std::same_as<std::remove_cvref_t<gate_expression_type>,
+	                            GateExpr<PauliX>>);
+	STATIC_REQUIRE(
+			std::same_as<decltype(std::declval<GateExpr<PauliX>&>().value()),
+	                 PauliX const&>);
+	CHECK(gate_expression.value().targets().front() == Qubit{4U});
+
+	constexpr auto empty = sequence();
+	STATIC_REQUIRE(empty.expressions() == std::tuple{});
+	constexpr auto empty_adjoint = adjoint(empty);
+	using empty_adjoint_type = std::remove_cvref_t<decltype(empty_adjoint)>;
+	STATIC_REQUIRE(
+			std::same_as<decltype(std::declval<empty_adjoint_type&>().expression()),
+	                 StaticSequence<> const&>);
+	constexpr auto empty_shifted = shift(empty_adjoint, QubitOffset{7});
+	constexpr auto empty_weakened = weaken<no_capabilities>(empty_shifted);
+	STATIC_REQUIRE(empty_shifted.offset() == QubitOffset{7});
+	STATIC_REQUIRE(empty_weakened.expression().offset() == QubitOffset{7});
+
+	auto static_sequence =
+			sequence(gate(PauliX{Qubit{1U}}), gate(PauliY{Qubit{2U}}));
+	using static_sequence_type = decltype(static_sequence);
+	using static_storage = std::tuple<GateExpr<PauliX>, GateExpr<PauliY>>;
+	STATIC_REQUIRE(std::same_as<
+								 decltype(std::declval<static_sequence_type&>().expressions()),
+								 static_storage const&>);
+	CHECK(std::get<0>(static_sequence.expressions()).value().targets().front() ==
+	      Qubit{1U});
+	CHECK(std::get<1>(static_sequence.expressions()).value().targets().front() ==
+	      Qubit{2U});
+
+	using round_type = GateExpr<PauliX>;
+	auto input = std::vector<round_type>(3U, gate(PauliX{Qubit{9U}}));
+	auto dynamic_sequence = sequence(input);
+	using dynamic_sequence_type = decltype(dynamic_sequence);
+	STATIC_REQUIRE(std::same_as<dynamic_sequence_type, DynSeq<round_type>>);
+	STATIC_REQUIRE(std::same_as<
+								 decltype(std::declval<dynamic_sequence_type&>().expressions()),
+								 std::span<round_type const>>);
+	input.clear();
+	CHECK(dynamic_sequence.expressions().size() == 3U);
+	CHECK(dynamic_sequence.expressions().front().value().targets().front() ==
+	      Qubit{9U});
+
+	auto const controls_value =
+			std::array{Control{Qubit{2U}, false}, Control{Qubit{5U}, true}};
+	auto controls = Controls::make(controls_value);
+	REQUIRE(controls);
+	auto controlled = control(gate(PauliZ{Qubit{7U}}), std::move(*controls));
+	using controlled_type = decltype(controlled);
+	STATIC_REQUIRE(
+			std::same_as<decltype(std::declval<controlled_type&>().expression()),
+	                 GateExpr<PauliZ> const&>);
+	STATIC_REQUIRE(
+			std::same_as<decltype(std::declval<controlled_type&>().controls()),
+	                 Controls const&>);
+	CHECK(std::ranges::equal(controlled.controls().values(), controls_value));
+
+	auto shifted = shift(gate(Hadamard{Qubit{3U}}), QubitOffset{-2});
+	using shifted_type = decltype(shifted);
+	STATIC_REQUIRE(
+			std::same_as<decltype(std::declval<shifted_type&>().expression()),
+	                 GateExpr<Hadamard> const&>);
+	STATIC_REQUIRE(std::same_as<decltype(std::declval<shifted_type&>().offset()),
+	                            QubitOffset>);
+	CHECK(shifted.offset() == QubitOffset{-2});
+
+	auto weakened = weaken<control_capabilities>(gate(TGate{Qubit{6U}}));
+	using weakened_type = decltype(weakened);
+	STATIC_REQUIRE(
+			std::same_as<decltype(std::declval<weakened_type&>().expression()),
+	                 GateExpr<TGate> const&>);
+	CHECK(weakened.expression().value().targets().front() == Qubit{6U});
+}
+
+TEST_CASE("Dynamic sequence type and template depth do not depend on degree",
+          "[circuit][expression]") {
+	using round_type = GateExpr<RotateZ>;
+	auto const round = gate(RotateZ{Qubit{0U}, Radians{0.25}});
+	auto degree_1 = sequence(std::vector<round_type>(1U, round));
+	auto degree_128 = sequence(std::vector<round_type>(128U, round));
+	auto degree_8105 = sequence(std::vector<round_type>(8105U, round));
+
+	STATIC_REQUIRE(std::same_as<decltype(degree_1), DynSeq<round_type>>);
+	STATIC_REQUIRE(std::same_as<decltype(degree_1), decltype(degree_128)>);
+	STATIC_REQUIRE(std::same_as<decltype(degree_128), decltype(degree_8105)>);
+	CHECK(degree_1.expressions().size() == 1U);
+	CHECK(degree_128.expressions().size() == 128U);
+	CHECK(degree_8105.expressions().size() == 8105U);
+}
+
+TEST_CASE(
+		"Range sequence preserves borrowed sources and transfers owned vectors",
+		"[circuit][expression]") {
+	using dynamic_gate = GateExpr<MultiQubitPhaseFlip>;
+	auto source = std::vector<dynamic_gate>{};
+	source.emplace_back(gate(MultiQubitPhaseFlip{{Qubit{3U}, Qubit{7U}}}));
+	source.emplace_back(gate(MultiQubitPhaseFlip{{Qubit{11U}}}));
+
+	auto copied = sequence(std::views::all(source));
+	CHECK(std::ranges::equal(source[0].value().targets(),
+	                         std::array{Qubit{3U}, Qubit{7U}}));
+	CHECK(
+			std::ranges::equal(source[1].value().targets(), std::array{Qubit{11U}}));
+	CHECK(std::ranges::equal(copied.expressions()[0].value().targets(),
+	                         source[0].value().targets()));
+	CHECK(std::ranges::equal(copied.expressions()[1].value().targets(),
+	                         source[1].value().targets()));
+
+	using fixed_gate = GateExpr<PauliX>;
+	auto owned = std::vector<fixed_gate>(4U, gate(PauliX{Qubit{13U}}));
+	auto const* owned_storage = owned.data();
+	auto transferred = sequence(std::move(owned));
+	CHECK(transferred.expressions().data() == owned_storage);
+}
+
+TEST_CASE(
+		"Shared expressions preserve explicit identity without exposing ownership",
+		"[circuit][expression]") {
+	auto const first = share(gate(PauliX{Qubit{1U}}));
+	auto const first_copy = first;
+	auto const second = share(gate(PauliX{Qubit{1U}}));
+	using shared_type = decltype(first);
+
+	STATIC_REQUIRE(
+			std::same_as<decltype(std::declval<shared_type&>().expression()),
+	                 GateExpr<PauliX> const&>);
+	STATIC_REQUIRE(std::same_as<decltype(std::declval<shared_type&>().identity()),
+	                            GateExpr<PauliX> const*>);
+	CHECK(first.identity() == first_copy.identity());
+	CHECK(first.identity() != second.identity());
+	CHECK(&first.expression() == first.identity());
+}
+
+TEST_CASE("Expression values expose neither mutation nor backend operations",
+          "[circuit][expression]") {
+	using gate_expression = GateExpr<PauliX>;
+	using static_sequence = StaticSequence<gate_expression>;
+	using dynamic_sequence = DynSeq<gate_expression>;
+	using adjoint_expression = AdjointExpr<gate_expression>;
+	using control_expression = ControlExpr<gate_expression>;
+	using shift_expression = ShiftExpr<gate_expression>;
+	using shared_expression = SharedExpr<gate_expression>;
+	using weakened_expression =
+			WeakenedExpr<control_capabilities, gate_expression>;
+	using expression_types =
+			boost::mp11::mp_list<gate_expression, static_sequence, dynamic_sequence,
+	                         adjoint_expression, control_expression,
+	                         shift_expression, shared_expression,
+	                         weakened_expression>;
+
+	STATIC_REQUIRE(all_are_final_without_backends(expression_types{}));
+	STATIC_REQUIRE_FALSE(temporary_value_access<gate_expression>);
+	STATIC_REQUIRE_FALSE(const_temporary_value_access<gate_expression>);
+	STATIC_REQUIRE_FALSE(temporary_expressions_access<static_sequence>);
+	STATIC_REQUIRE_FALSE(const_temporary_expressions_access<static_sequence>);
+	STATIC_REQUIRE_FALSE(temporary_expressions_access<dynamic_sequence>);
+	STATIC_REQUIRE_FALSE(const_temporary_expressions_access<dynamic_sequence>);
+	STATIC_REQUIRE_FALSE(temporary_expression_access<adjoint_expression>);
+	STATIC_REQUIRE_FALSE(const_temporary_expression_access<adjoint_expression>);
+	STATIC_REQUIRE_FALSE(temporary_expression_access<control_expression>);
+	STATIC_REQUIRE_FALSE(const_temporary_expression_access<control_expression>);
+	STATIC_REQUIRE_FALSE(temporary_controls_access<control_expression>);
+	STATIC_REQUIRE_FALSE(const_temporary_controls_access<control_expression>);
+	STATIC_REQUIRE_FALSE(temporary_expression_access<shift_expression>);
+	STATIC_REQUIRE_FALSE(const_temporary_expression_access<shift_expression>);
+	STATIC_REQUIRE(temporary_offset_access<shift_expression>);
+	STATIC_REQUIRE_FALSE(temporary_expression_access<shared_expression>);
+	STATIC_REQUIRE_FALSE(const_temporary_expression_access<shared_expression>);
+	STATIC_REQUIRE_FALSE(temporary_identity_access<shared_expression>);
+	STATIC_REQUIRE_FALSE(const_temporary_identity_access<shared_expression>);
+	STATIC_REQUIRE_FALSE(temporary_expression_access<weakened_expression>);
+	STATIC_REQUIRE_FALSE(const_temporary_expression_access<weakened_expression>);
+}
+
+}  // namespace
