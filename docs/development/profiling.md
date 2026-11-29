# Profiling QSP and QSVT

QSP synthesis and QSVT execution are profiled as related but separate
workloads. The Caliper observer covers the QSP synthesis graph run by
`qsvt_bin`, and ends before circuit construction, QuEST preparation, projection
and execution on the state vector; a QSP `.cali` file is therefore not a profile
of a whole QSVT run.

Profiling only observes. It must not change the phase convention, the
dependencies of the graph, the executor, the floating-point environment, the
resource accounting, the decisions to terminate or the certificates, and a
profiled run needs the same evidence of correctness and the same residuals as
the corresponding run without profiling.

## Building with profiling

Caliper support is disabled by default. With
`quest_qsvt_ENABLE_CALIPER_PROFILING=OFF` CMake does not look for Caliper and
synthesis uses the `NoopObserver` variant; a QuEST-enabled `qsvt_bin` then
reports `--caliper-config` and `--profile-output` as unsupported rather than
ignoring them. To enable profiling, the Caliper package must provide the
`caliper` CMake target:

```bash
cmake --preset release -Dquest_qsvt_ENABLE_CALIPER_PROFILING=ON
cmake --build --preset release --target qsvt_bin
```

The option builds the internal `qsp_caliper_profile` observer library and adds
the instrumented path to `qsvt_driver`. Neither the observer library nor
Caliper's types are exported as part of the numerical libraries; an installed
`qsvt_bin` from such a build keeps its profiling options.

## The observer

The observer is a template argument of the graph, not a virtual interface or a
type-erased callable. The driver chooses one of these types before it submits a
graph:

```cpp
using UnprofiledQspExecution =
    ObservedQspExecution<qsp_graph::NoopObserver>;
using ProfiledQspExecution =
    ObservedQspExecution<profiling::CaliperObserver>;
```

Dispatch of graph events makes the corresponding choice at compile time:

```cpp
if constexpr (std::same_as<Observer, NoopObserver>) {
    observer(event);
} else {
    auto environment = NativeFloatingEnvironment::capture();
    observer(event);
    environment->install();
}
```

The no-op variant therefore never instantiates the Caliper code or the
handling of the floating-point environment for observers. The Remez callable
keeps its type, and the norm, Weiss, NLFT, lowering and certification stages keep
their concrete executor and numeric types; instrumentation introduces no dynamic
dispatch into any numerical step. Whether the remaining empty observer call
costs anything must be measured rather than assumed from the generated code.

## Recording a QSP graph

Pass both profiling options to a driver built with profiling:

```bash
./out/build/release/src/driver/qsvt/qsvt_bin \
  --qsp-workers 4 \
  --caliper-config event-trace \
  --profile-output profiles/cavity-classic.cali \
  solve \
  --matrix test/data/matrices/orig/cavity-pc-4x4-i10.h5 \
  --init-state plus \
  --method classic
```

The driver starts the QSP executor, then Caliper, before the first synthesis
request; it samples the HPX totals, runs the whole synthesis, including any
retries, and waits for it to finish, samples the totals again, and finally
flushes and stops Caliper. The profile is flushed even when synthesis fails, so
that it records the failing path, and the driver still reports the failure
afterwards.

## Contents of a profile

Version 1 of the schema attaches global `qsp.profile.*` metadata recording the
Caliper configuration and resolved output; the build, run, case, scope,
backend and attempt; the requested and effective numbers of workers; the MPI
rank and size; the scheduler policy and pool; and the HPX and Caliper versions.

Point events carry the following groups of attributes:

| Group | Principal attributes |
|---|---|
| Event identity | `qsp.event.schema`, `qsp.event`, `qsp.graph.id`, the stage, index and kind of node, the outcome and a correlation identifier. |
| Dependency | The stage and index of the source, whether a source is present, and a deterministic edge identifier. |
| Root and retry | Domain, instance, attempt, route, catalogue flag and index, and retry tier. |
| Execution | Requested and effective workers, and the kinds of executor and scheduler. |
| Deterministic cost | Logical work and transient-workspace weight, each with a flag stating whether it is available. |

The pairs are `qsp.task.logical_work` with `qsp.task.has_logical_work`, and
`qsp.task.transient_workspace_weight_bytes` with
`qsp.task.has_transient_workspace_weight_bytes`. A zero whose flag is true is a
genuine zero; a zero whose flag is false merely stands in for an unavailable
value. Work fixed by the plan can therefore appear on the submit, start and finish
events, whereas work derived from the result of a Remez, norm, certificate or
lowering step first appears on `task.finish`. Aggregate over a single kind of
event, normally successful `task.finish`, rather than summing over all of them.
Joins and orchestration nodes report no cost where no reliable local model
exists.

