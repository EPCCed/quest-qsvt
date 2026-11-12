# HPX 2.0 migration validation, 2026-11-11

This records the dependency migration in `quest-qsvt-ewh.14`. The existing
future/executor graph, concrete executor types, C++23 consumer requirement,
and caller-owned runtime are retained. Scheduling consolidation and feature
experiments belong to later release work; this audit makes no performance
claim.

Linux backend-neutral compilation, runtime tests, and installed consumers
passed at `0fb99dba01e997f7d5a226b5c4125a9953c369bf`, which includes release
integration `b82b38415245d9c4111d0682c3dbeb83546ded2c`. Matching QuEST and
documentation validation passed at
`5a332b896cbb12cdd53e5b27eb5b539e38825cca`, with the optional GCC driver
memory settings described below. This is migration evidence, not final
release qualification.

## Dependency identity

Both `flake.lock` and `devenv.lock` retain Nixpkgs revision
`4fe25e12eb9f4c744966dd3de5a05246cf098601`. The shared
[`nix/environment.nix`](../../../nix/environment.nix) selects HPX 2.0.0,
jemalloc 5.4.0, and external stdexec revision
`04de75de5807e73a229acf047c6976575e313359`. The HPX source hash is
`sha256-9ot3584DGSbT2Bqp0ejS8KyWzQn0fy1aYHcQ6TP1Bho=`; the stdexec source
hash is `sha256-uknI66hVGD6GOPSnWwXpRaWHQCMNnPKXMv+7e5HjHhs=`.

The evaluated `devenv` and flake shell `CMAKE_PREFIX_PATH` values match
exactly (20 package prefixes). HPX CMake dependency fetching, C++ modules,
and networking are disabled. HPX is a host runtime even when an independently
selected QuEST variant uses CUDA. The external stdexec headers receive HPX's
host atomic compatibility patch; the installed HPX CMake module propagates
`STDEXEC_NO_CUDA_STD_ATOMIC` to consumers. stdexec's installed license and Nix
metadata both identify Apache 2.0 with the LLVM exception.

The Linux HPX package built successfully using GCC 16.2.0 and libstdc++.
The derivation is
`cbpxfz6wy8lfd0iw224g48as0ibfsmdq-hpx-2.0.0.drv`, with output
`ay2b1mvmwiz6bq3pxzrzx39pvpf75lia-hpx-2.0.0`.
The installed configuration records the external stdexec root and jemalloc
root. Library resolution finds jemalloc 5.4.0 and GCC 16.2.0's libstdc++ with
no missing dependencies. This checks dependency resolution; it does not
measure allocation performance or prove process-wide malloc interposition.

Both project configuration and the installed package now require HPX 2.0 or
newer. The version-floor negative check rejected the previous HPX 1.11
installation. The C++23 configure probe is compile/link evidence only;
explicit runtime evidence is required separately because its startup block
is guarded by `argc == 0`.

## Project and runtime evidence

The first HPX 2 project configure exposed one source incompatibility in the
capability probe: its global `experimental` namespace alias collided with the
global namespace declared by stdexec. Renaming that local alias to
`hpx_experimental` made the existing C++23 compile/link probe pass. No public
executor type, runtime ownership rule, numerical graph, or error mapping
changed for this fix.

The following checks passed with the default pocketfft backend:

| Boundary | Evidence |
| --- | --- |
| Backend-neutral discovery | `system-debug-hpx2-core` configured with QuEST and MPI discovery disabled. No `QuEST_DIR` was present. HPX 2.0.0 and external stdexec were found. |
| Installed public headers | `public_header_checks` compiled all 89 generated translation units from the target `FILE_SET`s. |
| Numerical and graph contracts | All 208 selected CTest cases passed: `unit_tests_qsp_graph_execution`, `unit_tests_qsp_graph_execution_runtime`, `unit_tests_nlft_executor_roots`, `unit_tests_qsp_pipeline`, `unit_tests_qsp_solvers`, interval tests and the rationals header consumer, plus `documentation.contract`. |
| Scheduled runtime | The graph runtime test exercised caller-owned startup and the selected pool. NLFT tests passed with two and four workers, including deterministic results and floating-point environment restoration. Existing lifecycle, failure-selection, resource-limit and directed-rounding fixtures passed. |
| Core installed consumers | `install_tree.consumer_and_data_contract` passed: the core and aggregate consumers, two documentation examples, QSP graph consumer and FFT consumer all built and ran as standalone installed-package consumers. |
| Explicit shutdown | The installed graph consumer verified sequenced synthesis without a runtime, caller startup, scheduled public synthesis, successful shutdown and a cleared runtime pointer afterward. |

