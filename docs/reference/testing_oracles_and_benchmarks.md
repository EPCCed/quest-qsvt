# Testing, oracles, and benchmarks

Tests in this repository distinguish executable contracts, numerical
cross-checks, configuration failures, installed-consumer boundaries, and
performance measurements. Passing one kind of evidence does not imply the
others.

These are scientific reproducibility and robustness contracts, not a security
boundary. Manifests, canonical sidecars, build stamps, byte counts, and hashes
help the project detect accidental drift, stale inputs, and mismatched runs;
they do not authenticate an artifact or defend against a malicious producer.
Invalid data, numerical failure, resource exhaustion, backend failure, and
stale mutable simulation state remain in scope.

## Ordinary CTest

Configure and build before invoking the matching preset:

```bash
cmake --preset=unix-clang-debug
cmake --build out/build/unix-clang-debug
ctest --preset=test-unix-clang-debug
```

The backend-neutral configuration covers circuit construction/freezing,
encodings, transforms available without execution, QSP solvers and utilities,
interval arithmetic, compile-failure contracts, CMake layout, and documentation
contracts. Enabling QuEST adds preparation, execution, generalized staged
transforms, diagnostics, Hadamard workflows, driver parsers, and CLI behavior.

Fixture-backed HDF5 and JSON regression tests are opt-in outside the docs
preset:

```bash
cmake --preset=unix-clang-debug \
  -Dquest_qsvt_ENABLE_IO_TESTS=ON
cmake --build out/build/unix-clang-debug
ctest --preset=test-unix-clang-debug
```

Focused build targets include:

```bash
cmake --build out/build/unix-clang-debug --target \
  unit_tests_circuit_core unit_tests_quest_executor \
  unit_tests_qsvt unit_tests_encoding unit_tests_compat
```

`unit_tests_qsvt` and `unit_tests_compat` are aggregate build targets, not
registered test names. CTest discovers Catch2 cases from the component
executables.

## Configuration and compile-failure evidence

Negative tests intentionally configure or compile invalid consumers. They
cover the required-interval rejection, forbidden construction of strong
projector handles, access to private circuit and QuEST headers, diagnostic
matcher constraints, and the required test CMake layout. A failure is success
only when it occurs at the expected boundary with the expected diagnostic.

`public_header_checks` compiles configured public header file sets in
isolation. It detects missing public includes and accidental reliance on
private include paths.

The installed-consumer projects are manual, unregistered fixtures rather than
ordinary CTest cases. After installing the matching package, configure and
build them explicitly:

```bash
cmake -S test/install/circuit_core_consumer \
  -B out/consumer/circuit-core \
  -DCMAKE_PREFIX_PATH=/path/to/core-only/prefix
cmake --build out/consumer/circuit-core

cmake -S test/install/quest_executor_consumer \
  -B out/consumer/quest-executor \
  -DCMAKE_PREFIX_PATH=/path/to/quest-enabled/prefix
cmake --build out/consumer/quest-executor

cmake -S test/install/qsp_graph_consumer \
  -B out/consumer/qsp-graph \
  -DCMAKE_PREFIX_PATH=/path/to/core-only/prefix
cmake --build out/consumer/qsp-graph
```

The standalone projects find the installed package and collectively compile
the exact documentation examples, verify the conditional export set, and
exercise the installed QSP executor boundary. None registers tests, so `ctest`
does not execute the resulting consumers or examples; run the built
executables explicitly when runtime evidence is required.

## Offline QSP oracle consumption

Ordinary QSP tests read committed files under `test/data/qsp_oracles/`. They
compare dense-grid action for classic `Wx` outputs, external convention order,
generalized control action, and representative inverse families. This path is
offline after the project dependencies and test binary exist: it does not run
external Python generators.

The fixtures are comparison evidence. Raw phase equality is not generally a
valid cross-tool criterion because global shifts, response choice, and
convention lowering can change phase values while preserving action.

## Locked live QSP validation

CMake adds maintainer targets using the configured `Python3_EXECUTABLE`:

```bash
cmake --build out/build/unix-clang-debug --target qsp_oracle_validate
cmake --build out/build/unix-clang-debug --target qsp_oracle_regen
```

The Nix environment supplies Python and the pinned oracle dependencies.
Validation regenerates fixtures in a temporary location and checks exact
structure, types, inputs, and metadata. Computed angles, samples, and maximum
errors use absolute and relative tolerances of 64 binary64 machine epsilons.
Regeneration updates the fixtures and should be reviewed as numerical source
data. These commands do not resolve or download packages. The inverse catalog
check below remains exact.

