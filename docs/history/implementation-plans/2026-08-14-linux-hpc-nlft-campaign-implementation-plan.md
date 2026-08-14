# Linux HPC NLFT Campaign Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make the validated NLFT/OpenMP campaign portable to a homogeneous Linux HPC node while preserving fail-closed provenance, deterministic result publication, and the existing macOS workflow.

**Architecture:** Keep the campaign runner scheduler-neutral. Platform adapters derive host and OpenMP-runtime evidence on Darwin and Linux, while one manifest continues to bind clean sources, one compiler/dependency set, seven fresh builds and stamps, and one joint compile/link preflight. The active manual supplies a single-allocation Slurm example that runs the seven configurations sequentially into one resumable JSONL; scheduler orchestration and concurrent writers remain outside the runner.

**Tech Stack:** Python 3.12, CMake 3.28+, Ninja, C++23, OpenMP, vcpkg, JSON Schema, `unittest`, Slurm documentation examples, and the repository documentation validator.

## Global Constraints

- Keep the runner scheduler-neutral; do not import Slurm, PBS, LSF, or scheduler environment variables into production campaign code.
- Preserve the seven configurations in this order: `baseline`, `candidate_openmp_off`, `candidate_openmp_1`, `candidate_openmp_2`, `candidate_openmp_4`, `candidate_openmp_8`, and `candidate_openmp_11`.
- Configure and build all seven routes serially in fresh, distinct directories, publishing one immutable build stamp per route.
- Publish one compile-contract index only after all seven live stamps compare equal under the declared normalization.
- Run configurations sequentially into one JSONL. Do not add concurrent writers, file-lock arbitration, job arrays, or scheduler-managed result merging.
- Resume only by reissuing the identical `run` command against the existing
  validated JSONL while the same scheduler allocation remains live; allocation
  loss requires a wholly fresh campaign.
- Use one scheduler allocation with one process and at least 11 allocated CPU cores. Set thread counts only through the runner's manifest-derived `OMP_NUM_THREADS` and `OMP_DYNAMIC=FALSE` environment.
- Use scheduler-level CPU binding in the Slurm example. Do not add `OMP_PLACES`, `OMP_PROC_BIND`, `KMP_AFFINITY`, or another unrecorded runtime policy.
- Require one homogeneous host identity, compiler pair, Release flags, vcpkg state, dependency status, OpenMP runtime, and absolute shared path layout for materialization, build, preflight, execution, and resume.
- Reject inherited `OMP_*`, `KMP_*`, `GOMP_*`, every `LD_*`/`DYLD_*`
  variable, and compiler/binutils/include/library/package/toolchain overrides
  before deriving or consuming campaign evidence.
- Keep the qsvt-paper repository read-only and never commit its 235 MB corpus.
- Commit compact evidence only: manifest, raw JSONL, seven build stamps, compile-contract index, normalized historical rows, four analysis files, and a dated Markdown report.
- Do not make performance ratios or cross-host timings a CI gate.
- Do not run the full campaign while implementing portability. Require an explicit external Linux smoke gate before claiming Linux support.

---

### Task 1: Derive platform-neutral host evidence

**Files:**
- Modify: `test/qsp_tools/benchmarks/run_nlft_openmp_campaign.py:53-94`
- Modify: `test/qsp_tools/benchmarks/test_campaign_runner.py:136-164`

**Interfaces:**
- Consumes: `sys.platform`, `platform.uname()`, `platform.machine()`, `/etc/os-release`, `/proc/cpuinfo`, `os.cpu_count()`, and Linux `os.sched_getaffinity(0)` when available.
- Produces: `inspect_live_host() -> dict[str, Any]` with exactly `cpu_model`, `cpu_arch`, `logical_cores`, `os_name`, `os_version`, and `kernel_version` on Darwin and Linux.
- Produces: `_inspect_darwin_host()` and `_inspect_linux_host()` as source-private platform adapters.

- [ ] **Step 1: Add failing Linux host-inspection tests**

Add focused tests that inject Linux OS-release, CPU-model, uname, and affinity data, then require this exact record:

