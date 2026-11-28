# CMake options, presets, and targets

This page is the authoritative user-facing inventory of configured boundaries.
The documentation test compares the installed target markers below with the
actual package export list and verifies that build-tree markers are absent from
that export.

## Configure options

All options use the `quest_qsvt_` prefix.

| Option | Default | Contract |
|---|---:|---|
| `ENABLE_QUEST` | `ON` | Build QuEST execution, diagnostics, Hadamard workflows, and drivers. |
| `ENABLE_INTERVALS` | `ON` | Required strict directed-rounding support; `OFF` is rejected. |
| `ENABLE_CALIPER_PROFILING` | `OFF` | Build the concrete Caliper observer and profile-enabled QSVT driver path. |
| `REDUCE_DEBUG_INFO` | `OFF` | Use minimal line-table debug info (`-g1` on GCC, `-gline-tables-only` on Clang) for tests and generated explicit-instantiation translation units in `Debug` and `RelWithDebInfo` builds. |
| `ENABLE_SPLIT_DWARF` | `OFF` | Emit split DWARF (`.dwo`) debug info (`-gsplit-dwarf`) on non-Apple GNU and Clang `Debug` and `RelWithDebInfo` builds. |
| `TEMPLATE_TEST_COMPILE_JOBS` | `4` | Maximum concurrent Ninja compile jobs in the shared template-heavy QSP pool; accepts decimal integers from `1` to `2147483647`, without leading zeros. |
| `ENABLE_BENCHMARKS` | `OFF` | Build opt-in circuit benchmarks; available only with QuEST. |
| `ENABLE_CAMPAIGN_TESTS` | `OFF` | Include the three native campaign targets and legacy NLFT benchmark fixtures in the default build and register campaign contract tests; backend neutral and defined only when the top-level test tree is enabled. |
| `ENABLE_MPI_TESTS` | `OFF` | Register the two-rank QuEST acceptance test; available only with QuEST. |
| `ENABLE_IO_TESTS` | `OFF` | Build fixture-backed HDF5, JSON, and state-vector tests; defined only when the top-level test tree is enabled. |
| `ENABLE_DOCS` | `OFF` | Add warning-fatal Doxygen generation; when the top-level test tree is enabled, also add rendered-output verification. |
| `ENABLE_INSTALL` | top level `ON` | Add package/install rules; defaults to `OFF` as a subproject. |
| `ENABLE_IPO` | `OFF` | Enable interprocedural optimization. |
| `WARNINGS_AS_ERRORS` | `OFF` | Promote project compiler warnings to errors. |
| `ENABLE_USER_LINKER` | `OFF` | Select the configured user linker. |
| `ENABLE_SANITIZER_ADDRESS` | `OFF` | Enable AddressSanitizer. |
| `ENABLE_SANITIZER_LEAK` | `OFF` | Enable LeakSanitizer. |
| `ENABLE_SANITIZER_UNDEFINED` | `OFF` | Enable UndefinedBehaviorSanitizer. |
| `ENABLE_SANITIZER_THREAD` | `OFF` | Enable ThreadSanitizer. |
| `ENABLE_SANITIZER_MEMORY` | `OFF` | Enable MemorySanitizer where supported. |
| `ENABLE_UNITY_BUILD` | `OFF` | Enable CMake unity builds. |
| `ENABLE_CLANG_TIDY` | `OFF` | Run clang-tidy through compilation. |
| `ENABLE_CPPCHECK` | `OFF` | Run cppcheck through compilation. |
| `ENABLE_COVERAGE` | `OFF` | Add coverage flags/targets. |
| `ENABLE_PCH` | `OFF` | Add the shared precompiled-header interface. |
| `ENABLE_CACHE` | `OFF` | Enable the configured compiler cache. |
| `FFT_BACKEND` | `POCKETFFT` | Select the strict Eigen FFT backend contract: `POCKETFFT` or `FFTW`. |

Sanitizers are not automatically composable; select a combination supported by
the active compiler and platform. Developer-analysis options are marked
advanced when the project is consumed as a subproject.

`quest_qsvt_REDUCE_DEBUG_INFO=ON` switches test translation units and generated
explicit-instantiation translation units to minimal line-table debug
information (`-g1` on GCC; `-gline-tables-only` on Clang and AppleClang) in
`Debug` and `RelWithDebInfo` configurations. `quest_qsvt_ENABLE_SPLIT_DWARF=ON`
adds `-gsplit-dwarf` on non-Apple GNU and Clang `Debug` and `RelWithDebInfo`
builds so debug info stays in `.dwo` sidecars instead of object archives and
linkers. Both options are opt-in developer build flags and do not propagate to
installed consumers.

