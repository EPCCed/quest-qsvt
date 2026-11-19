# Correctness and evidence

QuEST-QSVT separates mathematical claims, representation invariants, native
resource safety, and observed numerical behavior. Reviews and verification
reports should name the layer that actually supplies each claim.

## Evidence hierarchy

The strongest available evidence depends on the question:

1. A public type or factory prevents an invalid state from being represented
   or published.
2. A directed numerical proof certifies a finite matrix, vector, projector, or
   bound under the captured floating-point environment.
3. A transform guarantee derives normalization, layout, approximation, and
   route error from admitted source evidence.
4. Unit and negative tests exercise the published contract and its rejection
   boundaries.
5. External oracle fixtures compare independently generated numerical action.
6. Integration and installed-consumer tests exercise dependency and ownership
   boundaries.
7. A benchmark measures behavior on one configured host.

Later items do not replace earlier ones. A dense-grid comparison cannot prove
unitarity on an unsampled point; a factory proof does not establish end-user
accuracy if the requested polynomial is a poor approximation; a green unit
test does not prove that an installed package exports every intended target.

## Boundary map

| Boundary | Admission evidence | Principal verification |
|---|---|---|
| External matrix/state/JSON | Structural reader checks and typed results | Fixture-backed IO tests and CLI parser tests. |
| Payload values | Factories, exact canonical content, directed numeric checks | Factory, signed-zero, finite-value, and identity tests. |
| Circuit expression | Typed gate and operand values | Compile-time concepts and expression unit tests. |
| Frozen circuit | Two-pass freeze, register checks, immutable arena | Freeze, traversal, recording, sharing, and storage tests. |
| QSP synthesis | Mandatory contractivity admission and Weiss stopping; optional scoped response certificates; generalized certification ends at recovered reflections | Numerical-default, selected-analysis, retention and acceptance tests; directed bounds, dense-grid action, and committed or live external oracles. |
| Projected encoding | Oracle/isometry/layout factories and source guarantee | Encoding tests and transform prevalidation tests. |
| Standard/generalized transform | Phase/control, parity, route, projection, and normalization checks | Transform action, route, guarantee, and error-analysis tests. |
| QuEST preparation | Transactional lowering, validation, capacity admission, proof-bound native publication | Fault injection, cache/accounting, and no-mutation preflight tests. |
| Warm execution | Environment/register/application preflight | Executor action, repeated-run, density, and MPI acceptance tests. |
| CLI workflow | Parser exclusivity plus repeated driver policy | Driver unit tests, CLI tests, and fixture-backed end-to-end cases. |

## Core numerical rules

Numerical factories reject non-finite values before hashing, canonicalization,
or native publication. Signed zero is normalized for exact content and
parameter identity. Matrix and vector equality includes dimensions and exact
canonical value bits; coordinate projector equality includes dimension and the
complete factory-sorted basis-index sequence. Private digests narrow lookup,
but a kind-specific exact comparison confirms every match.

Strict directed-rounding code is compiled with explicit floating-point options.
Preparation captures a numerical-environment fingerprint and the bit-exact
QuEST validation epsilon. A proof is bound to that environment, instruction,
application identity, and selected value. Warm execution rechecks the
environment and epsilon before mutation.

These guarantees are narrower than arbitrary numerical reproducibility. They
do not promise identical phase values across compilers, external tools, or
mathematically equivalent conventions. When a result is convention-dependent,
compare the documented response at representative points and report the
tolerance.

The QSP task graph preserves a narrower, exact within-build contract. A public
request carries its concrete target type into one caller-executor HPX graph for
optional Remez approximation, certified disc-norm admission, Weiss completion,
inverse NLFT and numerical lowering. Selected reconstruction diagnostics and
response certificates have independent outcomes and resource caps. Publication
waits for submitted work, observation and resource release to finish. Every
parallel stage writes fixed indexed slots, joins, then selects the lowest-index failure
and commits in the documented sequenced order. Numerical callbacks return
typed errors rather than logging or throwing across the executor boundary.

Each interval task installs and restores the required rounding mode, and the
caller floating-point environment is restored when the operation returns.
Focused tests compare one-worker sequenced and two-worker scheduled
coefficients, mandatory numerical facts, and explicitly selected certified
evidence bitwise where the contract requires it.
Graph tests separately cover future flattening, stable node order, concurrent
roots, dual-failure precedence, weighted admission, cleanup, and sequenced
floating-environment restoration. Runtime start/stop failures remain an outer
infrastructure channel rather than being relabelled as numerical failures.

Observer neutrality is also part of this contract. `NoopObserver` and
`CaliperObserver` are different compile-time graph specializations selected at
the build-tree CLI edge. Caliper callbacks bracket their own native
floating-point environment and cannot become an erased numerical callback or
change Remez callable dispatch.

QSP report scopes must not be silently widened. Numerical success does not
establish a response-error certificate. Optional analysis failure preserves the
completed numerical owner, and `require_certified` evaluates available bounds
without repeating synthesis or analysis. Callers must also inspect the separate
`execution_failure` channel before treating a drained result as clean execution.
Requested retained artifacts keep their original scope after later failures;
retention does not enable extra analysis. The
[synthesis guide](../guides/qsp_synthesis.md) describes those ownership and
acceptance rules.

The mandatory phase projection bound and optional exported-phase direct
certificate begin after conversion to Chebyshev form.
The control route's shared direct reflection certificate ends before
`atan`/`arg` lowering and matrix construction, so generalized control action
remains test evidence rather than a certified consequence of that bound.

## Transform-level reasoning

Review a transform in this order:

1. identify the source matrix and normalization \f$\alpha\f$;
2. identify left/right logical layouts and any Hermitian dilation;
3. identify the exact phase convention or generalized control sequence;
4. identify polynomial degree, parity, and contractivity domain;
5. identify the standard, direct-Hermitian, Hermitianized, or multiplication
   route;
