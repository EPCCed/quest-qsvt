# Slide Deck Issues (Slides 3-13)

> **Historical resolution ledger.** This dated review is preserved as project
> provenance and is excluded from the active manual. See the
> [active manual](../../index.md) for current theory and architecture.

This document combines the executive summary and full remediation report for the issues reported in `Quest-qsvt issues.pptx` (slides 3-13).

Scope:
- Source issue set: `Quest-qsvt issues.pptx` (slides 3-13)
- Resolution scope: docs, runtime behavior, diagnostics, and tests
- Status: implemented and validated in targeted test suites

Follow-up clarification:

- After the initial slide-deck triage, users clarified that the main CLI should accept the original-space linear system `A x = b`, not a hand-embedded matrix and full-register state.
- The current CLI now reflects that interpretation:
  - `qsvt_bin solve` is the main workflow
  - `solve` takes original-space `A` and `b`
  - `embedded` is the expert raw-register workflow
- The current solve contract is intentionally narrower than the earlier remediation draft:
  - full-rank square matrices only
  - non-square pseudoinverse workflows are not exposed in `solve`
- For a square `2^n x 2^n` system:
  - generalized uses `n + 3` qubits
  - classic uses `n + 2` qubits

## Executive Summary

The reported issues fell into three groups:

- **Documentation gaps**: behavior existed but contracts/conventions were unclear (state layout, postselection semantics, QSP convention mapping, angle portability).
- **Theory constraints**: some expectations conflicted with NLFT mathematical requirements (for example strict contractivity `||B||_inf < 1`).
- **Code behavior fixes**: some runtime paths used defaults that caused avoidable failures or obscured failure causes.

High-level policy decisions now implemented:

- `auto` postselection:
  - QSP JSON input: `none`
  - NLFT-solved polynomial input: `none`
  - precomputed GQSP payloads: `odd` (unchanged)
- Polynomial execution is solver-first.
- Precomputed fallback phases are explicit opt-in via `--allow-precomputed-fallback`.
- Non-contractive polynomial payloads are still strictly rejected, now with quantitative diagnostics.

User-visible outcomes:

- `qsvt_bin solve` is now the primary original-problem workflow for `A x = b`.
- `qsvt_bin embedded` remains available for raw embedded-register simulation.
- `solve` reconstructs the original-space solution vector and can write both `x` and `x / ||x||`.
- Solve validation is explicit: full-rank square matrices only.
- New `qsvt_bin` expert state path: `--data-state-file` for direct data-vector loading and automatic embedding.
- New fallback gating in both drivers:
  - `qsvt_bin --allow-precomputed-fallback`
  - `hadamard_test_bin --allow-precomputed-fallback`
- QSP postselection requests (`odd/even/none`) are now honored on the QSP angle path.
- Non-contractive polynomial failures now report estimated `||B||_inf` and `eta`.
- External validation is now explicit:
  - offline fixture-backed oracle tests for classic and generalized paths
  - live `uv` validation against `pyqsp` and `LorenzoLaneve/nlft-qsp`
- Seeded end-to-end solve integration now reconstructs `A^{-1}`, `x`, and the normalized solution state for both classic and generalized methods on random square systems.

## Categorization Rubric

- `Document`: behavior exists, but contracts/conventions are unclear or under-documented.
- `Theory`: user expectation conflicts with mathematical constraints (for example NLFT contractivity).
- `Code`: behavior is reproducibly inconsistent with expected or documented semantics.

Each row is labeled with `Primary / Secondary` classification.

## Row-by-Row Resolution Ledger

