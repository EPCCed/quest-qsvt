# Task 3 Report: Backend-Neutral Circuit Core Values and Errors

## Status

DONE

- Branch: `codex/deterministic-typed-dag`
- Base commit: `886c65af44b7a223b441f5f93dda1a0ac5a85f10`
- Task commit: `814ff6d501746421c51f36f89f79f3aa2c0ea581`
- Commit message: `feat(circuit): add strong composition values`
- Product diff: 6 files, 576 insertions

## Implemented Scope

- Added the backend-neutral `qsvt_circuit_core` library, build-tree alias
  `quest_qsvt::circuit_core`, C++23 usage requirement, and installed export
  name `circuit_core`.
- Exported `Eigen3::Eigen`, `fmt::fmt-header-only`, `range-v3::range-v3`,
  `Boost::mp11`, and `Boost::hana` publicly. The target has no QuEST or spdlog
  edge.
- Added the complete approved `BuildErrorCode`, `BuildError`,
  `FreezeErrorCode`, `ExpressionPath`, and `FreezeError` public interface.
- Added the complete approved `Qubit`, `QubitOffset`, `Radians`, `Control`,
  `Controls`, and `RegisterShape` public interface plus constexpr `contains`.
- Implemented immutable `Controls::make`: it accepts empty input, copies caller
  storage, stable-sorts by ascending qubit, preserves each qubit/state pair,
  and returns structured `duplicate_control` errors for duplicate qubits.
- Added deterministic structured text for every build/freeze code, active
  numeric context, expression path, and debug-quoted gate field. Malformed
  oversized `context_size` values are clamped to the four-element bank rather
  than read out of bounds.
- Added explicit `{fmt}` formatter specializations for both public errors while
  retaining the required free `format_as` functions.
- Added `unit_tests_circuit_core` with only `circuit_values_tests.cpp`, Catch2
  prefix `unittests.circuit_core.`, and standalone checks for both new public
  headers through the existing `public_header_checks` aggregate.
- Added no gates, expressions, DAG nodes, executor code, channel API,
  stochastic API, logging, or backend declarations.

The six files listed in the Task 3 brief are the only committed files.
`.superpowers/` remains untracked and was not staged.

## Strict TDD Evidence

### Test and target registration first

Before either public header or the production source existed, the values test
and `unit_tests_circuit_core` were registered. A temporary interface-only core
target supplied the approved alias and public dependency contract so the test
could reach the intended missing-header failure rather than fail CMake target
resolution.

Command:

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core --parallel 4
```

Result: exit 1 at dependency scanning, for the expected missing production
header:

```text
test/qsvt_tools/circuit_values_tests.cpp:1:10:
fatal error: 'circuit/errors.hpp' file not found
ninja: build stopped: subcommand failed.
```

CMake configuration and generation completed before this compile failure,
proving that `quest_qsvt::circuit_core` resolved and CMake accepted
`EXPORT_NAME circuit_core`.

### Minimal GREEN implementation

The interface target was replaced by the concrete library, the two exact
public headers and one source file were added, and the core headers were
attached independently to `public_header_checks`.

The first GREEN compile completed but exposed test-only Clang warnings from
Catch2's C2y `__COUNTER__` use plus one omitted empty aggregate field. The test
adopted the repository's existing Clang diagnostic guard and explicitly
initialized the empty path. The next build had no compiler warning or error.

## Final Verification

Required combined build:

```bash
cmake --build out/build/clion-clang-debug \
  --target unit_tests_circuit_core public_header_checks --parallel 4
```

Result: exit 0. The generated graph built separate objects for:

```text
public_header_checks_qsvt_circuit_core_qsvt_headers_circuit_errors_hpp
public_header_checks_qsvt_circuit_core_qsvt_headers_circuit_values_hpp
```

Final fresh invocation after independent review reported
`ninja: no work to do`, confirming all requested target outputs were current.

Required tagged suite:

```bash
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_circuit_core \
  '[circuit][values]'
```

Result:

```text
All tests passed (64 assertions in 7 test cases)
```

CTest discovery inspection found exactly seven tests with the required prefix
`unittests.circuit_core.`.

Final hygiene checks:

```text
clang-format --dry-run --Werror <four Task 3 C++ files>: PASS
git diff --check: PASS
git diff --cached --check: PASS
```

## Backend-Neutral Dependency Audit

- The core target's only public CMake edges are Eigen, fmt, range-v3,
  Boost.MP11, and Boost.Hana. Its only private edges are the repository's
  warning and build-option interface targets.
- The generated `qsvt_circuit_core` compile/link commands contain the one core
  object and static archive operation, with no QuEST or spdlog library edge.
- The generated `unit_tests_circuit_core` link line contains only Catch2 and
  `libqsvt_circuit_core.a`.
- Searching the new declarations/definition for `<quest.h>`, `Qureg`,
  `QuEST::`, or `spdlog` produced no match.
- Searching undefined symbols in `libqsvt_circuit_core.a` for `quest` or
  `spdlog` produced no match.
- Both public headers compile alone against the core target's declared usage
  requirements.

## Test Coverage and Self-Review

- Static tests prove exact fixed-width member/enum types and reject implicit
  numeric conversion in both directions for `Qubit`, `QubitOffset`, `Radians`,
  and `RegisterShape`.
- Boundary tests cover zero shape, maximum representable qubit/count behavior,
  signed offset extrema, and double extrema.
- Controls tests cover empty input, duplicates with equal and conflicting
  states, ascending sort through the maximum qubit value, state preservation,
  size/empty accessors, and caller-input immutability.
- Formatting tests cover every enumerator, all four numeric context slots,
  empty and oversized context sizes, full 32-bit path elements, the gate field,
  and both fmt specializations.
- Re-read the Task 3 brief and binding constraints after implementation. The
  public declarations match the approved interface and no later task was
  started.
- Inspected the staged index before committing: it contained exactly the six
  Task 3 files and excluded `.superpowers/`.
- An independent read-only reviewer inspected the brief, design, diff,
  untracked new files, generated artifacts, and test freshness. It found no
  Critical, Important, or Minor issue and assessed the slice ready to commit.

## Concerns and Environment Notes

No product concern or blocker remains.

An optional sandboxed `cmake --graphviz` audit could not acquire the shared
vcpkg lock and, under a non-login shell, could not resolve the cached relative
compiler names. The canonical preset build then performed a full successful
reconfigure and generation. Dependency evidence was obtained instead from the
target CMake block, generated Ninja commands/dependency metadata, source
search, and archive symbols.

The full-file `cmake-format --check` is already non-green on both modified
CMake files at the base commit; formatting either whole file would cause broad
unrelated churn. The inserted blocks follow surrounding repository style, and
the required whitespace check is clean.

During a reconfigure CMake emitted the pre-existing h5pp `CMP0219` developer
warning and the project's intentional `Building Tests` author warning. The
final scoped build and test output introduced no warning or failure.
