# Task 18 report: typed Hermitianized GQSVT

## Result

Implemented the typed `Hermitianized` route and `Auto` dispatch without linking
legacy circuit/error-analysis objects into `qsvt_transforms`. The implementation
retains the source oracle structurally, uses a lazy adjoint branch, publishes the
exact C20/C24/C25 layouts, and preserves the admitted source guarantee.

Task 19 multiplication and the special C26 coherent Hermitian-only extraction
remain out of scope.

## Contract decisions

- The physical register order is response qubit 0, Hermitianization qubit 1,
  then the source register shifted by 2.
- Each barred walk lowers in exact physical order as `X(h)`, source `U` on
  `h=0`, lazy `U^dagger` on `h=1`, left reflection on `h=0`, right reflection
  on `h=1`, all open-controlled by the response qubit.
- `Hermitianized + None` exposes the full doubled C20 block through one
  validated `J_bar = |0>_response tensor (Pi_L direct-sum Pi_R)` isometry. It
  does not use legacy `J_R` metadata and does not select C26.
- `Odd` uses `J_R` as input and `J_L` as output. `Even` uses one pointer-identical
  `J_R` object for input and output.
- `Auto` selects `DirectHermitian` only when the complete direct-route contract
  validates; otherwise it selects `Hermitianized`. Explicit multiplication is
  still rejected.
- Isometry payloads retain a power-of-two ambient row dimension but now permit
  arbitrary normalized logical rank. This is required for unequal-rank
  `Pi_L direct-sum Pi_R`, whose column count need not be a power of two.

## Guarantee seam

`ProjectedUnitaryEncodingCircuit` now owns a shared immutable source
`BlockEncodingGuarantee`. The new admission overload validates and retains a
caller-supplied guarantee, including nonzero block/full-oracle errors,
provenance, observed defects, assumptions, and evidence. Existing convenience
admission constructs an explicit relative-to-the-admitted-block guarantee rather
than leaving the field absent.

Hermitianization copies this record, keeps `alpha`, `block_error`,
`full_oracle_error`, and observed source defects unchanged, wraps the source
provenance as `hermitianization(<source>)`, and appends only route-specific
evidence. It does not call or link legacy `src/error_analysis.cpp`.

## TDD transcript

### Guarantee RED

Command:

```text
cmake --build out/build/clion-clang-debug --target unit_tests_typed_encoding --parallel 4
```

Initial result: failed to compile because
`ProjectedUnitaryEncodingCircuit` had no `source_guarantee()` and there was no
`from_block_encoding(source, guarantee)` overload.

Minimal seam GREEN:

```text
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_typed_encoding '[guarantee]' --reporter compact
Filters: [guarantee]
All tests passed (13 assertions in 2 test cases)
```

### Route RED

Command:

```text
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_qsvt_transforms '[hermitianized]' --reporter compact
```

Initial result:

```text
FAILED: transform.has_value() for: false
FAILED: transform.has_value() for: false
FAILED: transform.has_value() for: false
FAILED: odd.has_value() for: false
test cases: 5 | 1 passed | 4 failed
assertions: 26 | 22 passed | 4 failed
```

The failures were the unsupported explicit/Auto Hermitianized routes and absent
C20/C24/C25 layouts, not test compilation failures.

Final route GREEN:

```text
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_qsvt_transforms '[hermitianized]' --reporter compact
Filters: [hermitianized]
All tests passed (389 assertions in 11 test cases)
```

## Independent reference evidence

The normative test oracle is independent of production graph traversal,
rotation-factor lowering, and layout construction:

1. It forms dense `U_bar`, `R_PiL_bar`, and `R_PiR_bar` directly from B16/B17.
2. It composes the complete response-plus-walk unitary from the admitted
   original 2-by-2 Ni control matrices in physical order.
3. It compares complete QuEST unitaries/states, including absolute phase.
4. It constructs `J_L`, `J_R`, and `J_bar` independently and compares extracted
   C24, C25, and C20 operators.
