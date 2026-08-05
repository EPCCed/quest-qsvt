# QSVT/GQSVT Correctness Audit

> **Historical dated audit.** Findings and measurements below describe the
> audited revision and are not a continuously updated contract. See
> [Correctness and evidence](../../development/correctness_and_evidence.md) for
> current verification guidance.

This is the canonical implementation audit for the current QSVT and
generalized-QSVT routes. It maps each implemented route to its mathematical
contract, source files, test coverage, references, and remaining limitations.

## Checked Sources

- Gilyen, Su, Low, Wiebe, "Quantum singular value transformation and beyond",
  arXiv:1806.01838, submitted 2018-06-05, STOC 2019:
  <https://arxiv.org/abs/1806.01838>.
- Martyn, Rossi, Tan, Chuang, "A Grand Unification of Quantum Algorithms",
  arXiv:2105.02859v5, revised 2021-12-10:
  <https://arxiv.org/abs/2105.02859>.
- Tang, Tian, "A CS guide to the quantum singular value transformation",
  arXiv:2302.14324v2, revised 2023-10-29:
  <https://arxiv.org/abs/2302.14324>.
- Suenderhauf, "Generalized Quantum Singular Value Transformation",
  arXiv:2312.00723v1, submitted 2023-12-01:
  <https://arxiv.org/abs/2312.00723>.
- Ni, Sarkar, Ying, Lin, "Inverse nonlinear fast Fourier transform on SU(2)
  with applications to quantum signal processing", arXiv:2505.12615v1,
  submitted 2025-05-19: <https://arxiv.org/abs/2505.12615>.

Zotero status on 2026-06-25: `zotero.py enable --restart` updated the local
preference file, but `status --json` still reports `api_status: 403`,
`api_error: HTTP Error 403: Forbidden`, and `connector_status: 200`. A
read-only search for "Quantum singular value transformation" failed with the
same 403 response. The audit therefore uses the primary arXiv sources above
and records Zotero as unavailable until the Desktop local API is enabled.

## Route Map

