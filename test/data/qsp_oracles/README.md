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
env UV_CACHE_DIR="$PWD/.cache/uv" \
uv run \
  --with pyqsp \
  --with git+https://github.com/LorenzoLaneve/nlft-qsp \
  python test/data/gen_qsp_oracles.py
```

The convention-only fixture is pinned to py-qsp 0.2.0 and can be regenerated
without the generalized NLFT dependency:

```bash
uv run --no-project --with pyqsp==0.2.0 \
  python test/data/gen_pyqsp_convention_oracles.py
```

Live validation command:

```bash
env UV_CACHE_DIR="$PWD/.cache/uv" \
uv run \
  --with pyqsp \
  --with git+https://github.com/LorenzoLaneve/nlft-qsp \
  python test/data/check_qsp_oracles.py
```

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
