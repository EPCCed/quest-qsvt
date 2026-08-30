# SDD ledger — plan: /var/home/erich/Projects/quest-qsvt/.worktrees/qsp-hpx-dag/.superpowers/sdd/qsp-hpx-dag-implementation-plan.md

## Authority and setup

- Spec: the user's approved HPX/Caliper/optional-FFTW implementation request in
  this thread; there is no separate repository spec file. The plan above is the
  durable transcription used for dispatch.
- Base: `a073b3352f7d5f8ef4582f460485ca6e8cbf2f8e`.
- Worktree: `/var/home/erich/Projects/quest-qsvt/.worktrees/qsp-hpx-dag` on
  branch `qsp-hpx-dag`.
- Original `develop` checkout has six pre-existing user modifications. They are
  not to be edited in place; relevant setup intent is incorporated in Task 1.

## Pre-flight consistency scan

| Producer | Consumer | Shared file/interface | Finding / ruling |
|---|---|---|---|
| Task 1 | Task 3 | dependency discovery, manifest, exported package | Consistent. HPX is required/exported; FFTW remains an opt-in feature. |
| Task 1 | Task 4 | HPX package and public executor contract | Consistent. Ruling: follow the approved required-HPX API, not the earlier research suggestion of an HPX-OFF serial fallback. Cost if wrong: installed consumers gain an unnecessary dependency. |
| Task 2 | Task 10 | campaign schema, baseline adapters, timing boundary | Consistent after the 2026-08-29 scope correction. Task 10 preserves Task-2 scientific evidence/comparability and frozen adapters, simplifies active hostile-input-only publication/validation machinery, then populates and applies gates. |
| Task 3 | Task 6 | Eigen backend macros, engines, FFT workspaces | Consistent. Task 3 fixes selection/link contract; Task 6 owns session concurrency and structured transforms. |
| Task 3 | Task 10 | PocketFFT/FFTW benchmark configurations | Consistent. No FFTW performance claim is allowed before Task 6 correctness admission. |
| Task 4 | Task 5 | graph context, fenv, error slots, tokens | Consistent. Task 5 consumes primitives without changing their semantics. |
| Task 4 | Task 6 | graph context, dataflow, workspace tokens | Consistent. Task 6 must not introduce blocking child waits or unbounded task creation. |
| Task 4 | Task 7 | graph context and top-level pipeline | Consistent. Task 7 composes nodes; it does not create another runtime/session. |
| Task 4 | Task 9 | observer policy and graph IDs | Consistent. Task 4 supplies a no-op/fake seam; Task 9 adds Caliper only in build-tree instantiations. |
| Task 5 | Task 7 | norm/Weiss executor roots and evidence | Consistent. Task 7 moves existing evidence into the checked report without recomputation. |
| Task 6 | Task 7 | inverse/forward roots, gamma and certification | Consistent. Root-product elision is permitted only inside synthesis; standalone inverse remains complete. |
| Task 6 | Task 10 | task counts, memory envelope, comparable kernels | Consistent. Logical work and opaque FFT workspace telemetry remain distinct. |
| Task 7 | Task 8 | new public pipeline replacing split solver calls | Consistent. Task 8 migrates drivers only after Task 7 removes old endpoints. |
| Task 7 | Task 9 | pipeline phases and stable observer events | Consistent. Profiling is a sidecar and never enters `PipelineReport`. |
| Task 8 | Task 9 | CLI runtime and profiler lifecycle | Consistent. Parse/profile setup precedes runtime; flush follows graph join. |
| Task 2 | Task 9 | profiling artifact fields | Consistent. Task 2 defines nullable fields; Task 9 provides artifacts. |
| Tasks 2-10 | Task 11 | active documentation and examples | Consistent. Documentation describes only implemented behavior and measured dated evidence. |
| Tasks 1-11 | Task 12 | final verification | Consistent. Task 12 validates rather than changes semantics, except focused fixes discovered by verification. |

### Task-local consistency

