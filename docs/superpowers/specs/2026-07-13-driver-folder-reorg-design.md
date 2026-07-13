# src/driver Folder Reorganization — Design

**Goal:** Split the flat `src/driver` folder (3 libraries + 2 executables + one 158-line `CMakeLists.txt`) into one subfolder per driver, each with its own `CMakeLists.txt`, following the `include/`+`src/`+own-`CMakeLists.txt` convention already used in `src/io/`. Pure file-layout and build-config refactor — no source-code or behavior changes.

## Current state

```
src/driver/
├── CMakeLists.txt          # defines all 3 libraries + 2 executables
├── cli_driver.{cpp,hpp}, cli_driver_types.hpp
├── qsvt_driver.hpp, qsvt_bin.cpp
├── qsvt_driver/{build_specs,controls,polynomial,run,setup}.cpp, detail.hpp
├── hadamard_driver.{cpp,hpp}, hadamard_bin.cpp
```

## Target layout

```
src/driver/
├── CMakeLists.txt              # 3x add_subdirectory(), nothing else
├── cli/
│   ├── CMakeLists.txt          # cli_driver (OBJECT library)
│   ├── include/
│   │   ├── cli_driver.hpp
│   │   └── cli_driver_types.hpp
│   └── src/
│       └── cli_driver.cpp
├── qsvt/
│   ├── CMakeLists.txt          # qsvt_driver (OBJECT library) + qsvt_bin executable
│   ├── include/
│   │   └── qsvt_driver.hpp
│   ├── src/
│   │   ├── build_specs.cpp
│   │   ├── controls.cpp
│   │   ├── detail.hpp          # private header, not in include/
│   │   ├── polynomial.cpp
│   │   ├── run.cpp
│   │   └── setup.cpp
│   └── bin/
│       └── qsvt_bin.cpp
└── hadamard/
    ├── CMakeLists.txt          # hadamard_driver (OBJECT library) + hadamard_test_bin executable
    ├── include/
    │   └── hadamard_driver.hpp
    ├── src/
    │   └── hadamard_driver.cpp
    └── bin/
        └── hadamard_bin.cpp
```

## CMake details

- `src/driver/CMakeLists.txt` shrinks to `add_subdirectory(cli)`, `add_subdirectory(qsvt)`, `add_subdirectory(hadamard)` — nothing else.
- Each subfolder's `CMakeLists.txt` owns `add_library`/`add_executable`, `target_sources` (with `FILE_SET headers TYPE HEADERS BASE_DIRS include FILES ...`), `target_link_libraries`, and its own `MPI_FOUND`/`OpenMP_FOUND` conditionals (these currently sit in one block at the bottom of the combined file and split cleanly per-target with no cross-folder coupling).
- No `target_include_directories()` calls — matches the existing `matrix_reader`/`json_reader` convention where `FILE_SET ... BASE_DIRS include` alone is sufficient to add the include path (there is no `install(TARGETS ...)` anywhere in this repo, so the old `$<BUILD_INTERFACE:...>`/`$<INSTALL_INTERFACE:include>` split was dead weight).
- `cli_driver`, `qsvt_driver`, and `hadamard_driver` become `OBJECT` libraries (`add_library(cli_driver OBJECT)`, etc.) instead of the CMake-default (static). `quest_qsvt::*` ALIAS targets are unaffected — CMake supports aliasing OBJECT libraries. Consumers (`qsvt_bin`, `hadamard_test_bin`, `test/driver` executables, and the driver libraries linking each other, e.g. `qsvt_driver` → `cli_driver`) keep using plain `target_link_libraries`; the repo's CMake minimum (3.28) fully supports transitive OBJECT-library linking through `target_link_libraries`, including through another OBJECT library, so no `$<TARGET_OBJECTS:...>` bookkeeping is needed.
- Target names (`cli_driver`, `qsvt_driver`, `hadamard_driver`, `qsvt_bin`, `hadamard_test_bin`) and aliases stay identical, so `src/CMakeLists.txt` (`add_subdirectory(driver)`) and `test/driver/CMakeLists.txt` need no changes.
- All `#include` statements stay unchanged (`"cli_driver.hpp"`, `"detail.hpp"`, etc.) since each target's own `include`/`src` dirs are added to its include path via `FILE_SET`.

## Non-goals

- No changes to `io_manager`, `matrix_reader`, or any other library's build type or layout.
- No changes to test files or test CMake — only `src/driver/**` moves.
- No changes to include paths used by consumers outside `src/driver` (`test/driver/*.cpp`, `test/driver/qsvt_driver_test_helpers.hpp`) since they already use flat angle-bracket includes (`<cli_driver.hpp>`, `<qsvt_driver.hpp>`) resolved via each target's own include dir.

## Verification

Configure and build the project, then run the existing driver unit tests (`unit_tests_qsvt_driver`, `unit_tests_hadamard_driver`) and their CLI `add_test` cases to confirm the reorganized build produces identical behavior.
