# Task 17 report: migrate the direct Hermitian GQSVT route

## Outcome

Implemented the typed direct-Hermitian generalized eigenvalue transform from
baseline `1d7e4be745137a0408bb446b915ec30aa6b1194e`.

The new `qsvt_transforms` path:

- admits only finite, unitary `GQSPControlSequence<double>` values which factor
  exactly into the repository's Ni response-control convention;
- implements `DirectHermitian` and `Auto -> DirectHermitian` only;
- rejects reduced controls, non-Hermitian projected encodings, non-shared
  projected subspaces, source layouts with external ancilla predicates,
  incompatible routes, and odd/even postselection;
- builds one immutable typed expression, shares the oracle and projector
  reflection, shifts them past the response qubit, applies both with an open
  response control, and freezes once;
- returns separately shared immutable logical-layout and guarantee metadata;
- exports the typed aggregate through the new typed `qsvt.hpp` without
  admitting any legacy circuit header.

The exact physical order for the K-absorbed Ni sequence is

```text
K, raw G_d, U(open q0), R_Pi(open q0), G_(d-1), ..., U, R_Pi, G_0,
```

where `R_Pi = 2 Pi Pi^dagger - I`. This makes the column-state operator equal
to `G_0 W G_1 ... W G_d K`, with `W = R_Pi U`, and preserves complex phase and
mixed parity. The legacy direct builders were corrected to the same physical
traversal so that existing consumers retain the Ni product contract.

## API and IR-family boundary

`GQSVTPostselection`, `GQSVTStrategy`, `GQSVTParity`, `GQSVTControlKind`, and
the validated `GQSVTControls` value now have one circuit-neutral declaration
in `gqsvt_controls.hpp`. The legacy duplicate definition was removed.

The public factories accept only `GQSPControlSequence<double>`; raw
`std::vector<Eigen::Matrix2cd>` and individual matrices are compile-time
rejected. The typed implementation links only the typed circuit core. The
legacy reference executable links only the legacy facade and writes a
versioned neutral binary artifact, so the same-qualified typed and legacy IR
models are never co-linked.

## RED evidence

The tests were written before the production implementation.

1. Building `unit_tests_qsvt_transforms` failed because the new public include
   `<qsvt.hpp>` did not exist.
2. After adding only the API skeleton/stub, the new focused direct-GQSVT suite
   compiled and five of six behavioral cases failed, establishing missing
   construction, route validation, metadata, ordering, and execution behavior.
3. The first isolated-oracle build failed because the legacy-only translation
   unit had not explicitly included the projected-encoding declaration. Adding
   that legacy header repaired the process boundary without introducing a
   typed/legacy co-link.

## Independent acceptance evidence

The typed QuEST tests compare full unitaries and extracted logical blocks with
an independent dense construction which uses the original admitted 2 by 2
matrices, the oracle, and `2 Pi Pi^dagger - I`; it does not inspect production
rotation factors or reuse the production graph. Coverage includes:

- a non-symmetric complex mixed-parity C8 witness which differs from the known
  forward-order defect by more than `0.1`;
- zero, rank-deficient, clustered, near-unit, scaled complex-Hermitian, and
  non-coordinate-projector cases;
- degree zero and absolute-phase-sensitive outer-control interference;
- exact structural recording of `K, raw G_d, W, ..., G_0`;
- a degree-slope storage check showing one shared dense oracle rather than a
  per-query dense copy;
- full-unitary equality with the process-isolated legacy executable's neutral
  artifact.

## GREEN verification

All commands used `out/build/clion-clang-debug`.

```text
unit_tests_qsvt_transforms '[gqsvt][direct]'
  239 assertions, 10 test cases, passed

unit_tests_qsvt '[direct],[legacy-contract]'
  589 assertions, 4 test cases, passed

unit_tests_qsvt_driver '[route]'
  52 assertions, 5 test cases, passed

unit_tests_hadamard_driver '[qsvt]'
  33 assertions, 6 test cases, passed

unit_tests_hadamard '[qsvt]'
  36 assertions, 1 test case, passed

unit_tests_qsvt_transforms
  1727 assertions, 25 test cases, passed

unit_tests_qsvt
  3180 assertions, 36 test cases, passed

ctest -R '^cmake\.circuit_ir_isolation\.'
  5/5 passed

ctest -R '(gqsvt.*direct|route.*direct|legacy-contract.*direct)'
  1/1 passed

git diff --check
  passed
```

The focused driver regression proves that `Auto` plus odd/even postselection
on a projected-Hermitian encoding resolves through Hermitianization, while an
explicit direct request rejects that sector selector. Hadamard inverse tests
likewise use admitted typed controls and retain their historical
Hermitianized/postselected behavior.

The repository-wide preset checkpoint was intentionally left to the root Task
17 review, as requested; this implementation run did not claim the full preset.

## Files

Production additions are `gqsvt_controls.hpp`, `gqsvt.hpp`, typed `qsvt.hpp`,
and `transforms/gqsvt_direct.cpp`. Existing legacy factories/builders and the
QSVT/Hadamard driver seams were migrated to the validated neutral controls and
the corrected route contract. Focused typed, independent-reference,
process-oracle, legacy-regression, driver, and hadamard tests were added or
updated beside their consumers.