## Pennylane inverse catalog

The compiled catalog is generated from
`data/pennylane/inverse/inverse.h5`. Its checker regenerates the table and
coefficient shards in a temporary directory and compares them exactly:

```bash
cmake --build out/build/unix-clang-debug \
  --target pennylane_inverse_catalog_validate
```

The corresponding `pennylane_inverse_catalog_regen` target overwrites generated
sources and is a deliberate maintainer action. The validation command uses
available system HDF5 inspection tools or the configured Python tool runner.
Both backend variants of the installed-consumer test check that the canonical
dataset is hydrated at the package data path and that legacy catalog files are
absent. `install_tree.data_validator` includes a negative Git LFS pointer fixture.

An ordinary solver regression explicitly selects phase and reflection
certificates for the degree-3,883 \f$\kappa=1000\f$, \f$\epsilon=0.01\f$
family, checks 3,884 output phases, and verifies the scoped bounds and work
against the production stage limits. The hidden `inverse-catalog` and
`resources` maintainer case runs every committed family once through the
classic route's shared reflection solve with those certificates selected. The
intermediate Weiss completion tolerance is \f$2\times10^{-12}\f$; projection,
direct response certification, and the iteration, grid, workspace, and
logical-work limits retain their distinct production budgets. All recorded
certificate and resource evidence must remain within those defaults.

## MPI acceptance

`quest_qsvt_ENABLE_MPI_TESTS=ON` requires all of the following at configure
time: an MPI C++ implementation, an available launcher with at least two
processes, a QuEST-enabled build, and a QuEST package compiled for MPI. CMake
rejects the option if any condition is missing.

The registered acceptance test uses exactly two ranks, is labelled for MPI and
the QuEST executor, runs serially with respect to CTest scheduling, sets one
OpenMP thread, and has a 60-second timeout. It verifies distributed acceptance
policy; it is not a scaling benchmark.

## Opt-in circuit benchmarks

Benchmarks require QuEST and are built only with
`quest_qsvt_ENABLE_BENCHMARKS=ON`. `circuit_benchmarks` is not registered with
ordinary CTest. Run the hidden benchmark-tag cases explicitly:

```bash
./out/build/unix-clang-debug/test/qsvt_tools/circuit_benchmarks \
  '[task23_benchmark][dag_scaling]'
./out/build/unix-clang-debug/test/qsvt_tools/circuit_benchmarks \
  '[task23_benchmark][degree8105]'
```

The DAG-scaling case separates expression construction, freeze, cold execution,
preparation, and warm prepared execution across several degrees. The degree
8105 case records fixed-sample coordinate-projector preparation. Both emit a
versioned `QSVT_BENCHMARK_STORAGE_V1` telemetry line combining frozen and
prepared storage categories.

There is also a separate strict-unitary proof microbenchmark inside the
benchmark executable. It exercises numerical admission work and is not part of
the two tagged performance commands above.

Benchmark times are empirical for the current host, build type, simulator, and
backend. The storage telemetry follows documented bounded models; it is not
allocator accounting or process RSS.

## Opt-in root-isolation benchmarks

The backend-neutral `critical_point_benchmarks` target is excluded from the
default build and ordinary CTest. Build and run it explicitly:

```bash
cmake --build out/build/unix-clang-debug \
  --target critical_point_benchmarks
./out/build/unix-clang-debug/test/qsp_tools/critical_point_benchmarks
```

Its root-free, split, repeated, flat, and representably close-root workloads
emit versioned `QSP_ROOT_ISOLATION_V1` lines with deterministic contractor,
contraction, subdivision, evaluation, work, and maximum-queue counters plus
the measured total runtime. Ordinary root-isolation tests assert the counter
invariants without comparing timings; only this opt-in executable measures
wall-clock time.

## QSP graph profiling

A Caliper-enabled testing build adds the explicit, unregistered
`nlft_qsp_profile_harness` target:

```bash
cmake --preset=unix-clang-release \
  -Dquest_qsvt_ENABLE_CALIPER_PROFILING=ON
cmake --build out/build/unix-clang-release \
  --target nlft_qsp_profile_harness
./out/build/unix-clang-release/test/qsp_tools/nlft_qsp_profile_harness \
  --caliper-config event-trace \
  --profile-output qsp-graph.cali \
  --workers 4 \
  --degree 1 \
  --run-id local-profile \
  --case-id odd-dyadic-polynomial
```