| Slide(s) | Reported issue | Interpretation | Primary / Secondary | How addressed | Verification evidence |
|---|---|---|---|---|---|
| 3-5 | Must provide full 32-amplitude state and nontrivial ordering for 2-qubit data vector | User intent was data-register input, but CLI exposed only full-register load semantics | Document / Code | Added `--data-state-file`; enforced exactly one init source (`--state-file`, `--data-state-file`, `--init-state`); added automatic embedding on odd-right branch with `idx = (i << 2) \| 0b10`; kept strict full-register semantics for `--state-file` | Integration test: data-state embedding equivalence in `unit_tests_qsvt_driver` |
| 6-7 | Chebyshev path computes phases but QSVT apply fails | Solver path worked; default extraction policy caused avoidable postselection failures | Code / Document | Changed solver-polynomial `auto` postselection to `none`; preserved explicit `odd/even`; preparation and execution now retain the failure stage and cause | Integration tests: polynomial `auto` success and explicit odd failure path in `unit_tests_qsvt_driver`; transform/executor error checks |
| 8 | Monomial `1/x` rejected with `\|\|B\|\|_inf < 1` | Expected behavior under NLFT contractivity constraints | Theory / Document | Kept strict rejection; added quantitative diagnostics (`||B||_inf`, `eta = 1 - ||B||_inf`) and remediation hints in drivers | Driver logs now include measured sup norm and eta; regression path in driver tests for non-contractive payload |
| 9 | Simple monomials produced mostly-zero angle pairs; only `0.5x` looked right | Sparse phase structure can be valid; forced postselection was the practical failure mode | Theory / Document | Removed polynomial auto parity extraction (`auto -> none`); added regression set for `0.5x^n` (`n=1..5`); documented sparse-angle validity and extraction semantics | Integration test loop in `unit_tests_qsvt_driver` |
| 10-11 | pyqsp QSP angle convention appeared opposite expected GQSP mapping | Conventions were compatible but under-explained (gauge/parameterization confusion) | Document / Theory | Added explicit conversion/convention section in README, including pyqsp interoperability table and caution on semantic vs gauge-equivalent transforms; added committed oracle fixtures and live `uv` validation against `pyqsp` and `nlft-qsp` | README convention and interoperability section updated; fixture-backed tests under `test/data/qsp_oracles` and oracle-backed solver/runtime tests |
| 12 | QSP path ignored requested postselection | The retired compatibility wrapper hardcoded `postselection=None`; the current driver owns this policy explicitly | Code / Document | Replaced the wrapper path with transform preparation/execution; the driver resolves `auto` by payload semantics, forwards explicit `odd/even/none`, records the absolute subnormalised probability, and conditions only as a separate checked step | Driver integration tests cover explicit/automatic selection, absolute probability, and conditioning equivalence; transform tests cover stale/zero-probability rejection without register mutation |
| 13A | Built-in precomputed inverse worked for one matrix but failed on another with same `(alpha, kappa)` | Matrix-agnostic fallback masked matrix/spectrum sensitivity | Code / Theory | Implemented solver-first default; fallback requires explicit `--allow-precomputed-fallback`; added warning when fallback is used; applied in both `qsvt_bin` and `hadamard_test_bin` | Fallback-gating tests in `unit_tests_qsvt_driver` and `unit_tests_hadamard_driver` |
| 13B | Degree-3 unit-test angles worked on one diagonal family but degraded on another | Precomputed angles are matrix/spectrum-specific, not portable by `(alpha, kappa)` alone | Theory / Document | Added portability caveat to docs; added regression that reuses fixed angle set on shifted spectrum and asserts materially larger error | New regression in `unit_tests_qsvt` (`matrix-specific and not portable`) |

## Key Artifacts Updated

Docs:
- `docs/state_loading.md`
- `docs/nlft_requirements.md`
- `docs/hadamard_driver.md`
- `README.md`

Key runtime/API updates:
- `qsvt_bin`: `--data-state-file`, `--allow-precomputed-fallback`
- `hadamard_test_bin`: `--allow-precomputed-fallback`
- `CliConfig` additions in qsvt/hadamard drivers
- validated `create_qsvt_transform(...)` / `create_gqsvt_transform(...)` admission
- `backend::quest::prepare(...)`, `PreparedTransform::execute(...)`, and
  explicit `condition(...)` over `PostselectionResult`

Key tests added/updated:
- `test/driver/qsvt/qsvt_driver_*_tests.cpp`
- `test/driver/hadamard/unit_tests_hadamard_driver.cpp`
- `test/qsvt_tools/transforms/standard_qsvt*_tests.cpp`
- `test/qsvt_tools/transforms/gqsvt_*_tests.cpp`
- `test/qsp_tools/unit_tests_qsp_solvers.cpp`
- `test/data/qsp_oracles/*.json`

## Interpretation Guide

- Rows marked `Theory` are mathematically constrained; mitigation focuses on diagnostics and docs.
- Rows marked `Document` are contract/convention clarity gaps; mitigation focuses on explicit usage guidance.
- Rows marked `Code` required behavior changes and regression coverage.

This closes the slide-issue remediation scope for rows 3-13 with documented policy, implementation, and validation.
