### Task 5: Add the capability-typed expression DSL

**Files:**
- Modify: `src/qsvt_tools/include/circuit/capabilities.hpp`
- Create: `src/qsvt_tools/include/circuit/expression.hpp`
- Create: `src/qsvt_tools/include/circuit/detail/expression_traits.hpp`
- Create: `test/qsvt_tools/circuit_expression_tests.cpp`
- Modify: `src/qsvt_tools/CMakeLists.txt`
- Modify: `test/qsvt_tools/CMakeLists.txt`

**Public interface:**

Task 4 already defines the three capability tags and `unitary_capabilities` in
`circuit/capabilities.hpp`; consume them here without redeclaration. Add:

```cpp
template<class>
struct expression_traits;  // intentionally undefined

template<class T>
using capabilities_t =
    typename expression_traits<std::remove_cvref_t<T>>::capabilities;

template<class T, class Capability>
inline constexpr bool has_capability_v =
    boost::mp11::mp_contains<capabilities_t<T>, Capability>::value;

template<class Subset, class Superset>
concept CapabilitySubset = boost::mp11::mp_empty<
    boost::mp11::mp_set_difference<Subset, Superset>>::value;

template<class T>
concept Expression = requires {
  typename expression_traits<std::remove_cvref_t<T>>::capabilities;
  typename expression_traits<std::remove_cvref_t<T>>::category;
};

template<class T>
concept Adjointable =
    Expression<T> && has_capability_v<T, adjoint_capability>;
template<class T>
concept Controllable =
    Expression<T> && has_capability_v<T, control_capability>;
template<class T>
concept Relocatable =
    Expression<T> && has_capability_v<T, shift_capability>;

template<UnitaryGate G> class GateExpr;
template<Expression... E> class StaticSequence;
template<Expression Round> class DynSeq;
template<Adjointable E> class AdjointExpr;
template<Controllable E> class ControlExpr;
template<Relocatable E> class ShiftExpr;
template<Expression E> class SharedExpr;
template<class Caps, Expression E> class WeakenedExpr;

template<UnitaryGate G>
[[nodiscard]] constexpr auto gate(G&&)
    -> GateExpr<std::remove_cvref_t<G>>;
template<Expression... E>
[[nodiscard]] constexpr auto sequence(E&&...)
    -> StaticSequence<std::remove_cvref_t<E>...>;
template<std::ranges::input_range R>
  requires Expression<
      std::remove_cvref_t<std::ranges::range_value_t<R>>>
[[nodiscard]] auto sequence(R&&)
    -> DynSeq<std::remove_cvref_t<std::ranges::range_value_t<R>>>;
template<Adjointable E> [[nodiscard]] constexpr auto adjoint(E&&);
template<Controllable E> [[nodiscard]] auto control(E&&, Controls);
template<Relocatable E>
[[nodiscard]] constexpr auto shift(E&&, QubitOffset);
template<Expression E>
[[nodiscard]] auto share(E&&) -> SharedExpr<std::remove_cvref_t<E>>;
template<class Caps, Expression E>
  requires CapabilitySubset<Caps, capabilities_t<E>>
[[nodiscard]] constexpr auto weaken(E&&)
    -> WeakenedExpr<Caps, std::remove_cvref_t<E>>;
```

`StaticSequence` stores a tuple, sequence capabilities are the MP11 intersection of child capability sets, `DynSeq<Round>` owns a private contiguous vector, and `SharedExpr` owns `shared_ptr<const E>` so copied wrappers preserve explicit identity.

**Controller-approved category/accessor contract:** Category tags live in
`circuit::detail` and are named `gate_category`, `static_sequence_category`,
`dynamic_sequence_category`, `adjoint_category`, `control_category`,
`shift_category`, `shared_category`, and `weakened_category`.
`GateExpr::value()` returns `G const&`; `StaticSequence::expressions()` returns
the owned tuple by const reference; `DynSeq::expressions()` returns
`span<Round const>`; adjoint/weakened wrappers expose `expression()` by const
reference; control exposes `expression()` and `controls()` by const reference;
shift exposes `expression()` and `offset()` by value; shared exposes
`expression()` by const reference and `identity()` as `E const*`, never the
owning `shared_ptr`. All storage is private and owned. Empty
`StaticSequence<>` has `unitary_capabilities`.

- [ ] Write type-level tests for every combinator and capability intersection.
- [ ] Add negative `requires` assertions showing unsupported adjoint/control/shift and capability strengthening fail to instantiate.
- [ ] Assert degree 1, 128, and 8105 ranges all produce exactly the same `DynSeq` C++ type.
- [ ] Assert expression values expose no execution/backend methods and no mutable child access.
- [ ] Implement the DSL and keep every combinator pure.

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core --parallel 4
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  '[circuit][expression]'
```

- [ ] Commit.

```text
feat(circuit): add typed expression composition
```
