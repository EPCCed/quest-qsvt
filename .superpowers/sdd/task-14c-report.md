# Task 14C implementation report

## Scope and baseline

- Branch: `codex/deterministic-typed-dag`
- Reviewed base: `3b88e58f607b891b11d8d5d16c775483bad0129d`
- Review-fix base: `8114da21562206d32d569af213385b39bf2d0456`
- Scope: source-private exact prepared QuEST values, directed numerical proofs,
  cache/scratch readiness identities, and a lexical certificate that marks and
  applies the exact certified `CompMatr`.
- Deliberately excluded: public executor/API changes, target aliases, 14D traits
  or execution, and the four pre-existing untracked 14D fixture files.

## TDD evidence

RED was recorded before the implementation:

1. The numerical fixture was registered first. Its build failed because
   `backend/quest/detail/numerical_proof.hpp` did not exist.
2. Certificate coverage was then added. Its build failed because
   `backend/quest/detail/unitary_certificate.hpp` did not exist.

Review-fix RED was also recorded before changing the implementation:

1. Four certificate regressions failed: a moved capability could be reused,
   cache pre-bind flag-pointer replacement was accepted, and consecutive fake
   and real QuEST applications rejected an already-certified `1` state.
2. The required by-value production and erased certificate function-pointer
   signatures failed to compile against the then-current rvalue-reference API.
3. A standalone indexed-write fixture was accepted by the previous regex
   audit, demonstrating that its reported two-write invariant was incomplete.

GREEN on the final tree:

- `unit_tests_quest_executor '[certificate]'`: 348 assertions in 6 test cases.
- `unit_tests_quest_executor '[quest_executor_numerical][proof]'`: 149
  assertions in 7 test cases.
- `unit_tests_quest_executor '[scratch][real]'`: 65 assertions in 1 test case.
- `unit_tests_quest_executor '[resources]'`: 533 assertions in 23 test cases.
- `unit_tests_quest_executor`: 3,743 assertions in 114 test cases.
- `unit_tests_circuit_core`:
  1,945 assertions in 97 test cases.
- Relevant circuit-core/executor/audit CTest group: 213/213 passed.
- `cmake --build out/build/clion-clang-debug --target
  unit_tests_quest_executor unit_tests_circuit_core public_header_checks`:
  passed.
- `cmake --preset=clion-clang-debug`: passed, including the extended QuEST 4.3
  API compile/link probe.
- `cmake --build out/build/clion-clang-debug --target qsp_oracle_validate`:
  passed.
- `clang-format --dry-run --Werror` over every changed C++ file: passed.
- `git diff --check`: passed.

## Implementation notes

- Prepared H, T, Rx, Ry, Rz, axis rotation, SqrtSwap, GQSVT structural shift,
  and projector values are materialized once in the selected orientation.
  Adjoints are literal conjugate transposes, including signed-zero bits.
- Exact-value seams are constrained to safe fixed prepared matrices and
  `ProjectorCoefficients`; arbitrary dynamic `CompMatr` values are not admitted.
- Proof workers use strict binary64 assumptions, outward-rounded arithmetic,
  software directed square root, checked sizes, and direct comparison of the
  certified upper bound with epsilon. Dense, diagonal, inline, axis, isometry,
  dense-projector, and general-projector formulas have independent references
  and failure-boundary tests.
- Task 14A evidence semantics were repaired: direct unitaries certify
  `M M^dagger`, adjoints certify `M^dagger M`; dense projectors similarly use
  `P P^dagger - P` versus `P^dagger P - P^dagger`. An asymmetric exact-dyadic
  regression distinguishes the two products.
- Dense cache and structured scratch capabilities carry owner/content/ready
  generation plus independently derived application identity. Raw native
  matrices remain private to production certificate code and testing probes.
- The owning native matrix captures the original QuEST unitary-flag pointer as
  an immutable `void const*`; cache and synchronized scratch certificates copy
  that independently held identity, so replacement before binding is rejected.
- `UnitaryCertificate` is non-forgeable and lexical. It validates matrix/flag
  identity, readiness, generations, fingerprint, epsilon bits, instruction,
  application identity, and the certified proof immediately before the native
  apply.
- Every certificate entry point consumes `CertifiedCompMatrRef` by value. Its
  move constructor clears all source identities, making the capability
  observably single-use. Both `-1` and `1` are valid incoming QuEST states;
  every successful path re-marks `1` immediately before applying.
- Axis, isometry, dense-projector, and diagonal-subtraction boundaries are
  computed by test-local 4096-bit/directed references. Their equality and
  next-down checks do not derive thresholds from production proof outputs or
  `projector_proof_terms`.

## Two-write invariant

`cmake/CheckQuESTUnitaryFlagWrites.cmake` invokes a compiler-independent C++
token scanner using the configured project Python interpreter. The scanner
ignores comments and literals, requires one exact token-context occurrence for
every permitted access, and rejects all other field accesses and token-pasting
macros. A registered CTest runner proves rejection of indexed, reference,
pointer, split/helper-return, mutation-call, macro, and compound-write attacks.
Final output:

`Verified token-aware QuEST unitary-flag access: invalidate=-1, certify=1`

The writes are solely:

- invalidation in `native_api.cpp`: `*matrix.isApproxUnitary = -1;`
- certification in `unitary_certificate.cpp`: `*matrix.isApproxUnitary = 1;`

## Handoff

The implementation remains private infrastructure for the following executor
slice. No public executor entry point or 14D fixture was implemented or staged.
