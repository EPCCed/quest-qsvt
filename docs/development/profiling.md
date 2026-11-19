# Profiling QSP and QSVT

QuEST-QSVT profiles QSP synthesis and QSVT execution as related but distinct
workloads. The current Caliper observer covers the ordered QSP synthesis graph
used by `qsvt_bin`; it stops before circuit construction, QuEST preparation,
projection, and state-vector execution. Do not interpret one QSP `.cali` file
as an end-to-end QSVT profile.

Profiling is observational. It must not change the phase convention, graph
dependencies, executor specialization, floating-point environment, resource
accounting, termination decision, or certificate. Every profiled run still
needs the same correctness and residual evidence as its unprofiled comparison.

## Configure and build

Caliper support is off by default:

```bash
cmake --preset=unix-clang-release \
  -Dquest_qsvt_ENABLE_CALIPER_PROFILING=OFF
cmake --build out/build/unix-clang-release --parallel 4
```

With this option off, CMake does not discover Caliper and ordinary QSP uses the
concrete `NoopObserver` specialization. A QuEST-enabled `qsvt_bin` still
diagnoses a supplied `--caliper-config`/`--profile-output` pair as unsupported;
it never silently ignores a profiling request.

Enable profiling only in a build whose Caliper package provides the `caliper`
CMake target:

```bash
cmake --preset=unix-clang-release \
  -Dquest_qsvt_ENABLE_CALIPER_PROFILING=ON
cmake --build out/build/unix-clang-release --parallel 4 --target \
  unit_tests_qsp_caliper_profile nlft_qsp_profile_harness qsvt_bin
```

The option builds the private `qsp_caliper_profile` observer library, the
registered `unit_tests_qsp_caliper_profile` executable, and the explicit
`nlft_qsp_profile_harness` developer target. It also adds the profiled concrete
path to `qsvt_driver`. The observer library and Caliper types are not exported
as numerical-library API. An installed `qsvt_bin` from a profiling-enabled
build retains its executable capability; the installed
`test/install/qsp_graph_consumer` fixture checks that numerical consumers see
the required QSP/HPX targets but no Caliper observer target.

Run the focused observer contract directly when required:

```bash
./out/build/unix-clang-release/test/qsp_tools/unit_tests_qsp_caliper_profile
```

## Static observer boundary

The observer is a concrete graph template argument, not a virtual interface or
an erased callable. The driver chooses one of these types before submitting a
graph:

```cpp
using UnprofiledQspExecution =
    ObservedQspExecution<qsp_graph::NoopObserver>;
using ProfiledQspExecution =
    ObservedQspExecution<profiling::CaliperObserver>;
```

Graph event dispatch makes the corresponding compile-time choice:

```cpp
if constexpr (std::same_as<Observer, NoopObserver>) {
    observer(event);
} else {
    auto environment = NativeFloatingEnvironment::capture();
    observer(event);
    environment->install();
}
```

The no-op specialization therefore does not instantiate the Caliper or
observer floating-environment branch. Remez retains its callable type; norm,
Weiss, NLFT, lowering, and certification retain their concrete executor and
numeric types. Instrumentation does not turn any numerical node into dynamic
dispatch. Performance claims about the remaining empty observer call still
require measurement rather than an assumption about generated code.

## Record a QSP graph

The small build-tree harness is the fastest structural check:

```bash
./out/build/unix-clang-release/test/qsp_tools/nlft_qsp_profile_harness \
  --caliper-config event-trace \
  --profile-output profiles/qsp-graph.cali \
  --workers 4 \
  --degree 1 \
  --run-id local-profile \
  --case-id odd-dyadic-polynomial
```

It runs one numerical `FunctionPhaseRequest`. One effective worker uses the
sequenced executor; more than one uses a caller-owned, unmodified HPX runtime
with the `local-priority-fifo` scheduler and `default` pool. The harness checks
mandatory admission, Weiss stopping, projection and inverse resource facts,
released NLFT resources, numerical phases and the absence of phase-response
analysis before reporting success. The selected Remez method retains its own
stopping contract; this does not certify the synthesized phase response.

To observe the graph selected by a real QSVT workflow, pass the paired root
options to a profiling-enabled driver:

```bash
./out/build/unix-clang-release/src/driver/qsvt/qsvt_bin \
  --qsp-workers 4 \
  --caliper-config event-trace \
  --profile-output profiles/cavity-classic.cali \
  solve \
  --matrix test/data/matrices/orig/cavity-pc-8x8-i100.h5 \
  --init-state plus \
  --method classic
```

The driver starts the selected QSP executor first, starts Caliper before the
first synthesis submission, samples HPX totals, runs and joins the complete
ordered synthesis/retry body, samples the totals again, then flushes and stops
Caliper. It flushes even when synthesis returns a typed failure, so the
artifact can retain the failing path; the driver still returns that numerical
failure after profiling finishes.

## Schema and scheduler counters

Schema version 1 attaches global `qsp.profile.*` metadata for the Caliper
configuration and resolved output, build/run/case/scope/backend/attempt,
requested and effective workers, MPI rank and size, scheduler policy and pool,
and HPX and Caliper versions.

Point events carry the following groups:

| Group | Principal attributes |
|---|---|
| Event identity | `qsp.event.schema`, `qsp.event`, `qsp.graph.id`, node stage/index/semantic, outcome, and correlation ID. |
| Dependency | source stage/index, source-present flag, and deterministic edge ID. |
| Root and retry | domain, instance, attempt, route, catalog flag/index, and retry tier. |
| Execution | requested/effective workers, executor kind, and scheduler kind. |
| Deterministic cost | logical work and transient-workspace weight, each paired with an explicit availability flag. |