| Route | Mathematical contract | Implementation | Coverage | Status |
| --- | --- | --- | --- | --- |
| Canonical block encoding | Build a unitary whose projected top block is `A / alpha`, with `alpha >= ||A||`. Zero matrices use `alpha = 1`, which is valid. | `src/qsvt_tools/include/encoding/block_encoding.hpp`, `src/qsvt_tools/src/transforms/projected_unitary_encoding.cpp` | `unit_tests_encoding` combines the block-encoding cases with `projected_unitary_encoding_tests.cpp` | Correct for dense padded matrices; sparse/input IO is outside this audit. |
| Standard QSVT | Apply the alternating left/right projected-unitary sequence and Tang--Tian odd/even extraction rules. The public boundary accepts only tagged py-qsp `Wx` strong types and lowers both response semantics to one canonical `imag(U00)` representation. | `src/qsvt_tools/src/transforms/standard_qsvt.cpp` and the QSP convention targets | `standard_qsvt_tests.cpp` plus independent full-unitary/SVD/py-qsp evidence in `standard_qsvt_execution_tests.cpp` | Correct for the documented py-qsp conventions. Public standard-QSVT postselection remains intentionally unsupported. |
| Direct generalized QSVT | For projected-Hermitian encodings, controls encode the requested polynomial `p` directly and run on the qubitized projected unitary. | `GQSVTControls::direct`, `src/qsvt_tools/src/transforms/gqsvt_direct.cpp`, `resolve_strategy` | Route tests plus independent dense references in `gqsvt_direct_execution_tests.cpp` | Hardened: direct controls are rejected if routed to multiplication. |
| Hermitianized GQSVT | For non-Hermitian projected-unitary encodings, use the Hermitian dilation `[[0,U],[U^*,0]]`; odd/even postselection selects the left/right logical block. | `src/qsvt_tools/src/transforms/gqsvt_hermitianized.cpp` | Route tests plus independent dense references in `gqsvt_hermitianized_execution_tests.cpp` | Correct for the current circuit Hermitianization layout. |
| Multiplication GQSVT | Apply generalized QSP to `A^* A` first. Controls must encode the reduced polynomial `q`: `q(x)=p_even(sqrt(x))` for even outputs or `q(x)=p_odd(sqrt(x))/sqrt(x)` for odd outputs. Odd extraction appends the final `A` factor. | `GQSVTControls::reduced_odd/even`, `encoding::multiply_adjoint_self`, `src/qsvt_tools/src/transforms/gqsvt_multiplication.cpp`, driver `compress_polynomial_by_parity` | Control/composition tests and independent state references in `gqsvt_multiplication_execution_tests.cpp` | Hardened: multiplication controls require odd/even postselection and matching parity; raw control-vector overloads have been removed. |
| Driver polynomial routing | Explicit phi/psi controls are treated as direct `p` controls. Polynomial and inverse payloads may use multiplication only after monomial support is non-negative, parity is definite, and `p` is reduced to `q`. | `classify_polynomial_route`, `compress_polynomial_by_parity`, `make_multiplication_controls`, `polynomial_gqsvt_spec`, `inverse_gqsvt_spec` | `unit_tests_qsvt_driver`, generalized/inverse tests in `unit_tests_qsvt` | Correct for supported polynomial bases. Unsupported basis/support falls back to hermitianized routing when strategy is `Auto`. |
| QSP/NLFT boundary | NLFT/GQSP synthesis requires strict contractivity of the analytic target on the unit circle and preserves Ni et al. provenance. Analytic Laurent GQSP targets reject negative support at the solver boundary. | `src/qsp_tools/solvers`, `src/qsp_tools/utils`, driver diagnostics in `src/driver/qsvt/src/` | `unit_tests_qsp_solvers`, `unit_tests_nlft`, oracle fixtures | Correct by policy; boundary `||P||_inf >= 1` remains rejected because completion is ill-conditioned. |

## QSP Convention Boundary

Classic QSP phases are represented by strong types:

- `WxSymmetricPhases` preserves py-qsp phase order and denotes the
  symmetric `Wx` convention with `imag(U00)` response.
- `WxLaurentPhases` preserves py-qsp phase order and denotes the Laurent
  `Wx` convention with X-basis expectation response.
- `CanonicalWxImagU00Phases` is an internal lowering type and is never parsed
  directly from JSON.

Both public phase types require non-empty finite lists. Symmetric input is
checked modulo `2 pi`. Laurent lowering adds `pi/2` to the first phase, then
both routes use the same tested `Wx`-to-projector-phase conversion. Classic JSON
must carry `"convention":"pyqsp-wx-symmetric"` or
`"convention":"pyqsp-wx-laurent"`; untagged arrays and the former classic
`lambda` shift are rejected. Generalized `phi`/`psi` remains paper-native.

## Control Contract

Callers use `qsvt_tools::GQSVTControls`:

- `GQSVTControls::direct(gates)` means the gates encode the target polynomial
  `p` directly. This is valid for `DirectHermitian` and `Hermitianized`.
- `GQSVTControls::reduced_odd(gates)` and
  `GQSVTControls::reduced_even(gates)` mean the gates already encode the
  reduced `q` polynomial for the multiplication route.
- Controls are rejected at the circuit boundary if empty, if direct
  controls are sent to `Multiplication`, if reduced controls are used outside
  `Multiplication`, or if reduced controls do not match odd/even postselection.

Raw phase vectors and raw `std::vector<Eigen::Matrix2cd>` control overloads are
not public APIs. This prevents a caller from bypassing the phase response or
route contract accidentally.

## Immutable Circuit IR and Storage

`Circuit<Caps>` is a small value-semantic handle to a private immutable arena
graph. The public surface exposes capability-checked expression composition, semantic
inspection/recording, and storage statistics; it exposes no raw node class,
root handle, or direct `apply(Qureg&)` member. Sequence, adjoint, control, and
shift remain lazy expressions and freeze into compact arena segments.

