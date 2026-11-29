# QSP Oracle Fixtures

Committed JSON fixtures produced by external QSP tools. The C++ tests read them
directly and stay offline; they compare actions, not raw phases, because global
shifts and convention lowering change phase values while preserving action.

Files:

- `classic_half_x_pows.json` — classic `Wx` QSP for `0.5 x^n`, `n = 1..5`,
  with angles from both py-qsp and nlft-qsp and sampled action values.
- `generalized_half_x_pows.json` — generalized QSP for the same monomials from
  `nlft_qsp.gqsp_solve`, plus the built-in default inverse payload sampled
  through `nlft_qsp.qsvt_solve`.
- `pyqsp_wx_conventions.json` — py-qsp 0.2.0 convention boundary: symmetric
  `imag(U00)` and Laurent X-basis responses, degree zero, odd/even monomials,
  multi-term Chebyshev polynomials, and Laurent first-phase gauge lowering.

Regenerate only when the oracle inputs or conventions change, inside the
pinned environment (which supplies py-qsp 0.2.0 and nlft-qsp):

```bash
devenv shell -- python test/data/gen_qsp_oracles.py
devenv shell -- python test/data/gen_pyqsp_convention_oracles.py
```

or build the `qsp_oracle_regen` target. Review the resulting diff as numerical
source data: native math libraries can change the last few bits of computed
angles and samples between platforms.