```python
{
    "cpu_model": "AMD EPYC 9654 96-Core Processor",
    "cpu_arch": "x86_64",
    "logical_cores": 11,
    "os_name": "Rocky Linux",
    "os_version": "9.4",
    "kernel_version": "5.14.0-427.31.1.el9_4.x86_64",
}
```

Also require malformed `/proc/cpuinfo`, missing OS-release fields, an empty affinity set, and unsupported platforms to fail with `CampaignRunError`.

- [ ] **Step 2: Run the host tests to verify RED**

Run:

```bash
python3 test/qsp_tools/benchmarks/test_campaign_runner.py \
  CampaignRunnerTests.test_linux_host_identity_uses_affinity_visible_cores \
  CampaignRunnerTests.test_linux_host_identity_rejects_incomplete_evidence
```

Expected: FAIL because the current inspector rejects every non-Darwin host.

- [ ] **Step 3: Implement the two platform adapters**

Keep the existing Darwin commands inside `_inspect_darwin_host()`. On Linux,
read the first non-empty model field from `/proc/cpuinfo`, derive distribution
name/version from `/etc/os-release`, and use
`len(os.sched_getaffinity(0))` so the manifest records the allocation-visible
CPU set.

Dispatch only `darwin` and `linux`; fail closed elsewhere.

- [ ] **Step 4: Run the host tests to verify GREEN**

Run the two focused tests from Step 2, then:

```bash
python3 test/qsp_tools/benchmarks/test_campaign_runner.py
```

Expected: the focused Linux tests and the complete campaign-runner suite pass.

- [ ] **Step 5: Commit the host adapter**

```bash
git add test/qsp_tools/benchmarks/run_nlft_openmp_campaign.py \
  test/qsp_tools/benchmarks/test_campaign_runner.py
git commit -m "bench: derive Linux campaign host evidence"
```

---

### Task 2: Generalize toolchain and qsvt-paper provenance

**Files:**
- Modify: `test/qsp_tools/benchmarks/run_nlft_openmp_campaign.py:201-306`
- Modify: `test/qsp_tools/benchmarks/campaign_validation.py:17-215`
- Modify: `test/qsp_tools/benchmarks/nlft_openmp_campaign.schema.json`
- Modify: `test/qsp_tools/benchmarks/campaign_test_fixtures.py`
- Modify: `test/qsp_tools/benchmarks/test_campaign_runner.py`
- Modify: `test/qsp_tools/benchmarks/test_campaign_validation.py`
- Modify: `test/qsp_tools/benchmarks/validate_nlft_openmp_campaign.py`
- Modify: `test/qsp_tools/benchmarks/analyze_nlft_openmp_campaign.py`
- Modify: `test/qsp_tools/nlft_bench_io.hpp`
- Modify: `test/qsp_tools/nlft_bench_campaign_tests.cpp`

**Interfaces:**
- Consumes: the active vcpkg repository, exactly one built-in or community
  triplet file, dependency manifest bundle, and qsvt-paper corpus/reference
  snapshot.
- Produces: campaign schema `0.3.0` with `vcpkg_provenance.platform_toolchain_files`, an array of `{path, sha256}` identities containing `scripts/toolchains/osx.cmake` on Darwin or `scripts/toolchains/linux.cmake` on Linux.
- Produces: a canonical qsvt-paper dirty-state contract containing only the untracked corpus; unrelated `AGENTS.md` content is neither required nor admitted as numerical evidence.

- [ ] **Step 1: Add failing Linux provenance tests**

Create a temporary vcpkg Git repository containing
`scripts/buildsystems/vcpkg.cmake`, `scripts/toolchains/linux.cmake`,
`triplets/x64-linux.cmake`, and a dependency manifest. Add a separate fixture
using `triplets/community/ppc64le-linux.cmake`. Assert that inspection accepts
exactly one built-in or community triplet, records the Linux toolchain file,
and never emits `osx_toolchain_sha256`.

Add a qsvt-paper fixture whose only untracked file is the canonical corpus and require snapshot validation to accept it. Add a second fixture with an unrelated untracked file and require rejection.