Payload descriptors retain validation bounds, numerical-environment
fingerprints, and other admission evidence separately from immutable numerical
content. Matrix/vector identity uses kind, dimensions, and exact finite value
bits after signed-zero normalization; Pauli identity uses kind and exact
string. Coordinate-projector structural identity uses kind, dimension, and the
factory-sorted exact basis-index sequence. The private two-lane digest is only
a prefilter: every match receives its full kind-specific exact comparison,
including the coordinate dimension and complete index sequence, so collisions
cannot merge unequal values. Independently admitted descriptors remain
distinct even when their content storage is shared. Projectors are coordinate,
shared-isometry, or dense fallback descriptors. Coordinate projector phases
and reflections use QuEST phase primitives without dense materialization.

Execution traverses the graph iteratively while accumulating adjoint, control,
and shift state. Preparation canonicalizes exact content across the complete
traversal, including O(1) imported segments, then assigns first-encounter
`ContentId` values. They are preparation-local and rank-local, never serialized
or exchanged between MPI ranks. `NativeMatrixKey` contains `ContentId`,
representation, and orientation. The separate tagged application/proof
alternatives remain disjoint: dense and diagonal each contain `ContentId` and
orientation; structured projectors contain `ContentId`, normalized phase,
orientation, view, and transform; coordinate projectors contain `ContentId`,
normalized phase, orientation, and transform; Pauli applications contain
`ContentId`, normalized phase, orientation, and mode; and inline gates contain
gate ordinal, orientation, normalized parameter count, and parameter words.
Each prepared owner retains the corresponding RAII native cache plus an
arity-indexed structured-scratch pool.

Instrumentation proves that graph transforms add no dense payload, host matrix
bytes are independent of QSVT degree, native compilation is once per exact
content/representation/orientation, and resident scratch is the sum of one
reusable allocation per active arity. The separately reported
largest-allocation field records the largest single structured matrix.

The retained conformance suites fix the execution semantics of every registered
unitary gate family and every standard/generalized route. They compare state
vectors and density matrices with independent dense references, standard QSVT
with full-unitary/SVD and committed py-qsp references, and postselection with
explicit subnormalised probability/conditioning contracts. These references
do not call a retired implementation and do not treat a `U; U^dagger`
round-trip as sufficient correctness evidence. Storage tests at degrees 1, 16,
64, 128, and 8105 require degree-independent unique dense payload bytes and
require copy, adjoint, control, and shift to add no payload backing.

### Model-Level Storage Comparison

For the documented degree-100 QSVT model on a 1024 by 1024 input, 201 expanded
copies of a 2048 by 2048 complex-double block encoding would occupy
`12.5625 GiB`. Freeze-local exact-content sharing retains one
`67,108,864`-byte (`64 MiB`) modeled dense-content contribution plus graph,
descriptor/evidence, and scalar metadata. These are bounded model-level
persistent circuit-storage quantities, not measurements of process resident set
size (RSS). Prepared/native matrices, structured scratch, the QuEST state
vector, shared libraries, and measured RSS are tracked separately.
Coordinate-projector logical category bytes use
`basis_indices.size() * sizeof(std::size_t)`, while physically retained content
and the persistent total use
`basis_indices.capacity() * sizeof(std::size_t)`. Basis-index vector spare
capacity is therefore included only in the physical view. Shared-pointer
control blocks, content-object shells, allocator metadata, and unmodeled
container capacity are excluded rather than claimed as actual allocation
bytes. The result remains a bounded model, not allocator-accurate accounting or
an RSS measurement. Consequently the unit tests assert exact persistent
payload invariants and do not impose a platform-specific RSS bound.

The detailed content-equality, storage-accounting, MPI, UUID, and test-access
contracts are recorded in `docs/content_identity_and_test_infrastructure.md`.

### Cavity RSS Acceptance Evidence