| Task | Code/tests/files agreement | Finding / ruling |
|---|---|---|
| 1 | Focused portability/resource tests precede dependency changes | Consistent. Carrying pre-existing setup intent is not RED evidence; new behavior still requires a failing compile/config test. |
| 2 | Harness setup regression and schema/adapter tests cover requested files | Consistent. Historical XML remains read-only provenance. |
| 3 | Include-order RED probes precede backend fixes; both selectors have consumer tests | Consistent. Ruling: user explicitly requires Eigen::FFT, so do not substitute a direct FFTW wrapper despite research concerns. Cost if wrong: more planner synchronization machinery. |
| 4 | Runtime/fenv/topology tests precede replacement of erased OpenMP runtime | Consistent. |
| 5 | Parity/cap/failure tests bind unchanged evidence semantics | Consistent. |
| 6 | Oracle/roundtrip/parity/memory tests precede rounding-order and allocation changes | Consistent. Ruling: coefficient bitwise equality to PocketFFT is not required; certified results and direct convolution bounds are. |
| 7 | Public API tests precede removal/migration of split API | Consistent. Immediate removal is intentional and plan-mandated. |
| 8 | Driver option/routing tests precede CLI changes; reproduction checks behavior | Consistent. |
| 9 | OFF/ON boundary and fake observer tests precede Caliper integration | Consistent. Stable IDs are trace metadata, never mathematical evidence. |
| 10 | Campaign gates use schema/boundaries from Task 2 and implementations from later tasks | Consistent. Profile, timing, and RSS runs must remain separate. |
| 11 | Docs follow implementation and have exact validation targets | Consistent. Primary papers support only mathematical claims, not empirical speed claims. |
| 12 | Verification enumerates all affected public boundaries | Consistent. macOS validation may only be reported unavailable, never inferred from Linux. |

## Rulings

- Ruling (2026-08-29, superseding every security-flavoured requirement in the
  remaining briefs): the trusted scientific-library model applies to the whole
  of `qsp_tools`—Remez, norm, Weiss, NLFT, solver/pipeline, graph/runtime,
  Caliper integration, and benchmark/artifact tooling—not only to stock HPX or
  proof objects. Retain validation and checked construction when they prevent a
  real numerical, lifetime, overflow, resource, backend, or ordinary file-I/O
  failure. Remove capability/issuance schemes, anti-spoof compile matrices,
  hostile-input/path/config defenses, and synthetic failure machinery whose
  only justification is an attacker or forged certificate. Private constructors
  may remain only as checked invariant construction and are not security
  boundaries. Completed Task-2 reports remain historical provenance, but their
  anti-tamper/no-clobber mechanisms are not continuing requirements. Tasks 9
  and 10 simplify active artifact/campaign paths to ordinary checked scientific
  I/O while preserving schema, semantic comparability, exact inputs, and raw
  evidence; Task 12 verifies that the obsolete hostile-input-only code/tests are
  gone. Task 12 performs a positive and negative whole-`qsp_tools` audit.
- Ruling (2026-08-29): `origin/main` is the Remez architectural baseline. Its
  approximation class and one-shot entrypoint own the concrete callable and
  statically dispatch the callable-dependent algorithm. Restore that constrained
  templated model and remove `CertifiedRemezTarget`/callable erasure. Compiled
  helpers are permitted only for callable-independent kernels when compile-time,
  binary-size, and runtime measurements justify them. Report/certificate
  constructors may enforce valid state, but no fixed compiled endpoint is
  justified by issuance authority.
- Ruling (2026-08-29): all HPX work uses the unmodified stock 1.11 public API,
  and all FFT work uses stock `Eigen::FFT` with PocketFFT or optional FFTW.
  Ordinary FFTW planning/destruction serialization, stable buffer lifetimes,
  and exclusive bounded lanes remain required. A patched HPX overlay and a
  private checked Eigen/FFTW adapter are prohibited.

- Ruling (2026-08-26): QuEST-QSVT has no hostile-input or proof-forgery
  threat model. Use unmodified stock HPX 1.11; rebuilding HPX with ordinary
  configuration options is allowed, but patching or vendoring HPX is not.
  Robustness covers supported numerical inputs, deterministic task completion,
  floating-environment restoration, resource admission, owned asynchronous
  lifetimes, and ordinary backend/runtime failures. It does not require
  synthetic allocation failure inside HPX, private-capability misuse, or
  hostile file/config races. Evidence-bearing reports and independent
  numerical certificates remain mandatory, but private issuance is not a
  security boundary. Benchmark hashes and build attestations remain only for
  scientific reproducibility.
- Consequence: Task 4 is being restarted around stock `hpx::async`,
  `hpx::dataflow`, and `hpx::when_all`; the uncommitted HPX overlay, strong-post
  patch, branded graph capabilities, proof-spoofing checks, and exhaustive
  allocation-failure machinery are discarded. Tasks 5--12 interpret their
  security-flavoured clauses through the ruling above while retaining all
  mathematical, fenv, resource, lifecycle, correctness-oracle, and performance
  requirements.

- Ruling: keep FFTW optional and PocketFFT shipped by default — this is the
  user's final licensing/distribution decision — cost if wrong: FFTW cannot be
  assumed in ordinary release performance.
- Ruling: the hard performance gates are admission criteria, not permission to
  weaken proofs or silently narrow the corpus — cost if hardware prevents a
  reproducible measurement: the task remains incomplete and is reported as such.
