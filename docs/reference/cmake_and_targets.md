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
| `ENABLE_BENCHMARKS` | `OFF` | Build opt-in circuit benchmarks; available only with QuEST. |
| `ENABLE_MPI_TESTS` | `OFF` | Register the two-rank QuEST acceptance test; available only with QuEST. |
| `ENABLE_DOCS` | `OFF` | Add Doxygen and documentation verification targets. |
| `ENABLE_INSTALL` | top level `ON` | Add package/install rules; defaults to `OFF` as a subproject. |
| `FETCH_DEPS` | `OFF` | Permit the limited CPM fallback paths implemented by the dependency setup. |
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

Sanitizers are not automatically composable; select a combination supported by
the active compiler and platform. Developer-analysis options are marked
advanced when the project is consumed as a subproject.

## Presets

Checked configure presets are:

- `windows-debug` and `windows-release` for MSVC;
- `windows-clang-debug` and `windows-clang-release`;
- `unix-gcc-debug` and `unix-gcc-release`;
- `unix-clang-debug` and `unix-clang-release`;
- `unix-clang-docs`, which inherits Clang debug and enables documentation and
  fixture-backed IO tests while leaving MPI tests and benchmarks off; and
- `nix-release`, which uses the Nix-provided `cc`/`CC` toolchain.

All except `nix-release` inherit the vcpkg toolchain and require `VCPKG_ROOT`.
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

## Useful build targets

| Target | Purpose |
|---|---|
| `unit_tests_qsvt` | Aggregate build target for QSVT transform tests; it is not a CTest test. |
| `unit_tests_compat` | Aggregate build target for transform and QSP solver tests. |
| `public_header_checks` | Compile configured public headers in isolation. |
| `documentation_example_circuit_core` | Compile the exact circuit guide example. |
| `documentation_example_qsp_synthesis` | Compile the exact synthesis guide example. |
| `documentation_example_quest_executor` | Compile the exact QuEST guide example when enabled. |
| `qsp_oracle_validate` / `qsp_oracle_regen` | Validate or regenerate external QSP fixtures when `uv` is available. |
| `pennylane_inverse_catalog_validate` / `pennylane_inverse_catalog_regen` | Check or regenerate the compiled inverse catalog. |
| `quest-qsvt-docs` | Generate warning-fatal Doxygen output when docs are enabled. |
| `documentation_doxygen_output_checks` | Check rendered Doxygen contracts. |
| `documentation_checks` | Run rendered-output and active Markdown contracts. |

The benchmark executable is deliberately not part of ordinary CTest. Several
developer utilities are likewise unregistered; see
[testing, oracles, and benchmarks](testing_oracles_and_benchmarks.md).

## Installed data

Every installed package includes the canonical inverse dataset at
`share/quest_qsvt/pennylane/inverse/inverse.h5`. A QuEST-enabled install test
checks this location and rejects legacy data layouts. The compiled coefficient
tables used by the drivers are built into the internal JSON-reader library;
the dataset is provenance and regeneration authority, not a runtime file lookup
performed for every selection.