The installed consumer caches all resolved HPX and stdexec to the recorded
package outputs. The graph consumer's compile command contains
`STDEXEC_NO_CUDA_STD_ATOMIC`. Its dynamic dependencies resolve to the recorded
HPX 2.0.0, jemalloc 5.4.0 and GCC 16.2.0 libstdc++ outputs without missing
libraries. This is a consumer resolution check, not a malloc-interposition
measurement.

The first broad build was intentionally interrupted after 199 of 217 actions
to let two short independent regression probes run. Its exit status was 130;
no acceptance or performance result is attributed to that interrupted run.
The same immutable checkpoint then resumed with completed objects retained.
The resumed build, all 208 tests and installed-consumer contract exited zero.
The session evidence is archived in
`/tmp/quest-hpx2-core-validation-0fb99db.log`; the interrupted log is separate.

The first QuEST build did not complete. The kernel reported a **global OOM**
(`CONSTRAINT_NONE`), with two compiler processes using approximately 14.8 GiB
and 9.1 GiB of resident memory. The memory scope was active; this was not a
cgroup-limit OOM or evidence of memory isolation from other host applications.
The scope stopped and the outer process exited 143. The remaining heavy
driver objects were `controls.cpp` and `hadamard_driver.cpp`; the expired
process command lines prevent an exact PID-to-translation-unit attribution.
The retry used one compiler at a time, with unchanged debug/optimization
settings and unchanged memory limits. No result is attributed to the failed
attempt. Its kernel, scope and build records are archived under
`/tmp/quest-hpx2-quest-validation-oom-0fb99db.*`.

Serial compilation alone was insufficient for this host. The coordinator
stopped the retry before another OOM when host `MemAvailable` fell below
1 GiB. The single active compiler was compiling `controls.cpp`; the scope
reported a 20.7 GiB memory peak and 2 GiB swap peak. The process and its
hardened status receipt both exited 130. This proactive interruption is
separate from the earlier OOM, and its records are archived under
`/tmp/quest-hpx2-quest-validation-headroom-stop-0fb99db.*`. This led to the
bounded compiler-memory experiment below.

An isolated compile of the exact `controls.cpp` command then passed with GCC
garbage-collection parameters `ggc-min-expand=5` and `ggc-min-heapsize=32768`.
The compiler's original optimization, `-g`, C++23, and rounding options were
retained. The 321 MiB object and its dependency file were written under
`out/compiler-memory-experiments/controls-ggc-5-32768` in the validation
checkout; they were not substituted into the Ninja build. That directory also
contains the exact argument vector, compiler diagnostics, sampled memory
records, and the result receipt.

The diagnostic run exited zero. Its sampled compiler RSS peak was
14,672,960 KiB; the cgroup peak was 16,348,860,416 bytes, with 1 GiB peak swap.
The minimum observed host `MemAvailable` was 4,616,777,728 bytes, above the
3 GiB stop threshold. Cgroup maximum-limit and OOM event counters remained
zero. The initial `MemoryHigh=14G` caused sustained reclaim throttling while
GCC emitted DWARF strings to a temporary assembly file. At
`2026-11-11T21:19:28.287271Z`, the coordinator raised this experiment's
`MemoryHigh` to 16 GiB while retaining its 16 GiB maximum, 1 GiB swap maximum,
and host-memory guard. Its 1,022.5-second elapsed time is an execution record,
not a timing comparison: the pressure setting changed during the run.

Although the scratch outputs were on project disk, GCC inherited a temporary
directory under `/tmp/nix-shell.NUB6Wz`. Its assembly intermediate accounted
for over 1.3 GiB of cgroup shared memory. Subsequent pinned commands set
`TMPDIR=/var/home/erich/Projects/quest-qsvt/out/compiler-tmp` after loading the
shell environment, so their compiler intermediates also use project disk.
They retain the lower 14/16/1 GiB scope settings.

