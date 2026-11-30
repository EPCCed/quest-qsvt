# CMake options, presets, and targets

This page lists the configure options, presets, and targets of QuEST-QSVT.

## Configure options

All options use the `quest_qsvt_` prefix.

| Option | Default | Contract |
|---|---:|---|
| `ENABLE_QUEST` | `ON` | Build QuEST execution, diagnostics, Hadamard workflows, and drivers. |
| `ENABLE_CALIPER_PROFILING` | `OFF` | Build the concrete Caliper observer and profile-enabled QSVT driver path. |
| `REDUCE_DEBUG_INFO` | `OFF` | Use minimal line-table debug info (`-g1` on GCC, `-gline-tables-only` on Clang) for tests and generated explicit-instantiation translation units in `Debug` and `RelWithDebInfo` builds. |
| `ENABLE_SPLIT_DWARF` | `OFF` | Emit split DWARF (`.dwo`) debug info (`-gsplit-dwarf`) on non-Apple GNU and Clang `Debug` and `RelWithDebInfo` builds. |
| `TEMPLATE_TEST_COMPILE_JOBS` | `4` | Maximum concurrent Ninja compile jobs in the shared template-heavy QSP pool; accepts integers from `1` to `9999`, without leading zeros. |
| `ENABLE_MPI_TESTS` | `OFF` | Register the two-rank QuEST executor test; available only with QuEST and requires an MPI-enabled QuEST package. |
| `ENABLE_IO_TESTS` | `OFF` | Build the HDF5, JSON, and state-vector reader tests; defined only when the top-level test tree is enabled. |
| `BUILD_EXAMPLES` | `OFF` | Build the guide example programs in `docs/examples`; top-level builds only. |
| `ENABLE_DOCS` | `OFF` | Add warning-fatal Doxygen generation (`quest-qsvt-docs`). |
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
(`quest_qsvt_heavy_compile`) covering explicit-instantiation translation units,
heavy driver translation units, and (when tests are enabled) template-heavy QSP
test and example targets. The default `4` bounds
concurrency in that pool while allowing multi-job builds under moderate host
memory; set `-Dquest_qsvt_TEMPLATE_TEST_COMPILE_JOBS=1` on memory-constrained
builders, or raise it when building with higher `--parallel` counts. The
overall build parallelism remains an upper bound, and this setting is not a
hard memory limit. It applies when using a Ninja generator; other generators
retain their normal scheduling. Zero, negative, fractional, malformed, and
out-of-range values fail at configuration. Compiler flags and installed
consumer targets are unaffected.

Dependencies must already be installed and discoverable; configuration never
downloads missing packages. Use `CMAKE_PREFIX_PATH`, package-specific roots, or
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

MPI follows the QuEST package. When the discovered QuEST was built with MPI,
its package configuration finds the matching MPI implementation and the drivers
link it; a single-process QuEST never picks up an unrelated system MPI.

## Presets

All presets use Ninja, build into `out/build/<preset>`, and take the compiler
and packages from the active environment (`devenv shell`, `nix develop`,
`spack env activate`, or site modules and `CMAKE_PREFIX_PATH` on HPC systems),
except the `spack-*` presets which point directly at `envs/<name>/.spack-env/view`.

| Preset | Configuration |
|---|---|
| `debug` | Debug build with QuEST, drivers, and tests. |
| `release` | `RelWithDebInfo` build. |
| `core-debug` | Debug build of the backend-neutral core (`quest_qsvt_ENABLE_QUEST=OFF`). |
| `docs` | Debug build with Doxygen and the IO reader tests. |
| `gcc-debug`, `gcc-release`, `clang-debug`, `clang-release` | As `debug`/`release`, forcing `gcc`/`g++` or `clang`/`clang++`. |
| `spack-gcc-debug`, `spack-gcc-release`, `spack-gcc-docs` | Build with `envs/gcc16/.spack-env/view` (`Debug`, `RelWithDebInfo`, and `Debug` + docs/IO). |
| `spack-hpc-release` | `RelWithDebInfo` build with `envs/hpc/.spack-env/view`, honoring site `CC`/`CXX`. |

Each configure preset has a build and test preset of the same name, and
`debug`, `core-debug`, `release`, `spack-gcc-debug`, and `spack-gcc-release`
also have workflow presets:

```bash
cmake --workflow --preset debug
```

