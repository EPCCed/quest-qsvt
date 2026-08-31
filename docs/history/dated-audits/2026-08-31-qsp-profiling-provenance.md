# QSP profiling provenance, 2026-08-31

Commit `c066e4e` on the local `caliper` proof-of-concept branch explored direct
Caliper annotations across driver, IO, Remez, NLFT, and solver translation
units. It established that the graph stages were observable, but it is not the
supported 0.4 architecture.

The current design supersedes that proof of concept with:

- an unmodified stock HPX runtime owned by the caller;
- one concrete observer template parameter propagated through the unified QSP
  graph;
- a `NoopObserver` branch selected by `if constexpr`, with no Caliper or
  observer floating-environment path in that specialization;
- a separately instantiated `CaliperObserver` at the build-tree driver edge;
  and
- nullable before/after/delta samples of HPX's public node-local cumulative
  execution and stealing counters.

Caliper lifecycle code remains a private driver/tool implementation detail.
The installed numerical targets preserve static executor and numerical
dispatch, while a profiling-enabled installed `qsvt_bin` may retain the
profiling capability. Active behavior, schemas, and commands are documented in
the current manual; this page records provenance only.
