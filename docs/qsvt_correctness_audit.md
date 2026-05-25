# QSVT Correctness Audit

This audit records the implementation contracts checked against the local theory
sources in `docs/theory`.

## Scope

- Standard QSVT builders and public wrappers in `src/qsvt_tools`.
- Generalized QSVT routing (`DirectHermitian`, `Hermitianized`,
  `Multiplication`) in `src/qsvt_tools`.
- NLFT-backed QSP/GQSP synthesis in `src/qsp_tools`.
- Canonical dense block encoding and projected-unitary lifting.

## Theory Mapping

- Canonical block encoding implements
  `[[A/alpha, sqrt(I-AA*/alpha^2)], [sqrt(I-A*A/alpha^2), -A*/alpha]]`.
  Zero and effectively zero matrices are encoded with `alpha=1`, which is valid
  because block encodings require `alpha >= ||A||`.
- Standard QSVT uses the alternating left/right projector phase sequence from
  `arXiv-2105.02859v5` and `arXiv-2302.14324v2`, with the local reflection
  phase conversion covered by scalar monomial tests.
- The public real-part standard-QSVT wrapper follows the Wx convention used by
  the NLFT classic solver. Degree-zero one-phase inputs now preserve the
  expected `cos(phi)` scalar action.
- Hermitianized GQSVT uses the projected-unitary dilation
  `Ubar = [[0,U],[U*,0]]`, with odd/even logical layouts matching
  `arXiv-2312.00723v1`.
- Multiplication-route GQSVT applies the polynomial to `A* A` first. Controls
  must be synthesized for `q(x)=p_even(sqrt(x))` or
  `q(x)=p_odd(sqrt(x))/sqrt(x)`; the odd route appends the final `A` factor.
- NLFT/GQSP synthesis is strictly contractive (`||B||_inf < 1`). Public GQSP
  control synthesis treats Laurent inputs as analytic targets `Q(z)`: negative
  powers are rejected rather than shifted. CLI polynomial payloads keep the
  existing WLOG Laurent normalization at the driver boundary. Laurent payloads
  are not used for monomial parity inference or multiplication-route
  preprocessing.

## Regression Coverage

- `unit_tests_encoding`: zero-matrix block encoding, unitarity, alpha, and
  projected top block.
- `unit_tests_qsvt`: standard scalar monomials, degree-zero Wx convention,
  direct/hermitianized/multiplication GQSVT paths, solve-layout tests, and
  generalized oracle fixtures.
- `unit_tests_qsp_solvers`: strict non-contractivity rejection, Laurent support
  policy, direct GQSP matrix-product action for analytic Laurent targets, and
  classic/generalized oracle fixtures.
- `unit_tests_standard_qsvt`: standard-QSVT status behavior for unsupported
  postselection.

## Remaining Limitations

- Boundary targets with `||B||_inf == 1` remain intentionally unsupported in
  the NLFT/Weiss path because the completion is ill-conditioned there.
- `hermiticity_tolerance` on native standard-QSVT matrix builders is kept only
  for API parity; the native standard sequence does not use a Hermitian-only
  route.
- Multiplication-route callers must currently transform `p` to the required
  `q` before synthesis. A future polynomial-aware builder could make that
  contract harder to misuse.
