# QSP Oracle Fixtures

This directory stores committed JSON fixtures for external QSP validation.

Normal C++ tests should read these files directly and stay fully offline.
Regeneration is optional and should only be done when the oracle inputs or
paper conventions change.

Expected files:

- `classic_half_x_pows.json`
- `generalized_half_x_pows.json`
- `pyqsp_wx_conventions.json`

Regeneration command:

```bash
devenv shell -- python test/data/gen_qsp_oracles.py
```

The convention-only fixture is pinned to py-qsp 0.2.0 and can be regenerated
without the generalized NLFT dependency:

```bash
devenv shell -- python test/data/gen_pyqsp_convention_oracles.py
```

Live validation command:

```bash
devenv shell -- python test/data/check_qsp_oracles.py
```

The Nix environment supplies the pinned numerical packages, py-qsp 0.2.0,
and the pinned NLFT oracle revision. After the environment has been realized,
these commands do not install or download dependencies. Inside `nix develop`,
run the same Python scripts directly.

Validation compares fixture structure, metadata, input coefficients, and sample
locations exactly. Computed angles, sampled values, and maximum errors allow
64 binary64 machine epsilons of absolute or relative roundoff (approximately
`1.4e-14` at unit scale), since native math libraries and compiler builds can
change the last few bits even with pinned package versions. Validation never
rewrites the committed numerical fixtures.

Fixture scope:

- Classic `Wx` QSP:
  - `0.5 x^n`, `n = 1..5`
  - angles from both `pyqsp` and `nlft-qsp`
  - sampled action values used as the offline test oracle
- py-qsp 0.2.0 convention boundary:
  - symmetric `imag(U00)` and Laurent X-basis expectation responses
  - degree zero, odd/even monomials, and multi-term Chebyshev polynomials
  - Laurent first-phase gauge lowering, exact phase order, and QuEST output
- Generalized QSVT:
  - `0.5 x^n`, `n = 1..5`, from `nlft-qsp.gqsp_solve`
  - the built-in default inverse payload sampled through `nlft-qsp.qsvt_solve`
    because the package's `gqsp_solve` rejects that near-boundary reciprocal fit