`quest_qsvt_TEMPLATE_TEST_COMPILE_JOBS` controls the shared Ninja compile pool
(`quest_qsp_template_tests`) covering explicit-instantiation translation units,
heavy driver translation units, and (when tests are enabled) template-heavy QSP
test, example, and harness targets, including Remez. The default `4` bounds
concurrency in that pool while allowing multi-job builds under moderate host
memory; set `-Dquest_qsvt_TEMPLATE_TEST_COMPILE_JOBS=1` on memory-constrained
builders, or raise it when building with higher `--parallel` counts. The
overall build parallelism remains an upper bound, and this setting is not a
hard memory limit. It applies when using a Ninja generator; other generators
retain their normal scheduling. Zero, negative, fractional, malformed, and
out-of-range values fail at configuration. Compiler flags and installed
consumer targets are unaffected.

Dependencies must already be installed and discoverable. Configuration never
downloads missing packages. A stale enabled `quest_qsvt_FETCH_DEPS` is rejected
with migration guidance; use `CMAKE_PREFIX_PATH`, package-specific roots, or
the pinned Nix development environment.

`quest_qsvt_FFT_BACKEND=POCKETFFT` is the header-only default and links no FFT
library. Select `-Dquest_qsvt_FFT_BACKEND=FFTW` to use the double-, float-,
and long-double FFTW CMake packages supplied by Nix or the system operators.
The installed package exports its selected backend and corresponding public dependency, so
consumers of inline QSP templates use the same Eigen backend as the library.
Distributing a linked FFTW configuration requires compliance with FFTW's
GPL-2.0-or-later terms or a commercial FFTW licence. Selecting the optional
backend does not relicense QuEST-QSVT itself.

The backend selector controls every project `Eigen::FFT` instantiation.
PocketFFT and FFTW are not mixed within one package, and the exported
`qsvt_config` target propagates the selected Eigen definition to installed
consumers. The QSP graph supplies task parallelism; the project does not start
a nested FFT thread team. With FFTW, process-global plan lifecycle operations
are serialized and restore the submitter floating-point environment, while
prepared exclusive NLFT lanes execute without holding that lifecycle lock.

HPX 2.0 or newer is required for every configuration because its executor,
future, and dataflow types are part of the installed QSP contract. The package
configuration calls `find_dependency(HPX 2.0 CONFIG)`. HPX discovers its
required stdexec dependency; the pinned Nix package supplies it separately
and links jemalloc. QSP APIs accept the
supported concrete sequenced or scheduled executor; they do not probe OpenMP
or choose a hidden task runtime.

`quest_qsvt_ENABLE_CALIPER_PROFILING=ON` requires a Caliper package providing
the `caliper` target. It builds a private concrete observer and, when the QSVT
driver is present, the `--caliper-config`/`--profile-output` CLI path. Profiling
and `quest_qsvt_ENABLE_INSTALL=ON` are compatible: exported numerical library
targets remain the same and expose neither Caliper types nor a dynamic
instrumentation policy, while an installed `qsvt_bin` built with profiling
retains that optional executable capability.

OpenMP is still detected for the independent Pauli-decomposition path in
`qsvt_transforms`. When it is found, that exported target may carry
`OpenMP::OpenMP_CXX`; OpenMP is not the QSP scheduler.

## Presets

Checked configure presets are:

- `windows-debug` and `windows-release` for MSVC;
- `windows-clang-debug` and `windows-clang-release`;
- `unix-gcc-debug` and `unix-gcc-release`;
- `unix-clang-debug` and `unix-clang-release`;
- `unix-clang-docs`, which inherits Clang debug and enables documentation and
  fixture-backed IO tests while leaving MPI tests and benchmarks off;
- `system-debug`, `system-release`, and `system-docs`, which honor `CC`, `CXX`,
  and normal CMake discovery; and
- `nix-release`, which also honors the development shell environment.

All presets use ordinary CMake package discovery. Use a fresh build directory
when changing compiler, C++ standard library, or QuEST variant.
Build presets are supplied for Unix GCC debug/release and Unix Clang
debug/docs/release. Test presets cover the Windows and Unix configure variants,
including `test-unix-clang-docs`.

Use a separate binary directory to modify a preset's architectural options:

```bash
cmake --preset=unix-clang-debug \
  -B out/build/unix-clang-debug-core \
  -Dquest_qsvt_ENABLE_QUEST=OFF
```

