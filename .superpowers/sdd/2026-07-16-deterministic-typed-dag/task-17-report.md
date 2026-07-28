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

## Second review follow-up: Definition 2 admission and reflection witness

The second independent audit found that the encoding factory's caller-selected
Hermiticity tolerance could be looser than the direct theorem. In particular,
`U = diag(i, -i)`, `PiL = PiR = |0>`, `alpha = 1`, and tolerance `2.0` was
classified as projected-Hermitian even though the full oracle is not
Hermitian. The direct route now:

- retains the relative full-oracle defect and the caller-selected tolerance as
  separate immutable encoding metadata;
- treats `projected_hermitian()` only as the caller-tolerance classification,
  not as a standalone Definition 2 certificate;
- requires that classification, an exact shared projected subspace, and a
  full-oracle defect no greater than the fixed route-owned `1e-12` ceiling;
- records both the observed defect and caller tolerance in validation evidence
  while leaving `block_error = 0` relative to the admitted logical block and
  leaving `full_oracle_error` unknown;
- states explicitly that the retained nonzero defect is a conditional
  numerical premise and that no perturbative GQET error bound is claimed.

The degree-zero phase test is now separate from the non-coordinate-projector
execution witness. The latter uses two complex controls, proves an
`IsometryProjector` reflection occurs inside the walk, compares the full QuEST
unitary to an independent dense construction using
`R_Pi = 2 Pi Pi^dagger - I`, and differs from a deliberately wrong coordinate
reflection by more than `0.1`.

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
8. The exact loose-tolerance counterexample initially failed at the expected
   assertion because direct construction succeeded (`81/82` assertions).
   Retaining the full-oracle defect and enforcing the route ceiling made the
   same case reject.
9. The evidence API test initially failed to compile because neither the
   observed full-oracle defect nor the caller tolerance was retained. The
   immutable encoding and guarantee evidence now expose both separately.
10. A deliberate missing-reflection mutation made the degree-positive
    non-coordinate test fail (`16/18` assertions): it recorded zero projector
    reflections and the full-unitary error was `1.06441348120868717`. Restoring
    `R_Pi` returned the test to GREEN.

## Independent acceptance evidence

The typed QuEST tests compare full unitaries and extracted logical blocks with
an independent dense construction which uses the original admitted 2 by 2
matrices, the oracle, and `2 Pi Pi^dagger - I`; it does not inspect production
rotation factors or reuse the production graph. Coverage includes:

- a non-symmetric complex mixed-parity C8 witness which differs from the known
  forward-order defect by more than `0.1`;
- zero, rank-deficient, clustered, near-unit, and scaled complex-Hermitian
  cases;
- a degree-positive non-coordinate-projector case with an explicit wrong-
  coordinate negative witness;
- degree zero and absolute-phase-sensitive outer-control interference;
- exact structural recording of `K, raw G_d, W, ..., G_0`;
- a degree-slope storage check showing one shared dense oracle rather than a
  per-query dense copy;
- full-unitary equality with the process-isolated legacy executable's neutral
  artifact.

## GREEN verification

All commands used `out/build/clion-clang-debug`.

```text
unit_tests_typed_encoding
  92 assertions, 6 test cases, passed

unit_tests_qsvt_transforms '[gqsvt][direct]'
  379 assertions, 13 test cases, passed

unit_tests_qsvt_transforms '[qsvt_transforms][typed][gqsvt][direct][route]'
  124 assertions, 1 test case, passed

unit_tests_qsvt_transforms '[qsvt_transforms][typed][gqsvt][direct][quest][projector]'
  18 assertions, 1 test case, passed

unit_tests_qsvt '[qsvt][error-analysis][validation]'
  10 assertions, 1 test case, passed

unit_tests_qsvt '[direct],[legacy-contract]'
  589 assertions, 4 test cases, passed

unit_tests_qsvt_driver '[route]'
  52 assertions, 5 test cases, passed

unit_tests_hadamard_driver '[qsvt]'
  33 assertions, 6 test cases, passed

unit_tests_hadamard '[qsvt]'
  36 assertions, 1 test case, passed

unit_tests_qsvt_transforms
  1867 assertions, 28 test cases, passed

unit_tests_qsvt
  3184 assertions, 36 test cases, passed

ctest -R '^cmake\.circuit_ir_isolation\.'
  5/5 passed

ctest -R '(gqsvt.*direct|route.*direct|legacy-contract.*direct)'
  1/1 passed

ctest --preset=test-clion-clang-debug --output-on-failure
  702/702 passed in 240.44 seconds
  one architecture-specific x86 rounding test skipped on arm64

qsp_oracle_validate
  passed

quest-qsvt-docs
  passed with the established Doxygen warnings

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

The root Task 17 checkpoint reran the complete preset after the second review
fix. Two independent final read-only audits reported zero Critical, Important,
or Minor findings. They separately confirmed the Definition 2 full-oracle
Hermiticity premise, exact shared-projector admission, Ni-to-Suenderhauf
physical order, conditional guarantee wording, degree-positive non-coordinate
reflection witness, immutable factory-only API, and typed/legacy IR isolation.

The accepted residual limits remain explicit: Hermiticity and control
admission are numerical policies rather than exact proofs; no perturbative
GQET bound is claimed for a nonzero Hermiticity defect; and target-polynomial
identity and contractivity remain synthesis premises without an independent
certificate. The process-isolated legacy oracle is supplementary evidence,
not the normative mathematical contract.

## Files

Production additions are `gqsvt_controls.hpp`, `gqsvt.hpp`, typed `qsvt.hpp`,
`transforms/gqsvt_direct.cpp`, and the source-private projected-encoding factory
access seam. Existing legacy factories/builders and the QSVT/Hadamard driver
seams were migrated to the validated neutral controls and the corrected route
contract. Focused typed, independent-reference, process-oracle,
legacy-regression, driver, and hadamard tests were added or updated beside
their consumers.
