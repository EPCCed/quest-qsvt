# QuEST‑QSVT — Development Guidelines (Project‑specific)

This document captures build, configuration, test, and development practices that are specific to this repository. It assumes familiarity with CMake, vcpkg, modern C++23, and Catch2.

## 1. Build and Configuration

- Minimum toolchain
  - C++23 compiler: Clang 16+ or GCC 13+
  - CMake ≥ 3.28 (presets provided in `CMakePresets.json`)
  - vcpkg available on PATH or `VCPKG_ROOT` set
  - Optional: OpenMP or MPI (runtime parallel backends)

- Presets
  - Configure: `cmake --preset=clion-clang-debug` (or `unix-gcc-…`, `windows-…`)
  - Build: `cmake --build out/build/clion-clang-debug -j` 
  - Tests: `ctest --preset=test-clion-clang-debug`

- Dependencies resolution
  - The project vendors several libs under `extern/` and finds others via CMake/VCPKG. The notable external requirement is QuEST.
  - QuEST dependency:
    - Preferred: install QuEST and expose it via `CMAKE_PREFIX_PATH` or `QuEST_DIR`.
    - Alternate: enable on-demand fetching via CPM by configuring with `-Dquest_qsvt_FETCH_DEPS=ON`. This will fetch and build QuEST @ 4.2.0 during configure.

    Example (verified):
    ```bash
    cmake --preset=unix-clang-debug -Dquest_qsvt_FETCH_DEPS=ON
    ```
    This successfully configured the project and fetched QuEST automatically.

- Known gotchas during full build
  - Linking order and symbol visibility when building shared libs can surface if sanitizers are enabled; AddressSanitizer is enabled by default in Debug on libc++ hosts (set in `ProjectOptions.cmake`). If you encounter link errors attributable to ASan+shared libs, you can temporarily disable with:
    ```bash
    cmake --preset=unix-clang-debug -Dquest_qsvt_ENABLE_SANITIZER_ADDRESS=OFF -Dquest_qsvt_FETCH_DEPS=ON
    ```
  - The `utilities` target links helpers that expect QuEST symbols. If you build fully without a properly resolved QuEST (or with mismatched ABI), you may see undefined symbols like `_createCompMatr`. Use `quest_qsvt_FETCH_DEPS=ON` or provide a valid `QuEST_DIR`.

- Targets overview (selected)
  - App: `qsvt_bin` (CLI driver in `src/`)
  - Libraries: `qsvt_tools`, `qsp_tools`, `utilities`, `io_manager`, `convert`, `quest`
  - Tests: defined under `test/` with multiple subdirectories (`utils`, `qsp_tools`, `qsvt_tools`, `driver`)

## 2. Testing

- Framework: Catch2 v3 (via vcpkg). CMake module `include(Catch)` is used in `test/CMakeLists.txt` for integration.

- Standard flow
  - Configure and build the test tree:
    ```bash
    cmake --preset=unix-clang-debug -Dquest_qsvt_FETCH_DEPS=ON
    cmake --build out/build/unix-clang-debug -j
    ```
  - Run all tests via preset:
    ```bash
    ctest --preset=test-unix-clang-debug
    ```
  - Ad‑hoc: run within the build tree directly:
    ```bash
    ctest --test-dir out/build/unix-clang-debug -j4 --output-on-failure
    ```

- Running a subset
  - Use labels/regex:
    ```bash
    ctest --test-dir out/build/unix-clang-debug -R qsp_tools -j4
    ```

- Adding new tests
  - Prefer adding to existing subdirectories in `test/`:
    - `test/qsp_tools` for polynomial/QSP functionality
    - `test/qsvt_tools` for QSVT and block-encoding paths
    - `test/utils` for generic utilities
  - Link requirements:
    - Unit tests that exercise project code should link `quest` where needed and the specific component libs (`qsp_tools`, `qsvt_tools`, `utilities`, etc.). See `test/CMakeLists.txt` for patterns: the `quest_test_runner` target composes Catch2 with `quest`.
  - Lightweight tests
    - For quick sanity checks that do not require the full stack, it’s fine to create a separate test executable that links only `Catch2::Catch2WithMain`. This avoids pulling QuEST or heavy modules when not required by the test.