6. identify route-level input, bridge, and output projections; and
7. compose source, polynomial, synthesis, and execution error terms without
   silently renormalizing absolute success mass.

Route metadata is not part of the unitary DAG. The generalized executor stages
one combined prepared circuit around logical projections and records absolute
probabilities. Conditioning is a separate mutation. A review that describes a
projector as an ordinary unitary gate has crossed the architecture boundary.

For solve, distinguish the normalized logical solution state from the physical
solution vector. The latter reconstructs source, RHS, reciprocal-polynomial,
postselection, and crop scales. Comparing only normalized states can hide an
incorrect solution norm.

## Resource and ownership evidence

Frozen storage and prepared storage have separate accounting models and
identity domains. `CircuitStorageStats` counts explicitly modeled arena banks,
logical gate/scalar occurrences, and unique retained payload capacity.
Preparation assigns first-encounter, rank-local `ContentId` values, plans native
caches and structured scratch, and reports separately modeled native/host
categories.

Neither model includes process RSS, allocator metadata, control blocks,
unmodeled container capacity, or opaque simulator allocations. A benchmark may
report both models, but it must not label their sum as actual resident memory.
The certified disc-norm ledger likewise counts its explicit coefficient,
interval, arc, heap, and staging storage. Disc norm is an adaptive subgraph of
the larger QSP DAG and keeps deterministic frontier commit points. Certified
norm admission and Weiss factorization each receive their full configured
grid, workspace, and work caps; these are per-stage limits, not a summed
pipeline budget. `weiss::Options::max_work` defaults to \f$2^{33}\f$ logical
arithmetic work. It is not bytes, RSS, elapsed time, or an HPX task allowance.
HPX futures, task descriptors, executor queues, and scheduler-private storage
remain backend-private overhead. Preallocated indexed result/error slots are
charged where the stage model retains them, while scheduling the same logical
work concurrently does not add it to the report a second time.

QuEST owner order is part of correctness:

```text
initialize environment
  construct immutable circuit or transform
  prepare move-only native owner
    create and initialize Qureg
    execute one or more times
    destroy Qureg
  destroy prepared owner
finalize environment
```

Preparation is transactional. Before publication, failure must unwind every
created native owner exactly once and expose no partially prepared object.
Execution preflight must reject invalid environment, width, scalar
representation, instruction operands, and distributed feasibility before the
first state mutation.

## Test selection

Choose checks that intersect the changed boundary:

- Circuit changes: focused circuit binary, recording/storage cases, compile
  failures for private construction, and core-only build.
- QSP changes: solver tests, committed offline oracles, and locked live oracle
  validation when available.
- Encoding/transform changes: encoding and transform tests, guarantee/error
  analysis, route-specific QuEST action, and aggregate compatibility target.
- QuEST changes: executor and staged-transform tests, fault injection,
  environment lifetime, and MPI acceptance when the configured simulator
  supports it.
- IO/driver changes: fixture-backed IO tests, parser unit tests, actual `--help`
  output, and focused end-to-end workflows.
- Public header/export changes: public-header checks, core-only and
  QuEST-enabled installed consumers, and package data installation.
- Documentation changes: active Markdown contract, exact compiled examples,
  reproducible figure check, and warning-fatal Doxygen in both architectural
  configurations.

The exact commands and opt-in distinctions are in
[testing, oracles, and benchmarks](../reference/testing_oracles_and_benchmarks.md).

## Repository test infrastructure

Filesystem fixtures use the move-only `test::support::TempDirectory` from
`test/support/test_helpers.hpp`. `create()` atomically claims a validated
`quest-qsvt-<prefix>-<uuidv4>` directory below the system temporary root;
`child()` accepts one safe path component. Explicit cleanup reports failure,
the destructor performs best-effort cleanup, and move assignment transfers
ownership only after destination cleanup succeeds. Tests should not introduce
fixed temporary paths or a second sandbox owner.

Production-private QSVT headers are admitted only through the non-installed
`qsvt_circuit_test_access`, `qsvt_executor_test_access`,
`qsvt_transform_test_access`, and `qsvt_hadamard_test_access` targets. Their
exact header file sets preserve one-consumer seams without broad include
directories or accidental installation. Public-header checks are separate:
they compile every installed header file set through its supported target.

## Reporting standard

A completion claim should include:

- the configured compiler, preset, and architectural options;
- build success for the changed targets;
- test command and number of tests or cases executed;
- whether numerical evidence was committed/offline or locked/live;
- installed-consumer and documentation results when public boundaries changed;
- any unavailable check and the concrete reason; and
- `git diff --check` plus the final staged/worktree state when committing.

Use precise verbs. “Compiled” does not mean “executed”; “CTest passed” does not
include unregistered tools; “oracle fixtures passed” does not mean the live
external generator ran; “storage model complete” does not mean all process
memory was measured.

## Review checklist

Before accepting a change, ask:

- Does the public API still make invalid states difficult or impossible to
  publish?
- Is every numerical claim tied to a factory, directed bound, guarantee, or
  explicit empirical tolerance?
- Are phase convention, parity, normalization, layouts, and postselection
  named rather than implied?
- Can failure occur before state mutation or native-owner publication?
- Are QuEST owners destroyed before environment finalization?
- Do test helpers use the repository's move-only temporary-directory owner and
  target-private header seams?
- Are core-only and QuEST-enabled target/export boundaries preserved?
- Are examples compiled from the exact bytes shown in the documentation?
- Are benchmark and storage claims limited to their stated model and host?
- Does the final report distinguish passed, skipped, unavailable, and
  unregistered evidence?