The certificate-seeking Task 23 cavity command specified by the brief was
attempted on 2026-07-29 with the unchanged
`test/data/matrices/orig/cavity-pc-16x16-i100.h5` fixture. Before circuit
construction, the fixture reported condition number `3440.64301112`. The
inverse catalogue rejects values above its maximum `kappa = 1500`, so this input
cannot truthfully select `pennylane-inverse-kappa1500-eps0p001-degree8105`.
This is a mathematical-premise mismatch, not a driver or executor failure. The
fixture was not mutated and the condition number was not silently clamped. The
brief's required verbose `kappa = 1500`, `epsilon = 0.001` automatic-selection
log was therefore infeasible and waived: the strict CLI correctly rejects the
fixture before catalogue selection, and emitting that log would make a false
claim about the input.

For a matched performance-only comparison, the degree-8105, `kappa = 1500`,
`epsilon = 0.001` catalogue payload was explicitly pinned. The historical
baseline was commit `1fa4080869a2b4fa3fb1ea4991052537c3cab6a9`; measurements
used arm64 macOS 26.5.2, a Homebrew Clang 22.1.8 Release build, and QuEST 4.3.0.
The temporary JSON contained the coefficients from the committed
`data/pennylane/inverse/inverse.h5` dataset `/poly/0.001/1500`, serialized as a
Chebyshev polynomial with `minimum_order = 0`; its paired reciprocal scale was
`1/3000`. The JSON SHA256 was
`666a9ebe9ad410a828839c1adaaf2d824a075845d9b98b2af48bb0150371244a`, and the
source dataset SHA256 was
`dccb518a24395d73af9ab701a922431f4600f553e904cc57507b49863a6d30a3`.

The controlled candidate command was:

```bash
/usr/bin/time -l env OMP_NUM_THREADS=1 ./out/build/clion-clang-release/src/driver/qsvt/qsvt_bin solve --verbose --matrix test/data/matrices/orig/cavity-pc-16x16-i100.h5 --qsp /tmp/pennylane-inverse-kappa1500-eps0p001-degree8105.json --init-state plus --method generalized --generalized-strategy hermitianized
```

Three quiet default-thread samples omitted the `env OMP_NUM_THREADS=1` pin and
`--verbose` but otherwise matched that command. They measured
`26.42 s / 127,729,664 B`,
`27.73 s / 127,434,752 B`, and `26.15 s / 127,270,912 B`. Their medians are
`26.42 s` and `127,434,752 B` (`121.531 MiB`). Against the historical `develop`
medians of `162.67 s` and `74.078 MiB`, the candidate is `83.76%` faster. Its
higher RSS is accepted only with the category reconciliation below. These runs
measure construction, preparation, and execution performance; they do not
certify the inverse polynomial on a matrix whose condition number exceeds the
catalogue premise.

The matched pre-streaming default-thread median was `27.55 s` and
`510,672,896 B` (`487.016 MiB`): streaming improved elapsed time by `4.10%` and
reduced peak RSS by `75.05%` on that path.

The controlled `OMP_NUM_THREADS=1` verbose profiling run measured `24.06 s` and
`129,368,064 B` (`123.375 MiB`). Its matched pre-streaming profile was
`46.58 s` and approximately `509,542,400 B` (`485.938 MiB`), so streaming
improved elapsed time by `48.35%` and reduced peak RSS by `74.61%` on that
path. The final sampled maximum was
`123,232 KiB` (`120.344 MiB`). It reconciles to a
`46.328 MiB` pre-freeze process plateau, `4.238 MiB` retained circuit graph,
`37.200 MiB` prepared model, and about `31.8 MiB` of allocator-retained empty
large regions: `119.566 MiB` total, within `0.65%` of the sampled maximum. The
`/usr/bin/time` peak leaves only `3.1%` unexplained, below the Task 23 `10%`
gate. A live heap snapshot contained `45.78 MiB` in `4,964` allocations, with
the former degree-shaped allocation bins absent. Path interning was therefore
not added: its measured upper bound was only `208 KiB`, while it would enlarge
the provenance design without materially changing RSS.

