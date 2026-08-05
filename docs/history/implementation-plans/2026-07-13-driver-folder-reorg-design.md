# Driver Folder Reorganization — Design

> **Historical design specification (July 2026).** The reorganization described
> here has been completed. Use the [current manual](../../index.md) and [CMake
> target reference](../../reference/cmake_and_targets.md) for supported paths,
> presets, and targets. In particular, references below to
> `clion-clang-debug` describe the historical workflow and are not current
> commands; the body is preserved as implementation evidence.

**Goal:** Split the flat driver source and test folders by workflow, with each
workflow owning its CMake declarations. Use CMake header file sets instead of
manual include-directory declarations and use OBJECT libraries for the three
internal driver implementations. This is a file-layout and build-configuration
refactor; C++ APIs and runtime behavior stay unchanged.

## Target layout

```text
src/driver/
├── CMakeLists.txt
├── common/
│   ├── CMakeLists.txt
│   ├── include/{cli_driver.hpp,cli_driver_types.hpp}
│   └── src/cli_driver.cpp
├── qsvt/
│   ├── CMakeLists.txt
│   ├── include/qsvt_driver.hpp
│   ├── src/{build_specs,controls,polynomial,run,setup}.cpp
│   ├── src/detail.hpp
│   └── bin/qsvt_bin.cpp
└── hadamard/
    ├── CMakeLists.txt
    ├── include/hadamard_driver.hpp
    ├── src/hadamard_driver.cpp
    └── bin/hadamard_bin.cpp

test/driver/
├── CMakeLists.txt
├── qsvt/
│   ├── CMakeLists.txt
│   ├── qsvt_driver_{embedded,parsing,routing,solve}_tests.cpp
│   └── qsvt_driver_test_helpers.hpp
└── hadamard/
    ├── CMakeLists.txt
    └── unit_tests_hadamard_driver.cpp
```

The source parent retains the shared CLI11 package lookup and adds the three
source subdirectories. The test parent retains the shared fixture paths and
adds the two test subdirectories. Each child CMake file owns its targets,
sources, dependencies, platform conditionals, test discovery, and CLI tests.

## CMake contracts

- `cli_driver`, `qsvt_driver`, and `hadamard_driver` are OBJECT libraries. Their
  existing `quest_qsvt::*` aliases and the two executable target names remain
  unchanged.
- Public headers use `PUBLIC FILE_SET ... TYPE HEADERS BASE_DIRS include`.
  QSVT's `detail.hpp` and the QSVT test helper use private header file sets.
  No driver source or test CMake file uses `target_include_directories()`.
- CMake does not propagate an OBJECT library's object files through another
  OBJECT library's interface. Each final executable and driver unit-test target
  therefore links directly to its workflow OBJECT library and `cli_driver`.
  This avoids `$<TARGET_OBJECTS:...>` wrappers and duplicate-object hazards.
- Existing include spellings stay unchanged because the header file-set base
  directories supply the build interfaces.
- MPI and OpenMP dependencies remain attached to the same targets and with the
  same visibility as before the reorganization.

## Compatibility

Namespaces, C++ declarations, CLI options, target names, aliases, CTest names,
and installed executable names remain unchanged. Build-tree artifacts move with
their defining CMake subdirectories:

- `out/build/<preset>/src/driver/qsvt/qsvt_bin`
- `out/build/<preset>/src/driver/hadamard/hadamard_test_bin`
- `out/build/<preset>/test/driver/qsvt/unit_tests_qsvt_driver`
- `out/build/<preset>/test/driver/hadamard/unit_tests_hadamard_driver`

Current README, AGENTS, driver-guide, and correctness-audit paths must be
updated. Historical plans and change-log material remain unchanged.

## Verification

Reconfigure with `clion-clang-debug`, build both executables and both driver
unit-test targets, and run the focused driver unit/CLI test filter. Then build
and test the complete existing preset, check the nested artifact paths, verify
the diff, and confirm no driver CMake file contains
`target_include_directories()`.
