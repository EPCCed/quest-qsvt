# Testing, oracles, and benchmarks

Tests in this repository distinguish executable contracts, numerical
cross-checks, configuration failures, installed-consumer boundaries, and
performance measurements. Passing one kind of evidence does not imply the
others.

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
```

The standalone projects find the installed package, compile the exact
documentation examples, and verify the conditional export set during
configuration. Neither project registers tests, so `ctest` does not execute
the resulting consumers or examples; run the built executables explicitly
when runtime evidence is required.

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

When `uv` is available at configure time, CMake adds:

```bash
cmake --build out/build/unix-clang-debug --target qsp_oracle_validate
cmake --build out/build/unix-clang-debug --target qsp_oracle_regen
```

Both use `uv run --locked --extra qsp-oracles`. Validation regenerates in a
temporary location and compares committed fixtures; regeneration updates the
fixtures and should be reviewed as numerical source data. Resolving a fresh
environment may require network access because the locked oracle extra includes
external QSP tools. Record this separately from the offline C++ result.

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
The QuEST-enabled install test also checks that the canonical dataset is
installed at the package data path and that legacy catalog files are absent.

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

## NLFT/OpenMP performance campaign

`nlft_bench_harness` is an unregistered, backend-neutral developer program. It
supports four explicit timing definitions whose names are part of the
campaign manifest:

| Scope | Timed region |
|---|---|
| `inverse_only` | Inverse NLFT only; canonical target preparation and Weiss completion are outside the timer. |
| `completion_inverse` | Weiss completion followed by inverse NLFT; canonical target preparation is outside the timer. |
| `validated_roundtrip` | Weiss completion, inverse NLFT, forward reconstruction, and validation metrics; canonical target preparation is outside the timer. |
| `solver` | The complete public phase/control synthesis operation, including its internal target preprocessing. |

For the first three scopes, the harness constructs the canonical target once,
including conversion from the corpus source basis, before the untimed warmup and
five measured samples. `inverse_only` also completes Weiss before either loop.
For `completion_inverse` and `validated_roundtrip`, the timed call begins at
Weiss completion. The `solver` scope instead passes the original corpus
polynomial to the public operation, so that operation's preprocessing remains
inside the timer.

The reproducible 0.4 campaign uses the complete 62-case qsvt-paper corpus in
canonical mode. For each case and scope it compares baseline commit
`37b5f974a77dceefb53f5c5f60cbc1fef13e21a3` built with OpenMP disabled, the
candidate built with OpenMP disabled, and the candidate with OpenMP enabled at
1, 2, 4, 8, and 11 requested threads. Enabled routes set `OMP_DYNAMIC=FALSE`;
each measurement has one untimed warmup and five timed samples. Baseline and
candidate comparisons must use the same host, compiler, Release flags,
dependency set, CMake generator, corpus, scope definitions, and tolerances.
The manifest pins those invariants, both source commits, clean-tree state, the
OpenMP runtime, and SHA-256 hashes.

Materialize the manifest from the complete corpus and a reviewed provenance
context:

```bash
python3 test/qsp_tools/benchmarks/run_nlft_openmp_campaign.py materialize \
  --corpus /Users/erich/Projects/qsvt-paper/data/benchmarks/nlft/20260302T151100Z/corpus_full.json \
  --corpus-record-path data/benchmarks/nlft/20260302T151100Z/corpus_full.json \
  --context /path/to/provenance-context.json \
  --method-source /clean/candidate/test/qsp_tools \
  --qsvt-paper-repository /Users/erich/Projects/qsvt-paper \
  --output /path/to/evidence/manifest.json
```

`--corpus` names the absolute live input, `--corpus-record-path` records its
canonical path relative to the read-only qsvt-paper repository, and
`--qsvt-paper-repository` identifies that repository snapshot.

The provenance context contains exactly `schema_version`, `campaign_id`,
`candidate_commit`, `openmp_runtime`, `host`, `compiler`, `build_common`,
`timing_scopes`, and `tolerances`. `compiler` records the absolute C and C++
executables. `build_common` records the CMake generator, Release flags, absolute
vcpkg toolchain and installed-directory paths, target triplet, and absolute
dependency-manifest directory.

Configure and build each candidate harness with the helper, which reads the
compiler executables, generator, and vcpkg fields from the validated manifest.
Substitute `candidate_openmp_1`, `candidate_openmp_2`,
`candidate_openmp_4`, `candidate_openmp_8`, or `candidate_openmp_11` and a
distinct build directory for each enabled configuration:

```bash
python3 test/qsp_tools/benchmarks/run_nlft_openmp_campaign.py configure \
  --manifest /evidence/manifest.json \
  --configuration candidate_openmp_off \
  --implementation-source /clean/candidate \
  --method-source /clean/candidate/test/qsp_tools \
  --build-dir /build/candidate-off
