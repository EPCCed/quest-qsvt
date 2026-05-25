# NLFT Solver Polynomial Requirements

This note explains when polynomial payloads are valid for the NLFT-based QSP/GQSP solver path used by `qsvt_bin`.

## Executive Summary

- The NLFT/Weiss solver requires a contractive target polynomial on the unit circle.
- In practice, this means the polynomial used as \(B(z)\) must satisfy `sup_{|z|=1} |B(z)| < 1`.
- The current drivers enforce this strictly (no automatic rescaling).
- Your example `x^2 - 0.5` violates this (`sup = 1.5`), so phase synthesis is expected to fail.
- This is consistent with both this repository's C++ implementation and the Python `nlft-qsp` reference implementation.

## Paper Conditions (2505.12615)

From the paper `Inverse nonlinear fast Fourier transform on SU(2) with applications to quantum signal processing`:

- Eq. (7): valid NLFT image pairs satisfy `aa* + bb* = 1` and `0 < a*(0) < ∞`.
- Section 2.2: `b ∈ B` iff `1 - bb* >= 0` on the unit circle.
- Eq. (10): stable regime uses `S_eta` with `sup_{|z|=1}|b(z)| <= 1 - eta`, `eta in (0,1)`.
- Section 2.3: as `sup|b| -> 1`, conditioning worsens (bounds scale like `1/eta`).
- Section 3: general Laurent inputs can be shifted so the minimum degree is zero without changing the core inverse-NLFT problem.

Interpretation for solver users:

- `sup|B| > 1` is invalid.
- `sup|B| = 1` is boundary/degenerate for Weiss logs (`log(1 - |B|^2)`), not robust numerically.
- `sup|B| < 1` is required; a buffer `eta` away from `1` is strongly preferred.
- Current policy: strict reject for boundary/non-contractive payloads (no auto-rescale).

## What This Repository Enforces

- `qsp_tools::solvers::NLFTSolver` converts the input polynomial to Laurent basis, then calls Weiss completion and inverse NLFT.
- The Weiss routine rejects non-contractive inputs via `eta = 1 - ||B||_∞` and returns invalid when `eta <= tol`.
- `solve_reflection()` applies the paper's WLOG reduction internally: if the Laurent minimum order is `m`, it shifts to `z^{-m} B(z)` so the normalized support starts at 0 before inverse NLFT.
- `find_gqsp_control_gates()` preserves its public GQSP target contract. Laurent targets must be analytic: negative powers are rejected, while positive offsets are padded with leading zeros instead of shifted.
- The command-line polynomial payload path normalizes negative Laurent minimum orders before calling `find_gqsp_control_gates()`, preserving the existing JSON workflow while keeping the lower-level solver contract explicit.
- Laurent JSON payloads are treated as analytic GQSP targets for synthesis, not as monomial polynomials for parity inference or multiplication-route preprocessing.
- On `InvalidPolynomialNonContractive`, `qsvt_bin` and `hadamard_test_bin` log:
  - estimated `||B||_inf`,
  - `eta = 1 - ||B||_inf`,
  - remediation guidance.

Relevant code:

- `src/qsp_tools/solvers/include/qsp_solver.hpp`
- `src/qsp_tools/utils/include/weiss.hpp`

Implementation note:

- Support shifting is an inverse-NLFT solve normalization, not a public GQSP target transformation. Use analytic monomial/Chebyshev payloads, or Laurent payloads with no negative powers, when synthesizing GQSP controls.

## Cross-check Against `nlft-qsp`

Using `temp/nlft-qsp` with `uv run`:

- Polynomial `[-0.5, 0, 1]` (i.e., `z^2 - 0.5`) gives `sup_norm = 1.5`.
- `nlft_qsp.qsp.gqsp_solve(..., mode='nlft')` raises `ValueError: The given polynomial cannot be too close to or larger than one on the unit circle.`
- A scaled control polynomial `[-0.3, 0, 0.6]` (`sup_norm = 0.9`) succeeds.

So the user report is reproducible and consistent across implementations.

## Worked Example: Why `x^2 - 0.5` Fails

For `z = e^{i\theta}` on the unit circle:

- `B(z) = z^2 - 0.5`
- `|B(z)|` ranges from `0.5` to `1.5`
- therefore `sup_{|z|=1}|B(z)| = 1.5 > 1`

This violates the contractivity condition required by Weiss/NLFT phase recovery.

## Practical Checklist Before Running `qsvt_bin --qsp <polynomial.json>`

1. Check `sup_{|z|=1}|B(z)| < 1`.
2. Prefer a margin: `sup <= 1 - eta` with visible `eta` (for stability/runtime).
3. If condition 1 fails:
4. Rescale polynomial coefficients, or
5. Use explicit precomputed generalized control gates instead of runtime NLFT solving.
6. For inverse workflows, omit `--qsp` to select a vendored Pennylane family by matrix condition number.
7. Tighten or relax that default selection with `--inverse-max-error 0.001|0.01|0.1`.

## Optional Quick Pre-check Script

```python
import cmath, math

def sup_norm_on_unit_circle(coeffs, samples=20000):
    # coeffs[k] is coefficient of z^k (analytic/monomial form)
    max_abs = 0.0
    for j in range(samples):
        t = 2.0 * math.pi * j / samples
        z = cmath.exp(1j * t)
        val = 0j
        for k, c in enumerate(coeffs):
            val += c * (z ** k)
        max_abs = max(max_abs, abs(val))
    return max_abs

print(sup_norm_on_unit_circle([-0.5, 0.0, 1.0]))  # about 1.5 -> invalid
print(sup_norm_on_unit_circle([-0.3, 0.0, 0.6]))  # about 0.9 -> valid
```
