# QSVT/GQSVT Correctness Audit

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
| Canonical block encoding | Build a unitary whose projected top block is `A / alpha`, with `alpha >= ||A||`. Zero matrices use `alpha = 1`, which is valid. | `src/qsvt_tools/include/encoding/block_encoding.hpp`, `src/qsvt_tools/src/projected_unitary_encoding.cpp` | `test/qsvt_tools/unit_tests_encoding.cpp`, split `test/qsvt_tools/qsvt_*_tests.cpp` | Correct for dense padded matrices; sparse/input IO is outside this audit. |
| Standard QSVT | Apply the alternating left/right projected-unitary sequence and Tang--Tian odd/even extraction rules. The public boundary accepts only tagged py-qsp `Wx` strong types and lowers both response semantics to one canonical `imag(U00)` representation. | `Circuit::build_qsvt_circuit` in `src/qsvt_tools/src/circuit/standard_builders.cpp`, convention policies in `src/qsp_tools/conventions`, wrappers in `src/qsvt_tools/src/standard_qsvt.cpp` | Committed py-qsp 0.2.0 symmetric/Laurent fixtures, scalar monomials, degree zero, exact phase order, and non-Hermitian SVD regressions for odd left-from-right and degree-2 even right-from-right output | Correct for the documented py-qsp conventions. Public standard-QSVT postselection remains intentionally unsupported. |
| Direct generalized QSVT | For projected-Hermitian encodings, controls encode the requested polynomial `p` directly and run on the qubitized projected unitary. | `GQSVTControls::direct`, `build_direct_generalized_circuit`, `resolve_strategy` | `Typed GQSVT controls preserve scalar route action`, route metadata tests | Hardened: typed direct controls are rejected if routed to multiplication. |
| Hermitianized GQSVT | For non-Hermitian projected-unitary encodings, use the Hermitian dilation `[[0,U],[U^*,0]]`; odd/even postselection selects the left/right logical block. | `hermitianized_circuit`, `make_hermitianized_layout` | Generalized routing, layout, solve, and scalar action tests | Correct for the current circuit Hermitianization layout. |
| Multiplication GQSVT | Apply generalized QSP to `A^* A` first. Controls must encode the reduced polynomial `q`: `q(x)=p_even(sqrt(x))` for even outputs or `q(x)=p_odd(sqrt(x))/sqrt(x)` for odd outputs. Odd extraction appends the final `A` factor. | `GQSVTControls::reduced_odd/even`, `encoding::multiply_adjoint_self`, `multiplication_circuit`, driver `compress_polynomial_by_parity` | Typed control validation, scalar route action, multiplication composition, driver route tests | Hardened: multiplication controls require odd/even postselection and matching parity; raw control-vector overloads have been removed. |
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

## Typed Control Contract

New code should use `qsvt_tools::GQSVTControls`:

- `GQSVTControls::direct(gates)` means the gates encode the target polynomial
  `p` directly. This is valid for `DirectHermitian` and `Hermitianized`.
- `GQSVTControls::reduced_odd(gates)` and
  `GQSVTControls::reduced_even(gates)` mean the gates already encode the
  reduced `q` polynomial for the multiplication route.
- Typed controls are rejected at the circuit boundary if empty, if direct
  controls are sent to `Multiplication`, if reduced controls are used outside
  `Multiplication`, or if reduced controls do not match odd/even postselection.

Raw phase vectors and raw `std::vector<Eigen::Matrix2cd>` control overloads are
not public APIs. This prevents a caller from bypassing the phase response or
route contract accidentally.

## Immutable Circuit IR and Storage

`Circuit` is a shared handle to a `const` node. The public IR comprises
`EmptyNode`, `GateNode`, `SequenceNode`, `AdjointNode`, `ControlledNode`, and
`ShiftedNode`; read-only root access and visitors support custom
transformations. Sequence, adjoint, control, and shift are lazy graph nodes.

Dense matrices live in identity-based `shared_ptr<const MatrixPayload>`
handles. Builders reuse handles explicitly rather than content-hashing equal
values. Projectors are coordinate, shared-isometry, or dense fallback
descriptors. Coordinate projector phases and reflections use QuEST phase
primitives without dense materialization.

Execution traverses the graph iteratively while accumulating adjoint, control,
and shift state. Each application owns an RAII native cache keyed by payload
identity and orientation and one reusable structured scratch allocation.
Instrumentation proves that graph transforms add no dense payload, host matrix
bytes are independent of QSVT degree, native compilation is once per
payload/orientation, and scratch high-water storage is bounded by the largest
active structured matrix.

The black-box legacy characterization suite fixes the execution semantics of
every deterministic unitary gate family, all standard and generalized routes,
tagged py-qsp phase order, postselection probabilities, and unique-payload
storage without inspecting circuit nodes or gate base classes. For degrees 1,
16, 64, and 128, the suite requires unique dense payload bytes to remain
degree-independent and requires copy, adjoint, control, and shift to add no
dense payload bytes. Exact register sizes are derived from public factory
arguments and generalized-layout metadata; because the legacy executor has no
public required-qubit preflight, the suite does not deliberately invoke it on
an undersized QuEST register, which would be unsafe to characterize in-process.

### Model-Level Storage Comparison

For the documented degree-100 QSVT model on a 1024 by 1024 input, eagerly
expanding the repeated dense matrices would occupy about `12.56 GiB`, whereas
identity-sharing the unique 2048 by 2048 complex block-encoding payload
requires approximately `64 MiB` plus graph and scalar metadata. These are
model-level persistent circuit-storage quantities, not measurements of process
resident set size (RSS). Prepared/native matrices, structured scratch, the
QuEST state vector, allocator overhead, shared libraries, and measured RSS are
separate categories. Consequently the unit tests assert exact persistent
payload invariants and do not impose a platform-specific RSS bound.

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

- `GQSVTPostselection::None` applies the circuit without logical extraction.
- `Odd` and `Even` attach input/output `LogicalSubspaceLayout` metadata so
  `apply_gqsvt_checked` can project ancillas and data isometries before and
  after circuit execution.
- Multiplication requires `Odd` or `Even`; `None` is mathematically incomplete
  for extracting the final singular-vector map.

## Remaining Limitations

- Multiplication preprocessing is automatic only for payloads convertible to
  non-negative monomial support with definite parity. Other payloads use the
  original direct/hermitianized route or return an error when multiplication is
  explicitly requested.
- The implementation does not prove that arbitrary typed gate matrices encode
  the claimed polynomial. The typed wrapper is a semantic contract; the driver
  can prove it only when it owns the polynomial-to-controls pipeline.
- Boundary targets with `||P||_inf == 1` remain intentionally unsupported in
  the NLFT/Weiss path.
- Floating-point certificates remain conditional mathematical bounds, not
  interval-arithmetic proofs of the executed numerical circuit.

## Current Verification

- `cmake --build out/build/clion-clang-debug --target unit_tests_encoding unit_tests_qsvt unit_tests_gates unit_tests_qsp_solvers unit_tests_nlft unit_tests_compat unit_tests_qsvt_driver unit_tests_hadamard_driver --parallel 4`
- `ctest --preset=test-clion-clang-debug --output-on-failure`
- `cmake --build out/build/clion-clang-debug --target qsp_oracle_validate`
- `cmake --build out/build/clion-clang-debug --target quest-qsvt-docs`
- `git diff --check`