## Guarantees and Empirical Evidence

`BlockEncodingGuarantee`, `ValidationEvidence`, `TransformErrorReport`, and
`ErrorEstimationOptions` keep normalization, block error, optional full-oracle
error, evidence, and provenance separate from observed unitarity/isometry
defects. Error budgets distinguish polynomial approximation, phase synthesis,
encoding, execution, and empirical observations.

- Product encodings use
  `epsilon_AB <= alpha_A epsilon_B + alpha_B epsilon_A`.
- Hermitianization preserves the block error.
- Recorded full-oracle error is propagated by query-count telescoping.
- The standard-SVT square-root robustness term is emitted only when the
  theorem hypotheses are recorded in the evidence.
- Unsupported generalized propagation remains `uncertified` with assumptions
  and provenance intact.

Empirical diagnostics require either an explicit dense reference or an
SVD-polynomial reference. They extract the unnormalised effective block up to
dimension 64 and otherwise use reproducibly seeded complex probes and power
iterations through the transform and reference adjoints. Randomized evidence
is always labelled observed, never a certified upper bound.

## Postselection Layouts

- `GQSVTPostselection::None` executes the unitary circuit without logical
  extraction.
- `Odd` and `Even` attach input/output `LogicalSubspaceLayout` metadata so
  `backend::quest::prepare`/`PreparedTransform::execute` can project ancillas
  and data isometries before and after circuit execution.
- Multiplication requires `Odd` or `Even`; `None` is mathematically incomplete
  for extracting the final singular-vector map.
- Execution returns an unnormalised `PostselectionResult`; only an explicit,
  fresh, nonzero-probability `condition(...)` call normalises the register.

## Remaining Limitations

- Multiplication preprocessing is automatic only for payloads convertible to
  non-negative monomial support with definite parity. Other payloads use the
  original direct/hermitianized route or return an error when multiplication is
  explicitly requested.
- The implementation does not prove that arbitrary gate matrices encode
  the claimed polynomial. The transform wrapper is a semantic contract; the driver
  can prove it only when it owns the polynomial-to-controls pipeline.
- Boundary targets with `||P||_inf == 1` remain intentionally unsupported in
  the NLFT/Weiss path.
- The public QSP/transform target set requires `quest_qsvt::intervals`;
  `quest_qsvt_ENABLE_INTERVALS=OFF` is rejected until a future
  `qsp_utils`/transforms component split can make an interval-free build
  truthful.
- Floating-point certificates remain conditional mathematical bounds, not
  interval-arithmetic proofs of the executed numerical circuit.

## Current Verification

- `cmake --build out/build/clion-clang-debug --target unit_tests_circuit_core unit_tests_quest_executor unit_tests_encoding unit_tests_qsvt unit_tests_qsp_solvers unit_tests_nlft unit_tests_compat unit_tests_qsvt_driver unit_tests_hadamard_driver --parallel 4`
- `ctest --preset=test-clion-clang-debug --output-on-failure`
- `cmake --build out/build/clion-clang-debug --target qsp_oracle_validate pennylane_inverse_catalog_validate --parallel 4`
- `cmake --build out/build/clion-clang-debug --target quest-qsvt-docs`
- `cmake --build out/build/clion-clang-debug --target public_header_checks`
- core-only and QuEST-enabled installed consumers under `test/install/`
- ordinary degree-8105 freeze/record/storage and exact coordinate-preparation
  coverage, without dense simulation
- real QuEST preparation and destruction through 100,000 imported wrappers
- opt-in `circuit_benchmarks` at degrees 1, 16, 64, and 128, plus a fixed
  three-sample degree-8105 preparation probe without adaptive recalibration;
  the documented narrow Task 23 filters exclude the separate slow strict-unitary
  proof microbenchmark
- `git diff --check`