- [ ] **Step 2: Run the provenance tests to verify RED**

Run:

```bash
python3 test/qsp_tools/benchmarks/test_campaign_runner.py \
  CampaignRunnerTests.test_linux_vcpkg_provenance_binds_platform_toolchain \
  CampaignRunnerTests.test_qsvt_paper_snapshot_binds_only_the_corpus
```

Expected: FAIL because provenance requires `osx_toolchain_sha256` and the canonical snapshot requires `AGENTS.md`.

- [ ] **Step 3: Implement the schema and inspector revision**

Replace the macOS-only scalar with `platform_toolchain_files`, dispatch the
expected vcpkg platform toolchain by `sys.platform`, accept exactly one matching
built-in or community triplet, and update the strict Python validator, JSON
Schema, fixtures, validator/analyzer CLI descriptions, C++ row writer, C++
campaign tests, and every schema constant together from `0.2.0` to `0.3.0`.
Retain exact file hashes and reject an empty or multi-platform toolchain array.
Add a C++ assertion that every emitted row uses
`schema_version == "0.3.0"` and a Python assertion that manifest and row
versions must match.

Change canonical qsvt-paper status validation to require exactly the untracked corpus path and its pinned bytes/hash. Continue rejecting modified tracked references and every unrelated dirty path.

- [ ] **Step 4: Run schema and provenance tests to verify GREEN**

Run:

```bash
python3 test/qsp_tools/benchmarks/test_campaign_runner.py
python3 test/qsp_tools/benchmarks/test_campaign_validation.py
python3 test/qsp_tools/benchmarks/test_campaign_analysis.py
cmake --build out/build/clion-clang-debug \
  --target unit_tests_nlft_bench_campaign
./out/build/clion-clang-debug/test/qsp_tools/unit_tests_nlft_bench_campaign
```

Expected: all three suites pass with schema `0.3.0` and no legacy provenance spelling.

- [ ] **Step 5: Commit the provenance revision**

```bash
git add test/qsp_tools/benchmarks/run_nlft_openmp_campaign.py \
  test/qsp_tools/benchmarks/campaign_validation.py \
  test/qsp_tools/benchmarks/nlft_openmp_campaign.schema.json \
  test/qsp_tools/benchmarks/campaign_test_fixtures.py \
  test/qsp_tools/benchmarks/test_campaign_runner.py \
  test/qsp_tools/benchmarks/test_campaign_validation.py \
  test/qsp_tools/benchmarks/validate_nlft_openmp_campaign.py \
  test/qsp_tools/benchmarks/analyze_nlft_openmp_campaign.py \
  test/qsp_tools/nlft_bench_io.hpp \
  test/qsp_tools/nlft_bench_campaign_tests.cpp
git commit -m "bench: make campaign provenance platform neutral"
```

---

### Task 3: Attest ELF OpenMP builds without weakening parity

**Files:**
- Modify: `test/qsp_tools/benchmarks/run_nlft_openmp_campaign.py:646-1848`
- Modify: `test/qsp_tools/benchmarks/test_campaign_runner.py`

**Interfaces:**
- Consumes: one trusted locally built harness, Ninja's final link command, Mach-O `otool -L` output on Darwin, and ELF `ldd` output on Linux.
- Produces: `inspect_openmp_linkage(executable: Path) -> Path | None` for Darwin `libomp.dylib`, Linux LLVM `libomp.so`, and Linux GNU `libgomp.so`.
- Produces: `inspect_openmp_runtime_identity(library: Path) -> dict[str, str]`
  with stable runtime family, version derived from the linked library's
  filename, absolute resolved path, and SHA-256. The context, manifest, and
  all five enabled stamps retain that complete identity.

- [ ] **Step 1: Add failing ELF linkage and runtime tests**

Cover these Linux lines:

```text
libomp.so.5 => /usr/lib64/llvm/libomp.so.5 (0x00007f00)
libgomp.so.1 => /usr/lib64/libgomp.so.1 (0x00007f00)
```