- Ruling: preserve unrelated QSVT OpenMP regions — the task scope is the QSP
  solver DAG — cost if wrong: nested parallelism may need a later, separately
  authorized redesign.
- Ruling: Task 7 mechanically migrates all repository drivers, examples, tests,
  and catalog consumers to a sequenced use of the new pipeline so the old API
  can be removed atomically; Task 8 then adds worker selection, caller-owned HPX
  runtime management, and CLI scheduling behavior. Cost if wrong: either Task 7
  leaves the tree uncompilable or Task 8 mixes API design with runtime policy.
- Ruling: retain project version `0.4.0` during the mandated no-wrapper API
  replacement because this repository has no release tags and the approved
  plan treats the branch as the pre-release 0.4 authority. Add migration and
  package-contract tests; do not invent an unapproved 0.5 release. Cost if the
  0.4 API has already been distributed externally: `SameMinorVersion` would
  overstate source compatibility and a separate release-version decision is
  required before publication.
- Ruling: make `FunctionTarget + controls` unrepresentable in the public request
  variant. Current control lowering interprets analytic/Laurent coefficients,
  while a real-domain Chebyshev Remez certificate does not compose with that
  interpretation. Function targets therefore route only to phases; controls
  require an admitted polynomial target. Cost if wrong: a future, separately
  proved coefficient map would require a new request alternative.
- Ruling: `PipelineOptions<Real>` has explicit per-stage tolerance/error budgets
  (Remez, completion, reconstruction/response as applicable) and may have an
  explicit outward total cap; it has no ambiguous tolerance silently reused at
  every stage. The report exposes atomic bounds and their outward total, and a
  configured total cap is checked before report construction. Cost if wrong:
  callers must spell out policy that the old split API hid.
- Ruling: all primary declarations spell the scalar type explicitly as
  `PipelineReport<Real>` and `PipelineFailure<Real>`; no erased/non-templated
  result type is implied by plan pseudocode.
- Ruling: public `PipelineFailure<Real>` exposes a documented
  `PipelineFailureLocation{PipelineStage stage, std::size_t index}` from
  `qsp_solver.hpp`, not Task 4's installed-internal `detail::NodeId`.
  Deterministic selection still uses the full internal NodeId and lowers it
  losslessly at the root. Cost if wrong: exposing a Doxygen-excluded detail type
  would make the installed failure API undocumented and unstable.
- Ruling: Caliper profiling is a developer build mode incompatible with
  installation: `quest_qsvt_ENABLE_CALIPER_PROFILING=ON` requires
  `quest_qsvt_ENABLE_INSTALL=OFF`. A privately linked shared Caliper still adds
  ELF runtime dependencies to `qsvt_bin`; silently installing that binary would
  violate the build-tree-only dependency contract. Cost if wrong: a future
  separately named non-installed profiling executable could relax this gate.
- Ruling: Task 8 introduces a build-tree-private, observer-generic typed QSP
  execution seam in headers close to the driver, instantiated with
  `NoopObserver` by ordinary builds. Task 9 instantiates the same seam with its
  source-private `CaliperObserver` in `qsvt_bin`/profile-harness translation
  units. Do not inject profiling through a global/function-pointer callback or
  link Caliper to `qsvt_driver`. Cost if wrong: some driver orchestration moves
  into private templates, but installed/exported surfaces remain unchanged.
- Ruling: profiling reads the six local scheduler totals directly through the
  installed public `hpx::threads::threadmanager` API. HPX 1.11 omits its full
  distributed performance-counter component from a node-local build, while a
  live two-worker probe against the lean profiling prefix confirmed that the
  cumulative and stealing methods compile, link, and yield deltas. Cost if
  wrong: Task 9 would require a separate distributed HPX profiling build for no
  numerical or scheduling benefit.
- Ruling: freeze Task-10 degree bands before measurements: medium
  `500 <= degree < 5000`, large `degree >= 5000`, and high-degree
  `degree >= 50000` (the quick/full Catch boundary). Cost if wrong: changing
  bands after seeing results would invalidate the admission campaign.
- Ruling: retain the existing deterministic stratified paired bootstrap's
  central 95% percentile interval (20,000 resamples) and use its 97.5th
  percentile endpoint as the plan's "95% upper CI". Cost if a one-sided 95%
  interval was intended: the chosen gate is more conservative and must not be
  changed after data collection.
- Ruling: fresh-process incremental RSS requires a matching no-work control for
  each build/run/worker/backend contract. Compare medians of case-minus-control
  observations; modeled resident/workspace bytes remain telemetry, not RSS.
  Missing a defensible FFTW opaque-memory allowance makes the parallel RSS gate
  unavailable, never an implicit zero allowance.
