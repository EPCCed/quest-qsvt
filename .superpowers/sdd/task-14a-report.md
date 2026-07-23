# Task 14A implementation report

## Outcome

Implemented Slice 14A strict numerical admission and immutable outward evidence
for matrix-backed circuit payload factories. The backend-neutral circuit core
captures the supported binary64 environment before every existing matrix input
check, rejects unsupported environments with the new exact build error, and
stores the admitted fingerprint together with deterministic directed-error
bounds. The slice is committed as
`38c2a583e7e3b2c3a48e230feda625c83e264440` with message
`feat(circuit): admit matrix payload numerics strictly`.

No Slice 14B-14D executor API or behavior was implemented. The four supplied
Task 14D executor fixtures remain present, untracked, and unchanged. This report
and the rest of `.superpowers/` also remain untracked.

## Files committed

Created:

- `src/qsvt_tools/src/circuit/numeric_bounds.hpp`
- `src/qsvt_tools/src/circuit/numeric_bounds.cpp`
- `src/qsvt_tools/src/circuit/numeric_environment.hpp`
- `src/qsvt_tools/src/circuit/numeric_environment.cpp`
- `test/qsvt_tools/circuit_numeric_environment_tests.cpp`

Modified:

- `src/qsvt_tools/CMakeLists.txt`
- `src/qsvt_tools/include/circuit/errors.hpp`
- `src/qsvt_tools/include/circuit/payloads.hpp`
- `src/qsvt_tools/src/circuit/payloads.cpp`
- `src/qsvt_tools/src/circuit/values.cpp`
- `test/qsvt_tools/CMakeLists.txt`
- `test/qsvt_tools/circuit_values_tests.cpp`

## Test-first evidence

The initial configure RED was recorded before removing only the premature Task
14D registrations:

```text
cmake --preset=clion-clang-debug
```

Result: configuration failed because
`quest_executor_public_header_test` linked the absent
`quest_qsvt::quest_executor` target.

After retaining the supplied fixtures but registering only the Slice 14A test,
the focused build RED was:

```text
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core --parallel 4
```

Result: compilation failed because `numeric_bounds.hpp` was absent.

During GREEN hardening, the exact boundary case
`gamma_up((1ULL << 53) - 1)` exposed an over-conservative unconditional
successor adjustment. The directed primitives were repaired to compare their
rounded values with exact `cpp_int` dyadics and adjust only an inward endpoint;
the boundary then passed while `gamma_up(1ULL << 53)` remained rejected.

## Implementation notes

- `numeric_environment.*` observes without mutating the rounding mode, gradual
  underflow behavior, and relevant x86 MXCSR or AArch64 FPCR control bits.
- The three proof translation units compile with contraction disabled and
  reject fast-math or an extended `FLT_EVAL_METHOD` model.
- `numeric_bounds.*` implements directed addition, subtraction,
  multiplication, squaring, checked size conversion, `gamma`, `A`/`omega`, and
  exact-dyadic software square roots. It does not use platform `sqrt` or
  `hypot`; `cpp_int` allocation failures remain untranslated.
- Matrix evidence is built with deterministic coefficient loops, outward
  complex-dot envelopes, outward row/column sums, and the required
  `sqrt_up(mul_up(norm_1, norm_infinity))` operator-norm bound.
- `make_unitary`, `make_isometry`, `make_diagonal`, and
  `make_dense_projector` perform environment admission first. Pauli and
  coordinate-projector construction remain exempt, while projector wrappers
  reuse already-admitted handles.

## Final verification

All commands ran from the deterministic typed-DAG worktree with the copied
`clion-clang-debug` preset and pinned QuEST installation.

```text
cmake --preset=clion-clang-debug
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core unit_tests_quest_executor \
           public_header_checks --parallel 4
```

Result: both commands exited 0. The build emitted only pre-existing Catch2
`__COUNTER__` C2y-extension warnings in unchanged executor-lowering tests.

```text
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  '[circuit_numeric_environment]'
```

Result: exit 0; 170 assertions in 7 test cases.

```text
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core '[payload]'
```

Result: exit 0; 165 assertions in 13 test cases.

```text
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_quest_executor
```

Result: exit 0; circuit core passed 1,914 assertions in 94 cases and executor
regressions passed 2,527 assertions in 78 cases.

```text
cmake --build out/build/clion-clang-debug --target qsp_oracle_validate
```

Result: exit 0; all committed QSP oracle fixtures validated. The managed Python
dependencies emitted two third-party invalid-escape `SyntaxWarning` messages;
the generated untracked bytecode cache was removed afterward.

```text
/opt/homebrew/opt/llvm/bin/clang-format --dry-run -Werror <all changed C++ files>
git diff --cached --check
rg -n 'quest\.h|Qureg|QuEST' <new circuit-private files>
rg -n 'std::(sqrt|hypot)|\.norm\(\)' <numeric proof sources>
```

