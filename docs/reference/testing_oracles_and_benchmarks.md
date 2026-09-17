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

The configured Python interpreter from the Nix development environment provides
the locked oracle packages used by these targets:

```bash
cmake --build out/build/unix-clang-debug --target qsp_oracle_validate
cmake --build out/build/unix-clang-debug --target qsp_oracle_regen
```

Validation regenerates in a temporary location. It compares structure, JSON
types, inputs, and metadata exactly, while computed angles, sample values, and
maximum-error values use absolute and relative tolerances of 64 binary64
epsilons. Regeneration updates the fixtures and should be reviewed as numerical
source data. Realize the locked Nix environment before running these targets.
The validation and regeneration commands themselves do not resolve or download
Python packages. Record live oracle validation separately from the offline C++
result. The inverse catalog check below remains exact.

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

### Execution host and scheduler boundary

The campaign runner is scheduler-neutral. It derives live-host and linked
OpenMP-runtime evidence through platform adapters for Darwin and Linux. Linux
performance evidence must not be claimed until the external Linux gate below
passes on the target system. One allocation owns context and manifest
materialization, seven serialized builds, joint preflight, sequential
measurement, validation, and analysis.

Before materialization, stage these inputs at stable absolute paths visible to
every process in the one active allocation:

- a clean candidate checkout at the manifest candidate commit;
- a clean detached baseline checkout at
  `37b5f974a77dceefb53f5c5f60cbc1fef13e21a3`;
- the read-only qsvt-paper snapshot and canonical untracked corpus;
- one pinned compiler pair and OpenMP runtime;
- ordered operator-provided or Nix dependency prefixes and a complete list of
  transitive headers, libraries, and metadata consumed by the harness;
- one Python 3.12 or newer interpreter exposed as `python3` at a stable
  absolute path; and
- one operator-controlled CMake and Ninja pair that remains stable on `PATH`
  for the complete allocation.

CMake, Ninja, and Python executable paths and versions are report metadata,
not manifest or build-stamp attestations. Record them through the launcher
below before the pilot and do not change `PATH` afterward. Every `python3`
command below must resolve to that same recorded interpreter.

The runner rejects inherited `OMP_*`, `KMP_*`, `GOMP_*`, `LD_*`, `DYLD_*`, and
all `CMAKE_*` variables, including compiler and linker launchers. It also
rejects `CCC_*`, `CLANG_*`, and `GCC_*` compiler-driver controls, plus compiler,
binutils, compiler/package search,
include/library search, SDK, and deployment-target
injection variables. Do not export thread or affinity variables in a scheduler
script; the runner derives `OMP_NUM_THREADS` from each configuration and sets
`OMP_DYNAMIC=FALSE`. Stage the toolchain and runtime so neither
`LD_LIBRARY_PATH` nor `DYLD_LIBRARY_PATH` is needed; the exact linked OpenMP
library path, version, and hash are attested instead.

For Slurm, use one task with at least 11 allocated cores and scheduler-level
binding. Account, partition, memory, walltime, module, reservation, and local
scratch directives are site-specific and belong in the dated report:

```bash
#!/usr/bin/env bash
#SBATCH --job-name=qsp-0.4-nlft
#SBATCH --nodes=1
#SBATCH --ntasks=1
#SBATCH --cpus-per-task=11
#SBATCH --exclusive
#SBATCH --output=/path/to/logs/qsp-0.4-nlft-%j.log

set -euo pipefail
cd /clean/candidate

while IFS= read -r campaign_variable; do
  case "${campaign_variable}" in
    OMP_*|KMP_*|GOMP_*|LD_*|DYLD_*) unset "${campaign_variable}" ;;
  esac
done < <(compgen -v)

unset AR CC CXX LD NM RANLIB STRIP
unset CFLAGS CXXFLAGS CPPFLAGS LDFLAGS CPATH CPLUS_INCLUDE_PATH
unset C_INCLUDE_PATH OBJC_INCLUDE_PATH LIBRARY_PATH
unset CMAKE_PREFIX_PATH CMAKE_TOOLCHAIN_FILE COMPILER_PATH GCC_EXEC_PREFIX
unset PKG_CONFIG_LIBDIR PKG_CONFIG_PATH PKG_CONFIG_SYSROOT_DIR
unset SDKROOT MACOSX_DEPLOYMENT_TARGET

campaign_step() {
  srun --ntasks=1 --cpus-per-task=11 --cpu-bind=cores "$@"
}

# Run context/evidence derivation, builds, preflight, runs, validation, and
# analysis through campaign_step, in order, within this one allocation.
# Post-validation artifact mkdir/cp commands are exempt.
```