The opt-in CMake setting `quest_qsvt_REDUCE_GCC_DRIVER_MEMORY=ON` now applies
those two GCC parameters only to `controls.cpp` and `hadamard_driver.cpp`.
It defaults to `OFF` and rejects non-GCC compilers. Comparing the generated
compile commands before and after enabling it confirmed that only those two
translation units gained the two GC flags. The benchmark generator's commit,
tree, and source-inventory definitions also changed as expected for the new
checkpoint. All other compiler arguments were unchanged. The installed
consumers' commands contain neither GC flag.

The normal QuEST build then passed at `5a332b8`, without a compiler cache or
reuse of the scratch object. Both CLI binaries linked, all 112 generated
public-header translation units had compiled objects, and
`documentation_checks` plus warning-fatal `quest-qsvt-docs` passed. All five
selected CTest checks passed: the installed-consumer contract and the four
documentation checks. The installed contract built and ran five executables:
the QuEST executor consumer, its two documentation examples, the QSP graph
consumer, and the FFT consumer. The graph consumer again exercised sequenced
and scheduled synthesis with caller-owned runtime startup and shutdown.

All three standalone consumer configurations found the same HPX, stdexec,
and QuEST package roots. Dynamic resolution of the QuEST executor consumer
found QuEST 4.3.0 and GCC 16.2.0's libstdc++; the graph consumer found the
recorded HPX 2.0.0, jemalloc 5.4.0, and libstdc++ outputs. Neither had a missing
dynamic dependency.

The normal group retained `MemoryHigh=14G`, `MemoryMax=16G`, and
`MemorySwapMax=1G` throughout. Its scope peaked at 15,032,848,384 bytes with
371,740,672 bytes of swap; the minimum sampled host `MemAvailable` was
6,064,685,056 bytes. The host guard did not fire, and cgroup maximum-limit and
OOM counters remained zero. Both the command group and guard exited zero.
The normal-build monitor did not capture individual compiler RSS because
Ninja placed compiler children in separate process groups; these normal-run
figures are scope measurements, not per-compiler peaks. The complete group
took 1,889.6 seconds; this is an execution record, not a performance result.
Logs and status are archived as
`/tmp/quest-hpx2-quest-validation-5a332b8.{log,exit}`. Memory and dependency
resolution receipts are under
`out/compiler-memory-experiments/quest-validation-5a332b8` in the validation
checkout. The earlier configure-only comparison exit is archived separately;
it stopped on the expected benchmark provenance changes before compilation.

## Reproduction environment

All compilation, including configure probes and installed consumers, uses a
single shared `flock /tmp/quest-qsvt-release-build.lock`. The completed core
checks and the first two QuEST attempts used
`systemd-run --user --scope -p MemoryHigh=24G -p MemoryMax=28G
-p MemorySwapMax=2G`. Core builds used two jobs, including nested consumers.
After the observed memory failures, the coordinator lowered these ceilings to
`MemoryHigh=14G`, `MemoryMax=16G`, and `MemorySwapMax=1G`, with one compiler
and `CMAKE_BUILD_PARALLEL_LEVEL=1` for nested consumers. The subsequent
compiler-memory experiment also stops the compiler process group when host
`MemAvailable` falls below 3 GiB. No competing heavy build is allowed. These
host-protection changes do not alter optimization, debugging, or directed
rounding flags.

This host realized the pinned shell in a repository-local Nix store so Nix
dependency compilation also remained inside the memory scope. The session
wrapper `/tmp/quest-qsvt-release-hpx2-env` selects that exact shell and its
already realized Bash. The older session wrapper selects HPX 1.11 and is not
valid migration evidence. The local wrapper is a session convenience; the
committed flake and devenv definitions are the reproducible dependency source.

Portable CPU configurations explicitly set
`CMAKE_DISABLE_FIND_PACKAGE_MPI=ON` to avoid unrelated host MPICH discovery.
Core configuration additionally sets `quest_qsvt_ENABLE_QUEST=OFF` and
`CMAKE_DISABLE_FIND_PACKAGE_QuEST=ON`. Compiler and QuEST variants use distinct,
fresh build directories under `out/build/`.