This harness is a one-shot structural profile, not a timing benchmark. It runs
the verified degree-one `FunctionPhaseRequest` fixture through the complete
numerical function-to-phase graph with the concrete `CaliperObserver`. One
requested worker uses the sequenced executor without starting HPX; larger
counts use a caller-owned stock local HPX runtime, its `default` pool, and the
`local-priority-fifo` scheduler. Before accepting the artifact, the harness
checks the completed numerical phases, mandatory contractivity and Weiss
stopping facts, modeled Weiss and NLFT resource limits, and captured inverse
workspace telemetry. Additional response certificates and fast reconstruction
diagnostics remain disabled; no response bound is inferred from this profile.

The successful summary prints the resolved artifact path, byte count, SHA-256,
worker count, scheduler, and pool. Caliper point events identify graph nodes,
task intervals, dependency edges, outcomes, logical work, and
transient-workspace admission weight. Per-task availability flags distinguish
an authoritative zero from an unavailable value. For a scheduled run, the
artifact also records before/after/delta windows for the stock HPX cumulative
execution and stealing counters when the
linked HPX exposes them; availability fields distinguish missing counters from
measured zeroes. Profiling observes the same statically dispatched numerical
templates as the no-op route and therefore does not turn Remez, norm, Weiss,
NLFT, or certification into dynamic dispatch.

See [Profiling QSP and QSVT](../development/profiling.md) for the build-tree
targets, event schema, lifecycle, floating-point rules, and artifact contract.

## NLFT sequenced/HPX performance campaign

The current campaign compares three explicit routes on one pinned host:

- the `main` baseline through a sequenced executor;
- the candidate through the same sequenced executor; and
- the candidate through caller-owned HPX executors using the
  `local-priority-fifo` scheduler and `default` pool at each declared worker
  count.

All routes consume the same canonical common-input bundle. Timing rows retain
the input hash, every raw sample, median, unscaled MAD, executor identity,
correctness metrics, resource evidence, build stamp, and provenance identity.
Validation runs after each stop timestamp. RSS uses alternating fresh control
and case processes and publishes paired canonical sidecars; it is not inferred
from timing-process RSS.

The candidate's `full_pipeline_numerical` scope times request construction and
one numerical QSP graph, with additional analysis and extensive retention
unselected. Its scope contract names `numerical_qsp_graph` as the timed stage
and `sampled_phase_or_control_action` as validation after timing. The action
check uses the original input and reports `solver_response_linf`; it is a
sampled numerical observation. Completion/inverse reconstruction metrics remain
null because that scope does not retain or reconstruct those artifacts.
Compact completion work still supplies the resource-policy facts.

This scope replaces the earlier certified `full_pipeline` measurement contract.
The active campaign schema and validator reject that older scope identifier;
its historical records must not be renamed or pooled with numerical-default
measurements. Neutral input readers and frozen adapters retain their historical
encoding support. The `completion_inverse` timing and validation contract is
unchanged. New input bundles, build stamps and manifests must record the new
scope before measuring a numerical pipeline.

Successful `forward_only` rows retain the finite `forward_error_linf`
comparison for both permitted reference roles. The retained
`reference_authority` field controls interpretation, not metric availability.
The adjacent
`forward_reference_role` result field is a closed vocabulary:

- `mathematical_oracle` records that `independent-direct-recurrence-v1` is an
  independently implemented mathematical oracle and may support a correctness
  claim; and
- `regression_reference` records that `attested-current-api-v1` is a
  hash-identified regression reference produced through the current API. The
  retained vocabulary value is a schema-compatibility name, not a claim about
  authenticated origin. It exposes numerical drift, including a
  finite-but-wrong result at large degree, but is not an independent proof of
  mathematical correctness.

The field is null for non-`forward_only` scopes. Both the reference and actual
factor/target coefficients are admitted as finite before their maximum error
is reduced, so NaN cannot be hidden by `max` operand ordering. The input
evidence sidecar retains the source role beside the reference hash, and the
result row and per-case CSV retain its typed interpretation; analysis must
never relabel a current-API regression comparison as an independent oracle.

`run_nlft_hpx_campaign.py` is the canonical entry point. The former
`run_nlft_openmp_campaign.py` name remains a compatibility entry point for
stable repository references, but does not select an OpenMP route. Given an
already validated schema-0.4 manifest, recorded harness/build identities, and
the common-input generator, inspect and execute timing leaves with:

```bash
python3 test/qsp_tools/benchmarks/run_nlft_hpx_campaign.py validate \
  --manifest /evidence/manifest.json

python3 test/qsp_tools/benchmarks/run_nlft_hpx_campaign.py dry-run \
  --manifest /evidence/manifest.json \
  --harness serial-pocketfft=/build/main/nlft_bench_harness \
  --harness hpx-pocketfft=/build/candidate/nlft_bench_harness

python3 test/qsp_tools/benchmarks/run_nlft_hpx_campaign.py run \
  --manifest /evidence/manifest.json \
  --harness serial-pocketfft=/build/main/nlft_bench_harness \
  --harness hpx-pocketfft=/build/candidate/nlft_bench_harness \
  --build-stamp serial-pocketfft=/evidence/build-stamps/main.json \
  --build-stamp hpx-pocketfft=/evidence/build-stamps/candidate.json \
  --input-generator /build/input-generator/nlft_bench_input_generator \
  --input-generator-stamp /evidence/input-generator-stamp.json \
  --output /evidence/raw_samples.jsonl
```

Optional `--run-id`, `--case-id`, and `--scope` arguments narrow timing work.
Omit them for the complete manifest. The manifest, rather than the command
line, binds the comparable route matrix and worker counts. A candidate HPX run
must declare `kind=hpx`, its exact worker count,
`scheduler=local-priority-fifo`, and `pool=default`; the two sequenced routes
declare no requested worker, scheduler, or pool.

Inspect and execute the paired RSS plans with:

```bash
python3 test/qsp_tools/benchmarks/run_nlft_hpx_campaign.py rss-dry-run \
  --manifest /evidence/manifest.json \
  --harness serial-pocketfft=/build/main/nlft_bench_harness \
  --harness hpx-pocketfft=/build/candidate/nlft_bench_harness

python3 test/qsp_tools/benchmarks/run_nlft_hpx_campaign.py rss-run \
  --manifest /evidence/manifest.json \
  --harness serial-pocketfft=/build/main/nlft_bench_harness \
  --harness hpx-pocketfft=/build/candidate/nlft_bench_harness \
  --build-stamp serial-pocketfft=/evidence/build-stamps/main.json \
  --build-stamp hpx-pocketfft=/evidence/build-stamps/candidate.json \
  --input-generator /build/input-generator/nlft_bench_input_generator \
  --input-generator-stamp /evidence/input-generator-stamp.json \
  --output /evidence/rss
```

Use `validate_nlft_hpx_campaign.py` and `analyze_nlft_hpx_campaign.py` for the
timing JSONL. `analyze_nlft_rss.py` consumes the paired RSS sidecar directory.
Historical `plan/result.gcc.xml` rows remain inverse-only degree-trend context:
they lack the host, build, input, and affinity identities required for a
regression ratio and are classified `trend_only_non_comparable`.

### Dated performance report contract

The dated report must record the execution environment and exact commands,
including the compared Git revisions, compiler and version, build type,
semantic floating-point flags, CPU and NUMA placement, thread affinity, HPX
scheduler and pool, FFT backend, and complete case dimensions. It must separate
numerical admission and certificate construction from measured NLFT work and
must distinguish cold preparation from warm execution where both are relevant.

Report medians and normalized MAD, paired target/reference ratios with 95%
bootstrap intervals, and HPX speedup, scaling efficiency, and crossover. Report
peak RSS and retained workspace or cache capacity beside timing results; never
infer memory behavior from timing alone. The report must include all correctness
comparisons, residual and certificate evidence actually produced, termination
state, output count, and modeled resource evidence for every measured case.
Unavailable analysis remains absent and must be interpreted using the recorded
scope contract.

State the limitations of the historical reference, especially that
`plan/result.gcc.xml` lacks the identities needed for a regression ratio. Give
an evidence-backed explanation or an explicit unresolved disposition for every
`slowdown_flag`, every algorithmic-route (`execution_route.phases`) change, and
every status, error-stage, or exact correctness-metric change. An unresolved
item must name the missing evidence or follow-up needed; it must not be omitted
or silently waived.

### Dependency and compiler evidence

`materialize_frozen_adapters.py` and `materialize_input_generator_stamp.py`
accept repeated `--dependency-prefix /absolute/prefix` arguments in discovery
order, with explicit `--cc` and `--cxx` compiler paths. Under Nix, declare each
needed compiler-wrapper variable with `--toolchain-env NIX_NAME=VALUE`; an
inherited but unrecorded toolchain setting is rejected. The generator's
`--dependency-manifest` option records additional lock evidence. Dependency
manager toolchain and triplet arguments are no longer accepted.

