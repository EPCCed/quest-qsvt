# HPX 2.0 migration research, 2026-11-11

Scope: source-based migration assessment and performance experiments for C++23
scientific simulation. No dependency, implementation, or lockfile changes and no
HPX 2.0 build or performance measurements were performed in this investigation.
Existing changes in `nix/environment.nix` and `devenv.lock` must be preserved.

## Release and current boundary

The official [v2.0.0 release](https://github.com/TheHPXProject/hpx/releases/tag/v2.0.0)
was published on **2026-10-31 at 22:46:35 UTC**, as confirmed by its GitHub API
metadata and the [tagged release notes][release]. This assessment uses that tag,
not the moving `master` branch or `latest` documentation.

The current [public executors](../../../src/qsp_tools/solvers/include/qsp_executor.hpp)
admit exactly `sequenced_executor` and `scheduler_executor<thread_pool_scheduler>`.
The [graph implementation](../../../src/qsp_tools/utils/include/detail/graph_execution.hpp)
uses futures, promises, executor-based dataflow, joins, explicit resource accounting,
and an explicitly large stack for evidence-bearing leaves. The caller owns the
runtime and pool. These are the migration boundary; adopting senders throughout
the QSP graph is a separate design change.

## Migration requirements

| Finding | Consequence for this repository |
| --- | --- |
| HPX 2.0 requires C++20, GCC 12+, Clang 16+, or Visual Studio 2022; ordinary builds require CMake 3.18+. [Release notes][release] | C++23 remains appropriate. Rebuild HPX and consumers with matching compiler/runtime settings in fresh build directories. |
| The old sender/receiver implementation is removed; NVIDIA stdexec is mandatory. With fetching disabled, HPX finds an installed Stdexec package/header tree. [Setup source][stdexec] | `nix/environment.nix` currently disables fetching and replaces HPX build inputs with Asio/Boost. Explicitly package/provide stdexec and verify the installed consumer can discover it; merely changing the HPX version is insufficient. |
| The release pins stdexec to `04de75de5807e73a229acf047c6976575e313359`; the fetch path applies compatibility patches and exports compile definitions. [CMake source][cmake] · [Setup source][stdexec] | Pin a compatible stdexec revision outside configuration-time downloads. Check which upstream patches/definitions the chosen host or CUDA/SYCL build actually requires; external dependency discovery does not run the fetch-path patches. |
| Tagged `scheduler_executor` remains copyable, declares `future_type = hpx::future<T>`, implements `async_execute` using `make_future`, and retains two-way-executor traits. The pool scheduler retains pool-pointer/launch-policy construction. [Executor][executor] · [Scheduler][scheduler] | Source inspection supports retaining the current public executor/future surface. This is not yet compile/link/runtime evidence. |
| Executor-based `dataflow` remains present and dispatches to future-backed execution. [Dataflow source][dataflow] | Preserve the existing graph initially; a sender rewrite is not a prerequisite for HPX 2.0. |
| `tag_invoke` customizations largely become member customizations; strided-loop semantics and schedule-hint access change. [Release notes][release] | No direct use of those affected customization/strided-loop APIs was found in the inspected production/test sources. Retain the capability check to catch indirect incompatibilities. |
| With optional C++20 modules enabled, internal `hpx/<module>/...` headers conflict with imported modules; use public entry headers or `hpx/modules/<module>.hpp`. Modules default OFF. [Release notes][release] | QSP graph headers already use module umbrella headers. Driver/test code still includes `hpx/runtime_local/...`; migrate those includes before claiming module compatibility. Keep modules OFF for the initial upgrade. |

Update the dependency baseline consistently in `ProjectOptions.cmake`,
`cmake/quest_qsvtConfig.cmake.in`, capability-probe diagnostics, and the active
dependency documentation. The current `find_package(HPX 1.11)` is a minimum,
not an exact pin: upstream generates `AnyNewerVersion` compatibility, so the
old spelling alone does not prove that HPX 2.0 will be rejected. [Package source][package]
Synchronize the intended dependency source across the two Nix entry points and
lockfiles without incidental upgrades of unrelated dependencies.

## Optional experiments, in suggested order

| Experiment | Released mechanism and limits |
| --- | --- |
| Measure the existing graph on 2.0 first | Scheduler changes include NUMA-aware stealing, cache-aligned per-worker data, reduced task metadata, and task-memory/lifetime fixes. These may help current code without an API rewrite, but imply no measured QuEST-QSVT speedup. [Release notes][release] |
| Batch homogeneous numerical leaves | Scheduler executors accept sized/unsized forward-range bulk shapes with distinct sentinels. Try bulk submission for genuinely independent sampling or evaluation batches; preserve ordered reductions where rounding or reproducibility needs them. [Executor source][executor] |
| Trial sender composition behind the current future boundary | The retained executor already bridges scheduler senders to futures. An isolated sender subgraph may reduce intermediate ownership/allocation work, but measure it. `make_future` turns sender errors into exceptions and **terminates on `stopped`**, so map cancellation deliberately before the boundary. [Bridge source][bridge] |
| Tune task granularity | New `task_size_chunk_size` parameters can size loop chunks using annotated body duration; `HPX_WITH_TASK_SIZE_DEFAULT_PARAMETERS` defaults OFF. Task-size annotations alone are not consumed by schedulers yet. Try this only for algorithm/bulk kernels, after measuring existing task sizes. [Release notes][release] |
| Trial stackless leaves selectively | Stackless parallel-algorithm support was added and stackless child execution was corrected. It is not a reason to replace the repository's large-stack policy wholesale: first establish leaf stack use, waiting/suspension behavior, and supported execution paths. [Upstream change](https://github.com/TheHPXProject/hpx/pull/6790) · [Release notes][release] |
| Reduce allocation cost where measured | Sender `when_all_vector` now obtains its operation-state allocator from the receiver environment; the pool scheduler's allocator query returns `std::allocator<std::byte>`. These do not automatically place QSP futures or workspaces in an arena. Evaluate allocator-aware sender joins separately from the existing bounded workspace pool. [Join source][join] · [Scheduler source][scheduler] |
| Use additional profiling only when investigating | HPX 2.0 adds unified tracing and Tracy event gating, plus local-runtime APEX support. Keep this optional alongside existing Caliper instrumentation; disabled diagnostics should remain cheap. [Release notes][release] |

P2079 `get_parallel_scheduler()` and named-pool support are available, but the
current public concept does not accept an arbitrary scheduler. Treat that as an
optional interface experiment. C++20 modules, C++26 reflection/contracts, new
concurrent containers, and distributed parcelports do not need to enter the
initial local-runtime C++23 migration. [Release notes][release]

## Acceptance evidence still needed

Run the existing C++23 [capability probe](../../../cmake/probes/hpx_graph_execution.cpp),
public-header checks, installed QSP consumer, sequenced/scheduled graph tests,
failure/cancellation/lifetime tests, and numerical/rounding fixtures on the new
dependency. The CMake probe only compiles and links; its runtime block is not run.
Keep correctness-critical domain, finite-value, ownership, runtime-lifetime,
resource-limit, and rounding checks in the fast path. Expensive certificates,
extra diagnostics, and exploratory profiling can remain explicit options.

Benchmark identical requests, compiler flags, workers/affinity, allocator, and
FFT backend, recording wall time and peak RSS with diagnostics disabled first.
Then compare optional experiments individually. Use the existing
[campaign contract](../../reference/testing_oracles_and_benchmarks.md), and report
both wins and regressions; no performance conclusion follows from this review.

[release]: https://github.com/TheHPXProject/hpx/blob/v2.0.0/docs/sphinx/releases/whats_new_2_0_0.rst
[stdexec]: https://github.com/TheHPXProject/hpx/blob/v2.0.0/cmake/HPX_SetupStdexec.cmake
[cmake]: https://github.com/TheHPXProject/hpx/blob/v2.0.0/CMakeLists.txt#L658-L670
[executor]: https://github.com/TheHPXProject/hpx/blob/v2.0.0/libs/core/executors/include/hpx/executors/scheduler_executor.hpp
[scheduler]: https://github.com/TheHPXProject/hpx/blob/v2.0.0/libs/core/executors/include/hpx/executors/thread_pool_scheduler.hpp
[dataflow]: https://github.com/TheHPXProject/hpx/blob/v2.0.0/libs/core/executors/include/hpx/executors/dataflow.hpp
[package]: https://github.com/TheHPXProject/hpx/blob/v2.0.0/cmake/HPX_GeneratePackage.cmake
[bridge]: https://github.com/TheHPXProject/hpx/blob/v2.0.0/libs/core/execution/include/hpx/execution/algorithms/make_future.hpp
[join]: https://github.com/TheHPXProject/hpx/blob/v2.0.0/libs/core/execution/include/hpx/execution/algorithms/when_all_vector.hpp