```

Build the baseline adapter against an exact installation of the detached
baseline while continuing to use the hash-pinned candidate harness method:

```bash
python3 test/qsp_tools/benchmarks/run_nlft_openmp_campaign.py configure \
  --manifest /evidence/manifest.json \
  --configuration baseline \
  --implementation-source /clean/detached-baseline \
  --method-source /clean/candidate/test/qsp_tools \
  --build-dir /build/baseline-adapter \
  --adapter-source /tmp/baseline-adapter \
  --baseline-install-prefix /exact/baseline-install
```

The `configure` operation materializes the standalone adapter when required,
then runs the manifest-derived CMake configure and a serialized harness build.
Its `--dry-run` mode prints those exact two commands without creating the
adapter, configuring, or building.

Run each manifest configuration into the same JSONL, omitting `--case-id` and
`--scope` to select all 62 cases and all four scopes:

```bash
python3 test/qsp_tools/benchmarks/run_nlft_openmp_campaign.py run \
  --manifest /path/to/evidence/manifest.json \
  --configuration candidate_openmp_4 \
  --implementation-source /clean/candidate \
  --method-source /clean/candidate/test/qsp_tools \
  --harness /path/to/candidate-openmp-build/test/qsp_tools/nlft_bench_harness \
  --output /path/to/evidence/raw_samples.jsonl
```

Repeat that command for `baseline`, `candidate_openmp_off`, and
`candidate_openmp_1`, `candidate_openmp_2`, `candidate_openmp_4`,
`candidate_openmp_8`, and `candidate_openmp_11`, selecting each matching
harness. For `baseline`, `--implementation-source` names the clean
`37b5f974a77dceefb53f5c5f60cbc1fef13e21a3` checkout and `--harness` names its
standalone adapter binary; `--method-source` remains the clean candidate so
the hash-pinned shared harness method is identical. Optional `--case-id` and
`--scope` narrow a focused run. `--dry-run` prints the plan and writes no
schema rows.

Raw rows use schema 0.2.0 and retain all five samples, their median and unscaled
median absolute deviation (MAD), correctness metrics, route/status, and any
error stage. Validate a complete campaign before analysis:

```bash
python3 test/qsp_tools/benchmarks/validate_nlft_openmp_campaign.py \
  --manifest /path/to/manifest.json \
  --input /path/to/results.jsonl

python3 test/qsp_tools/benchmarks/analyze_nlft_openmp_campaign.py \
  --manifest /path/to/manifest.json \
  --input /path/to/results.jsonl \
  --output-dir /path/to/empty-analysis-directory
```

The analysis emits `per_case.csv`, `aggregate.csv`, `route_changes.csv`, and
`summary.json` atomically into an empty directory. It reports medians,
normalized MAD, paired target/reference ratios, speedup, scaling efficiency,
and deterministic 95% paired bootstrap intervals with 20,000 replicates.
Aggregates use geometric means and retain corpus family/source-basis strata.
The scaling crossover is reported only when every timing-eligible endpoint
pair needed for the higher-degree suffix is present and successful. Same-host
slowdowns above 10% are flagged only when the confidence interval excludes
parity; no timing comparison is a CI gate. Analytic endpoints expected to
reject contractivity admission are counted but excluded from timing
aggregates; classic phase endpoints are analyzed normally when their converted
Chebyshev target succeeds. Route, status, error-stage, or exact
correctness-metric changes are reported separately.

When the campaign is complete, commit only `raw_samples.jsonl`,
`manifest.json`, normalized historical input at
`test/qsp_tools/benchmarks/references/nlft_historical_references.jsonl`, the
four files under `analysis/`, and a dated Markdown report under
`docs/development/performance/`. Do not commit the external 235 MB corpus.
Until the campaign and report are complete, this page specifies methodology
rather than claiming a result.

Historical reference data have narrower uses.
[`result.gcc.xml`](../../plan/result.gcc.xml) places Weiss setup outside its
timer and lacks enough host, build, and input provenance for a same-host
regression claim, so it is inverse-only degree-trend context. The read-only
qsvt-paper repository supplies its recorded C++ and Python rows and the full
corpus; neither its corpus nor repository is modified. Python rows are
cross-implementation context, not evidence of OpenMP scaling in this C++
library.

## Unregistered developer programs

The tree also contains programs that may compile but are not ordinary CTest
tests:

- `nlft_bench_harness` for the explicit QSP/NLFT performance scopes above;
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