On another scheduler, replace only `campaign_step` with the site's equivalent
single-task, 11-core bound launcher. On a workstation, define it as
`campaign_step() { "$@"; }`. Keeping the same launcher for context, builds,
preflight, and runs ensures Linux affinity inspection sees the same
allocation-visible logical-core count, at least 11, at every reattestation.
The manifest does not attest CPU IDs, and generic `--cpu-bind=cores` need not
select identical IDs for separate steps; use and record a site-specific
explicit mask if that stronger binding is required.

Record the operator-controlled build tools now:

```bash
campaign_step sh -c 'command -v cmake'
campaign_step cmake --version
campaign_step sh -c 'command -v ninja'
campaign_step ninja --version
campaign_step sh -c 'command -v python3'
campaign_step python3 --version
```

Use a homogeneous node and a POSIX filesystem that supports same-directory
atomic replacement and directory `fsync`. Keep every source, build, install,
stamp, index, corpus, and result path available and unchanged until the final
campaign validates. The runner does not estimate memory or walltime; use an
external pilot to size those scheduler requests, keep it outside the canonical
campaign JSONL, and record the resulting resource choice.

Before deriving evidence, use a separate, untimed pilot directory to discover
the compiler's complete effective semantic flag sequence. Configure it with
the intended base Release flags and otherwise the same candidate-off settings
as the campaign:

```bash
campaign_step cmake \
  -S /clean/candidate \
  -B /pilot/candidate-openmp-off \
  -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_LIBDIR=lib \
  -DCMAKE_C_COMPILER=/absolute/toolchain/bin/cc \
  -DCMAKE_CXX_COMPILER=/absolute/toolchain/bin/c++ \
  '-DCMAKE_PREFIX_PATH=/absolute/eigen;/absolute/boost;/absolute/fmt;/absolute/other-prefixes' \
  -DCMAKE_FIND_PACKAGE_PREFER_CONFIG=ON \
  -Dquest_qsvt_FETCH_DEPS=OFF \
  -DQUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256=0000000000000000000000000000000000000000000000000000000000000000 \
  -DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=TRUE \
  -DCMAKE_DISABLE_FIND_PACKAGE_MPI=TRUE \
  -DCMAKE_CXX_SCAN_FOR_MODULES=OFF \
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON \
  -DBUILD_TESTING=ON \
  -Dquest_qsvt_ENABLE_QUEST=OFF \
  -Dquest_qsvt_ENABLE_DOCS=OFF \
  -Dquest_qsvt_ENABLE_IO_TESTS=OFF \
  -Dquest_qsvt_ENABLE_BENCHMARKS=OFF \
  -Dquest_qsvt_ENABLE_MPI_TESTS=OFF \
  -Dquest_qsvt_ENABLE_IPO=OFF \
  -Dquest_qsvt_ENABLE_CACHE=OFF \
  '-DCMAKE_C_FLAGS_RELEASE=-O3 -DNDEBUG' \
  '-DCMAKE_CXX_FLAGS_RELEASE=-O3 -DNDEBUG'

campaign_step cmake \
  --build /pilot/candidate-openmp-off \
  --target nlft_bench_harness \
  --parallel 1
```

Inspect the one harness compilation after repository code has expanded any
admitted response file:

```bash
campaign_step python3 - /pilot/candidate-openmp-off <<'PY'
from pathlib import Path
import sys

sys.path.insert(0, "/clean/candidate/test/qsp_tools/benchmarks")
import run_nlft_openmp_campaign as campaign

arguments, _ = campaign._harness_compile_argv(Path(sys.argv[1]))
for argument in arguments:
    print(repr(argument))
PY
```

