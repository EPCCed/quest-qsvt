# Development plan review, 2026-11-11

This review covers `develop` at `4fc3598` and the two later commits on
`codex/full-qsp-20261013`. It uses production code, tests, and the
[active manual](../../index.md) as the current contract. The working tree had
local changes to `devenv.lock` and `nix/environment.nix` before the review.
The Linux checks used the cached local devenv shell, including those dependency
overrides and the local CUDA/MPI QuEST selection.

## Plan and implementation status

| Development thread | Current state and evidence |
| --- | --- |
| Research and early NLFT | [`plan/`](../../../plan/) holds the Sünderhauf GQSVT paper, the Yamamoto–Yoshioka angle-finding paper, the Martyn–Rall randomization paper, and three Catch2 NLFT benchmark XMLs. The [benchmark manual](../../reference/testing_oracles_and_benchmarks.md#nlft-sequencedhpx-performance-campaign) documents why the old GCC data supports degree trends only. |
| Deterministic typed circuit DAG | The [July design](../implementation-plans/2026-07-16-deterministic-typed-dag-design.md) and [implementation plan](../implementation-plans/2026-07-16-deterministic-typed-dag.md) trace to the live [circuit core](../../../src/qsvt_tools/include/circuit.hpp), [prepared executor](../../../src/qsvt_tools/include/backend/quest_executor.hpp), and [transform routes](../../architecture/transforms_and_analysis.md). The checklist was archived with unchecked boxes. Live tests cover degree 8,105, 100,000 imports, gate/orientation conformance, density execution, and explicit postselection. The [dated correctness audit](qsvt_correctness_audit.md) preserves the prior storage and RSS evidence. |
| QSP numerical foundations | The [compile-time derivative plan](../implementation-plans/2026-08-10-compile-time-interval-derivative-bundles-implementation.md) was followed by the HPX and certified-pipeline changes. Use the [QSP synthesis guide](../../guides/qsp_synthesis.md) for the shipped owned requests, caller-owned execution, and the scope of each certificate. The generalized control certificate ends at the reflection coefficients before angle and gate lowering. |
| HPX, FFT, and profiling | The QSP ledger and task evidence are recoverable with `git ls-tree -r --name-only 1c02da6 .superpowers/sdd` and `git show 1c02da6:.superpowers/sdd/qsp-hpx-dag-implementation-plan/progress.md`. The ledger names an implementation-plan file absent from tracked history. `71bcf46` landed the unified pipeline and `1c02da6` integrated it with the CLI, concrete Caliper observer, campaign tooling, and manual. `7fe7f74` removed the intermediate reports. The current manual explicitly supports installing a profiling-enabled `qsvt_bin`, a departure from the ledger's installation restriction. The [profiling provenance](2026-08-31-qsp-profiling-provenance.md) records the shipped decision. |
| HPC performance evidence | The [August OpenMP plan](../implementation-plans/2026-08-14-linux-hpc-nlft-campaign-implementation-plan.md) was superseded by the [HPX timing and RSS workflow](../../reference/testing_oracles_and_benchmarks.md#nlft-sequencedhpx-performance-campaign). The harness and evidence format exist. The review found no tracked controlled campaign completing the performance gates or fresh evidence for the historical final platform matrix. |
| Nix and public package | `3176fc0` migrated development dependencies to Nix. `4fc3598` added the accelerated Linux QuEST selection and separate HDF5/QuEST package checks. The core package conditionally omits QuEST discovery. HPX and directed intervals are required public dependencies. The installed-consumer and documentation contracts are specified in the [target reference](../../reference/cmake_and_targets.md). |

The deterministic milestone explicitly deferred the channel and stochastic QSVT
design. Generalized transform bounds, MPI driver restrictions, and the
contractivity boundary for certified synthesis are documented scope limits.
The repository MPI acceptance fixture covers one two-rank CPU executor case.
Evidence for GPU and distributed transform workflows requires those routes and
their actual runtime environments.

## Correction plan

Each numbered item is an independently reviewable change. Add the regression
through the normal entry point, observe it fail, apply the local correction,
and rerun the named target. For each change review both repository standards
and the behavior promised by the current contract. Items 1–5 correct published
behavior and can proceed independently. Item 6 closes the QSP resource and
failure reporting gaps with two focused changes. Item 7 restores reproducible
release evidence after the relevant correctness work is green.

### 1. Make factory-admitted circuit payloads immutable

- [ ] Reproduce through the installed headers. Copy a factory-made identity
  `UnitaryPayload` into `std::shared_ptr<UnitaryPayload>`, freeze a `DenseUnitary`
  that uses it, assign a factory-made Pauli X descriptor through the mutable
  owner, then cold-execute the same frozen circuit again. A public QuEST probe
  reproduced a change in the `|1>` amplitude from zero to one on input `|0>`.
  Freeze retains the first descriptor and the recording's local payload key
  stays the same. The same special-member exposure exists for
  `IsometryPayload`, `DiagonalPayload`, `PauliPayload`, and
  `DenseProjectorPayload`. [Descriptor declarations](../../../src/qsvt_tools/include/circuit/payloads.hpp#L68) · [Freeze retention](../../../src/qsvt_tools/src/circuit/freeze.cpp#L364)
- [ ] Remove assignment and destructive moves from the five descriptor types.
  Preserve handle copying and move semantics. Review callers before removing
  public descriptor copy construction, which can remain safe if the new copy
  has immutable state. Preserve per-admission evidence during private rebind.
- [ ] Add compile-time assertions beside the content-identity tests and rerun
  `unit_tests_circuit_core`, `unit_tests_quest_executor`, and
  `public_header_checks`. Exercise the installed core consumer after the public
  header change.
- [ ] Follow with a separate circuit-expression fix. `SharedExpr`'s implicit
  move leaves the source null. A public probe froze the destination successfully
  and segfaulted when freezing the source. Give it copy-like moves, matching
  `Circuit`, and test source and destination after move construction and
  assignment. [SharedExpr](../../../src/qsvt_tools/include/circuit/expression.hpp#L144) · [Freeze dispatch](../../../src/qsvt_tools/include/circuit/detail/freeze_impl.hpp#L202)

### 2. Preserve Laurent offsets in roots-of-unity sampling

- [ ] Bring the polynomial regression cases from `b4e3fa8` onto `develop`.
  A coefficient of 1 at exponent `INT_MIN` gives all ones at 32,768 roots.
  The current floating phase recurrence gave maximum absolute error
  `5.25966e-7` in a public-entry probe. An offset of `n/2` should produce
  alternating `+1` and `-1` at the same grid size. Include signed offsets,
  wraparound, and alias folding with a grid shorter than the coefficient vector.
- [ ] Port the polynomial-only diff from `b4e3fa8`. It places each residue
  class in the FFT bin for its absolute exponent using integer modulo. The same
  probe returned zero error for all three tested offsets with those hunks applied
  to a temporary header overlay. [Current FFT code](../../../src/qsp_tools/utils/include/polynomial/poly_base.hpp#L251)
- [ ] Run `unit_tests_poly` and `unit_tests_fft_backend` with PocketFFT and
  FFTW. Run the relevant certified Weiss tests, since the sampler supplies its
  factorization. Preserve the existing public backend and certification policy.

### 3. Enforce the classic reciprocal-solve contract

- [ ] Add solve fixtures for both explicit Wx tags with a nonzero degree-zero
  response and with an even degree greater than zero. Use a nontrivial full-rank
  square input, check rejection before output, and keep an odd solve and an even
  embedded case. The current payload validation checks polynomial JSON only.
  A classic `solve` can proceed with an even explicit response despite the
  documented odd reciprocal contract. [Payload validation](../../../src/driver/qsvt/src/build_specs.cpp#L625) · [CLI contract](../../reference/cli_and_errors.md#solve)
- [ ] Check the degree after resolving the classic phase payload in the solve
  path. Raw phases still require caller-supplied reciprocal semantics. Run
  `unit_tests_qsvt_driver` with IO fixtures and exercise `qsvt_bin solve`.
- [ ] Add a separate physical-scale regression. A finite transform scale near
  `1e308` can overflow the product with `sigma_max` and silently turn the
  physical solution into zero. Use range-safe scaling, preserve representable
  subnormal output, and return a typed failure when the requested result cannot
  be represented. Check both physical-vector and normalized-state outputs.
  [Physical reconstruction](../../../src/driver/qsvt/src/run.cpp#L739)

### 4. Correct PSD square-root and guarantee arithmetic

- [ ] In `unit_tests_matrix_sqrt`, require `diag(1e-16, 1)` to yield
  `diag(1e-8, 1)`, `diag(-tol, 1)` to yield a finite clipped root, and a value
  below `-tol` to fail. The current absolute-value clamp erases small positive
  eigenvalues and takes `sqrt(-tol)` at the admitted endpoint. Validate the
  tolerance and clip only admitted negative eigenvalues. Recheck canonical
  encoding admission and independent near-unit SVD/action cases in the encoding
  and transform suites. [Matrix square root](../../../src/qsvt_tools/include/encoding/block_encoding.hpp#L198)
- [ ] In `error_analysis_tests.cpp`, require `product` of two guarantees with
  `alpha=1e-200` to reject the unrepresentable normalization. Add a nonzero
  standard degree with `block_error=1e-100` and `alpha=1e300`. The robustness
  term's square root is representable even though the intermediate ratio is
  zero in binary64. Use a range-safe calculation and retain the conservative
  bound. Check normal values and exact zero alongside the extreme cases. Run
  `unit_tests_qsvt_transforms`. [Product](../../../src/qsvt_tools/src/error_analysis.cpp#L218) · [Standard bound](../../../src/qsvt_tools/src/error_analysis.cpp#L264)

### 5. Preserve phase action for admitted large finite angles

- [ ] Compare standard QSVT action from a single symmetric Wx phase of `1e20`
  against the independent Wx response used in the execution tests. Both
  `π/4` corrections round away at that magnitude. Cover the Laurent `π/2`
  conversion and conjugate response as well. Use trigonometric argument
  reduction or composition before applying the gauge. Remainder against a
  rounded `2π` loses the phase at this magnitude. Preserve original tagged
  values and ordinary-angle oracle behavior. [Wx conversion](../../../src/qsp_tools/conventions/include/qsp_phase_convention.hpp#L245)
- [ ] Cover `GQSVTRotation{theta=0, phi=1e20, lambda=π/2}` in the QuEST gate
  conformance tests, including the controlled phase. Compute the upper-left
  phase using independently evaluated unit factors for `phi` and `lambda`.
  `phi + lambda` currently loses `lambda` even though the result can pass
  unitarity checks. Run `unit_tests_qsvt_transforms`,
  `unit_tests_quest_executor`, and the QSP convention oracle tests.
  [Rotation preparation](../../../src/qsvt_tools/src/backend/quest/numerical_proof.cpp#L558)

### 6. Complete the QSP resource and failure-evidence contracts

- [ ] Extend `request_validation_resource_tests.cpp` to assert the typed cause
  and requested/available counts. A Laurent delay of 32 with one coefficient
  requires 33 dense coefficients. A coefficient limit of 32 currently yields
  `workspace_limit` even when the reported byte requirement is well below the
  byte limit. Check the polynomial's representable count, coefficient cap,
  bytes, and padding work before materialization. Include exact-cap and
  one-under cases. Run `unit_tests_qsp_solvers`.
  [Preparation](../../../src/qsp_tools/solvers/include/detail/qsp_pipeline_nodes.hpp#L340)
- [ ] Force inverse-NLFT plan rejection after completion with a `0.25*T1`
  phase request and `nlft.max_resident_bytes=1`. Assert the failure stage and
  retained source, target, and Weiss evidence. Preserve already sealed
  evidence on plan, placement, submission, and inverse-body failures. Include
  the admitted plan where available. Keep failure selection deterministic
  across sequenced and HPX runs. Run `unit_tests_qsp_solvers` and the pipeline
  graph tests. [Inverse graph](../../../src/qsp_tools/solvers/include/detail/qsp_pipeline_graph.hpp#L631) · [Failure contract](../../guides/qsp_synthesis.md#reading-retained-evidence)

### 7. Close portability and release evidence

- [ ] Fix the Linux-red `tooling.nlft_dependency_provenance` fixture. Pass
  `platform_name="darwin"` to both calls that use the synthetic Homebrew
  `.dylib` path. The Linux fixture already selects `platform_name="linux"`.
  Rerun the provenance and native-build contract tests together.
  [Failing fixture](../../../test/qsp_tools/benchmarks/test_dependency_provenance.py#L19)
- [ ] Record a clean Linux baseline with both Nix entry points using the same
  intended dependency revision. The local `devenv.lock` points to a newer
  Nixpkgs revision than `flake.lock`, and the corresponding local toolchain
  overrides change the Darwin compiler and CUDA selection. Resolve the pin
  update as its own change with Linux CPU, configured GPU/MPI, and macOS checks
  for the supported routes. Record the actual compiler, MPI wrapper, QuEST
  variant, and FFT backend. In this review, host MPI wrapper flags initially
  mixed with Nix MPICH libraries. Use explicit matching discovery inputs when
  the host provides another MPI. [Nix environment](../../../nix/environment.nix)
- [ ] Build and test both architectural configurations, run
  `public_header_checks` and `install_tree.consumer_and_data_contract`, and
  validate docs and figures. Run a staged installed profiling-enabled CLI with
  shared Caliper to exercise the documented runtime dependency. Run the two
  maintainer oracle/catalog targets separately. Exercise MPI and GPU only on
  matching hardware and package variants and record that coverage explicitly.
- [ ] Run the schema-0.4 timing/RSS campaign on a pinned Linux host after
  correctness admission. Record comparable sequenced and HPX cases, raw
  samples, paired RSS, fixture hashes, and the dated report. The old XML and
  one-sample smokes cannot establish a speedup or regression ratio.

## Decisions for the October branch

Port the narrow Laurent FFT fix first. `c0d0bb8` also changes FFTW discovery and
precision availability, introduces numerical synthesis, changes polynomial
requests to use it by default, and changes the public evidence surface. Review
FFTW discovery separately with an installed-consumer test for the advertised
precision set. A numerical route can be evaluated as an explicit option with
separate evidence types for sampled residuals and outward bounds. Changing the
default or public evidence layout is a separate API decision. The current
certified behavior is the compatibility baseline for the corrections above.

## Verification recorded for this review

- Configured `system-docs` with QuEST and IO enabled. Configured the separate
  `system-debug-core` directory with `quest_qsvt_ENABLE_QUEST=OFF` and QuEST
  discovery disabled. Its cache had no `QuEST_DIR` entry, and
  `documentation_example_circuit_core` built and ran there.
- Ran `unit_tests_circuit_core` directly. It passed 128 cases and 2,580
  assertions. `unit_tests_fft_backend` passed nine cases and 162 assertions
  with PocketFFT. The Laurent probe reproduced the drift on `develop` and
  passed with the polynomial-only patch in a temporary directory.
- Public-entry probes reproduced the frozen payload action change, the
  moved-from shared expression crash, the PSD root's zero and NaN results, and
  the product normalization returned as zero. The CLI, large-angle action, and
  QSP resource and evidence findings were traced in code. Their regression
  cases are specified above.
- The focused CTest selection passed 147 of 148 checks across circuit core,
  PocketFFT, documentation, and tooling. `tooling.nlft_dependency_provenance`
  failed on the Darwin fixture on Linux. The `documentation_checks` and
  warning-fatal `quest-qsvt-docs` build targets passed.
- The standalone figure `--check` reached Chromium, which the managed sandbox
  blocked at `setsockopt`. This run provides no figure byte-comparison result.
- Catch2 discovery for the QuEST suites reached `MPI_Init`, which the sandbox
  blocked at OFI endpoint creation. The payload action probe explicitly used a
  local CPU QuEST environment. The full QuEST, installed-consumer, oracle, GPU,
  and performance matrices remain to be verified.
