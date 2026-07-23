# Task 1 Report: Quarantine unsupported sampling headers

## Status

DONE

- Branch: `codex/deterministic-typed-dag`
- Base commit: `264779b`
- Task commit: `134a52af530ecd6c7df9c20f3ecf0ade92b024d6`
- Commit message: `build: quarantine unsupported sampling headers`
- Product diff: 10 files, 134 insertions, 254 deletions

## Implemented scope

- Added `add_public_header_checks(TARGET ... FILE_SET ... CHECK_TARGET ...)`.
  It reads `HEADER_SET_<name>` and `HEADER_DIRS_<name>`, derives the public
  include path, generates one build-tree source per header containing only that
  include, links each object target to the owning target's declared usage
  requirements, and attaches every object target to the requested aggregate
  target.
- Registered `qsvt_tools/qsvt_headers` as `public_header_checks` under the test
  build.
- Made `QuEST::QuEST` public on the legacy `qsvt_tools` target, as required
  until the later executor split removes QuEST types from backend-neutral
  declarations.
- Removed `sampling/channel.hpp`, `sampling/ensemble.hpp`, and
  `sampling/stochastic.hpp` from `qsvt_headers` and deleted them. No forwarding
  headers or deprecated declarations remain.
- Updated `README.md` and `AGENTS.md` to state the deterministic typed-DAG and
  QuEST-executor milestone comes first; the channel/stochastic layer requires a
  separate later design and has no provisional public API.
- Corrected `AGENTS.md` JSON examples so classic py-qsp inputs carry an explicit
  `pyqsp-wx-symmetric` or `pyqsp-wx-laurent` tag, while generalized input is the
  paper-native `phi`/`psi` pair without `lambda`.

No typed-DAG, channel-node, stochastic-ensemble, density-matrix-policy, or RNG
implementation was started.

## Strict TDD evidence

### Test harness first

The public-header helper, aggregate target, and CMake wiring were added while
all three sampling headers were still in `qsvt_headers`.

Configure command:

```bash
cmake --preset=clion-clang-debug
```

Relevant result: exit 0; configure and generation completed and wrote
`out/build/clion-clang-debug`.

### RED 1: declared public dependency contract

Command:

```bash
cmake --build out/build/clion-clang-debug --target public_header_checks --parallel 4
```

Result: exit 1. Independent supported headers exposed the expected legacy
dependency defect before sampling could be isolated:

```text
src/qsvt_tools/include/gates/base.hpp:5:10: fatal error: 'quest.h' file not found
ninja: build stopped: subcommand failed.
```

Minimal implementation: changed the legacy target's existing
`QuEST::QuEST` edge from `PRIVATE` to `PUBLIC`, exactly as Task 1 requires.

### Required RED: unsupported sampling headers

After reconfiguring with the dependency contract corrected, the same command
was rerun unchanged:

```bash
cmake --build out/build/clion-clang-debug --target public_header_checks --parallel 4
```

Result: exit 1, now isolated to all three unsupported sampling headers:

```text
sampling/channel.hpp:13:10: fatal error: 'block_encoding.hpp' file not found
sampling/ensemble.hpp:13:10: fatal error: 'block_encoding.hpp' file not found
sampling/stochastic.hpp:14:10: fatal error: 'block_encoding.hpp' file not found
ninja: build stopped: subcommand failed.
```

This is the required RED failure: each stale prototype fails in its own
translation unit, with no unrelated source regression obscuring it.

Minimal implementation: removed the three prototypes from the public file set
and deleted them; they were not repaired or adapted.

### GREEN: supported public headers

Command:

```bash
cmake --build out/build/clion-clang-debug --target public_header_checks --parallel 4
```

Result: exit 0; the build completed `[45/45]`. The generated graph contains 19
active object targets for the 19 supported headers. Spot checks of generated
sources were exactly:

```cpp
#include <qsvt.hpp>
#include <encoding/block_encoding.hpp>
#include <gates/base.hpp>
```

Each line above is from a different generated translation unit.

## Complete verification

Fresh verification after the final formatter-only edit:

```bash
cmake --build out/build/clion-clang-debug \
  --target public_header_checks unit_tests_gates unit_tests_qsvt unit_tests_hadamard \
  --parallel 4
```

Result: exit 0; no compiler warnings or errors.

```bash
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_gates
```

```text
All tests passed (123 assertions in 17 test cases)
```

```bash
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_qsvt
```

```text
All tests passed (2048 assertions in 32 test cases)
```

```bash
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_hadamard
```

```text
All tests passed (51 assertions in 3 test cases)
```

```bash
git diff --check
cmake-format --check cmake/AddPublicHeaderChecks.cmake test/public_headers/CMakeLists.txt
```

Result: both exited 0 with no output.

## Files changed in commit

Created:

- `cmake/AddPublicHeaderChecks.cmake`
- `test/public_headers/CMakeLists.txt`

Modified:

- `CMakeLists.txt`
- `src/qsvt_tools/CMakeLists.txt`
- `test/CMakeLists.txt`
- `AGENTS.md`
- `README.md`

Deleted:

- `src/qsvt_tools/include/sampling/channel.hpp`
- `src/qsvt_tools/include/sampling/ensemble.hpp`
- `src/qsvt_tools/include/sampling/stochastic.hpp`

`.superpowers/` was never staged or committed.

## Self-review

- Re-read the Task 1 brief and binding global constraints line by line; every
  listed change is present and no later typed-DAG work was started.
- Confirmed the generated target graph has one active object target per public
  header (19 total), rather than an omnibus translation unit.
- Confirmed the generated include path is relative to the file set's `include/`
  base and every object target consumes the owning target's public contract.
- Confirmed CMake APIs used by the helper are available in the repository's
  minimum CMake 3.28 contract.
- Searched production sources for the deleted sampling includes and provisional
  class/function names. No surviving channel/stochastic API was found; only the
  implementation plan's deletion references remain.
- Confirmed the contributor examples preserve explicit py-qsp convention tags,
  phase order semantics, and paper-native generalized `phi`/`psi` input.
- Ran the repository CMake formatter on both new files and repeated the full
  required verification afterward.
- An independent read-only reviewer found no Critical, Important, or Minor
  issues and assessed the change ready to commit.
- Inspected the staged index before committing: it contained exactly the ten
  Task 1 files and excluded `.superpowers/`.

## Concerns and environment notes

No product concerns or blockers.

The first sandboxed configure attempt could not access the shared vcpkg lock
and lacked the login-shell LLVM path. The exact configure command was rerun with
narrow access to the shared vcpkg directory and succeeded. CMake 4.4 emitted the
pre-existing h5pp `CMP0219` developer warning and the project's intentional
`Building Tests` author warning during configure; the final scoped build and
tests introduced no warnings or failures.

The QuEST 4.3 requirement remains binding for later executor work. Task 1 only
exposes the legacy QuEST dependency transitively and does not begin executor
implementation.
