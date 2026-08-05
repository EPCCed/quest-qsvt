# QSVT Naming Cleanup Implementation Plan

> **Historical implementation plan (July 2026).** The identifiers record the
> naming checkpoint, but its flat source and test paths predate the completed
> responsibility layout and driver reorganization. For current contracts, use
> the [manual](../../index.md), [circuit freezing and storage
> guide](../../architecture/circuit_freezing_and_storage.md), and [correctness
> and evidence guide](../../development/correctness_and_evidence.md). Commands,
> paths, and checklists below are retained unchanged as historical task evidence.

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Apply the approved shorter, meaningful names across QSP conventions, circuit IR, diagnostics, validation, encoding, and support utilities without changing behavior.

**Architecture:** This is a source-compatible-in-behavior but intentionally source-breaking naming refactor. Update strong types and public declarations first, then propagate names through implementations, visitors, drivers, tests, and documentation while retaining serialized convention and route strings.

**Tech Stack:** C++23, CMake presets, Catch2, QuEST 4.3, clang-format, Doxygen.

## Global Constraints

- Keep `pyqsp-wx-symmetric`, `pyqsp-wx-laurent`, and `hermitianized` serialized values unchanged.
- Do not alter mathematical formulas, circuit structure, validation logic, or execution behavior.
- Preserve the repository's immutable-value, `std::expected`, ranges, and RAII style.
- Do not commit unless the user requests it.

---

### Task 1: Convention and circuit names

**Files:**
- Modify: `src/qsp_tools/conventions/include/qsp_phase_convention.hpp`
- Modify: `src/qsp_tools/solvers/include/qsp_solver.hpp`
- Modify: `src/qsvt_tools/include/gates/controlled.hpp`
- Modify: `src/qsvt_tools/include/gates/projector.hpp`
- Modify: `src/qsvt_tools/include/gates/variant.hpp`
- Test: `test/qsp_tools/unit_tests_qsp_solvers.cpp`
- Test: `test/qsvt_tools/circuit_ir_tests.cpp`

**Interfaces:**
- Produces: `WxSymmetricPhases`, `WxLaurentPhases`, `ControlledAxisRotationOperation`, `StateControlledReflectionOperation`, `StateControlledUnitaryOperation`, and `LogicalSubspaceProjectorOperation`.

- [x] Replace representative test consumers with the new names.
- [x] Build focused targets and confirm missing-name compiler failures.
- [x] Rename declarations, definitions, variants, and all remaining consumers.
- [x] Rebuild the focused targets and require success.

### Task 2: Driver, diagnostics, and validation names

**Files:**
- Modify: `src/driver/qsvt_driver/detail.hpp`
- Modify: `src/driver/qsvt_driver/build_specs.cpp`
- Modify: `src/driver/qsvt_driver/setup.cpp`
- Modify: `src/driver/qsvt_driver/run.cpp`
- Modify: `src/qsvt_tools/include/circuit.hpp`
- Modify: `src/qsvt_tools/include/error_analysis.hpp`
- Modify: `src/qsvt_tools/src/error_analysis.cpp`
- Modify: `src/qsvt_tools/include/qsvt.hpp`
- Test: `test/qsvt_tools/error_analysis_tests.cpp`

**Interfaces:**
- Produces: `GQSVTSpec`, `make_gqsvt_spec`, `make_gqsp_spec`, `run_gqsvt`, `run_qsvt`, `graph_metadata_bytes`, `scratch_allocations`, `peak_scratch_bytes`, `controls_disjoint`, `qsvt_bounded`, `reference_contractive`, and `encoding_contractive`.
- Removes: `apply_gqsvt_checked_with_circuit`; checked matrix application delegates directly after a successful circuit build.

- [x] Rename declarations and designated-initializer fields.
- [x] Propagate names through implementations and tests.
- [x] Eliminate the nullable internal checked-application helper.
- [x] Build driver and QSVT test targets and require success.

### Task 3: Encoding and utility names

**Files:**
- Rename: the legacy British-spelled encoding header to `src/qsvt_tools/include/encoding/hermitianization.hpp`
- Modify: `src/qsvt_tools/include/encoding/projected_unitary_encoding.hpp`
- Modify: `src/qsvt_tools/src/projected_unitary_encoding.cpp`
- Modify: `src/qsp_tools/utils/include/function_info.hpp`
- Modify: `src/qsp_tools/utils/include/golden_search.hpp`
- Modify: `src/qsvt_tools/include/pauli_decomposer.hpp`
- Modify: `src/qsvt_tools/src/pauli_decomposer.cpp`
- Test: `test/qsvt_tools/unit_tests_encoding.cpp`
- Test: `test/qsvt_tools/unit_tests_pauli.cpp`

**Interfaces:**
- Produces: American-spelled Hermitianization identifiers, `ComplementFlagFactory`, `mark_complement`, `FunctionTraits`, `FunctionInfo::arity`, and noun-style Pauli helpers.

- [x] Rename the header, namespace, functions, factories, traits, and Pauli helpers.
- [x] Update includes, CMake source lists, tests, and documentation.
- [x] Build encoding, Pauli, and utility test targets and require success.

### Task 4: Shared test payload and full verification

**Files:**
- Modify: `test/support/test_helpers.hpp`
- Modify: `test/driver/qsvt_driver_test_helpers.hpp`
- Modify: `test/driver/unit_tests_hadamard_driver.cpp`
- Modify: `README.md`
- Modify: `docs/qsvt_correctness_audit.md`
- Modify: `docs/hadamard_driver.md`

**Interfaces:**
- Produces: one shared `ClassicPhaseJson` test payload.

- [x] Replace the duplicate driver payload structs with `ClassicPhaseJson`.
- [x] Update documentation to use the renamed public identifiers and consistent American spelling.
- [x] Run clang-format on touched C++ files.
- [x] Build all targets and run `ctest --preset=test-clion-clang-debug --output-on-failure`.
- [x] Run `qsp_oracle_validate`, `quest-qsvt-docs`, and `git diff --check`.
