QuEST-QSVT: Development Guidelines (project-specific)

Audience: Experienced C++ developers working on this repository. This file captures only repo-specific details and proven commands. For a broad overview, see AGENTS.md.

1) Build and configuration (CLion/CMake presets in this repo)
- Use an existing CLion CMake profile; do not create new build dirs. Available profiles and build dirs:
  - clion-clang-debug → out/build/clion-clang-debug
  - clion-clang-release → out/build/clion-clang-release
  - clion-clang-release-Coverage → cmake-build-clion-clang-release-coverage
- Build targets of interest (subset):
  - Libraries: qsvt_tools, qsp_tools, qsp_solver, qsp_utils, convert, matlab_loader, quest_test_runner
  - Executables: qsvt_bin, fft_test, quest_test, poly_examples, unit_tests_*
- External dependencies
  - vcpkg (manifest mode via vcpkg.json) supplies Catch2, CLI11, spdlog, fmt, Eigen3, etc.
  - QuEST and autodiff are provided in extern/; QuEST is used via QuEST::QuEST target.
- Configure tips
  - Presets are already set up via CMakePresets/UserPresets; CLion profiles point to out/build/... and a coverage build.
  - If vcpkg packages seem missing, ensure your environment points to a vcpkg installation (e.g., VCPKG_ROOT) consistent with your local toolchain.

Proven build commands (from this machine)
- Build a single test target in debug profile and run it (see Testing section for details):
  cmake --build out/build/clion-clang-debug --target unit_tests_utils

- Build the main library/executable targets similarly by swapping the target name (e.g., qsvt_bin).

2) Testing
The project uses Catch2 v3. Tests are organized by component under test/{utils,qsp_tools,qsvt_tools}/ with per-component executables (unit_tests_*). There is also integration-style test quest_test and some additional executables like fft_test and poly_examples.

How tests are wired
- test/CMakeLists.txt creates a small quest_test_runner (Catch main + QuEST link) and pulls in subdirectories for each component, where each component defines one or more test executables and registers them with catch_discover_tests for CTest integration.
- Executables commonly link:
  - Catch2::Catch2WithMain or the quest_test_runner
  - Eigen3::Eigen, fmt::fmt, spdlog::spdlog, range-v3::range-v3
  - The appropriate quest_qsvt::* libraries (utilities, qsp_tools, qsvt_config, etc.)

Run an existing unit test (verified example)
- Profile: clion-clang-debug
- Command executed and verified to pass on this repository snapshot:
  cmake --build out/build/clion-clang-debug --target unit_tests_utils && out/build/clion-clang-debug/test/utils/unit_tests_utils
- Observed result:
  All tests passed (16 assertions in 4 test cases)

Run all tests for a component
- Replace unit_tests_utils with another unit test target, e.g. unit_tests_qsvt, unit_tests_poly, unit_tests_remez, etc. The binary paths mirror their directories, e.g. out/build/clion-clang-debug/test/qsvt_tools/unit_tests_qsvt

Using CTest (optional)
- Components call catch_discover_tests, so after building a test target you can use CTest from the build dir. Example (assuming the directory has already been configured by CLion):
  ctest -R unit_tests_utils -j

Adding a new test (guidance)
- Create a new source under the appropriate component folder, e.g. test/utils/unit_tests_my_feature.cpp
- Register it either by:
  a) Adding a new executable in the component CMakeLists.txt, following existing patterns; or
  b) Adding your file to an existing executable’s target_sources if it logically belongs there.
- Minimal example file using Catch2 v3:
  #include <catch2/catch_test_macros.hpp>
  TEST_CASE("my feature smoke", "[smoke]") {
      REQUIRE(1 + 1 == 2);
  }
- Minimal CMake snippet (option a):
  add_executable(unit_tests_my_feature)
  target_sources(unit_tests_my_feature PRIVATE unit_tests_my_feature.cpp)
  target_link_libraries(unit_tests_my_feature PRIVATE quest_qsvt::quest_qsvt_warnings quest_qsvt::quest_qsvt_options Catch2::Catch2WithMain Eigen3::Eigen range-v3::range-v3 fmt::fmt spdlog::spdlog quest_qsvt::utilities quest_qsvt::qsvt_config)
  catch_discover_tests(unit_tests_my_feature TEST_PREFIX "unittests." REPORTER XML OUTPUT_DIR . OUTPUT_PREFIX "unittests." OUTPUT_SUFFIX .xml)
- After adding, build and run as shown above, substituting your new target name.

3) Additional development information
Code style and language level
- C++23. Follow the patterns already used: concepts and constrained templates in public headers, strong type aliases where appropriate, constexpr utilities when feasible, and RAII for resources (e.g., QuEST registers).
- Warnings-as-errors and a strict warnings set are configured via quest_qsvt::quest_qsvt_warnings; keep new code warning-free on Clang.

Numerics and dependencies
- Eigen3 is the canonical matrix backend; prefer Eigen types in public APIs where matrix semantics are required.
- Polynomial and approximation tooling lives under src/qsp_tools/utils/include; reuse existing helpers (Chebyshev, Remez, NLFT, golden search, critical points) rather than re-implementing algorithms.
- For QSVT/QSP algorithms, prefer building on qsvt_tools/include (circuit, encoding, hermitianisation, pauli_decomposer) and the qsp_tools solvers. See test suites in test/qsvt_tools and test/qsp_tools for expected behavior and API usage patterns.

QuEST integration
- When writing tests that involve QuEST state simulation, link QuEST::QuEST and prefer using quest_test_runner if you need a shared Catch2 main linked with QuEST.

Logging/printing
- Prefer fmt::format for formatting and spdlog for logging if needed in new tools or binaries. Tests typically keep logging minimal.

File I/O and MATLAB
- Use utilities/matlab_loader for .mat files. See test/data/testdata.mat and tests referencing it for expected formats.

Performance/testing notes
- Some test utilities seed PRNGs for reproducibility (you may see a "Randomness seeded to: <number>" line). Keep tests deterministic when possible.
- Many tests use catch_discover_tests to emit XML reports; keep that integration intact when adding new test executables.

Troubleshooting
- If link errors appear for QuEST or autodiff, ensure extern/ content is available and that the corresponding CMake targets (e.g., QuEST::QuEST) are found; test/CMakeLists.txt already links to them.
- If vcpkg packages are missing, confirm your vcpkg installation and triplet match the compiler used by the CLion profile.

Reference
- See AGENTS.md for a more exhaustive overview of architecture, dependencies, and repository conventions.