- Ruling: Task 6 uses a globally byte-weighted, evictable size-class FFT
  workspace pool. A fixed maximum-size pair per worker is O(Pn), conflicts with
  the Ni Algorithm-1 O(n) auxiliary-space structure, and is forbidden. Bind
  allocation lifetimes to recursive antichain bounds and test actual high-water
  marks, exact caps, eviction, and zero active leases on every failure path.
- Ruling: a coefficient-l1 comparison of already-rounded fast NLFT outputs is
  an observation, not a certificate for the exact SU(2) product or exported
  phase bits. Task 7 adds an independent outward direct SU(2) recurrence with
  O(n^2) work/O(n) memory over exact stored gamma bits, and repeats it from an
  interval enclosure of each exact exported phase bit. Its work/workspace
  policy and evidence are separate from Weiss; only its bound enters certified
  pipeline totals.

## Progress

- Setup: isolated worktree created; execution plan and local preset installed.
- Baseline GCC Debug configured at the base commit. Focused targets and the
  complete public-header matrix built successfully (184/184), with pre-existing
  warning noise recorded from root isolation, polynomial conversions, Weiss,
  NLFT, and Remez.
- Baseline tests: disc norm 6,728 assertions/36 cases; Weiss 319/18; QSP solver
  3,256/43; non-benchmark NLFT 339/17; all passed. Catalog source maintainer
  validation also passed.
- Hidden baseline solver audit: all 21 committed inverse families certified
  under the default resource policy (168 assertions/1 case, passed).
- Tooling note: the packaged `task-brief` script cannot invoke its sibling
  `sdd-workspace` because both lack execute permission. `sdd-workspace` was run
  explicitly through Bash; Task 1's brief is an exact manual extraction below.
- Task 1: implementation committed as `94f409f` (`Add HPX dependency
  foundation`); focused CTest 97/97, catalog validation, installed consumer,
  and core-only HPX manifest dry-run passed. Full CTest was not run because the
  manifest change forced a new 261-step Debug rebuild; final verification owns
  the full matrix. Review approved with no findings.
- Task 1: complete.
- Ruling: Task 2 is split into 2A (Catch2 quick/full benchmark fixture
  correctness) and 2B (campaign schema, API-0.2 adapter, RSS/provenance). The
  original task combines a focused C++ correctness repair with a large Python/
  JSON campaign migration; separate commits/reviews keep RED/GREEN evidence and
  review surfaces coherent. Cost if wrong: one extra review cycle.
## Task 2A: Catch2 NLFT benchmark fixture correctness

- Status: complete. Initial implementation `b42d0fe`; review fixes
  `109f7f3`; evidence report `c6c7fe3`. Independent re-review approved with
  no blocking findings.
- Implementer: `/root/task2a_benchmark_fix`
- Base: `94f409fe28e65e30ce9fe8b3048d44a15bee0172`
- Scope: repair the quick and full Catch2 inverse-NLFT benchmarks so certified fixture construction is untimed, retain the complete benchmark order set through forward-prepared high-order fixtures, and add focused fixture validation.
- Evidence: quick 12/1 and full 5/1 (through order 1,000,000) pass;
  focused fixtures 13 assertions/3 cases; normal NLFT 352/20; campaign
  170/18. The high-order fixture uses a measured well-conditioned
  `1e-3/sqrt(N)` reflection envelope and a conservative cross-backend oracle.
- Review findings closed: componentwise recovery now rejects non-finite
  coefficients and reductions, and every retained Weiss fixture receives one
  untimed inverse preflight before registration. Fresh review verification:
  focused fixtures 19/5, quick benchmark 12/1, and `git diff --check` passed.
- Task 2A: complete.

## Task 2B: Campaign contract and frozen adapters

- Status: audited; Task 2B1 implementation may begin from `c6c7fe3`.
- Ruling: split Task 2B into four sequential, independently reviewed commits:
  1. schema-0.4 measurement/comparison contract;
  2. exact API-0.2, API-0.3, and frozen API-0.4 adapters;
  3. fresh-process RSS and separate profiling-artifact sidecars;
  4. historical-reference non-comparability regression.
- Reason: the existing runner and analyzer are structurally two-version-only,
  while the requested evidence has three frozen implementations, distinct
  build/run identities, and three mutually exclusive record classes. Keeping
  schema, adapters, and sidecars in separate commits makes fail-closed review
  possible. Cost if wrong: three additional review cycles.
- Comparison ruling: a raw timing comparison is gate-eligible only when both
  `scope_contract_id` and `timed_input_sha256` match. Independently completed
  Weiss inputs are mathematical-only/non-gating unless their timed input hashes
  match exactly.