## Installed package targets

The 0.x package uses `SameMinorVersion` compatibility. A 0.3 installation does
not satisfy a consumer that requests 0.4, and a 0.4 installation does not
satisfy 0.3: the deliberate QSP API migration is source-breaking and has no
deprecated aliases. A 0.4.1 installation likewise does not satisfy an exact
0.4.0 request. Within the 0.4 line, a non-`EXACT` request may accept a newer
patch release; 0.5 begins another incompatible minor line.

These targets are always exported by `find_package(quest_qsvt CONFIG)`:

<!-- documentation-target: quest_qsvt::quest_qsvt_options -->
<!-- documentation-target: quest_qsvt::quest_qsvt_warnings -->
<!-- documentation-target: quest_qsvt::qsvt_config -->
<!-- documentation-target: quest_qsvt::utilities -->
<!-- documentation-target: quest_qsvt::intervals -->
<!-- documentation-target: quest_qsvt::qsp_phase_conventions -->
<!-- documentation-target: quest_qsvt::qsp_utils -->
<!-- documentation-target: quest_qsvt::qsp_solver -->
<!-- documentation-target: quest_qsvt::circuit_core -->
<!-- documentation-target: quest_qsvt::transforms -->
<!-- documentation-target: quest_qsvt::analysis -->
<!-- documentation-target: quest_qsvt::qsvt_tools -->

The option/warning/configuration targets primarily carry transitive build
requirements. Application-facing capability targets are described in the
[C++ API guide](../guides/cpp_api.md).

A QuEST-enabled package additionally exports:

<!-- documentation-target: quest_qsvt::quest_executor -->
<!-- documentation-target: quest_qsvt::quest_diagnostics -->
<!-- documentation-target: quest_qsvt::hadamard -->

It also installs the following programs:

<!-- documentation-executable: qsvt_bin -->
<!-- documentation-executable: hadamard_test_bin -->

`quest_qsvt_WITH_QUEST` records which package form was installed. The package
configuration finds QuEST only for the QuEST-enabled form. Both forms carry
their other public dependencies through imported targets; consumers should not
reconstruct link lines manually.

## Build-tree integration targets

The following aliases support drivers, repository tests, and in-tree tools but
are not installed package targets:

<!-- documentation-build-target: quest_qsvt::qsp_tools -->
<!-- documentation-build-target: quest_qsvt::io_manager -->
<!-- documentation-build-target: quest_qsvt::block_encoding_io -->
<!-- documentation-build-target: quest_qsvt::json_reader -->
<!-- documentation-build-target: quest_qsvt::matrix_reader -->
<!-- documentation-build-target: quest_qsvt::state_vector_io -->

QuEST-enabled builds also contain these driver seams:

<!-- documentation-build-target: quest_qsvt::convert -->
<!-- documentation-build-target: quest_qsvt::cli_driver -->
<!-- documentation-build-target: quest_qsvt::qsvt_driver -->
<!-- documentation-build-target: quest_qsvt::hadamard_driver -->

Do not advertise or consume those targets from an installed application. Their
headers, dependency closure, and source compatibility are repository-internal.

## Useful build targets and availability

The repository test subtree is added only for a top-level configure with
`BUILD_TESTING=ON`. Consequently every test, test-side example, and oracle
target below has that baseline unless the availability column says otherwise.