Require exactly one OpenMP runtime, reject unresolved `not found` entries and simultaneous libomp/libgomp linkage, and preserve `None` for an OpenMP-off executable.

Add GNU and Clang Linux compile/link fixtures. Require normalized contracts to remove only the declared OpenMP runtime difference and reject any additional enabled-only support library or flag.

- [ ] **Step 2: Run the linkage tests to verify RED**

Run:

```bash
python3 test/qsp_tools/benchmarks/test_campaign_runner.py \
  CampaignRunnerTests.test_linux_linkage_identifies_libomp_and_libgomp \
  CampaignRunnerTests.test_linux_linkage_rejects_ambiguous_or_missing_runtime \
  CampaignRunnerTests.test_linux_compile_link_contracts_preserve_route_parity
```

Expected: FAIL because linkage inspection currently requires Darwin and runtime identity requires a Homebrew Cellar path.

- [ ] **Step 3: Implement platform linkage inspection**

Keep `otool -L` for Darwin. On Linux, run the trusted harness through `ldd`, classify resolved absolute `libomp.so*` or `libgomp.so*` entries, and return exactly one runtime. Hash the resolved binary and derive the version from its versioned SONAME or final filename rather than a package-manager directory.

Continue requiring the Ninja generator and enforce
`cmake_generator == "Ninja"` during provenance validation. Normalize only the
exact family-matched OpenMP compile/link flag, runtime library, `pthread`, and
runtime-parent search contributions; do not hide any other compile or link
difference. Treat the bare CMake and Ninja executables as operator-controlled,
allocation-stable prerequisites whose resolved paths and versions are report
metadata rather than manifest attestations.

Pass `-DCMAKE_INSTALL_LIBDIR=lib` to baseline source installation and candidate configuration so the package location is deterministic on `lib`/`lib64` distributions.

- [ ] **Step 4: Run the linkage tests to verify GREEN**

Run the focused tests from Step 2, then the complete campaign-runner suite.

Expected: Darwin fixtures, GNU/Linux fixtures, and Clang/Linux fixtures pass; ambiguous or unresolved linkage remains rejected.

- [ ] **Step 5: Commit portable build attestation**

```bash
git add test/qsp_tools/benchmarks/run_nlft_openmp_campaign.py \
  test/qsp_tools/benchmarks/test_campaign_runner.py
git commit -m "bench: attest Linux OpenMP campaign builds"
```

---

### Task 4: Freeze the scheduler-neutral staged workflow

**Files:**
- Modify: `test/qsp_tools/benchmarks/run_nlft_openmp_campaign.py:2662-3466`
- Modify: `test/qsp_tools/benchmarks/test_campaign_runner.py`

**Interfaces:**
- Consumes: one validated manifest, seven fresh build directories, seven build-stamp destinations, one baseline install prefix, and one output JSONL.
- Produces: the frozen `materialize`, `configure`, `preflight`, and `run` CLI contract.
- Produces: one compile-contract index that embeds all seven stamp/build bindings and one resumable JSONL with at most one row per `(configuration, case_id, scope)`.

- [ ] **Step 1: Add CLI-contract tests before freezing flags**

Parse each documented command through `_parser()` and assert configure always requires a `--build-stamp` destination; preflight requires exactly the seven manifest configurations; run requires `--build-dir`, `--build-stamp`, and `--compile-contract-index`; and baseline additionally binds its install prefix.

Add a regression that starts with a valid partial JSONL, reruns the same configuration, and proves only missing keys execute. Add a negative test documenting that the shared output has no concurrent-writer contract; do not add a lock or merge implementation.

- [ ] **Step 2: Run the CLI tests to verify RED**

Run the new focused test names directly through `test_campaign_runner.py`.

Expected: any parser/runtime mismatch fails before the CLI is declared frozen.

- [ ] **Step 3: Make the parser and runtime contract identical**

Move every required argument into `argparse` rather than accepting it optionally and rejecting it later. Configure dry-run still receives `--build-stamp` but does not create it. Keep dry-run behavior explicit: candidate configure prints two commands; baseline configure prints four; run dry-run validates live evidence and writes no schema rows.