### Task 2B1: schema-0.4 contract

- Status: implementation `fb699ed`, verification report `d7ab8f5`; independent
  review requested changes. Focused repair committed as `b1000fe`; independent
  re-review is in progress before Task 2B2.
- GREEN: Python campaign validator/runner/analyzer 56 tests; reference
  normalization 13 tests; C++ campaign harness 204 assertions/19 cases;
  compiled harness dry-run, manifest validation, and diff check passed.
- Scope audit: the first rewrite temporarily reduced the runner to dry-run only;
  the execution/resume/attestation path was restored before commit. Review must
  compare old safety behavior explicitly because the protocol rewrite has a
  large net deletion.
- Independent review findings:
  1. The C++ self-description still reported schema `0.1.0`, while runner
     attestation checked only binary/stamp hashes and external provenance. It
     neither invoked `--describe-build` nor parsed/bound stamp contents, so a
     hash-matching but schema/API/project/OpenMP/cutoff/C++/identity-incompatible
     harness could be admitted, including during resume.
  2. `CompletionState` discarded Weiss resource evidence and every live row was
     initialized with an empty resource policy. Consequently a real successful
     certified row had five null policy fields and was excluded as
     `not_common_admission`, while synthetic fixtures advertised evidence the
     harness could not produce.
- Review verification remained green (C++ 204/19, Python 56, normalization 13,
  and `git diff --check`), which confirms these are missing contract tests rather
  than incidental build failures.
- Repair evidence: C++ 217 assertions/20 cases; Python campaign 62 tests;
  historical normalization 13 tests. The runner now parses and binds schema,
  API/project generation, OpenMP route, cutoffs, C++ level, binary identity, and
  strict stamp contents on execution, resume, and pre-publication. Rows preserve
  typed `error_code` and the exact successful completion's factorization work.
  The explicit cross-version policy identity binds tolerance bits, iterations,
  grid/workspace/work, and independent per-stage caps. A live certified row
  reported admitted work 2,528 under the 2^33/2^30 caps and became analyzer
  eligible; the former 2^30 policy remains excluded as drift.
- Independent re-review: APPROVED at clean report HEAD `be98180` (implementation
  `b1000fe`). Fresh CTest 21/21, C++ 217/20, Python 62, normalization 13,
  live matching-policy and noncontractive evidence proofs, Python/JSON checks,
  and `git diff --check` passed. No production or historical data changed.
- Task 2B1: complete.

### Task 2B2: exact frozen API adapters

- Status: DONE at `dfed920`; final evidence report approved.
  Implementation commits: `cd1b211`, `89e0025`, `a23b119`, `304daf5`,
  `960eb6e`, and `dfed920`. Evidence report: `task-2b2-report.md`.
- Exact frozen authorities and tree IDs:
  - API 0.2 `a932e7e081ac3766cad19ad6f8f4b920c8fa7fcf`, tree
    `197677b853cb071da43dcfc2f2f4a48890f7cfd2`;
  - API 0.3 `37b5f974a77dceefb53f5c5f60cbc1fef13e21a3`, tree
    `c061a9cf7831b11745c6b362f87ec447550b408d`;
  - frozen OpenMP 0.4 `a073b3352f7d5f8ef4582f460485ca6e8cbf2f8e`,
    tree `589774186885fbb52253ae6c457d38e1f7859224`.
- Capability ruling: API 0.2 supports raw inverse/forward only and has no
  immutable Weiss certificate/resource evidence; API 0.3 and frozen 0.4 support
  the first four scopes under the explicit common policy; `full_pipeline` is
  current-candidate-only. No frozen generation reports solver-response evidence,
  and frozen 0.4 reports cutoffs but not task counts/task workspace.
- Common-input ruling: versioned binary64 raw-bit exchange, zero-offset gamma,
  canonical scattering offsets, digest and identity binding, full checked
  parsing before allocation, and bitwise reconstruction checks. Raw hashes come
  from the same serialized bytes, never independent completions.
- Adapter ruling: API-neutral common campaign/exchange layer plus three typed
  compile-time shims against exact installed packages; no current production
  model headers or runtime callable erasure cross the frozen seam.
- Real frozen builds: API 0.2, serial 0.3, and OpenMP 0.4 all configure,
  compile, install, link, self-describe, publish a live-revalidated stamp, and
  pass the one-case forward dry-run. The crossed 0.3-adapter/0.2-package
  configure fails as required. All use C++23 GCC Release `-O3 -DNDEBUG`, static
  libraries, IPO off, no compiler cache, and dependency-set SHA256
  `ffe234bdc2a249471df551bdd9c68561c6187753453f4e92ba70dfe6802800b5`.
