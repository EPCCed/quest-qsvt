# Task 5 Report: Capability-Typed Immutable Expression DSL

## Status

Complete on `codex/deterministic-typed-dag`.

- Base: `cc70cf5ed04d593a1d6305a1f6b275aa876dd94a`
- Commit: `ce33b42fbf3fe8e3fbb219c49486cf93951d39a6`
  (`feat(circuit): add typed expression composition`)
- Scope: exactly the six files listed in the Task 5 brief
- `.superpowers/` remained untracked and was never staged

## Controller Clarification

The approved design named only `frozen_expression_category` and did not define
the Task 5 categories or read-only accessor vocabulary needed by Task 6. Work
stopped before tests or production API were bound. The controller approved:

- detail categories `gate_category`, `static_sequence_category`,
  `dynamic_sequence_category`, `adjoint_category`, `control_category`,
  `shift_category`, `shared_category`, and `weakened_category`;
- const-only `value()`, `expressions()`, `expression()`, `controls()`,
  `offset()`, and `identity()` accessors with the exact return types recorded in
  the brief discussion;
- `unitary_capabilities` as the empty static sequence identity;
- raw identity observation for `SharedExpr`, without exposing its owning
  `shared_ptr`.

The category tags live in `circuit::detail` as requested.

## TDD Evidence

### Initial RED

The new expression test source and its `unit_tests_circuit_core` registration
were added before any production expression header existed.

```text
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core --parallel 4
```

The build reached dependency scanning and failed for the intended reason:

```text
test/qsvt_tools/circuit_expression_tests.cpp:5:10:
fatal error: 'circuit/expression.hpp' file not found
```

### Initial GREEN and refactor

The minimal capability traits and immutable wrappers were then implemented.

```text
All tests passed (90 assertions in 6 test cases)
```

Exact combinator return types and every approved accessor type were added during
the green refactor, producing 99 assertions in the same six cases.

### Lifetime and borrowed-range RED/GREEN

Independent review found two issues before commit:

1. non-owning accessors were callable on temporary wrappers and could return an
   immediately dangling reference, span, or pointer;
2. a temporary non-owning `ref_view` was treated as an owning rvalue range and
   moved elements out of its lvalue source.

Negative temporary-inspection assertions and observable borrowed/owned range
regressions were added first. The build failed with the expected static
assertions because temporary access was still well-formed. The implementation
then:

- const-lvalue-qualified every non-owning accessor and deleted both nonconst and
  const rvalue overloads;
- forwarded the yielded element reference category rather than the range
  object's value category;
- added an exact rvalue `std::vector<Round>` transfer path.

Final focused result:

```text
All tests passed (125 assertions in 7 test cases)
```

The range regression proves a temporary `ref_view` preserves its source gates,
while an owned rvalue vector transfers the same contiguous storage pointer.

## Type and Capability Matrix

| Expression | Category | Capability rule | Read-only view |
|---|---|---|---|
| `GateExpr<G>` | `gate_category` | unique `gate_traits<G>::capabilities` | `G const&` |
| `StaticSequence<E...>` | `static_sequence_category` | MP11 intersection of children | `tuple<E...> const&` |
| `StaticSequence<>` | `static_sequence_category` | full `unitary_capabilities` identity | empty tuple |
| `DynSeq<Round>` | `dynamic_sequence_category` | unique `capabilities_t<Round>` | `span<Round const>` |
| `AdjointExpr<E>` | `adjoint_category` | unique child capabilities | `E const&` |
| `ControlExpr<E>` | `control_category` | unique child capabilities | `E const&`, `Controls const&` |
| `ShiftExpr<E>` | `shift_category` | unique child capabilities | `E const&`, offset by value |
| `SharedExpr<E>` | `shared_category` | unique child capabilities | `E const&`, `E const*` identity |
| `WeakenedExpr<Caps, E>` | `weakened_category` | unique requested subset | `E const&` |

`expression_traits` remains an undefined primary. Each valid wrapper has an
explicit specialization. Static sequence intersection is a single
`mp_set_intersection` anchored by `unitary_capabilities`; there is no recursive
metaprogram. A strengthening `WeakenedExpr` does not model `Expression`, and the
`weaken` combinator is unavailable unless `Caps` is a subset of the child's
capabilities.

## Degree-Type Proof

Runtime degrees 1, 128, and 8105 are all constructed from a homogeneous range of
`GateExpr<RotateZ>` and statically proven to have exactly this type:

```text
DynSeq<GateExpr<RotateZ>>
```

Only the private vector length changes. Template type and depth do not depend on
degree. Sized ranges reserve once, and an owned rvalue vector transfers its
allocation directly.

## Immutability, Ownership, and Identity

- All wrapper storage is private and owned by value, tuple, vector, or
  `shared_ptr<const E>`.
- Every child/container accessor returns only const data and is unavailable on
  temporaries; the value-returning `offset()` remains safe on a temporary.
- No wrapper exposes execution, preparation, backend, QuEST, or mutable
  collection methods.
- Variadic combinators forward lvalues as copies and rvalues as moves into owned
  values.
- Generic ranges preserve the reference category yielded by their iterators;
  borrowed lvalue sources are not mutated by a temporary view.
- `ControlExpr` owns the moved `Controls` value.
- Copies of one `SharedExpr` have identical raw identity pointers; independent
  `share` calls over equal values have distinct identity pointers. No owning
  pointer is public.

## Compile-Time Negative Proofs

The Catch2 source statically proves that:

- adjoint/control/shift are unavailable when their capability is absent;
- weakening to a superset or an unrelated capability is unavailable;
- an attempted strengthening wrapper does not model `Expression`;
- all temporary ref/span/pointer access is unavailable for nonconst and const
  rvalues.

Standalone syntax-only checks provided a second compiler-level proof:

- the negative `requires` assertions compile successfully;
- an actual unsupported `adjoint` call fails with an unsatisfied
  `Adjointable` constraint;
- an actual capability-strengthening call fails with an unsatisfied
  `CapabilitySubset` constraint.

## Final Verification

```text
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core public_header_checks --parallel 4
```

Result: success. `capabilities.hpp`, `detail/expression_traits.hpp`, and
`expression.hpp` each compile standalone through the core public-header checks.

```text
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  '[circuit][expression]'
All tests passed (125 assertions in 7 test cases)

./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core
All tests passed (414 assertions in 32 test cases)
```

Additional audits:

- `clang-format --dry-run --Werror`: success for all four C++ files;
- `git diff --check` and `git diff --cached --check`: success;
- staged path list: exactly the six Task 5 files;
- forbidden dependency scan: no QuEST/Qureg, spdlog/logging, legacy gate IR,
  sampling, stochastic/channel, density-matrix, or RNG references in core;
- `.superpowers/` was excluded from the commit.

## Self-Review and Concerns

The only Important review findings were the temporary-access lifetime hole and
temporary-`ref_view` move bug. Both were reproduced by failing tests and fixed
before commit. No Critical findings or known Task 5 contract issues remain.

For a truly single-pass unsized input range, its length cannot be known before
consumption, so the private vector uses normal amortized growth. Sized and
forward ranges reserve once, and the intended runtime-degree vector path
transfers or reserves one contiguous allocation without degree-dependent
templates.