This is a maintainer audit of a repository-private helper, not installed API.
From that output, record every non-OpenMP semantic argument in its observed
order for repeated `--release-flag` options. The list includes the injected
optimization and `NDEBUG` flags plus every observed standard, visibility,
strict-rounding, architecture, target, sysroot, standard-library, and other
`-f*` or `-m*` semantic option. Exclude include paths, warnings, dependency
file options, source/output arguments, and the OpenMP flag group. Do not infer
this list from the two injected flags, and never reuse the pilot build as an
evidence build.

Now derive the provenance context from the live allocation. Replace the two
shown semantic placeholders with the complete pilot-derived list, repeating
`--release-flag` once per argument. Every path is absolute, every repeated
flag is one exact compiler argument, and the output is published atomically:

```bash
campaign_step python3 \
  test/qsp_tools/benchmarks/run_nlft_openmp_campaign.py context \
  --campaign-id nlft-openmp-YYYY-MM-DD \
  --candidate-source /clean/candidate \
  --c-compiler /absolute/toolchain/bin/cc \
  --cxx-compiler /absolute/toolchain/bin/c++ \
  --dependency-prefix dependency_0=/absolute/eigen \
  --dependency-prefix dependency_1=/absolute/boost \
  --dependency-identity dependency_0=header:include/Eigen/Core \
  --dependency-identity dependency_1=header:include/boost/hana.hpp \
  --dependency-identity dependency_1=header:include/boost/mp11.hpp \
  --toolchain-env 'NIX_CFLAGS_COMPILE=<exact captured value, when required>' \
  --toolchain-env 'NIX_LDFLAGS=<exact captured value, when required>' \
  --openmp-runtime /absolute/runtime/libgomp.so.1 \
  --configure-release-flag=-O3 \
  --configure-release-flag=-DNDEBUG \
  --release-flag='<first pilot-derived semantic argument>' \
  --release-flag='<second pilot-derived semantic argument; repeat as needed>' \
  --output /evidence/provenance-context.json
```

Repeat `--dependency-prefix` for every distinct prefix and
`--dependency-identity` for every transitive header, static or dynamic linked
library, and dependency metadata file. Include compiler and system headers as
dependency identities or explicit compiler-support files unless they are
project files inside the recorded source/build/install roots. The two Boost
header entries above are abbreviated examples, not a complete campaign
identity.

The helper verifies the clean candidate commit and records live host,
allocation-visible logical-core count, compiler identity, full OpenMP runtime
identity (name, version, absolute path, and SHA-256), every declared
dependency file, and compiler wrapper provenance. Nix wrapper support files,
the underlying compiler, and required `NIX_*` compiler variables are captured
explicitly and rehashed. The helper validates context schema 0.2.0 and
publishes it atomically. Context schema 0.2.0 and campaign manifest/row schema
0.4.0 are separate intentional contracts. Keep the reviewed configured and
effective flag lists identical for all seven evidence builds. Capture every
active Nix wrapper control by its exact name, including target-suffixed forms
such as `NIX_CFLAGS_COMPILE_arm64_apple_darwin`; any inherited undeclared
`NIX_*` variable is rejected.

Materialize the schema-0.4.0 manifest from the complete corpus and that
reviewed context:

```bash
campaign_step python3 \
  test/qsp_tools/benchmarks/run_nlft_openmp_campaign.py materialize \
  --corpus /inputs/qsvt-paper/data/benchmarks/nlft/20260302T151100Z/corpus_full.json \
  --corpus-record-path data/benchmarks/nlft/20260302T151100Z/corpus_full.json \
  --context /evidence/provenance-context.json \
  --method-source /clean/candidate/test/qsp_tools \
  --qsvt-paper-repository /inputs/qsvt-paper \
  --output /evidence/manifest.json
```

`--corpus` names the absolute live input, `--corpus-record-path` records its
canonical path relative to the read-only qsvt-paper repository, and
`--qsvt-paper-repository` identifies that repository snapshot. The snapshot
must be at the pinned HEAD with exactly the canonical corpus untracked; any
modified tracked file or additional untracked file is rejected.

The provenance context contains exactly `schema_version`, `campaign_id`,
`candidate_commit`, `openmp_runtime`, `host`, `compiler`, `build_common`,
`timing_scopes`, and `tolerances`. `compiler` records the absolute C and C++
executables. `build_common` records the generator, Release flags, ordered
dependency prefixes, canonical dependency-file identity, compiler wrappers,
underlying compilers, wrapper configuration/support files, and captured
compiler environment. Build-stamp creation and every resume rehash these
records and rejects any non-project header reported by Ninja, library named by
the link command, or non-system dynamic library reported by the platform loader
that is absent from the dependency/toolchain identity lists.