- Dependency incident: the first real configure allowed vcpkg manifest
  installation to prune 7,954 records/51 ports from the shared Debug installed
  tree. `304daf5` pins `VCPKG_MANIFEST_INSTALL=OFF`; reconfiguration restored
  the tree to 15,239 records and the exact digest above. All frozen and
  generator stamps were revalidated after restoration.
- Current GREEN: Python campaign suite 151 tests, focused exchange 70/7,
  focused measurement boundary 7/2, C++ campaign 393 assertions/39 cases,
  Python compile check, real adapter smokes, wrong-generation negative, and
  live stamp rehashes pass. The two Release description CTests pass after
  explicitly building their generator target.
- Common-input GREEN: deriving the CLI from the live-validated generator stamp
  materialized a complete one-case/five-scope bundle with SHA256
  `7fdcec37095a614da991d89c34b977ffed1d6509996562d186c417abc53afa12`,
  five entries and 11 inventoried non-inventory files. All three actual raw
  inverse and forward rows passed with 128 gamma values, finite errors, and identical
  per-scope timed-input hashes. API 0.3 and frozen 0.4 also passed actual
  `completion_inverse` and `validated_roundtrip` rows with the exact common
  admitted policy/evidence. Thus every frozen supported scope is live; only
  candidate-only `full_pipeline` is intentionally unavailable. The one-sample
  durations are smoke evidence only, not performance results.
- Fresh artifact ruling: exact adapter binary/stamp pairs are `ac5e...` /
  `c13e...`, `783f...` / `c56a...`, and `19ac...` / `f875...`; the generator
  is commit `dfed920`, tree `7a0d...`, binary `4211...`, stamp `b3a6...`.
  The installed file rosters and archive member payloads remain identical to
  the preceding materialization. Six static archives per generation differ
  only in recorded member timestamps, so their fresh live-byte bundle hashes
  supersede the old stamps without implying frozen solver drift.
- Historical review checkpoint: the initial native-boundary implementation
  `cd1b211` was rejected for open evidence-authority defects. The later Task-2B2
  commits close executor attribution, stable warmup/sample evidence,
  no-clobber publication, clean generator/source binding, complete generated
  package/adapter/toolchain attestation, and known-commit alias rejection. The
  remaining gate was the common-input materialization above, which is now
  green; exact frozen builds are not paused.
- Task-10 corpus audit: the user supplied the paper repository at
  `/var/home/erich/Projects/QuEST-QSVT-SoftwareX`. Its working corpus has the
  exact pinned 246,388,990 bytes and SHA256
  `806b1557498debe5d409b214609ad30a74a86d529ae36045a2b3c428b9546e6d`;
  the current index's LFS pointer independently records the same oid and size.
  The materialized file also matches the local LFS object byte-for-byte and its
  schema validates as profile `full`, seed 1337, with 62 unique sorted cases
  (51 random, five filter, five heat, one inverse) and ordered-case SHA256
  `89aec80876085a3ac5d39be049142611b5e2ac018b9de44f003fc2bf857a5c4e`.
  The historical snapshot commit `cd853f22...` is absent because this local
  paper history is the later LFS-migrated eight-commit history at HEAD
  `245938a5...`. Task 10 must record that provenance migration explicitly and
  must not claim that the current HEAD is the old historical commit.
  Schema 0.4 may consume the exact materialized corpus path (prefer a stable
  read-only bind/copy for campaign execution) because admission is by exact
  path/size/hash/schema/ordered-case identity and generated bundles live beside
  the campaign manifest. Do not regenerate or replace this canonical corpus:
  its generator timestamp and unpinned NumPy/SciPy path would create a distinct,
  explicitly nonhistorical campaign.
  `plan/result.gcc.xml` instead records a 14-order
  inverse-only Catch2 trend with runtime-generated seeded inputs, not that
  corpus. Keep the XML descriptive-only; the exact corpus bytes now unblock
  canonical input generation once the LFS-aware read-only snapshot contract is
  updated and tested.

### Task 2B3 pre-audit

- Read-only seam audit complete; implementation remains gated on a committed,
  approved Task 2B2.
- GNU Time 1.9 byte-level probes established that command-signal/nonzero markers
  occur at byte zero of the `-o` report, not wrapper stderr. A signaled child
  returned wrapper status 143 while the report ended in `Exit status: 0`, so an
  anchored report signal marker outranks both. Valid observations capture and
  bind the report, stdout, and stderr independently; successful child stdout
  and stderr are empty.
- Local diagnostic `/usr/bin/time` SHA256 is
  `909e093b36b17e73da85952ee0986e12de46c4fe7da8c2b0cff4de47570828f7`;
  its GNU Time 1.9 version-output SHA256 is
  `168ced0a9d43f0b45704bcc51ee56d3b5d2be41af0acb9ff1a40c910a7f11d38`.
  These are diagnostic only and must be re-attested in a campaign manifest.
