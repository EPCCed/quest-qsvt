# Task 2B1 — schema-0.4 measurement and comparison contract

## Status and implementation commit

DONE at initial implementation commit
`fb699edeece23c2544a42369cd9f7c653719f24c`, with the independent-review
contract repair at `b1000fe8bec30e21ea4f37bf99949093f3899687`. The change is
confined to the NLFT campaign harness, schema, validators, analyzer, and
focused tests. It does not change production QSP arithmetic or APIs,
production resource defaults, FFT code, `plan/result.gcc.xml`, or normalized
historical JSONL.

## Independent-review repair

The follow-up closes two authority gaps that the initial implementation left
open.

First, an artifact hash is no longer sufficient build attestation. Before a
measurement, before publishing its atomic delta, and when accepting existing
or resumed rows, the runner executes the supplied harness's
`--describe-build` endpoint in the sanitized run environment. It strictly
parses exactly these fields: schema version, build identity, API generation,
project version, OpenMP compiled/routing state, the three 0.4 cutoffs, and
`__cplusplus`. Missing, unknown, duplicate, type-invalid, or mismatching
values fail closed.

The build stamp is also strict rather than opaque. Its exact top-level shape
is `schema_version`, `build_id`, `implementation_id`,
`implementation_commit`, `build_identity_sha256`, `executable`, and
`describe`. The executable object binds its absolute path and SHA-256; the
embedded description must exactly equal both the live endpoint and the
manifest-derived contract. The worker-independent build identity hashes the
campaign schema/campaign identity, complete implementation record, and the
semantic build record excluding the two artifact hashes. This avoids a stamp
hash cycle while binding compiler/build/vcpkg/runtime provenance and the C++
language level. Binary and stamp hashes are rechecked after executing the
endpoint to close the mutation window.

Second, certified result rows now retain evidence from the exact completion
that produced the measured/validated values. The explicit common benchmark
policy uses 10 iterations, grid size 2^20, workspace 2^30 bytes, and a
logical-work cap of 2^33. Its versioned policy ID binds all four knobs, the
actual tolerance as stable binary64 bits, and the `independent-stage-caps`
rule: norm admission and Weiss factorization each receive the full independent
work cap. A row's `logical_work` is only the work reported by Weiss
factorization, never norm work or an aggregate. The 2^33 value is an explicit
API-0.3 benchmark override; it is not described as that API's default.

Successful `completion_inverse`, `validated_roundtrip`, and `full_pipeline`
samples carry the exact final measured completion evidence. `inverse_only`
truthfully carries its setup-completion evidence, while raw comparison gating
continues to ignore resource policy. Typed completion/admission failures retain
the evidence that is available without fabricating work. No completion was
added inside validation, no sample recomputes certification merely for
evidence, and all setup/timed/post-validation boundaries remain unchanged.

`StageError.code` is now serialized as nullable `error_code`; success rows use
null and failure/unsupported rows preserve the exact typed code. The manual
validator, JSON Schema, fixtures, analyzer CSVs, and C++ Glaze mapping all
carry the field, so status-code drift remains observable.

### Review RED evidence

The review tests were patched before the repair. The focused C++ build-contract
case ran 9 assertions and failed only the new version assertion: the harness
self-description reported `0.1.0` where the campaign protocol required
`0.4.0`. The corpus itself remains separately and correctly versioned
`0.1.0`.

The initial focused Python review run covered 24 cases and produced two
failures and 20 errors. The runner had no strict description/stamp parser, the
manifest rejected the newly required `cplusplus` field, and the resulting
fixture failures cascaded through resume/re-attestation tests. Those failures
were retained until the runner rejected opaque/malformed/mismatched stamps and
all schema/API/OpenMP/cutoff/C++/build-identity mismatches, including resumed
outputs. Matching contracts then passed.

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

The independent-review repair itself changed the following 13 files (the
other files above belong to the initial schema-0.4 implementation):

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

- C++: 20 test cases and 217 assertions passed.
- Schema/manual validator, runner, and analyzer: 62 tests passed.
- Historical reference normalization: 13 tests passed.
- Python compilation and JSON syntax checks passed.
- A complete three-case fixture validated as schema 0.4 with 42 timing rows.
- The runner validation command accepted the fixture, the selected dry-run
  printed exactly one declarative leaf, and the compiled harness independently
  loaded the same corpus and printed its one selected work item without writing
  a timing row.
- The compiled harness self-description reported campaign schema `0.4.0`, API
  `0.4`, C++ `202302`, the exact OpenMP compiled/routing state, and all three
  cutoffs.
- A live successful `completion_inverse` row passed the manual validator with
  `error_code=null`, `admitted=true`, Weiss factorization work 2,528, the 2^33
  work cap, the 2^30-byte workspace cap, and the final
  `weiss-v1-independent-stage-caps-...` policy identity.
- Two live compiled rows using one and four workers had the same exact policy
  and work evidence. The analyzer admitted the pair, emitted no exclusion
  reason, and produced one aggregate group. The focused negative test excludes
  the former `weiss-default-2^30` policy as `resource_policy_drift`.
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

The ordinary developer-test harness intentionally embeds the all-zero build
identity placeholder. It is suitable for unit/live-row probes but cannot pass
campaign attestation; Task 2B2's materialized builds must compile in the
manifest-derived nonzero identity and matching strict stamp.