- IO tests (optional fixtures)
  - The IO tests are guarded by the CMake option `quest_qsvt_ENABLE_IO_TESTS` and rely on Python to generate HDF5 fixtures:
    ```bash
    cmake --preset=unix-clang-debug -Dquest_qsvt_FETCH_DEPS=ON -Dquest_qsvt_ENABLE_IO_TESTS=ON
    cmake --build out/build/unix-clang-debug -j
    ctest --test-dir out/build/unix-clang-debug -R io -j4
    ```
  - CMake will find Python (prefers a virtualenv via `VIRTUAL_ENV`) and run `test/data/gen_h5_fixtures.py` to populate `${binary_dir}/test/fixtures` before executing IO tests.

- Verified example
  - A minimal Catch2 test that does not link project libs was added temporarily to validate the test harness, built successfully, and ran with:
    ```bash
    cmake --build out/build/unix-clang-debug --target smoke_test -j
    ctest --test-dir out/build/unix-clang-debug -R smoke --output-on-failure
    ```
  - Output: 1 test passed, 0 failed.
  - Note: This temporary target is not committed to the repository; use the pattern above if you need a similar lightweight check locally.

## 3. Development Notes (Project‑specific)

- C++ Modules
  - The codebase uses C++20/23 modules (`.ixx`) across `src/*/include` and implementation units. CMake uses `FILE_SET cxx_modules` on several targets. When adding new modules:
    - Keep module partitions and exports consistent with existing patterns.
    - Avoid cyclic imports; use named partitions for large components.
    - Match visibility defaults: the root `CMakeLists.txt` sets `CMAKE_CXX_VISIBILITY_PRESET hidden`.

- Numeric stack and conventions
  - Eigen (header‑only) is the primary linear algebra backend. Prefer `Eigen::VectorX<T>` and expression templates; avoid unnecessary `.eval()` unless lifetime requires it.
  - Boost.Multiprecision and Boost.Interval are used in `qsp_tools` for robust polynomial/approximation routines.
  - Ranges-v3 is used extensively; prefer composable pipelines (`views::transform`, `views::filter`, `ranges::to_vector`).

- QuEST integration
  - Target `quest` is linked broadly (e.g., by `qsvt_driver` and `utilities`). If adding functionality which depends on QuEST low-level C API functions, put the C interop in `.cpp` or a private module unit to avoid polluting exported module units with C headers.
  - OpenMP vs MPI: `src/CMakeLists.txt` conditionally links OpenMP or MPI to `qsvt_bin`. Ensure the chosen backend is consistent across QuEST and your additions.

- Testing scale considerations
  - Catch2 benchmarks are present (e.g., `test/qsp_tools/unit_tests_poly.cpp` includes `catch2/benchmark`). Keep heavy numeric tests behind short sections or mark as `[benchmark]` and exclude them from default CI runs.

- Preset customization
  - If you create local variations, prefer user presets `CMakeUserPresets.json` so they don’t affect shared CI. You can mirror the shipped presets and tweak compilers, sanitizer flags, or enabling IO tests.

- Code style
  - Follow the module/file local conventions for naming and import order. Prefer `snake_case` for internal helpers, `CamelCase` for types, and `ALL_CAPS` for compile-time constants.
  - Keep error handling explicit. Many core types return `std::expected<..., PolynomialError>`—propagate and branch on `.has_value()`/`!value()` rather than exceptions.

## 4. Quick Recipes

- Full configure + fetch dependencies + run all tests
  ```bash
  cmake --preset=clion-clang-debug -Dquest_qsvt_FETCH_DEPS=ON
  cmake --build out/build/clion-clang-debug -j
  ctest --preset=test-clion-clang-debug
  ```

- Build only a specific test target
  ```bash
  cmake --build out/build/clion-clang-debug --target quest_test -j
  ctest --test-dir out/build/clion-clang-debug -R quest_test --output-on-failure
  ```

- Enable IO tests with generated fixtures
  ```bash
  cmake --preset=clion-clang-debug
  cmake --build out/build/clion-clang-debug-j
  ctest --test-dir out/build/clion-clang-debug -R io -j4 --output-on-failure
  ```