- Ruling: keep timing rows unchanged; add separate sidecar module/record
  validators and a neutral C++ fresh-process `0/0` control versus `1/1` case
  seam. Raw channels are capped at 1 MiB each, immutable publication uses
  no-replace plus directory fsync, incomplete-pair resume is earliest-first,
  and analysis consumes RSS only when `status == "ok"`.

### Task 2B3: fresh-process RSS and profile sidecars

- Status: DONE at `1fe5f03`; evidence report:
  `task-2b3-report.md`. Independent review approved with no remaining
  actionable finding.
- Timing rows remain unchanged. Schema 0.4 now discriminates manifest, timing,
  RSS, and profile records; builds bind instrumentation/allocator identity,
  runs bind record kinds and exact sanitized environments, and explicit plans
  select RSS/profile leaves independently of timing completeness.
- RSS uses one fresh process per role, alternating matching control/case pairs.
  The same executable admits input and initializes executor/runtime state;
  control executes/validates 0/0 and case 1/1. Exact argv, tool, build, input,
  affinity, worker, environment, and pair identities are replay-validated.
- GNU Time evidence has three independently bounded raw channels, checked KiB
  conversion, deterministic signal/exit/structure/identity/correctness error
  precedence, and immutable one-object sidecars. Byte-zero process markers are
  retained from malformed reports, while exit trailers require a complete
  untruncated channel. RSS analysis preserves signed deltas and consumes only
  complete successful matching pairs.
- Profile publication accepts only a pre-existing stable regular artifact below
  its declared root, with exact hash/size/configuration/rank/path evidence and
  atomic no-replace. Caliper and HPX counter collection remain Task 9 work.
- GREEN: Python 213 tests; native C++ 437 assertions/43 cases; focused CTest
  45/45 with the available system MPI runtime selected explicitly; Python
  compile, standalone headers, clang-format dry run, strict independent
  review, and diff checks passed. A direct GNU Time smoke proved
  0/0 versus 1/1 and 13,692 versus 14,276 KiB without treating the observation
  as a performance result.
- All three exact frozen adapters were rebuilt from clean historical sources
  after adding the no-work seam. Their common source-bundle SHA256 is
  `c05ae8f4639adc64bdcfe7ba792c1574fdad0907e928db5746e8b09ba54033f4`;
  fresh main/serial/OpenMP binary hashes begin `a6c2bd84`, `03b8fab8`, and
  `a2c13abb`, with stamp hashes `874181d1`, `e409c5d2`, and `c12ca2d6`.
  All stamps live-revalidated after six silent strict child smokes; every
  control was 0/0 with null correctness and every case 1/1 with certified
  correctness and 128 gamma values.
- Task 10 still owns at-least-three-pair RSS campaigns, envelopes, and gates.
  Task 2B4 may now address historical reference normalization only.

### Task 2B4: historical-reference non-comparability

- Status: DONE at `5140f3b`; evidence report: `task-2b4-report.md`. Two
  independent reviews approved the final boundary with no actionable finding.
- Historical artifact classes are separate from ordinary timing/run comparison
  classes. Live artifacts bind path, byte count, SHA-256, source kind, and the
  fixed parser version; historical records remain physically outside
  `Campaign.rows`.
- The XML and JSONL loaders parse the exact payload bytes they attest and fail
  closed on duplicate/unknown keys, non-JSON numbers, malformed or incomplete
  Catch2 topology, crossed classification, source drift, and incomplete record
  matrices. The public XML authority requires the complete ordered 14-degree
  benchmark set.
- Legacy values are retained only under a descriptive view with literal sorted
  per-kind schema-0.4 unavailable-evidence paths. The trend renderer has an
  explicit non-comparable label and no ratio, speedup, bootstrap, CI, gate,
  verdict, pass, fail, or regression field.
- Analyzer guards reject historical data before per-case projection,
  comparison, aggregation, or bootstrap. Forged non-gating eligibility and
  invalid ratios also fail before aggregation.
- GREEN: all 222 benchmark Python tests, Python compilation, schema parity,
  authority-backed 14-row dry-run rendering, two independent reviews, and diff
  checks passed. The deterministic report SHA256 begins `c6690444`.
- The frozen authorities remain exactly unchanged: XML 7,517 bytes /
  `51714dfc...440c`; normalized JSONL 234,145 bytes / `e020f203...3f4`.
  Task 2B is complete; Task 3 may begin.

### Task 3: deterministic Eigen FFT backends

- Status: DONE at `eedc6d5`; evidence committed at `7ee1265` in
  `task-3-report.md`.