5. It independently evaluates the known Chebyshev coefficients through full
   SVD singular-value transforms and through the Hermitian dilation polynomial.

Covered numerical cases: square and rectangular complex non-Hermitian inputs,
nontrivial normalization, zero, rank-deficient/padded, clustered, near-unit
singular values, non-coordinate source isometries/reflections, degree zero,
rectangular right null directions with nonzero even response at zero,
unnormalized postselection probability, and outer-control interference.

Command and result:

```text
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_qsvt_transforms '[hermitianized][quest]' --reporter compact
Filters: [hermitianized] [quest]
All tests passed (232 assertions in 5 test cases)
```

## Legacy differential isolation

`gqsvt_hermitianized_legacy_oracle` is a legacy-only executable. It constructs
and executes legacy paper-conforming Odd and Even routes in its own process and
writes a neutral binary artifact. The typed executable reads only that artifact;
the two IR families are never co-linked. Legacy `None` metadata is deliberately
not normative because it records `J_R`, not the required full doubled C20
`J_bar`.

Command and result:

```text
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_qsvt_transforms '[hermitianized][legacy]' --reporter compact
Filters: [hermitianized] [legacy]
All tests passed (14 assertions in 1 test case)
```

The `qsvt_transforms` archive query lists only typed/core objects, including
`gqsvt_hermitianized.cpp`; it contains neither `error_analysis.cpp` nor
`qsvt_legacy_tools`.

## Mutation and storage evidence

- Removing the response open-control from `X(h)` fails the exact recorded
  controls and the complete dense-unitary comparison.
- Swapping `X`, source branches, or either reflection fails the exact five-leaf
  recording and dense B18/B19 comparison.
- Materializing dense `U_bar` changes the asserted unique payload byte count
  from the source payload size; materializing a separate `U^dagger` also changes
  unique payload count/identity and loses the asserted adjoint orientation.
- Degree 0/1/3 witnesses assert exactly `d` forward and `d` adjoint source
  occurrences and `d` controlled `X(h)` occurrences. Degree zero retains no
  unused oracle payload; each positive degree retains exactly one source
  payload with source-exact bytes.
- Copy/move and adjoint/shared wrappers retain layout pointer identity and
  unique source payload counts.

## Verification

Prescribed build command:

```text
cmake --build out/build/clion-clang-debug --target unit_tests_encoding unit_tests_qsvt --parallel 4
```

Result: exit 0. Ninja repeatedly printed its pre-existing
`premature end of file; recovering` warning and rebuilt more prerequisites than
expected, but both requested legacy targets linked successfully.

Affected typed/core target build:

```text
cmake --build out/build/clion-clang-debug --target unit_tests_qsvt_transforms unit_tests_typed_encoding unit_tests_circuit_core --parallel 4
```

Result: exit 0.

Full affected binaries:

```text
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_qsvt_transforms --reporter compact
All tests passed (2258 assertions in 39 test cases)

./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_typed_encoding --reporter compact
All tests passed (103 assertions in 8 test cases)

./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core --reporter compact
All tests passed (1971 assertions in 98 test cases)
```

Prescribed focused CTest regex:

```text
ctest --test-dir out/build/clion-clang-debug --output-on-failure -R '(hermitianiz|gqsvt.*hermitian|legacy-contract.*hermitian)'
100% tests passed, 0 tests failed out of 2
```

Catch-generated test names do not include the new source-level tags, so the
full typed transform binary above is the binding verification for the new
route. The two regex matches were the existing guarantee propagation and driver
Auto-route tests.

IR isolation fixtures:

```text
ctest --test-dir out/build/clion-clang-debug --output-on-failure -R '^cmake\.circuit_ir_'
100% tests passed, 0 tests failed out of 7
```

Final hygiene:

```text
git diff --check
```

Result: exit 0, no diagnostics.

The interactive shell emitted `(eval):5: parse error near 'end'` before many
commands due to the existing shell startup configuration. Commands themselves
ran and returned the exit statuses and test results recorded above.
