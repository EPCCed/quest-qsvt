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
- Postselection is validated as exactly `None`, `Odd`, or `Even` before any
  route is built. Unknown enum values cannot fall through to the full C20
  branch.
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
evidence. The generalized route clears the unsupported
`polynomial_has_required_parity`, `qsvt_bounded`, and
`reference_contractive` flags instead of inheriting source-transform claims.

The direct route now also derives its guarantee from `source_guarantee()`.
It preserves nonzero block/full-oracle errors, source provenance, assumptions,
and observed defects, fills route-observed Hermiticity evidence only when the
source did not provide it, clears the same unsupported transform-specific
flags, and appends direct-route provenance. Neither route calls or links legacy
`src/error_analysis.cpp`.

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
All tests passed (466 assertions in 13 test cases)
```

### Review-fix RED/GREEN cycles

Direct/Auto source-guarantee RED:

```text
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_qsvt_transforms \
  'typed direct and Auto GQSVT preserve the source guarantee' --reporter compact
FAILED: guarantee.block_error == 0.125 for: 0.0 == 0.125
FAILED: guarantee.full_oracle_error.has_value() for: false
test cases: 1 | 1 failed
assertions: 7 | 5 passed | 2 failed
```

After deriving the route certificate from `encoding.source_guarantee()` and
appending direct-route evidence, the focused test passed all 35 assertions for
both explicit Direct and Auto.

Unknown-postselection RED:

```text
FAILED: !(result.has_value()) for: !true
test cases: 1 | 1 failed
assertions: 4 | 3 passed | 1 failed
```

The failing explicit Hermitianized case demonstrated that enum value 255 was
being interpreted as `None`. A domain check at the public dispatcher made both
explicit Hermitianized and Auto pass all 9 focused assertions.

Hostile inherited-flags RED:

```text
FAILED: !polynomial_has_required_parity for: !true
FAILED: !qsvt_bounded for: !true
FAILED: !reference_contractive for: !true
test cases: 1 | 1 failed
assertions: 23 | 20 passed | 3 failed
```

Clearing only those three transform-specific fields made the focused guarantee
test pass while its nonzero block/full-oracle errors and observed unitary,
isometry, and oracle defects remained unchanged. The expanded storage version
of that test now passes 55 assertions.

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
unnormalized postselection probability, and outer-control interference. The
padding case now includes a canonical 1-by-3 input padded to 1-by-4, its 5-by-5
canonical unitary dilation identity-extended to ambient dimension 8, and a
rank-4 right isometry with `PiL.cols() + PiR.cols() = 5 < U.rows()`. Independent
dense, SVD, and QuEST checks agree on the nonzero even `p(0)` response over all
three right-null directions, including the explicit fourth padding coordinate.

Command and result:

```text
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_qsvt_transforms '[hermitianized][quest]' --reporter compact
Filters: [hermitianized] [quest]
All tests passed (262 assertions in 6 test cases)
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
- Transform/circuit copies plus adjoint, shift, and control wrappers retain
  layout pointer identity and preserve the exact unitary/isometry/dense-projector
  payload counts, bytes, and total unique payload bytes.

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
All tests passed (2370 assertions in 42 test cases)

./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_typed_encoding --reporter compact
All tests passed (103 assertions in 8 test cases)

./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core --reporter compact
All tests passed (1971 assertions in 98 test cases)
```

Prescribed focused CTest regex:

```text
ctest --test-dir out/build/clion-clang-debug --output-on-failure -R '(hermitianiz|gqsvt.*hermitian|legacy-contract.*hermitian)'
100% tests passed, 0 tests failed out of 15
```

The lowercase regex now visibly binds all 13 Task-18 typed Hermitianized tests,
including the canonical identity-extension padding, invalid-postselection,
guarantee/storage, exact B18/B19 recording, C20/C24/C25 layout, dense/SVD,
legacy-isolation, probability, and controlled-phase cases. The other two
matches are the pre-existing guarantee-propagation and driver Auto-route tests.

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