- PocketFFT remains the default and FFTW is opt-in. Both routes use stock
  `Eigen::FFT`; selector/include order, package exports, direct DFT/DCT/
  convolution oracles, installed consumers, solver parity, and documentation
  checks passed.
- The retained OpenMP/FFTW planner crash is a Task-6 RED for exclusive planned
  FFT lanes, not permission to replace Eigen::FFT or patch FFTW.

### Task 4: stock-HPX graph execution substrate

- Status: DONE at `51b80d5`; evidence is in `task-4-report.md`.
- Stock HPX 1.11 public executors/futures/dataflow only; sequenced graphs start
  no runtime and scheduled graphs use the caller-owned pool/runtime.
- Stable topology, complete joins/lowest indexed failure, owned asynchronous
  inputs, immutable move-only fan-out, dependency skips, exact worker/caller
  fenv restoration, weighted asynchronous FIFO admission, and a re-entrant
  single-drainer trampoline are covered by focused tests.
- `transient_workspace_capacity` covers leaf scratch only. Tasks 5 and 6 must
  separately pre-size and budget persistent result/intermediate ownership.
- Final GCC Debug, GCC Release, and Clang Debug graph/runtime/legacy-runtime
  tests passed at 16,477/9, 21/1, and 779/11 assertions/cases respectively;
  public header and installed-consumer checks passed. Independent review found
  no remaining blocker.

### Task 5: certified norm and Weiss graph roots

- Status: DONE. Implementation `8b9727b`; evidence checkpoint `8e6f7f6` in
  `task-5-report.md`.
- Certified disc norm and Weiss now expose owning executor-first roots and
  same-context submissions on the Task-4 graph. Sequenced defaults start no
  runtime; scheduled work uses the caller-owned stock-HPX executor. Exact
  interval arithmetic, full O(n^2) Weiss residual certification, deterministic
  failure order, fenv restoration, `2^33` logical-work default, and exact-cap/
  one-under resource semantics are unchanged.
- The compiled disc-norm implementation is deliberately one serial graph leaf;
  its independent `SupNormMemoryEvidence` remains separate from graph transient
  telemetry, so no inner norm speedup or aggregate pipeline-RSS claim is made.
- GCC Debug PocketFFT/FFTW focused suites, QSP solver, complete public headers,
  and independent review passed. Final highlighted counts are disc-norm
  geometry 6,668/38, adaptive 661/27, general-disc 3,168/52, Weiss graph
  PocketFFT 167/11, Weiss graph FFTW 228/12, and ordinary Weiss 324/18.

### Task 6: bounded HPX NLFT DAG

- Status: DONE at `8769aac5d90c2cc8c3a9cbe4506d563462cda8dc`;
  evidence is in `task-6-report.md`. All builds used at most four jobs.
- NLFT production no longer uses `detail/task_runtime`. Immutable checked plans,
  caller-owned executor roots, strict upper -> Eq. 39 -> lower -> Eq. 40 inverse
  continuations, one disjoint-span gamma allocation, bounded coefficient/lane
  residence, and the stock-Eigen 4-forward/2-inverse structured kernel are in
  place. Remez remains fully templated/static, and no HPX or FFT backend was
  patched or replaced.
- GCC 16.2 Debug/Release and Clang 23 Debug PocketFFT matrices passed; GCC and
  Clang Debug FFTW matrices passed. Principal counts are plan 249/11, workspace
  293/13 PocketFFT and 304/14 FFTW, graph 16,569/16, FFT lifecycle 162/9 and
  220/10, structured oracles 48,858/14, roots 347/17, ordinary NLFT 358/22,
  hidden large roundtrips 84/1, and scheduled 1/2/4 parity 93/99/111.
- Independent installed PocketFFT and FFTW consumers configured, linked, ran
  all three precisions, and returned zero. A stock unmodified HPX Clang
  ASan/UBSan build passed all 107 focused registered tests; LeakSanitizer was
  disabled because ptrace is unavailable in the managed environment, so no
  leak-sanitizer claim is made.
- GCC Release solver and runtime catalog evidence passed at 3,256/43, 18/1,
  and all 21 families at 168/1. The optional generated-source catalog target
  still observes unrelated clang-format generator drift in an untouched file;
  it is not a solver/catalog-certification failure.
- Quick and full Catch2 one-sample benchmark smokes passed, including degree
  1,000,000. Their raw times are encouraging versus the historical XML and
  Task-2A smoke, but are not a statistical comparison. The candidate campaign
  harness still reports the legacy OpenMP/task-runtime route; Task 7 owns that
  caller migration and Task 10 owns controlled sequenced/parallel timing and
  fresh-process RSS admission.
