# Task 14A Review Fix Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:test-driven-development and superpowers:receiving-code-review. Execute inline in the existing isolated worktree; do not dispatch Slice 14B work.

**Goal:** Restore the exact pre-Slice-14A public factory tolerance semantics while strengthening numerical-environment and immutable-evidence regression coverage.

**Architecture:** Public matrix factories first admit the numerical environment and validate tolerance, shape, and finiteness. They then apply the legacy Eigen/Frobenius acceptance predicates unchanged, independently compute immutable directed evidence, and store that evidence with the exact captured fingerprint. Test-only platform control-register helpers mutate and restore the real register through RAII.

**Tech Stack:** C++23, Eigen, Catch2, CMake presets, IEEE binary64, platform MXCSR/FPCR access.

## Global Constraints

- Work only on Slice 14A; do not add Slice 14B-14D executor behavior or public API.
- Preserve the four untracked Task 14D executor fixtures unchanged and never stage `.superpowers/`.
- Keep the circuit core QuEST-free and keep outward evidence deterministic and source-private.
- Add tests before production changes and record every observed RED honestly.

---

### Task 1: Legacy factory acceptance boundaries

**Files:**
- Modify: `test/qsvt_tools/circuit_payload_tests.cpp`
- Modify: `src/qsvt_tools/src/circuit/payloads.cpp`

**Interfaces:**
- Consumes: existing `make_unitary`, `make_isometry`, `make_diagonal`, and `make_dense_projector` APIs.
- Produces: legacy admission based on `tolerance.relative * max(1, reference.norm())`, per-entry diagonal magnitude references, and dense-projector `P * P - P`.

- [ ] Add accepted/rejected boundary sections for all four matrix factories. Use a one-entry exact-dyadic Gram perturbation for unitary/isometry, magnitude two for diagonal, and a non-Hermitian exact idempotent matrix whose `P^2-P` is zero but whose Gram defects are nonzero for dense projector.
- [ ] Run `./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core '[payload]'`; require the accepted-side assertions to fail under the Slice 14A proof-bound admission.
- [ ] Restore the prior `within_relative` helper and exact Eigen/Frobenius expressions after environment/tolerance/shape/finiteness checks. Compute `*_numerics` only after legacy acceptance and never compare its bounds with the factory tolerance.
- [ ] Rerun the payload filter and require all cases to pass.

### Task 2: Fingerprint, exact-dyadic evidence, and real control state

**Files:**
- Modify: `test/qsvt_tools/circuit_numeric_environment_tests.cpp`
- Modify only if a genuine test failure requires it: `src/qsvt_tools/src/circuit/numeric_environment.*`, `src/qsvt_tools/src/circuit/payloads.cpp`

**Interfaces:**
- Consumes: source-private `testing::make_*_with_capture`, `PayloadNumericsAccess`, and `capture_numeric_environment`.
- Produces: exact distinctive fingerprint retention checks, a Gram bound that independently exceeds every residual entry, and an actual MXCSR/FPCR rejection/observational test.

- [ ] Add a successful injected fingerprint with distinctive values and construct all four matrix payloads through the capture seams; require exact field-for-field retention.
- [ ] Add a 4x2 exact-dyadic isometry with residual entries `2^-40`; independently derive row/column maxima `2^-39` and require the stored Gram operator bound to be at least `2^-39` and strictly greater than `2^-40`.
- [ ] Add an RAII test-local MXCSR/FPCR guard. Set the supported FTZ/DAZ or FZ bit, require capture to reject it, require capture not to change the mutated register, and restore the complete original register during unwinding.
- [ ] Run `./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core '[circuit_numeric_environment]'` before any seam changes. Record whether each strengthening assertion exposes a production defect; do not fabricate a RED if already satisfied.
- [ ] Make only production/seam changes demanded by a genuine failure, then rerun the focused filter.

### Task 3: Verification and focused commit

**Files:**
- Append: `.superpowers/sdd/task-14a-report.md` (unstaged)
- Stage only the reviewed Slice 14A source/test files.

**Interfaces:**
- Produces: one separate focused review-fix commit and an unstaged evidence report.

- [ ] Reconfigure/build the circuit core, executor regressions, and public-header checks with `clion-clang-debug`.
- [ ] Run focused numerical and payload filters, the full circuit-core and executor binaries, `qsp_oracle_validate`, clang-format dry-run, forbidden-symbol scans where applicable, and `git diff --check`.
- [ ] Review the exact staged diff and verify the Task 14D fixtures plus `.superpowers/` remain untracked.
- [ ] Commit with a focused message and append the commit hash, RED/GREEN results, changed files, and self-review to `.superpowers/sdd/task-14a-report.md`.
