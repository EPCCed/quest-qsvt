# Task 2B1 — schema-0.4 measurement and comparison contract

## Status and implementation commit

DONE at implementation commit
`fb699edeece23c2544a42369cd9f7c653719f24c`. The change is confined to the
NLFT campaign harness, schema, validators, analyzer, and focused tests. It does
not change production QSP arithmetic or APIs, resource limits, FFT code,
`plan/result.gcc.xml`, or normalized historical JSONL.

## RED evidence

The focused schema test was added before implementation:

```sh
cd test/qsp_tools/benchmarks
python3 -m unittest -v test_campaign_contract_0_4.py
```

Both tests failed: the implementation still declared schema `0.3.0`, and the
manifest retained the old fixed configuration shape instead of separate
implementation/build/run records.

The C++ contract test was then run before the row migration:

```sh
env XDG_RUNTIME_DIR=/tmp \
  out/build/bazzite-gcc-debug/test/qsp_tools/unit_tests_nlft_bench_campaign \
  '[schema-0.4]' --reporter console
```

It failed two assertions: the C++ row version was `0.3.0`, and the harness
exported the former four scopes rather than the five fixed 0.4 boundaries.

The new analyzer tests initially produced nine errors out of ten. The old
analyzer required the removed compile-contract index and indexed rows through
the old nested `implementation` object instead of manifest comparison records.
The restored execution tests initially produced five errors because the first
0.4 runner draft had only a planner and lacked `run_campaign` and
`attest_live_build`. Those failures prevented a green-by-feature-deletion
result; live attestation, subprocess execution, exact delta binding, atomic
publication, and resume were restored before GREEN.

## Schema and boundary choices

- The version is exactly `0.4.0` in C++, Python, JSON Schema, fixtures, and
  serialized timing rows. Unknown keys and IDs fail closed.
- Manifests now separate declarative implementations, attested builds, runs,
  scope contracts, comparisons, and historical-input artifacts. Build identity
  contains no worker count, so one binary is reused by multiple runs.
- The closed scopes are `inverse_only`, `forward_only`,
  `completion_inverse`, `validated_roundtrip`, and candidate-only
  `full_pipeline`. The allegedly equivalent `solver` timing scope was removed.
- Setup, timed, and post-validation stage lists are fixed independently.
  In particular, validation is outside `validated_roundtrip` timing.
- `timed_input_sha256` hashes the actual prepared input: certified `(a,b)` for
  inverse, exact dyadic gamma for forward, canonical target for completion and
  roundtrip, and the production polynomial for the full pipeline.
- Rows carry generic executor, task-policy, resource-policy, and correctness
  objects. Optional evidence is nullable only when its exact dotted path is
  present in the sorted `unavailable_evidence` list.
- Comparison classes are closed. Raw aggregation requires the same boundary and
  equal non-null input hashes. Certified aggregation requires common positive
  resource admission and excludes status or resource-policy drift. Candidate,
  mathematical, historical, and trend-only records never become regression
  ratios.
- Timing is the only row kind accepted by the timing loader. RSS and profile
  are reserved discriminants for separate later artifacts, not nullable timing
  payloads. At this stage manifest artifacts remain historical inputs only.
- The FFT backend values remain `pocketfft` and `fftw`. The pinned NLFT harness
  includes configured Eigen state first and is therefore truthfully PocketFFT;
  no frozen build was relabelled.
- Raw samples, the sample median, and unscaled MAD retain their previous
  definitions. Sample counts remain positive and odd.

## Preserved execution and evidence safety

The schema runner remains an executable campaign runner for supplied attested
build/harness mappings, not just a command planner. It rechecks live host,
compiler, vcpkg, runtime, binary, and build-stamp identity; rejects ambient
build/loader/task-runtime variables; derives OpenMP worker variables from the
run record; validates every subprocess delta against the manifest and expected
run/case/scope identity; publishes atomically; resumes without overwriting an
existing identity; and removes failed staging files. Dry-run uses the same
validated declarative plan.

The analyzer remains manifest-driven while preserving every raw sample,
per-case median and unscaled MAD, deterministic paired bootstrap intervals,
explicit exclusion reasons, and atomic no-clobber output.

## Test migration accounting

