# Task 21 report: typed Hadamard workflows and prepared execution

## Result

Replaced the legacy Hadamard component with the conditional typed
`qsvt_hadamard` target (`EXPORT_NAME hadamard`, alias
`quest_qsvt::hadamard`). Its public surface accepts only
`circuit::UnitaryCircuit`, `QSVTTransform`, and `GQSVTTransform`; the target
publicly links the typed transform and QuEST-executor targets and has no
legacy-IR dependency.

`PreparedOverlap` freezes and prepares the coherent state-loading and
interferometer prefix once, then reuses it for real, imaginary, modulus, and
norm observations. Register width comes from `circuit::required_qubits()` or
the admitted immutable transform shape. The implementation contains no raw
node walker, legacy gate constructor, compatibility wrapper, or loose
matrix/phase/control overload.

## Overlap and transform contract

- The low-level workflow returns the complete complex overlap with the same
  imaginary-sign convention for either active outer-control state.
- Standard QSVT loads the input with `J_in`, loads the reference with
  `J_out`, controls the immutable typed transform structurally, and applies
  the logical output projector only to the active branch.
- Generalized execution consumes the complete Task 19 stage contract rather
  than only `GQSVTTransform::circuit()`. Odd multiplication therefore executes
  exactly `J_R -> V_q -> J_R -> U -> J_L`.
- Branch-selective projectors use two persistent scratch registers, preserve
  the inactive branch, keep the outer interferometer qubit out of the logical
  ancilla set, and copy the recombined result back only after all fallible
  projector operations succeed.
- Input and output logical state dimensions are validated separately, so
  rectangular transforms are admitted.
- The public result distinguishes overlap modulus, transformed-state norm,
  total retained mass, active absolute probability, and absolute versus
  conditional quadrature probabilities. Scaling is applied to the extracted
  overlap and norm, never to the success ledger.

The source-private `PreparedTransformStages` seam is now also the
implementation of public `PreparedTransform`; Task 19 and Hadamard execution
therefore share one route traversal, projector cache, native ownership model,
stage ordering, and per-execution statistics.

## Driver and build migration

The Hadamard driver constructs typed workflows at its boundary and links
`quest_qsvt::hadamard` and `quest_qsvt::transforms`, not the legacy aggregate.
Standard mode uses a typed identity circuit, matvec uses a typed standard-QSVT
monomial transform, and the existing generalized inverse CLI uses a validated
typed `GQSVTTransform` including its staged postselection contract.

The established human and JSON field contract is retained for Task 21.
Broader CLI result-schema redesign and Pennylane/catalog workflow changes
remain Task 22 scope; physical deletion of the retained legacy Hadamard files
and QuEST-optional topology remain Task 23 scope.

## Independent acceptance evidence

The component tests use literal Eigen/complex references rather than a
production overlap or extraction helper. They cover:

- the exact `0.3 + 0.4 i` fixture for both active states, including absolute
  and conditional probabilities, overlap modulus, and transformed norm;
- arbitrary positive/negative structural controls, noncanonical target order,
  and controlled global phase;
- distinct standard input/output layouts and unequal logical dimensions;
- the scaled constant-polynomial inverse ledger, including the regression
  against the legacy extra success-probability factor;
- direct generalized absolute phase for both active states;
- odd multiplication with `J_L != J_R`, both active states, the complete
  continuation, warm projector-cache reuse, and a valid zero-active-success
  row;
- stage-by-stage bitwise preservation of an inactive sentinel across input,
  main, bridge, continuation, and output stages;
- invalid dimensions, normalization, scales, and transform-layout admission;
- moved-from behavior, structured executor/transform error provenance, warm
  zero-allocation/zero-compilation statistics, public-header compile/link, and
  process-isolated QuEST lifetime teardown.

The public-header executable forces link definitions for all six prepare/run
overloads and rejects raw matrices, phase vectors, and raw control lists at
compile time. Configure-time checks require the typed IR property and exact
public target dependencies. The existing plain, conditional, direct-link,
object, and compatible IR-isolation fixtures all pass, including
`INTERFACE_LINK_LIBRARIES_DIRECT` rejection.

## RED/GREEN evidence

The first configure failed because `quest_qsvt::hadamard` did not exist.
After adding only the target/header shell, the public test link failed on the
undefined `UnitaryCircuit` overlap definitions. The low-level fixture was then
made green before standard-QSVT tests were added; those link-failed on the
undefined standard overload. Standard, controlled-phase, and inverse rows
were made green before generalized tests were added; the generalized slice
then link-failed on the undefined `GQSVTTransform` overload. Finally, the odd
route stayed red until the Task 19 prepared-stage seam was factored and every
branch-preserving projection and continuation was executed in semantic order.

Focused GREEN milestones progressed from 35 assertions/2 cases through
46/3, 69/5, 107/7, 155/9, 169/10, and 190/12 to the final 203 assertions in
13 component cases. The typed driver adapter finishes at 50 assertions in
8 cases.

## Final verification

```text
cmake --build out/build/clion-clang-debug \
  --target unit_tests_hadamard unit_tests_hadamard_driver \
           hadamard_public_header_test hadamard_lifecycle_test \
           unit_tests_qsvt_transforms unit_tests_quest_executor \
  --parallel 4
Result: exit 0

./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_hadamard
All tests passed (203 assertions in 13 test cases)

./out/build/clion-clang-debug/test/driver/hadamard/unit_tests_hadamard_driver
All tests passed (50 assertions in 8 test cases)

./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_qsvt_transforms
All tests passed (3459 assertions in 89 test cases)

./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_quest_executor
All tests passed (79111 assertions in 172 test cases)

ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '(unittests\.hadamard\.|hadamard_driver)'
100% tests passed, 23/23

ctest --test-dir out/build/clion-clang-debug --output-on-failure \
  -R '^cmake\.circuit_ir_'
100% tests passed, 7/7

git diff --check
Result: exit 0
```

Build output retained the repository-wide Catch2 `__COUNTER__` C2y-extension
warnings and Ninja's recovered generated `.ninja_deps` warning. The shell also
printed the pre-existing zsh startup `(eval):5` parse diagnostic. All requested
build and test commands nevertheless exited zero.
