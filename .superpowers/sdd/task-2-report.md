# Task 2 Report: Legacy Black-Box Contracts

Status: DONE

Commit: `f40a152 test(circuit): characterize deterministic legacy behavior`

## Scope

- Added black-box circuit contracts covering all 22 deterministic unitary gate
  families in the approved future registry. Each family is checked against an
  independent dense-state oracle for execution order, adjoint, shift, mixed
  arbitrary control state `{0, 1}`, exact-size register execution, norm, and
  every real and imaginary amplitude.
- Added standard QSVT plus Direct Hermitian, Hermitianized, and Multiplication
  route contracts against dense SVD operators, including odd/even output
  blocks, postselected subnormalised probabilities, and rejected classic
  postselection without state mutation.
- Added exact first-to-last tagged py-qsp symmetric/Laurent phase checks and all
  committed py-qsp 0.2.0 output samples.
- Added exact unique dense-payload count/byte contracts for copy, adjoint,
  control, shift, and degrees 1, 16, 64, and 128.
- Documented the degree-100, 1024 by 1024 model comparison (`12.56 GiB`
  expanded versus approximately `64 MiB` unique) separately from process RSS.

The five product files in the task brief are the only committed files.
`.superpowers/` remains untracked and was not staged.

## TDD Evidence

Before source registration, each required filter was run and failed with exit
code 2 because no matching test case existed:

```text
unit_tests_gates '[legacy-contract][circuit]': No test cases matched
unit_tests_gates '[legacy-contract][memory]': No test cases matched
unit_tests_qsvt '[legacy-contract][transform]': No test cases matched
```

After registration, the first transform run exposed a fixture-only Eigen
lifetime error: a lazy expected-value product referenced a destroyed temporary
SVD matrix. Materialising the expected `Eigen::VectorXcd` corrected the oracle;
no product source was changed.

## Final Verification

The prescribed build and filters were run in order, with both binaries run
twice using independent Catch seeds:

```text
cmake --build out/build/clion-clang-debug --target unit_tests_gates unit_tests_qsvt --parallel 4: PASS
unit_tests_gates '[legacy-contract]' run 1: PASS, 2222 assertions / 3 cases
unit_tests_qsvt '[legacy-contract]' run 1: PASS, 538 assertions / 3 cases
unit_tests_gates '[legacy-contract]' run 2: PASS, 2222 assertions / 3 cases
unit_tests_qsvt '[legacy-contract]' run 2: PASS, 538 assertions / 3 cases
git diff --check: PASS
git diff --cached --check: PASS
```

Self-review found no `CircuitNode`, `CircuitNodeHandle`, `root_handle`, raw-node
variant, gate-base-state, or random-number use in the new contracts. The legacy
API has no public required-qubit preflight; exact minimum sizes are therefore
derived from public factory arguments/layout metadata, while deliberately
undersized QuEST execution is excluded as unsafe. This limitation is recorded
in the correctness audit. No product-code defect was found.

## Review Follow-Up: Even Standard QSVT

Status: DONE

Plan refinement: `ee9b84b docs: require even standard QSVT regression`

Fix commit: `886c65a fix(qsvt): correct even standard QSVT route`

This follow-up supersedes the earlier statement that no product defect was
found. The first characterization used only a degree-1 odd standard case; the
review-required non-Hermitian degree-2 case exposed the even-route defect.

### Oracle Lifetime Corrections

Review found that `axis_rotation()` retained an unevaluated Eigen expression
whose temporary Pauli matrices had expired. The generator and returned rotation
are now materialized as `Eigen::Matrix2cd`. A full audit found and corrected the
same lifetime class in the normalized temporary axis fixture, and materialized
the SVD diagonal matrix. Remaining Eigen expressions either have explicit
concrete result types, call `.eval()`, or are consumed within the full
expression while all referenced lvalues remain alive.

### Theorem Contract and RED

Tang--Tian Theorem 10 requires odd standard QSVT to expose
`Pi_L U_Phi Pi_R`, while even standard QSVT exposes
`Pi_R U_Phi Pi_R`. Therefore the degree-2 monomial must apply
`0.23 A^dagger A / alpha^2` on the right singular space.

Before product modification, the new non-Hermitian regression was run:

```text
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_qsvt 'legacy contract standard*'
exit 42: 48 passed / 4 failed assertions
actual:   [(0.0564109,-0.0594967), (-0.0864838,0.123930)]
expected: [(0.0355128,-0.0344917), (-0.0664721,0.114973)]
```

The actual vector equals `0.23 A A^dagger / alpha^2` applied to the input; the
expected vector equals `0.23 A^dagger A / alpha^2` applied to it. Odd and Even
unsupported-postselection/no-mutation assertions already passed in this RED
run; only the four real/imaginary output components failed.

### Root Cause and Fix

`Circuit::from_sequence` executes children in listed order. The degree-2 even
branch built the chronological sequence
`R_L(phi0), U^dagger, R_L(phi1), U, R_R(phi2)`. Its inner product is
`U R_L U^dagger`, producing the left-left action `A A^dagger`.

The corrected sequence is
`R_R(phi0), U, R_L(phi1), U^dagger, R_R(phi2)`. Its inner product is
`U^dagger R_L U`, producing the theorem-required right-right action
`A^dagger A`. The fix changes only the initial projector and `U`/`U^dagger`
order for even standard sequences. Odd construction, phase indices/order,
standard readout, and every generalized route are unchanged.

### Final GREEN Verification

```text
cmake --build out/build/clion-clang-debug --target unit_tests_gates unit_tests_qsvt --parallel 4: PASS
unit_tests_qsvt 'legacy contract standard*': PASS, 53 assertions / 1 case
unit_tests_qsvt '[integration][qsvt][classic]': PASS, 412 assertions / 8 cases
unit_tests_gates '[legacy-contract]' run 1: PASS, 2222 assertions / 3 cases
unit_tests_qsvt '[legacy-contract]' run 1: PASS, 566 assertions / 3 cases
unit_tests_gates '[legacy-contract]' run 2: PASS, 2222 assertions / 3 cases
unit_tests_qsvt '[legacy-contract]' run 2: PASS, 566 assertions / 3 cases
git diff --check: PASS
git diff --cached --check: PASS
```

The regression explicitly proves that its right-right expected vector differs
from both left-from-right and the previously produced left-left result. The
correctness audit now records the non-Hermitian odd/even SVD evidence. Only the
four authorized correction files were staged and committed; `.superpowers/`
remains untracked.