Build the baseline adapter first, against an exact installation of the
detached baseline while continuing to use the hash-pinned candidate harness
method:

```bash
campaign_step python3 \
  test/qsp_tools/benchmarks/run_nlft_openmp_campaign.py configure \
  --manifest /evidence/manifest.json \
  --configuration baseline \
  --implementation-source /clean/detached-baseline \
  --method-source /clean/candidate/test/qsp_tools \
  --build-dir /build/baseline-adapter \
  --adapter-source /build/baseline-adapter-template \
  --baseline-install-prefix /exact/baseline-install \
  --build-stamp /evidence/build-stamps/baseline.json
```

The baseline checkout remains pristine. The runner copies only Git-tracked
files to a fresh materialized tree, verifies the complete inventory, and
replaces only `cmake/CPM.cmake` with the candidate-owned, hash-recorded offline
stub. That stub forbids downloads and supplies package redirects for the four
historical header-only Boost component configs through `Boost::headers`.
The adapter resolves operator-provided autodiff before the historical package
and uses a real build-tree proxy directory containing only an `autodiff`
symlink to force that external header root ahead of the bundled historical
install. The same explicit include contract applies to the candidate harness;
normalization verifies the proxy inventory and symlink target, retains its
dependency-root identity, and Ninja dependency evidence proves the consumed
headers match the attested external package.
Preflight and resume recheck the patch hash and prove that no production file
besides `cmake/CPM.cmake` changed.

Then build all six candidate configurations in manifest order. This shell
function expands to the exact frozen `configure` arguments and each call
returns before the next begins:

```bash
configure_candidate() {
  local configuration="$1"
  local build_name="$2"
  campaign_step python3 \
    test/qsp_tools/benchmarks/run_nlft_openmp_campaign.py configure \
    --manifest /evidence/manifest.json \
    --configuration "${configuration}" \
    --implementation-source /clean/candidate \
    --method-source /clean/candidate/test/qsp_tools \
    --build-dir "/build/${build_name}" \
    --build-stamp "/evidence/build-stamps/${configuration}.json"
}

configure_candidate candidate_openmp_off candidate-openmp-off
configure_candidate candidate_openmp_1 candidate-openmp-1
configure_candidate candidate_openmp_2 candidate-openmp-2
configure_candidate candidate_openmp_4 candidate-openmp-4
configure_candidate candidate_openmp_8 candidate-openmp-8
configure_candidate candidate_openmp_11 candidate-openmp-11
```

The `configure` operation materializes the standalone adapter when required,
then runs the manifest-derived CMake commands serially. Candidate dry-run
prints its configure and harness-build commands; baseline dry-run prints the
source configure/install and adapter configure/build commands. `--dry-run`
does not create a tree or publish the required stamp.

Every real configuration publishes a distinct build stamp. Build all seven
configurations serially in manifest order, using fresh build directories and,
for the baseline, fresh source-build, install, and adapter directories. Do not
reuse or repair a partial baseline tree as campaign evidence.

After all seven stamps exist, run the joint preflight once. Preflight reattests
every live compiler, dependency, package, executable, compile command, link
command, runtime, and build description; it then publishes one immutable
compile-contract index only if all seven normalized compile/link contracts
match. All five OpenMP-enabled stamps must report the same full runtime
identity recorded by the context and manifest. The seven build trees, stamps,
baseline installation, and index must remain available and unchanged
throughout measurement and resume.