Personal settings belong in an untracked `CMakeUserPresets.json`; see
`CMakeUserPresets.json.example` (which defines `local-debug`/`local-release` for
the active environment and `local-spack-debug`/`local-spack-release` for
`envs/gcc16`). Use a fresh build directory when changing
compiler, C++ standard library, or QuEST variant.

## Installed package targets

The 0.x package uses `SameMinorVersion` compatibility. A 0.4 installation does
not satisfy a consumer that requests 0.5, and a 0.5 installation does not
satisfy 0.4, since minor releases before 1.0 may make documented
source-breaking changes without deprecated aliases. A 0.5.1 installation
likewise does not satisfy an exact 0.5.0 request. Within the 0.5 line, a
non-`EXACT` request may accept a newer patch release; 0.6 begins another
incompatible minor line.

The library is built with C++ module scanning disabled. A consumer whose
CMake enables scanning, by default from CMake 3.28 for C++20 and later,
should set `CMAKE_CXX_SCAN_FOR_MODULES` to `OFF` before creating targets that
use the package: with scanning, GCC 16 fails with an internal compiler error
in the HPX and stdexec headers included by the QSP solver.
`find_package(quest_qsvt)` warns when scanning is enabled.

These targets are always exported by `find_package(quest_qsvt CONFIG)`:

- `quest_qsvt::quest_qsvt_options`
- `quest_qsvt::quest_qsvt_warnings`
- `quest_qsvt::qsvt_config`
- `quest_qsvt::utilities`
- `quest_qsvt::intervals`
- `quest_qsvt::qsp_phase_conventions`
- `quest_qsvt::qsp_utils`
- `quest_qsvt::qsp_solver`
- `quest_qsvt::circuit_core`
- `quest_qsvt::transforms`
- `quest_qsvt::analysis`
- `quest_qsvt::qsvt_tools`

The option/warning/configuration targets primarily carry transitive build
requirements. Application-facing capability targets are described in the
[C++ API guide](../guides/cpp_api.md).

A QuEST-enabled package additionally exports:

- `quest_qsvt::quest_executor`
- `quest_qsvt::quest_diagnostics`
- `quest_qsvt::hadamard`

It also installs the following programs:

- `qsvt_bin`
- `hadamard_test_bin`

`quest_qsvt_WITH_QUEST` records which package form was installed. The package
configuration finds QuEST only for the QuEST-enabled form. Both forms carry
their other public dependencies through imported targets; consumers should not
reconstruct link lines manually.

## Build-tree integration targets

The following aliases support drivers, repository tests, and in-tree tools but
are not installed package targets:

- `quest_qsvt::qsp_tools`
- `quest_qsvt::io_manager`
- `quest_qsvt::block_encoding_io`
- `quest_qsvt::json_reader`
- `quest_qsvt::matrix_reader`
- `quest_qsvt::state_vector_io`

QuEST-enabled builds also contain these driver seams:

- `quest_qsvt::convert`
- `quest_qsvt::cli_driver`
- `quest_qsvt::qsvt_driver`
- `quest_qsvt::hadamard_driver`

Do not advertise or consume those targets from an installed application. Their
headers, dependency closure, and source compatibility are repository-internal.

## Developer targets

The test subtree is added only for a top-level configure with
`BUILD_TESTING=ON`. Test programs are listed in [Testing](testing.md).

| Target | Purpose | Availability |
|---|---|---|
| `example_*` | Guide example programs from `docs/examples`. | `BUILD_EXAMPLES=ON`; QuEST examples need `ENABLE_QUEST=ON`. |
| `qsp_oracle_regen` | Regenerate the committed external QSP fixtures. | Python with py-qsp and nlft-qsp (supplied by the Nix environment). |
| `pennylane_inverse_catalog_regen` | Regenerate the compiled inverse catalogue from `inverse.h5`. | Python with h5py, or HDF5 command-line tools. |
| `quest-qsvt-docs` | Generate warning-fatal Doxygen output. | `ENABLE_DOCS=ON`. |

## Installed data

Every installed package includes the canonical inverse dataset at
`share/quest_qsvt/pennylane/inverse/inverse.h5`. Hydrate
`data/pennylane/inverse/inverse.h5` with Git LFS before packaging a Git
checkout. A source archive containing the HDF5 payload
needs no Git LFS runtime. The compiled coefficient
tables used by the drivers are built into the internal JSON-reader library;
the dataset is the canonical regeneration source, not a runtime file lookup
performed for every selection.
