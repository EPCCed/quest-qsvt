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

## Review follow-up hardening

The post-implementation review identified four admission and lifetime edges;
the follow-up resolves each without widening the Task 17 route:

- control admission now owns a fixed `1e-10` numerical policy, and the public
  factories no longer accept caller-selected tolerances which could admit an
  arbitrarily non-unitary sequence;
- factorization canonicalizes the off-diagonal phase only for an exactly zero
  entry, preserving the argument of every nonzero complex entry even when its
  magnitude is below the admission tolerance;
- admitted sequences, factors, kind, and parity live in one shared immutable
  storage object. Copy-like `noexcept` moves, move assignment, and self-move
  preserve a valid source object and the same storage identity;
- direct construction defensively rejects empty or mismatched admitted storage
  before indexing it, even though public factories maintain that invariant.

The route-negative fixture now also proves that direct construction rejects a
projected-Hermitian encoding whose left and right layouts are distinct and a
source layout carrying an ancilla predicate. A source-private factory-access
header provides the latter fixture without adding a public construction seam
or changing the circuit-IR family boundary.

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
4. The review regression first compiled against the caller-selected tolerance
   overload; removing that overload made the negative API concept hold.
5. The tiny-phase witness initially reconstructed the wrong control because
   its nonzero off-diagonal argument had been canonicalized to zero; exact-zero
   canonicalization repaired both the factor and reconstructed matrix.
6. The move witness initially observed different storage identities and an
   empty moved-from sequence; shared immutable storage made source, destination,
   assignment, and self-move all remain usable.
7. The source-ancilla fixture first failed to compile because no private test
   seam existed. Moving the existing friend factory into a source-private
   header enabled the negative route test without exposing it publicly.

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
  295 assertions, 12 test cases, passed

unit_tests_qsvt '[direct],[legacy-contract]'
  589 assertions, 4 test cases, passed

unit_tests_qsvt_driver '[route]'
  52 assertions, 5 test cases, passed

unit_tests_hadamard_driver '[qsvt]'
  33 assertions, 6 test cases, passed

unit_tests_hadamard '[qsvt]'
  36 assertions, 1 test case, passed

unit_tests_qsvt_transforms
  1783 assertions, 27 test cases, passed

unit_tests_qsvt
  3180 assertions, 36 test cases, passed

ctest -R '^cmake\.circuit_ir_isolation\.'
  5/5 passed

ctest -R '(gqsvt.*direct|route.*direct|legacy-contract.*direct)'
  1/1 passed

git diff --check
  passed
```

The build directory repeatedly emitted
`ninja: warning: premature end of file; recovering` and rebuilt dependencies.
An isolated object build exposed one missing test include, and a fresh scoped
relink plus the test results above confirmed that the final binaries contain
the follow-up sources. This is a build-directory/Ninja bookkeeping warning,
not a source or test failure.

The focused driver regression proves that `Auto` plus odd/even postselection
on a projected-Hermitian encoding resolves through Hermitianization, while an
explicit direct request rejects that sector selector. Hadamard inverse tests
likewise use admitted typed controls and retain their historical
Hermitianized/postselected behavior.

The repository-wide preset checkpoint was intentionally left to the root Task
17 review, as requested; this implementation run did not claim the full preset.

## Files

Production additions are `gqsvt_controls.hpp`, `gqsvt.hpp`, typed `qsvt.hpp`,
`transforms/gqsvt_direct.cpp`, and the source-private projected-encoding factory
access seam. Existing legacy factories/builders and the QSVT/Hadamard driver
seams were migrated to the validated neutral controls and the corrected route
contract. Focused typed, independent-reference, process-oracle,
legacy-regression, driver, and hadamard tests were added or updated beside
their consumers.