The exact pairs are `qsp.task.logical_work` with
`qsp.task.has_logical_work`, and
`qsp.task.transient_workspace_weight_bytes` with
`qsp.task.has_transient_workspace_weight_bytes`. A zero whose availability
flag is true is an authoritative zero; a zero whose flag is false is only the
placeholder for an unavailable metric. Fixed-plan work can therefore appear
on submit, start, and finish events, whereas work derived from a successful
Remez, norm, certificate, or lowering result first appears on `task.finish`.
Aggregate one lifecycle class—normally successful `task.finish`—rather than
summing all lifecycle events. Joins and orchestration nodes remain unavailable
when no trustworthy node-local model exists.

Logical work is deterministic algorithm-model or certificate evidence. It is
not CPU instructions, elapsed time, bytes, RSS, or necessarily work completed
before a failed task. The transient-workspace field is the task's admission
weight against the graph gate, not its total allocation or retained storage.

The emitted event names are `graph.start`, `graph.finish`, `task.submit`,
`task.start`, `task.finish`, and `dependency.edge`. Task start/finish pairs use
the correlation ID; dependency events use the edge ID. Intentionally skipped
tasks do not emit a Caliper point. Stage and semantic names distinguish Remez,
materialization/preparation, norm batches, Weiss work, inverse NLFT, fast and
direct reconstruction, lowering, and report construction.

When a scheduled local HPX runtime exposes both cumulative-thread and stealing
counts, the session records before, after, and delta values for:

- executed threads;
- executed thread phases;
- stealing from pending and from staged work; and
- stealing to pending and to staged work.

Each value has an `.available` attribute. Unavailable counters are therefore
different from measured zeroes. The source is recorded as
`hpx.node_local_thread_manager.cumulative_totals`, and the window as
`complete_joined_qsp_graph_or_retry_body`. These are public, node-local HPX
cumulative counters sampled without resetting the runtime. They are not wall
time, logical-work evidence, memory consumption, or exclusive attribution when
unrelated work shares the runtime.

## Floating-point and lifecycle contract

Caliper is observational and does not participate in numerical computation.
Each active observer callback captures and restores the complete native
floating-point environment. Session
start, flush, stop, and cleanup do the same around Caliper lifecycle calls, and
the graph layer separately restores the environment around every non-no-op
observer dispatch. Ordinary Caliper exceptions are contained by the observer
and cannot change a numerical result.

A session-level restoration failure is returned as an explicit error. An
observer or noexcept-cleanup restoration failure is fail-stop: continuing the
graph in an unknown environment would violate the strict floating-point
contract. This does not replace the existing interval rounding guards or the
captured environment installed by numerical graph leaves.

`ProfileSession::finish()` first disables event publication under its lifecycle
lock, attaches the scheduler window, flushes, and stops the manager. It accepts
the result only when the output is a non-empty artifact whose byte count and
SHA-256 can be read.

## Artifact paths and reproducibility

A profile configuration must resolve to exactly one filesystem artifact;
`stdout`, `stderr`, and configurations selecting multiple outputs are rejected.
Missing parent directories are created. The resolved path has explicit
replace-on-run semantics: an existing file is truncated before Caliper starts.
This is ordinary local-output replacement, not crash-atomic publication; use a
distinct output path when an interrupted run must not destroy an earlier
artifact.

MPI aggregation is disabled. A multi-rank path such as `trace.cali` becomes
`trace.rank-0-of-4.cali`, `trace.rank-1-of-4.cali`, and so on, whether the path
comes from `--profile-output` or the Caliper configuration. Global metadata
also records `mpi_rank` and `mpi_size`.

After a successful flush, the harness or driver reports the resolved path,
byte count, and SHA-256. These values identify the exact measured bytes for
comparison and provenance. They do not authenticate the file, establish a
trust boundary, or prove mathematical correctness. QuEST-QSVT treats profile
files as ordinary locally produced scientific outputs; validation is aimed at
programming mistakes, stale or mismatched runs, backend failures, and resource
or numerical failures.

## Separate QSP and QSVT measurements

For performance work, retain at least these non-overlapping boundaries:

1. numerical admission and QSP synthesis, recording any separately selected
   analysis and retention;
2. circuit expression construction and freezing;
3. lowering, validation, and resource planning;
4. native-resource preparation and cache construction;
5. warm prepared-circuit execution;
6. projection, continuation, postselection, and conditioning; and
7. total end-to-end execution.

The current Caliper graph covers the first boundary. The opt-in
`circuit_benchmarks` executable separates expression construction, freeze,
cold execution, preparation, and warm prepared execution. Neither measurement
should be relabelled as the other. QSVT execution remains on QuEST's selected
CPU, MPI, or GPU backend; this profiler does not add HPX tasking around QuEST
kernels or create nested parallelism.

For every comparison record the exact revisions, compiler and build type,
strict floating-point flags, CPU/NUMA placement, worker count and affinity,
QuEST backend and MPI/GPU configuration, problem dimensions and QSVT degree,
timing distribution, peak RSS or modeled storage category, and the associated
correctness/residual evidence. Compare profiled and no-op builds separately so
instrumentation overhead is visible.

The focused commands, performance-campaign contract, and QSVT circuit
benchmarks are indexed in
[Testing, oracles, and benchmarks](../reference/testing_oracles_and_benchmarks.md).