Campaign builds use ordered external dependency prefixes passed explicitly
through `CMAKE_PREFIX_PATH`. Their schema-0.4 provenance includes package
configuration files, headers, libraries, compiler and wrapper inputs, and a
canonical dependency-bundle hash. Nix locks supplement those file identities;
locks alone do not attest the inputs used by a build. Runtime libraries are
identified separately, including HPX and OpenMP when linked. Live input
validation rejects changed dependencies and undeclared environment injection
before execution and resume.

Campaign build-stamp materialization currently supports Linux Ninja build
graphs. Darwin host inspection and ordinary macOS builds remain available;
the strict build-graph parser does not yet support Darwin archive rules and
SDK flags.

`materialize_native_build_stamp.py` verifies an already configured native
harness from a clean checkout, cleans its Ninja target and project
prerequisites, and rebuilds them under the recorded compiler environment. Supply `--manifest`, `--build-id`, `--source`, `--build`,
`--binary`, `--cmake`, `--ninja`, `--configure-command`, and `--output`.
The configure-command file is a JSON array of the exact configuration argv.
The tool validates the implementation commit, source and generated headers,
compiler inputs, dependency files, Ninja graph, and executable description
both before and after rebuilding, then writes the stamp atomically.
`--jobs` bounds build parallelism (default two). It prints the binary and stamp hashes to
record in the manifest; it does not modify that manifest. An optional
`--measurement-contract` JSON file supplies a nondefault allocator or
instrumentation descriptor.

Native HPX or sequenced campaign harnesses require a fresh build configured
with `-DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=ON`. Their stamps reject additional
OpenMP linkage because the executor-neutral native protocol records HPX or
sequenced execution. Historical OpenMP implementations retain their explicit
OpenMP runtime identities. This campaign constraint does not change the
ordinary QuEST or Pauli-decomposition OpenMP options.

Comparable runs must share their effective ordered compiler and linker
inputs, subject to recorded implementation and executor differences. Input
order is significant. Every timing build is checked before execution,
including when a run selection or resume skips its measurements. Within one
implementation, project include and library order and consumed project-header
identities must also match. Across historical implementations, project layout
paths are normalized because their source and installation layouts differ;
each original layout and file identity remains recorded and independently
validated against its source and installation snapshot. Ordered external
dependency inputs and semantic compiler/linker flags are still compared.

Frozen source checkouts remain pristine. Any compatibility overlay is
materialized in a separate build copy, restricted to the historical CPM
bootstrap, and recorded with its patch and resulting source identities. Its
replacement rejects dependency fetching. Production source changes invalidate
the frozen-source contract.

### Historical schema-0.3/OpenMP campaign provenance

The superseded schema-0.3/OpenMP workflow is preserved in
`docs/history/implementation-plans/2026-08-14-linux-hpc-nlft-campaign-implementation-plan.md`.
Its configuration names and removed parser operations are historical
provenance, not supported commands for the HPX implementation. Use only the
schema-0.4 commands above.

## Approximation comparison campaigns

The [approximation comparison workflow](../development/approximation_comparison.md)
provides nineteen frozen workload cases, supported Remez controls, independent
accuracy and separate timing/RSS/stage-profile processes. Its smoke run tests
correctness and protocol behavior; it does not select a faster method.

## Unregistered developer programs

The tree also contains programs that may compile but are not ordinary CTest
tests:

- `nlft_qsp_profile_harness` for the one-shot numerical Caliper graph profile
  above;
- `nlft_bench_harness` for the explicit QSP/NLFT performance scopes above;
- `approximation_bench_harness` for the frozen approximation comparison workflow;
- `quest_test` for manual QuEST integration;
- `poly_examples`, excluded from the default build; and
- `json_tests`, excluded from the default build.

Do not report these as passing merely because `ctest` is green. Invoke an
unregistered program explicitly when its behavior is relevant and record the
exact command.

## Reporting evidence

A useful verification report records configuration, build targets, CTest
filter and test count, oracle mode (offline or locked live), catalog result,
documentation/figure checks, and any benchmark command. Preserve skipped or
unavailable evidence as such. Do not translate a missing tool, disabled option,
or unbuilt executable into a successful check.

[dag_scaling]: #opt-in-circuit-benchmarks
[degree8105]: #opt-in-circuit-benchmarks