Project validation used the clean detached checkout
`.worktrees/release-validation`. The coordinator's
`/tmp/quest-qsvt-validate FULL_COMMIT bash VALIDATION_SCRIPT` helper holds the
shared lock across checkout selection, configure, build and test. It rejects
dirty checkouts and candidates that do not include the current integration
tip. The core command group was:

```bash
cmake --preset system-debug -B out/build/system-debug-hpx2-core \
  -U CMAKE_PROJECT_quest_qsvt_INCLUDE \
  -Dquest_qsvt_ENABLE_QUEST=OFF \
  -DCMAKE_DISABLE_FIND_PACKAGE_QuEST=ON \
  -DCMAKE_DISABLE_FIND_PACKAGE_MPI=ON \
  -Dquest_qsvt_ENABLE_INSTALL=ON
cmake --build out/build/system-debug-hpx2-core --parallel 2 --target \
  unit_tests_qsp_graph_execution unit_tests_qsp_graph_execution_runtime \
  unit_tests_nlft_executor_roots unit_tests_qsp_pipeline unit_tests_qsp_solvers \
  unit_tests_intervals intervals_rationals_header_consumer \
  public_header_checks qsvt_analysis
ctest --test-dir out/build/system-debug-hpx2-core -j2 \
  --output-on-failure --no-tests=error --timeout 300 \
  -R '^(unittests\.(qsp_graph_execution(_runtime)?|nlft_executor_roots|qsp_pipeline|qsp_solvers|intervals)\.|intervals\.rationals_header_consumer$|documentation\.contract$)'
ctest --test-dir out/build/system-debug-hpx2-core -j2 \
  --output-on-failure --no-tests=error --timeout 1800 \
  -R '^install_tree\.consumer_and_data_contract$'
```

The group sets `CMAKE_BUILD_PARALLEL_LEVEL=2` and `OMP_NUM_THREADS=2` in the
pinned environment. Removing `CMAKE_PROJECT_quest_qsvt_INCLUDE` clears any
temporary target injection left by an earlier focused probe; it changes no
production source.

The successful QuEST group used the same pinned compiler and dependencies,
one build job, one CTest job, and `OMP_NUM_THREADS=2`. Its temporary directory
was on project disk. The equivalent configure/build/test commands are:

```bash
export CMAKE_BUILD_PARALLEL_LEVEL=1 CTEST_PARALLEL_LEVEL=1 OMP_NUM_THREADS=2
export TMPDIR="$PWD/out/compiler-tmp"
mkdir -p "$TMPDIR"
cmake --preset system-docs -B out/build/system-docs-hpx2-quest \
  -U CMAKE_PROJECT_quest_qsvt_INCLUDE \
  -DCMAKE_C_COMPILER_LAUNCHER= -DCMAKE_CXX_COMPILER_LAUNCHER= \
  -Dquest_qsvt_ENABLE_QUEST=ON \
  -DCMAKE_DISABLE_FIND_PACKAGE_MPI=ON \
  -Dquest_qsvt_ENABLE_INSTALL=ON \
  -Dquest_qsvt_REDUCE_GCC_DRIVER_MEMORY=ON
cmake --build out/build/system-docs-hpx2-quest --parallel 1 --target \
  public_header_checks documentation_checks quest-qsvt-docs \
  qsvt_bin hadamard_test_bin qsvt_quest_diagnostics qsvt_hadamard
ctest --test-dir out/build/system-docs-hpx2-quest -j1 \
  --output-on-failure --no-tests=error --timeout 1800 \
  -R '^(install_tree\.consumer_and_data_contract|documentation\..*)$'
```

Run this group under the shared build lock, the 14/16/1 GiB scope, and host
headroom monitoring described above. The empty launcher settings make the
uncached qualification explicit if a previous development configuration used
a compiler cache.

## Coverage limits

Darwin's HPX derivation was evaluated, but no macOS compilation or runtime
check was performed. GPU, MPI, multi-node, C++ modules, and other compiler or
standard-library configurations are not runtime validated by this migration.
The existing figure-rendering drift is tracked separately by
`quest-qsvt-nzx`; it is outside the dependency migration.