Result: formatting and staged whitespace checks exited 0; both forbidden-symbol
scans returned no matches.

## Self-review and concerns

- Rechecked the Slice 14A brief against environment precedence, immutable
  record fields, exact square-root behavior, directed primitive range handling,
  source envelope inclusion, and the Pauli/projector exemptions.
- Rechecked the committed file list and post-commit status. No Task 14D fixture,
  public executor alias/header, executor API, or `.superpowers` file entered the
  commit.
- No Slice 14A correctness concern remains. The only observed diagnostics are
  the pre-existing Catch2 compiler warnings and third-party oracle-script
  warnings recorded above.

## Review-fix follow-up

### Outcome and files

The Slice 14A review fix is committed as
`994a767df8d5f9618ea9c761368183827797e997` with message
`fix(circuit): preserve payload admission semantics`.

Modified and committed:

- `src/qsvt_tools/src/circuit/payloads.cpp`
- `test/qsvt_tools/circuit_payload_tests.cpp`
- `test/qsvt_tools/circuit_numeric_environment_tests.cpp`

No Slice 14B work was started. The four Task 14D fixtures and `.superpowers/`
remain untracked and were not included in the commit.

### Review RED and GREEN

The acceptance regressions were written before the production repair and the
focused target was rebuilt:

```text
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core --parallel 4
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  '[payload]'
```

RED result: the build exited 0 and the test exited 42 with exactly four failed
accepted-side assertions. The failures independently covered the unitary
Frobenius identity reference, isometry Frobenius identity reference, diagonal
entry-magnitude reference, and dense-projector legacy `P^2-P` predicate. The
paired rejected-side assertions already passed. Overall: 173/177 assertions
and 9/13 cases passed.

The review-strengthening tests were also added before any production or seam
change and run with:

```text
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core --parallel 4
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  '[circuit_numeric_environment]'
```

Pre-production result: exit 0; 188 assertions in 10 cases. These checks did not
expose a production defect: the existing implementation already retained a
distinctive injected fingerprint for all four matrix payloads, bounded the
independently derived exact-dyadic Gram row/column sums, and rejected a real
AArch64 FPCR FZ mutation without clearing it. No artificial failure or test seam
was introduced. The control-register test was then strengthened to assert
normal-path restoration as well as RAII restoration during assertion unwinding.

GREEN restored the exact pre-Slice-14A acceptance sequence after environment,
tolerance, shape, and finiteness admission:

- unitary and isometry use the original Eigen Gram residual Frobenius norm and
  identity Frobenius reference;
- diagonal entries use their original magnitude-scaled reference; and
- dense projectors use the original Hermiticity and `P^2-P` Frobenius checks.

Only after those public acceptance predicates pass does the factory compute
and store independent directed evidence. No evidence bound participates in
factory tolerance acceptance; it remains available for later certificate
authorization.

### Follow-up verification

```text
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core unit_tests_quest_executor \
           public_header_checks --parallel 4
```

Result: exit 0; circuit-core, executor, and public-header targets built.

```text
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  '[circuit_numeric_environment]'
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core '[payload]'
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_quest_executor
```

Final results: numerical admission passed 189 assertions in 10 cases; payload
regressions passed 177 assertions in 13 cases; the full circuit core passed
1,945 assertions in 97 cases; executor regressions passed 2,527 assertions in
78 cases.

```text
cmake --build out/build/clion-clang-debug --target qsp_oracle_validate
/opt/homebrew/opt/llvm/bin/clang-format --dry-run -Werror \
  src/qsvt_tools/src/circuit/payloads.cpp \
  test/qsvt_tools/circuit_payload_tests.cpp \
  test/qsvt_tools/circuit_numeric_environment_tests.cpp
git diff --cached --check
```

Result: oracle validation, formatting, and staged whitespace checks all exited
0. The oracle-created untracked Python bytecode cache was removed afterward.

### Follow-up self-review

- Compared each restored expression directly with `308ccd1`/`HEAD^`, including
  error precedence and the diagonal and dense-projector details.
- Verified that boundary acceptance depends on the legacy predicates while the
  retained evidence remains finite, immutable, independently computed, and
  unused by factory tolerance decisions.
- Verified the exact injected fingerprint for unitary, isometry, diagonal, and
  dense-projector payloads.
- Independently derived the 4x2 exact-dyadic isometry residual entries as
  `2^-40`, maximum row/column sums as `2^-39`, and required the stored operator
  bound to reach `2^-39`, so a maximum-entry implementation cannot pass.
- The platform control-register guard snapshots and restores the complete
  control state with RAII; capture preserves all control fields while rejecting
  the deliberately set FZ/FTZ/DAZ state.
- Post-commit status contains only `.superpowers/` and the four preserved
  untracked Task 14D fixtures. No correctness concern remains.