| Target | Purpose | Additional availability |
|---|---|---|
| `unit_tests_qsvt` | Aggregate build target for QSVT transform tests; it is not a CTest test. | `ENABLE_QUEST=ON`. |
| `unit_tests_compat` | Aggregate build target for transform and QSP solver tests. | `ENABLE_QUEST=ON`. |
| `unit_tests_qsp_pipeline` | Aggregate build target for the QSP pipeline test groups and `unit_tests_qsp_admission_work`; it has no executable of its own. | No additional option; backend neutral. |
| `public_header_checks` | Compile configured public headers in isolation. | No additional option. |
| `unit_tests_approximation_integration` | Check explicit cross-method retry, native candidate types, and retained ownership under both executors. | No additional option; backend neutral. |
| `unit_tests_approximation_interpolation` | Check installed FFT strategies, bounded search, resources, rounding, and synthesis admission under both executors. | No additional option; backend neutral. |
| `interpolation_actual_output` | Export eight actual installed-API coefficient arrays for independent numerical checks. | Explicit target (`EXCLUDE_FROM_ALL`); backend neutral, no timing or RSS collection. |
| `unit_tests_approximation_constrained` | Check installed constrained strategies, bounded search, retention, resources, rounding and synthesis admission under both executors. | No additional option; backend neutral. |
| `constrained_actual_output` | Export twelve representative installed-strategy coefficient arrays for the independent Wolfram worksheet. | Explicit target (`EXCLUDE_FROM_ALL`); backend neutral, no timing or RSS collection. |
| IO test binaries and fixtures | Exercise HDF5 matrix, JSON, and state-vector readers. | `ENABLE_IO_TESTS=ON`. |
| `documentation_example_circuit_core` | Compile the exact circuit guide example. | No additional option. |
| `documentation_example_qsp_synthesis` | Compile the exact synthesis guide example. | No additional option. |
| `documentation_example_qsp_tolerance_search` | Compile the exact tolerance-search guide example. | No additional option. |
| `documentation_example_qsp_analytic_filters` | Compile the exact analytic-filter construction and synthesis example. | No additional option. |
| `documentation_example_qsp_reciprocals` | Compile the exact physical-reciprocal construction and synthesis example. | No additional option. |
| `documentation_example_quest_executor` | Compile the exact QuEST guide example. | `ENABLE_QUEST=ON`. |
| `qsp_oracle_validate` / `qsp_oracle_regen` | Validate or regenerate external QSP fixtures. | The configured `Python3_EXECUTABLE` and installed oracle dependencies. |
| `pennylane_inverse_catalog_validate` / `pennylane_inverse_catalog_regen` | Check or regenerate the compiled inverse catalog. | No additional option; execution uses HDF5 command-line tools when both are found, otherwise the configured Python runner. Validation compares the full file set and content after formatting both committed and regenerated C++ with the same platform `clang-format` and repository style. Committed files are not modified, and cosmetic differences between formatter versions do not fail the check. |
| `quest-qsvt-docs` | Generate warning-fatal Doxygen output. | `ENABLE_DOCS=ON`; unlike test-side targets, it does not require `BUILD_TESTING` or a top-level configure. |
| `documentation_doxygen_output_checks` | Check rendered Doxygen contracts. | `ENABLE_DOCS=ON`. |
| `documentation_checks` | Run active Markdown contracts and, with docs enabled, rendered-output checks. | Rendered-output dependency only with `ENABLE_DOCS=ON`. |
| `quest_executor_mpi_test` and `unittests.quest_executor.mpi.two_rank` | Build and register the two-rank acceptance test. | `ENABLE_QUEST=ON`, `ENABLE_MPI_TESTS=ON`, MPI C++, a usable two-rank launcher, and MPI-enabled QuEST. |
| `circuit_benchmarks` | Build the unregistered circuit benchmark executable. | `ENABLE_QUEST=ON` and `ENABLE_BENCHMARKS=ON`; never added to ordinary CTest. |
| `critical_point_benchmarks` | Build the standalone root-isolation counter/runtime benchmark. | Explicit target only (`EXCLUDE_FROM_ALL`); backend neutral and never added to ordinary CTest. |
| `unit_tests_qsp_caliper_profile` | Exercise the concrete observer, artifact, scheduler-counter, and floating-environment contracts. | `ENABLE_CALIPER_PROFILING=ON`. |
| `nlft_qsp_profile_harness` | Record one complete numerical function-to-phase graph with the concrete Caliper observer and response analysis disabled. | `ENABLE_CALIPER_PROFILING=ON`; explicit target only (`EXCLUDE_FROM_ALL`) and never added to ordinary CTest. |
| `approximation_bench_harness` | Run frozen approximation inputs with separate numerical, RSS and instrumented stage modes. | Explicit build-tree target (`EXCLUDE_FROM_ALL`), backend neutral; no timing CTest. |
| `approximation_native_contract` | Check the approximation harness's native resource policies and failure publication. | Explicit build-tree target (`EXCLUDE_FROM_ALL`), backend neutral; focused non-measurement checks. |
| `approximation_hamiltonian_action` | Validate saved Hamiltonian phase artifacts by coherent SELECT against an independent small-matrix propagator. | Explicit build-tree target (`EXCLUDE_FROM_ALL`), QuEST only; separate from synthesis timing. |
| `approximation_constrained_pipeline_contract` | Check retained constrained candidates and explicit actual-target admission through the concrete phase adapters. | Explicit build-tree target (`EXCLUDE_FROM_ALL`), backend neutral; separate from constructor checks and timing campaigns. |
| `qsp_analytic_filter_outputs` | Export representative installed-strategy coefficients for the independent Wolfram worksheet. | Explicit build-tree target (`EXCLUDE_FROM_ALL`), backend neutral; no performance measurement. |
| `approximation_interpolation_transform_contract` | Check the production FFT interpolation kernel against known modes and the existing dense DCT-I reference. | Explicit build-tree target (`EXCLUDE_FROM_ALL`), backend neutral; no synthesis or timing benchmark. |
| `nlft_bench_harness` | Run QSP/NLFT performance scopes and emit raw campaign rows. | Backend neutral; `EXCLUDE_FROM_ALL` unless `ENABLE_CAMPAIGN_TESTS=ON`. Only its describe probe is registered with that option. |
| `nlft_bench_input_generator` | Generate native campaign inputs and describe the generator. | Backend neutral; `EXCLUDE_FROM_ALL` unless `ENABLE_CAMPAIGN_TESTS=ON`. Only its describe probe is registered with that option. |
| `unit_tests_nlft_bench_campaign` | Check native campaign contracts with Catch2. | Backend neutral; `EXCLUDE_FROM_ALL` and unregistered unless `ENABLE_CAMPAIGN_TESTS=ON`. |

