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
| Canonical block encoding | Build a unitary whose projected top block is `A / alpha`, with `alpha >= ||A||`. Zero matrices use `alpha = 1`, which is valid. | `src/qsvt_tools/include/encoding/block_encoding.hpp`, `src/qsvt_tools/src/projected_unitary_encoding.cpp` | `test/qsvt_tools/unit_tests_encoding.cpp`, `test/qsvt_tools/unit_tests_qsvt.cpp` | Correct for dense padded matrices; sparse/input IO is outside this audit. |
| Standard QSVT | Apply the alternating left/right projector phase sequence on a projected-unitary encoding. The public real-part wrapper uses the local Wx phase convention expected by the NLFT solver. | `Circuit::build_qsvt_circuit` in `src/qsvt_tools/src/circuit.cpp`, wrappers in `src/qsvt_tools/src/standard_qsvt.cpp` | Scalar monomial, degree-zero, QSPPACK compatibility, and postselection-rejection tests in `unit_tests_qsvt` and `unit_tests_compat` | Correct for the implemented phase convention. Public standard-QSVT postselection remains intentionally unsupported. |
| Direct generalized QSVT | For projected-Hermitian encodings, controls encode the requested polynomial `p` directly and run on the qubitized projected unitary. | `GQSVTControls::direct`, `build_direct_generalized_circuit`, `resolve_strategy` | `Typed GQSVT controls preserve scalar route action`, route metadata tests | Hardened: typed direct controls are rejected if routed to multiplication. |
| Hermitianized GQSVT | For non-Hermitian projected-unitary encodings, use the Hermitian dilation `[[0,U],[U^*,0]]`; odd/even postselection selects the left/right logical block. | `build_hermitianized_generalized_circuit`, `make_hermitianized_layout` | Generalized routing, layout, solve, and scalar action tests | Correct for the current circuit Hermitianization layout. |
| Multiplication GQSVT | Apply generalized QSP to `A^* A` first. Controls must encode the reduced polynomial `q`: `q(x)=p_even(sqrt(x))` for even outputs or `q(x)=p_odd(sqrt(x))/sqrt(x)` for odd outputs. Odd extraction appends the final `A` factor. | `GQSVTControls::multiplication_odd/even`, `encoding::multiply_adjoint_self`, `build_multiplication_generalized_circuit`, driver `compress_polynomial_by_parity` | Typed control validation, scalar route action, multiplication composition, driver route tests | Hardened: typed multiplication controls require odd/even postselection and matching parity. Raw-vector overloads remain legacy unchecked. |
| Driver polynomial routing | Explicit phi/psi controls are treated as direct `p` controls. Polynomial and inverse payloads may use multiplication only after monomial support is non-negative, parity is definite, and `p` is reduced to `q`. | `classify_polynomial_route`, `compress_polynomial_by_parity`, `make_multiplication_controls`, `build_generalized_spec_from_polynomial`, `build_generalized_spec_from_inverse_selection` | `unit_tests_qsvt_driver`, generalized/inverse tests in `unit_tests_qsvt` | Correct for supported polynomial bases. Unsupported basis/support falls back to hermitianized routing when strategy is `Auto`. |
| QSP/NLFT boundary | NLFT/GQSP synthesis requires strict contractivity of the analytic target on the unit circle. Analytic Laurent GQSP targets reject negative support at the solver boundary. | `src/qsp_tools/solvers`, `src/qsp_tools/utils`, driver diagnostics in `qsvt_driver.cpp` | `unit_tests_qsp_solvers`, `unit_tests_nlft`, oracle fixtures | Correct by policy; boundary `||P||_inf >= 1` remains rejected because completion is ill-conditioned. |

## Typed Control Contract

New code should use `qsvt_tools::GQSVTControls`:

- `GQSVTControls::direct(gates)` means the gates encode the target polynomial
  `p` directly. This is valid for `DirectHermitian` and `Hermitianized`.
- `GQSVTControls::multiplication_odd(gates)` and
  `GQSVTControls::multiplication_even(gates)` mean the gates already encode the
  reduced `q` polynomial for the multiplication route.
- Typed controls are rejected at the circuit boundary if empty, if direct
  controls are sent to `Multiplication`, if reduced controls are used outside
  `Multiplication`, or if reduced controls do not match odd/even postselection.

The raw `std::vector<Eigen::Matrix2cd>` overloads are retained for source
compatibility. They are intentionally documented as unchecked legacy entry
points because the type cannot say whether a sequence encodes `p` or reduced
`q`.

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
- `hermiticity_tolerance` on native standard-QSVT matrix builders is kept for
  API parity; the native standard sequence itself is not Hermitian-only.

## Current Verification

- `cmake --build out/build/clion-clang-debug --target unit_tests_qsvt --parallel 4`
- `./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_qsvt`
- `cmake --build out/build/clion-clang-debug --target unit_tests_encoding unit_tests_qsvt unit_tests_qsp_solvers unit_tests_nlft unit_tests_compat unit_tests_qsvt_driver --parallel 4`
- `ctest --preset=test-clion-clang-debug --output-on-failure`
- `cmake --build out/build/clion-clang-debug --target quest-qsvt-docs`
- `git diff --check`

The local preset was reconfigured with `CMAKE_DISABLE_FIND_PACKAGE_MPI=TRUE`
because Homebrew MPI is absent on this machine and the old build cache pointed
to a removed `mpich` include path. The scanner cache was also refreshed to the
current Homebrew LLVM `clang-scan-deps`. The docs target builds successfully;
the remaining Doxygen warnings are existing warnings in unrelated formatter,
function-traits, critical-point, Chebyshev, and Hadamard-overlap documentation.