The old validator module had 55 schema-0.3 test methods. The 0.4 validator has
26 migrated tests plus two focused contract tests. The 29 removed old methods
were tied to the fixed seven-configuration/11-core/OpenMP ladder, reserved
baseline/candidate names, the removed `solver` scope, compile-index records,
and exact historical snapshot pins now owned by Tasks 2B2/2B4. The replacement
coverage retains/adapts fail-closed host, compiler, Ninja/Release flags, vcpkg
toolchain/triplet/dirty evidence, runtime identity, corpus bytes/order/route,
duplicate keys and IDs, cross references, build-stamp/provenance binding,
statistics, nullable capability evidence, resource policy, and gating
environment/input checks.

The runner moved from 51 old tests to 18 focused 0.4 tests. The 33 removed
methods exercised frozen-adapter materialization, configuration/build
orchestration, compile-contract indexing, and pinned snapshot acquisition,
which are deliberately deferred to Task 2B2. Equivalent live
host/toolchain/vcpkg/runtime attestation, environment sanitation,
binary/build-stamp checks, real subprocess execution, exact row binding,
resume/no-overwrite, atomic publication, and cleanup all remain covered.

The analyzer moved from 19 fixed-configuration tests to 10 manifest-driven
tests. The nine removed tests described hard-coded baseline/OpenMP pairings and
the old report layout. Raw statistics, geometric ratios, deterministic paired
bootstrap, non-gating exclusions, partial campaigns, and atomic output remain
covered.

## Files changed

- `test/qsp_tools/nlft_bench_io.hpp`
- `test/qsp_tools/nlft_bench_campaign.hpp`
- `test/qsp_tools/nlft_bench_models.hpp`
- `test/qsp_tools/nlft_bench_harness.cpp`
- `test/qsp_tools/nlft_bench_campaign_tests.cpp`
- `test/qsp_tools/benchmarks/nlft_openmp_campaign.schema.json`
- `test/qsp_tools/benchmarks/campaign_validation.py`
- `test/qsp_tools/benchmarks/campaign_test_fixtures.py`
- `test/qsp_tools/benchmarks/run_nlft_openmp_campaign.py`
- `test/qsp_tools/benchmarks/analyze_nlft_openmp_campaign.py`
- `test/qsp_tools/benchmarks/validate_nlft_openmp_campaign.py`
- `test/qsp_tools/benchmarks/test_campaign_contract_0_4.py`
- `test/qsp_tools/benchmarks/test_campaign_validation.py`
- `test/qsp_tools/benchmarks/test_campaign_runner.py`
- `test/qsp_tools/benchmarks/test_campaign_analysis.py`

## GREEN verification

```sh
env XDG_RUNTIME_DIR=/tmp cmake --build out/build/bazzite-gcc-debug \
  --target unit_tests_nlft_bench_campaign nlft_bench_harness
env XDG_RUNTIME_DIR=/tmp \
  out/build/bazzite-gcc-debug/test/qsp_tools/unit_tests_nlft_bench_campaign \
  --reporter console

cd test/qsp_tools/benchmarks
python3 -m unittest -q test_campaign_contract_0_4.py \
  test_campaign_validation.py test_campaign_runner.py \
  test_campaign_analysis.py
python3 -m unittest -q test_reference_normalization.py
```

- C++: 19 test cases and 204 assertions passed.
- Schema/manual validator, runner, and analyzer: 56 tests passed.
- Historical reference normalization: 13 tests passed.
- Python compilation and JSON syntax checks passed.
- A complete three-case fixture validated as schema 0.4 with 42 timing rows.
- The runner validation command accepted the fixture, the selected dry-run
  printed exactly one declarative leaf, and the compiled harness independently
  loaded the same corpus and printed its one selected work item without writing
  a timing row.
- `git diff --check` passed.

The build emitted pre-existing GCC warnings in polynomial, Weiss/NLFT, Remez,
and root-isolation headers; none was promoted or suppressed by this task.
Catch discovery required `XDG_RUNTIME_DIR=/tmp` in this sandbox.

## Deferred work

- Task 2B2: exact frozen-version adapters, build materialization, compile/link
  attestation, and pinned frozen corpus execution.
- Task 2B3: fresh-process RSS execution and parsing, Caliper/profile sidecar
  metadata and publication, HPX counter availability, and MPI rank metadata.
- Task 2B4: normalized historical ingestion and regression/trend reporting.

No later-task adapter, RSS/profile executor, Caliper, or historical regression
logic is implemented here, and no unavailable evidence is fabricated.