The `unit_tests_qsp_pipeline_*` executables separate request and graph contracts,
admission, qualification, failures, telemetry, numerical synthesis, synthesis
admission, analysis, ownership, and reuse so full debug information remains
linkable. They and `unit_tests_qsp_admission_work` retain the
`unittests.qsp_pipeline.` CTest prefix and the shared template-test compile pool.

`quest_qsvt_ENABLE_CAMPAIGN_TESTS` is independent of QuEST and the
QuEST-dependent circuit option `quest_qsvt_ENABLE_BENCHMARKS`. With the campaign
option `OFF`, the three native targets above remain explicitly buildable, but
are excluded from `ALL` and their campaign CTests are absent. With it `ON`,
they join `ALL`, and CTest registers the campaign Catch2 tests, the
`unittests.nlft_bench_campaign.describe_build` and
`unittests.nlft_bench_campaign.describe_generator` probes, and the Python
contracts `tooling.nlft_dependency_provenance`,
`tooling.nlft_native_build_contract`, and
`tooling.approximation_campaign_contract`. Timing campaigns are never registered
with CTest. The option does not gate the explicit approximation output or
Hamiltonian action tools.

The campaign option also gates the legacy benchmark fixtures in
`unit_tests_nlft`: seven ordinary fixture cases and four hidden benchmark cases
are available with `ON`. The production NLFT tests remain available with either
setting.

The `test/install/circuit_core_consumer`,
`test/install/quest_executor_consumer`, `test/install/qsp_graph_consumer`, and
`test/install/qsp_fft_consumer` directories are standalone CMake projects for
checking an installed package. The registered
`install_tree.consumer_and_data_contract` test installs the package and
builds and runs these consumers. It selects the QuEST executor consumer when
QuEST is enabled and the circuit core consumer otherwise. The core fixture
traps any QuEST package-discovery attempt. Both configurations check the
installed inverse dataset and reject unhydrated Git LFS pointers; the focused
`install_tree.data_validator` test exercises that rejection separately.
The QSP graph consumer checks the installed executor/HPX dependency boundary,
numerical defaults, scoped acceptance and numerical ownership after optional
analysis failure under both executors. It builds and runs the tolerance-search
example against `quest_qsvt::qsp_utils`, and confirms that the private Caliper
observer target is not exported. The QSP FFT consumer verifies that
the exported Eigen backend, dependency targets, and executable behavior agree
for `float`, `double`, and `long double`. Consumers supply external autodiff
separately; QuEST-QSVT does not install a standalone autodiff package.

Timing benchmark runs are deliberately not part of CTest. Several developer
utilities are likewise unregistered; see
[testing, oracles, and benchmarks](testing_oracles_and_benchmarks.md).

## Installed data

Every installed package includes the canonical inverse dataset at
`share/quest_qsvt/pennylane/inverse/inverse.h5`. Both backend variants of the
install test check this location and reject unhydrated Git LFS pointers and
legacy data layouts. Hydrate `data/pennylane/inverse/inverse.h5` with Git LFS
before packaging a Git checkout. A source archive containing the HDF5 payload
needs no Git LFS runtime. The compiled coefficient
tables used by the drivers are built into the internal JSON-reader library;
the dataset is the canonical regeneration source, not a runtime file lookup
performed for every selection.