Logical work is a deterministic count from the algorithm's model or from a
certificate; it is not a count of CPU instructions, time, bytes or memory, nor
necessarily the work completed before a task failed. The transient-workspace
field is the weight with which a task is admitted against the graph's limit, not
its total allocation or retained storage.

The events are `graph.start`, `graph.finish`, `task.submit`, `task.start`,
`task.finish` and `dependency.edge`. Start and finish events of a task share a
correlation identifier, and dependency events carry the edge identifier. Tasks
skipped on purpose emit no event. The names of stages and node kinds distinguish
Remez, materialization and preparation, norm batches, Weiss work, the inverse
NLFT, fast and direct reconstruction, lowering and the construction of reports.

When a scheduled local HPX runtime provides cumulative counters of threads and
of work stealing, the profile records their values before and after, and the
difference, for

- executed threads;
- executed thread phases;
- stealing from pending and from staged work; and
- stealing to pending and to staged work.

Each value has an `.available` attribute, so an unavailable counter is
distinguished from a measured zero. The source is recorded as
`hpx.node_local_thread_manager.cumulative_totals` and the window as
`complete_joined_qsp_graph_or_retry_body`. These are HPX's public node-local
cumulative counters, sampled without resetting the runtime; they are not times,
logical work or memory, and cannot be attributed to the synthesis alone when
other work shares the runtime.

## Floating-point environment and life cycle

Caliper takes no part in the numerical computation. Each active observer
callback saves and restores the complete floating-point environment, as do the
start, flush, stop and clean-up of a profiling session around Caliper's own
calls, and the graph restores the environment again around every call of an
observer other than the no-op one. Ordinary Caliper exceptions are caught by the
observer and cannot alter a numerical result.

If the environment cannot be restored at the level of a session, an error is
returned. If it cannot be restored within an observer or in clean-up that may
not throw, the program stops, since continuing the graph in an unknown
environment would break the strict floating-point guarantees. This is in
addition to the rounding guards of interval code and the environment that each
numerical task of the graph sets.

`ProfileSession::finish()` first stops the publication of events under its
lock, attaches the scheduler window, flushes and stops Caliper's manager. It
accepts the result only if the output is a non-empty file whose size and SHA-256
digest can be read.

## Output files

A profiling configuration must write exactly one file; `stdout`, `stderr` and
configurations with several outputs are rejected. Missing parent directories are
created. The file is replaced on each run, being truncated before Caliper
starts; this is not an atomic replacement, so use a new path whenever an
interrupted run must not destroy an earlier profile.

Caliper's MPI aggregation is disabled. Under MPI a path such as `trace.cali`
becomes `trace.rank-0-of-4.cali`, `trace.rank-1-of-4.cali` and so on, whether it
was given by `--profile-output` or in the Caliper configuration, and the global
metadata also records `mpi_rank` and `mpi_size`.

After a successful flush the driver reports the resolved path, the size of the
file and its SHA-256 digest. These identify the exact bytes for comparison and
provenance; they do not authenticate the file or say anything about the
correctness of the mathematics. Profiles are treated as ordinary local
scientific output, and the checks described here are aimed at programming
errors, stale or mismatched runs, backend failures, and resource or numerical
failures.

## Measuring QSP and QSVT separately

For performance work, measure at least the following stages separately:

1. numerical admission and QSP synthesis, noting any analysis and retention
   requested;
2. construction and freezing of circuit expressions;
3. lowering, validation and resource planning;
4. preparation of native resources and caches;
5. repeated execution of the prepared circuit;
6. projection, continuation, postselection and conditioning; and
7. the whole run.

The Caliper graph covers only the first of these and should not be presented as
a measurement of the others. QSVT execution runs on QuEST's chosen CPU, MPI or
GPU backend; the profiler adds no HPX tasks around QuEST's kernels and creates no
nested parallelism.

For every comparison, record the exact revisions, the compiler and build type,
the strict floating-point flags, the CPU and NUMA placement, the number and
affinity of workers, the QuEST backend and its MPI or GPU configuration, the
problem dimensions and QSVT degree, the distribution of times, the peak memory
or modelled storage, and the corresponding evidence of correctness and
residuals. Compare builds with profiling and with the no-op observer
separately, so that the overhead of instrumentation is visible.