```bash
campaign_step python3 \
  test/qsp_tools/benchmarks/run_nlft_openmp_campaign.py preflight \
  --manifest /evidence/manifest.json \
  --stamp baseline=/evidence/build-stamps/baseline.json \
  --stamp candidate_openmp_off=/evidence/build-stamps/candidate_openmp_off.json \
  --stamp candidate_openmp_1=/evidence/build-stamps/candidate_openmp_1.json \
  --stamp candidate_openmp_2=/evidence/build-stamps/candidate_openmp_2.json \
  --stamp candidate_openmp_4=/evidence/build-stamps/candidate_openmp_4.json \
  --stamp candidate_openmp_8=/evidence/build-stamps/candidate_openmp_8.json \
  --stamp candidate_openmp_11=/evidence/build-stamps/candidate_openmp_11.json \
  --build-dir baseline=/build/baseline-adapter \
  --build-dir candidate_openmp_off=/build/candidate-openmp-off \
  --build-dir candidate_openmp_1=/build/candidate-openmp-1 \
  --build-dir candidate_openmp_2=/build/candidate-openmp-2 \
  --build-dir candidate_openmp_4=/build/candidate-openmp-4 \
  --build-dir candidate_openmp_8=/build/candidate-openmp-8 \
  --build-dir candidate_openmp_11=/build/candidate-openmp-11 \
  --baseline-install-prefix /exact/baseline-install \
  --output /evidence/compile-contract-index.json
```

Run all seven configurations sequentially into the same JSONL, omitting
`--case-id` and `--scope` to select all 62 cases and all four scopes. Continue
using the same `campaign_step` launcher so runner arguments and CPU binding do
not change.

The baseline form binds the installed 0.3 package and remains first in manifest
order:

```bash
campaign_step python3 \
  test/qsp_tools/benchmarks/run_nlft_openmp_campaign.py run \
  --manifest /evidence/manifest.json \
  --configuration baseline \
  --implementation-source /clean/detached-baseline \
  --method-source /clean/candidate/test/qsp_tools \
  --harness /build/baseline-adapter/nlft_bench_harness_0_3 \
  --build-dir /build/baseline-adapter \
  --baseline-install-prefix /exact/baseline-install \
  --build-stamp /evidence/build-stamps/baseline.json \
  --compile-contract-index /evidence/compile-contract-index.json \
  --output /evidence/raw_samples.jsonl
```

Then invoke every candidate route, still one process at a time:

```bash
run_candidate() {
  local configuration="$1"
  local build_name="$2"
  campaign_step python3 \
    test/qsp_tools/benchmarks/run_nlft_openmp_campaign.py run \
    --manifest /evidence/manifest.json \
    --configuration "${configuration}" \
    --implementation-source /clean/candidate \
    --method-source /clean/candidate/test/qsp_tools \
    --harness "/build/${build_name}/test/qsp_tools/nlft_bench_harness" \
    --build-dir "/build/${build_name}" \
    --build-stamp "/evidence/build-stamps/${configuration}.json" \
    --compile-contract-index /evidence/compile-contract-index.json \
    --output /evidence/raw_samples.jsonl
}

run_candidate candidate_openmp_off candidate-openmp-off
run_candidate candidate_openmp_1 candidate-openmp-1
run_candidate candidate_openmp_2 candidate-openmp-2
run_candidate candidate_openmp_4 candidate-openmp-4
run_candidate candidate_openmp_8 candidate-openmp-8
run_candidate candidate_openmp_11 candidate-openmp-11
```

For the external smoke gate, append `--dry-run` to the runner arguments in
each of those seven invocations. It validates and launches the harness plan
without writing a schema row. Optional `--case-id` and `--scope` narrow a
focused diagnostic but are omitted from the canonical campaign.

Run those configurations sequentially in manifest order. They may share one
JSONL only because there is exactly one writer. The atomic per-row publication
protects completed rows from interruption but is not a multi-writer lock;
concurrent commands, scheduler job arrays, and overlapping case/scope shards
can lose an update and are unsupported.

To resume after a harness failure while the same allocation remains active,
retain the manifest, all seven builds and stamps, the preflight index, and the
partial JSONL, then reissue the identical `run` command. The runner validates
existing rows and their build-stamp identity, skips completed keys, and
continues in canonical case/scope order. It fails closed rather than repairing
an invalid JSONL or accepting a changed build. Allocation identity is not
attested, so timeout, preemption, requeue, or any other allocation loss
invalidates the partial campaign as canonical evidence. Start again with a
fresh context, manifest, seven builds and stamps, preflight index, and empty
JSONL even if the scheduler returns the same physical node.

Raw rows use schema 0.4.0 and retain all five samples, their median and unscaled
median absolute deviation (MAD), correctness metrics, route/status, and any
error stage. Validate a complete campaign before analysis:

```bash
campaign_step python3 \
  test/qsp_tools/benchmarks/validate_nlft_openmp_campaign.py \
  --manifest /evidence/manifest.json \
  --compile-contract-index /evidence/compile-contract-index.json \
  --input /evidence/raw_samples.jsonl

campaign_step python3 \
  test/qsp_tools/benchmarks/analyze_nlft_openmp_campaign.py \
  --manifest /evidence/manifest.json \
  --compile-contract-index /evidence/compile-contract-index.json \
  --input /evidence/raw_samples.jsonl \
  --output-dir /evidence/analysis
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
`manifest.json`, the seven build stamps, the compile-contract index,
normalized historical input at
`test/qsp_tools/benchmarks/references/nlft_historical_references.jsonl`, the
four files under `analysis/`, and a dated Markdown report under
`docs/development/performance/`. Do not commit the external 235 MB corpus.
Until the campaign and report are complete, this page specifies methodology
rather than claiming a result.

Use one dated evidence directory containing `manifest.json`,
`raw_samples.jsonl`, `compile-contract-index.json`,
`build-stamps/<configuration>.json`, and
`analysis/{per_case.csv,aggregate.csv,route_changes.csv,summary.json}`.
Keep the dated report beside that directory. Exclude source and build trees,
the baseline installation, qsvt-paper, and the external corpus.

After validation and analysis, collect only those immutable outputs:

```bash
artifact_root=docs/development/performance/YYYY-MM-DD-qsp-0.4
mkdir -p "${artifact_root}/build-stamps" "${artifact_root}/analysis"
cp /evidence/manifest.json "${artifact_root}/manifest.json"
cp /evidence/raw_samples.jsonl "${artifact_root}/raw_samples.jsonl"
cp /evidence/compile-contract-index.json \
  "${artifact_root}/compile-contract-index.json"
cp /evidence/build-stamps/*.json "${artifact_root}/build-stamps/"
cp /evidence/analysis/per_case.csv /evidence/analysis/aggregate.csv \
  /evidence/analysis/route_changes.csv /evidence/analysis/summary.json \
  "${artifact_root}/analysis/"
```

Write the corresponding dated report at
`docs/development/performance/YYYY-MM-DD-qsp-0.4.md`, and keep the normalized
historical rows at their repository path rather than duplicating them in the
dated directory.

The dated report must record the execution environment and exact commands;
medians and normalized MAD, paired target/reference ratios with 95% bootstrap
intervals, and OpenMP speedup, scaling efficiency, and crossover; all
correctness comparisons; and the limitations of the historical reference.
It must give an evidence-backed explanation or an explicit unresolved
disposition for every `slowdown_flag`, every algorithmic-route
(`execution_route.phases`) change, and every status, error-stage, or exact
correctness-metric change. An unresolved item must name the missing evidence
or follow-up needed; it must not be omitted or silently waived.

### External Linux smoke gate

Linux support requires evidence from an external homogeneous Linux
allocation before any timed campaign begins:

1. Run the campaign runner, validator, and analyzer Python unit suites on that
   host.
2. Derive and validate the context and complete manifest from clean, pinned
   inputs on that allocation.
3. Configure all seven routes serially in fresh directories and publish all
   seven stamps.
4. Publish the joint compile-contract index from those live builds.
5. Execute `run --dry-run` sequentially for all seven configurations under the
   documented CPU allocation and binding; no raw timing row may be written.
6. Record the distribution and kernel, CPU/allocation, compiler and runtime,
   dependency prefixes and identity hashes, compiler-wrapper inputs,
   CMake/Ninja/Python paths and versions, scheduler
   directives, exact commands, and exit codes.

The first gate step is:

```bash
campaign_step python3 test/qsp_tools/benchmarks/test_campaign_runner.py
campaign_step python3 test/qsp_tools/benchmarks/test_campaign_validation.py
campaign_step python3 test/qsp_tools/benchmarks/test_campaign_analysis.py
campaign_step python3 test/qsp_tools/benchmarks/test_reference_normalization.py
```

Mocked Linux probes, macOS results, or successful compilation alone do not
satisfy this gate. The full 62-case timing campaign remains informational and
starts only after the gate passes.

Historical reference data have narrower uses. The repository-private
`result.gcc.xml` places Weiss setup outside its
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