Do not add a scheduler subcommand, job-array generation, parallel configuration, or concurrent output merge.

- [ ] **Step 4: Run the campaign Python suites to verify GREEN**

```bash
python3 test/qsp_tools/benchmarks/test_campaign_runner.py
python3 test/qsp_tools/benchmarks/test_campaign_validation.py
python3 test/qsp_tools/benchmarks/test_campaign_analysis.py
python3 test/qsp_tools/benchmarks/test_reference_normalization.py
```

Expected: all campaign tooling suites pass and `--help` matches runtime requirements.

- [ ] **Step 5: Commit the frozen CLI**

```bash
git add test/qsp_tools/benchmarks/run_nlft_openmp_campaign.py \
  test/qsp_tools/benchmarks/test_campaign_runner.py
git commit -m "bench: freeze staged campaign workflow"
```

---

### Task 5: Publish the Linux HPC runbook and compact artifact contract

**Files:**
- Modify: `docs/reference/testing_oracles_and_benchmarks.md:181-338`
- Test: `test/documentation/validate_documentation.py`

**Interfaces:**
- Consumes: the frozen runner `--help`, the seven configuration IDs, scheduler-neutral workflow invariants, and the Slurm resource model.
- Produces: one active runbook from clean checkouts through materialization, seven serialized builds/stamps, joint preflight, sequential/resumable execution, validation, analysis, artifact collection, and an external Linux gate.
- Produces: one complete, tested `context` helper command before `materialize`
  that derives every host, compiler, runtime, dependency, vcpkg,
  timing-scope, and tolerance field and publishes them atomically.

- [ ] **Step 1: Capture failing documentation predicates**

Run:

```bash
rg -n 'single scheduler allocation|compile-contract index|concurrent writers|--cpus-per-task=11' \
  docs/reference/testing_oracles_and_benchmarks.md
```

Expected: no complete HPC workflow is documented.

- [ ] **Step 2: Document provenance-context generation**

Inspect the frozen top-level and subcommand help first:

```bash
python3 test/qsp_tools/benchmarks/run_nlft_openmp_campaign.py --help
python3 test/qsp_tools/benchmarks/run_nlft_openmp_campaign.py context --help
python3 test/qsp_tools/benchmarks/run_nlft_openmp_campaign.py materialize --help
```

Document the complete tested `context` helper command immediately before
`materialize`, including campaign/source/compiler/vcpkg/runtime paths,
repeated configured and effective Release flags, and the atomic output. State
which identities it derives and validates; do not tell readers to infer
values, copy a macOS context, or import a source-private function.

- [ ] **Step 3: Replace every stale command from frozen `--help`**

Document the exact final arguments for `materialize`, each candidate and baseline `configure`, the seven-stamp `preflight`, candidate and baseline `run`, full validation, and analysis. State that all builds are serialized and fresh, all runs are sequential, and reissuing the identical run command skips valid completed keys.

Document the clean-environment rejection of every inherited `OMP_*`, `KMP_*`,
`GOMP_*`, every `LD_*`/`DYLD_*`, compiler/binutils flag or path, include/library
or package-search path, SDK/deployment target, and vcpkg root/overlay variable.
Require the resolved runtime without loader-search injection, shared absolute
paths, and one writer; explicitly forbid concurrent run commands and job
arrays.

- [ ] **Step 4: Add a concrete but non-authoritative Slurm example**

Use this resource header:

```bash
#SBATCH --nodes=1
#SBATCH --ntasks=1
#SBATCH --cpus-per-task=11
#SBATCH --exclusive
```

Run every measured or dry-run harness invocation beneath
`srun --ntasks=1 --cpus-per-task=11 --cpu-bind=cores`. Explain that
site-specific account, partition, memory, walltime, and module directives are
supplied locally and must be recorded in the dated report.

- [ ] **Step 5: Document artifact collection**

Use this compact tree:

```text
docs/development/performance/YYYY-MM-DD-qsp-0.4.md
docs/development/performance/YYYY-MM-DD-qsp-0.4/manifest.json
docs/development/performance/YYYY-MM-DD-qsp-0.4/raw_samples.jsonl
docs/development/performance/YYYY-MM-DD-qsp-0.4/compile-contract-index.json
docs/development/performance/YYYY-MM-DD-qsp-0.4/build-stamps/<configuration>.json
docs/development/performance/YYYY-MM-DD-qsp-0.4/analysis/per_case.csv
docs/development/performance/YYYY-MM-DD-qsp-0.4/analysis/aggregate.csv
docs/development/performance/YYYY-MM-DD-qsp-0.4/analysis/route_changes.csv
docs/development/performance/YYYY-MM-DD-qsp-0.4/analysis/summary.json
```

Keep normalized historical rows at `test/qsp_tools/benchmarks/references/nlft_historical_references.jsonl`. Exclude the external corpus, build trees, baseline installation, and qsvt-paper repository.

- [ ] **Step 6: Run documentation verification**

```bash
python3 test/documentation/validate_documentation.py --root .
ctest --test-dir out/build/clion-clang-debug \
  -R '^documentation\.contract$' --output-on-failure
git diff --check
```

Expected: the standalone validator and configured exact-byte documentation contract pass, and the diff check is clean.

- [ ] **Step 7: Commit the active runbook**

```bash
git add docs/reference/testing_oracles_and_benchmarks.md
git commit -m "docs: add Linux HPC campaign runbook"
```

---

### Task 6: Require an external Linux smoke gate

**Files:**
- Modify: `docs/reference/testing_oracles_and_benchmarks.md`
- Evidence only: external Linux build directories, stamps, compile-contract index, and command log

**Interfaces:**
- Consumes: one clean Linux candidate checkout, one clean detached baseline, the pinned qsvt-paper snapshot, a Ninja/vcpkg Release toolchain, and an allocation exposing at least 11 CPUs.
- Produces: external evidence that all seven builds publish stamps, joint preflight succeeds for GNU or Clang, and every configuration can execute `run --dry-run` without writing benchmark rows.

- [ ] **Step 1: Run the focused Python suites on Linux**

```bash
python3 test/qsp_tools/benchmarks/test_campaign_runner.py
python3 test/qsp_tools/benchmarks/test_campaign_validation.py
python3 test/qsp_tools/benchmarks/test_campaign_analysis.py
```

Expected: all suites pass on the external Linux host.

- [ ] **Step 2: Derive the context and manifest on the allocation**

Execute the exact runbook `context` and `materialize` commands against clean,
pinned inputs visible to the allocation.

Expected: schema-0.1.0 context and schema-0.3.0 manifest validation pass, and
both documents are published atomically.

- [ ] **Step 3: Build all seven routes and publish stamps serially**

Execute the exact runbook configure commands in manifest order, never reusing a build, adapter, install, or stamp destination.

Expected: seven stamp JSON files exist and each live stamp verification succeeds.

- [ ] **Step 4: Publish the joint preflight index**

Execute the runbook `preflight` command with all seven stamp/build pairs.

Expected: the index contains exactly seven build locations and one normalized compile/link contract hash.

- [ ] **Step 5: Exercise every route without timing**

Execute each runbook `run` command with `--dry-run`, one at a time, under the same allocation and CPU binding.

Expected: every configuration validates and launches its harness dry-run, and `raw_samples.jsonl` remains absent.

- [ ] **Step 6: Record the external gate**

Record Linux distribution/kernel, CPU and allocation, compiler paths/versions, OpenMP runtime identity, vcpkg commit/triplet, CMake/Ninja versions, scheduler resource directives, all commands, and exit codes in the dated performance report.

Do not claim Linux portability from mocked unit tests or macOS evidence alone. Do not collect or publish timing ratios until this external gate passes.

- [ ] **Step 7: Run the final source checks**

```bash
python3 test/documentation/validate_documentation.py --root .
git diff --check
git status --short
```

Expected: documentation validation and the diff check pass; only intentional campaign code, tests, schema, plan, and active documentation changes are present.
