# Task 4 — stock-HPX graph execution substrate

## Status and implementation commit

DONE. Commit `51b80d5e5f47ad8f2a79bf3223b07c36ae915c93` adds the
executor-generic QSP graph substrate using only the public API of the unmodified
stock HPX 1.11 installation. The caller owns every scheduled runtime and thread
pool. Sequenced graphs require no initialized HPX runtime.

This task does not migrate norm, Weiss, NLFT, Remez, or the solver. Those stages
consume this substrate in Tasks 5--7. The legacy QSP task runtime remains intact
until all production users have migrated.

## RED evidence

The graph target and installed header did not exist at the Task-3 checkpoint,
so the new executor, lifetime, fenv, admission, topology, and installed-consumer
tests were initially uncompilable.

A more specific concurrency RED was preserved after the first gate
implementation. A capacity-one sequenced stress with 16,384 queued continuations
recursively re-entered gate draining when each inline leaf released its lease.
The focused `[gate]` run terminated with signal 11 after 3,314 assertions. The
final single-drainer trampoline passes 16,402 assertions in the gate subset and
an independent 100,000-waiter normal-stack reproducer.

The first graph draft also had no multi-consumer representation for a move-only
node value. The fan-out regression required a pending move-only source to remain
alive for two successors and therefore could not be expressed with the original
single-consumer `hpx::future` API. The final immutable shared-future path covers
pending success, typed source failure, and exceptional source translation.

## Execution and ownership contract

`GraphContext<Executor, Observer>` accepts either HPX's sequenced executor or a
`scheduler_executor<thread_pool_scheduler>` bound to a caller-selected pool. It
decay-owns submitted callables and arguments and shares only context state. The
configure-time compile/link probe verifies the exact stock APIs used by the
implementation, including caller-owned `manage_runtime` start/stop,
`run_as_hpx_thread`, pool access, executors, `async`, `dataflow`, and `when_all`.

Single-successor values remain move-only. Explicit immutable fan-out converts a
successful value once into `shared_ptr<const T>` behind an HPX shared future;
successors receive `T const&` and retain the owner through leaf completion.
Typed and ordinary exceptional source failures preserve the original source
node. A failed dependency emits an honest `task_skip` event and never emits a
submission/start/finish lifecycle for work that did not run.

Stable graph/node IDs and block plans are independent of worker count and
completion order. Indexed joins wait for all siblings, translate exceptional
futures, scan all failures before moving any success value, and choose the
lowest stable source node.

## Floating environment and admission

Context creation captures the complete caller floating environment. Each leaf
saves the worker environment, installs the root environment, runs a
non-suspending body, restores the worker state, emits its terminal event, and
only then releases admission. Tests cover value, typed failure, exception, and
an actual one-worker scheduled pool with distinct caller and worker rounding,
exception-flag, and x86 MXCSR states.

The asynchronous weighted FIFO gate never blocks an HPX worker. Exact capacity
succeeds, overweight work fails with typed evidence, zero-weight work bypasses
a blocked positive-weight head, and a single outer drainer handles re-entrant
sequenced wakeups without recursive stack growth. A focused observer regression
requires `finish(A)` before releasing capacity that permits `start(B)`.

`GraphOptions::transient_workspace_capacity` deliberately governs only scratch
held while a leaf executes. Persistent numerical intermediates/results must be
pre-sized, owned, and budgeted by each later graph plan. This distinction avoids
misstating transient admission as a resident-memory bound.

## GREEN verification

All configurations used the installed unmodified stock HPX 1.11 prefix at
`/var/home/erich/Projects/opt/hpx-qsp-node-local-release`.

| Configuration | Graph | Scheduled runtime | Legacy task runtime | Header check |
|---|---:|---:|---:|---:|
| GCC 16.2 Debug | 16,477 assertions / 9 cases | 21 / 1 | 779 / 11 | passed |
| GCC 16.2 Release | 16,477 / 9 | 21 / 1 | 779 / 11 | passed |
| Clang 23.1 Debug | 16,477 / 9 | 21 / 1 | 779 / 11 | passed |

The Clang public-header matrix also built all 136 requested dependencies/checks.
Release compilation retained pre-existing project and optimizer diagnostics;
no warning suppression or compiler-flag change was made.

An installed GCC Debug package was configured into
`/tmp/qsp-graph-install.NeNX3P`. The independent consumer in
`test/install/qsp_graph_consumer` found the imported `quest_qsvt::qsp_utils`
and transitive `HPX::hpx`, compiled, linked, ran a no-runtime sequenced graph,
started a caller-owned two-worker runtime, ran a scheduled graph, stopped the
runtime, and returned zero.

Additional final gates:

- stock-HPX configure capability probe: passed under GCC Debug, GCC Release,
  and Clang Debug;
- project formatting dry run on every changed C++ file: passed;
- `git diff --check`: passed; and
- independent final review plus 100,000-waiter/fan-out probes: no remaining
  implementation blocker.

No private HPX patch, overlay, runtime owner, profiler dependency, proof
capability, production numerical arithmetic, or public solver API was added by
this task.
