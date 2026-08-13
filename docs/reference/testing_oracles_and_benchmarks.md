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

When `uv` is available at configure time, CMake adds:

```bash
cmake --build out/build/unix-clang-debug --target qsp_oracle_validate
cmake --build out/build/unix-clang-debug --target qsp_oracle_regen
```

Both use `uv run --locked --extra qsp-oracles`. Validation regenerates in a
temporary location and compares committed fixtures; regeneration updates the
fixtures and should be reviewed as numerical source data. Resolving a fresh
environment may require network access because the locked oracle extra includes
external QSP tools. Record this separately from the offline C++ result.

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

## Unregistered developer programs

The tree also contains programs that may compile but are not ordinary CTest
tests:

- `nlft_bench_harness` for synthesis experiments;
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
