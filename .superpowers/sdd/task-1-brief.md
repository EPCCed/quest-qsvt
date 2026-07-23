### Task 1: Quarantine unsupported sampling headers and enforce public-header self-containment

**Files:**
- Create: `cmake/AddPublicHeaderChecks.cmake`
- Create: `test/public_headers/CMakeLists.txt`
- Modify: `CMakeLists.txt`
- Modify: `src/qsvt_tools/CMakeLists.txt`
- Modify: `test/CMakeLists.txt`
- Delete: `src/qsvt_tools/include/sampling/channel.hpp`
- Delete: `src/qsvt_tools/include/sampling/ensemble.hpp`
- Delete: `src/qsvt_tools/include/sampling/stochastic.hpp`
- Modify: `AGENTS.md`
- Modify: `README.md`

**Interface and build contract:**

```cmake
add_public_header_checks(
  TARGET qsvt_tools
  FILE_SET qsvt_headers
  CHECK_TARGET public_header_checks
)
```

The helper reads `HEADER_SET_qsvt_headers`, strips each header's `include/` base prefix, generates one build-tree translation unit containing only that public include path (for example `#include <circuit.hpp>`), links the owning target for its declared include contract, and adds all object targets to `public_header_checks`. The install-tree consumers in Task 23 separately compile `<quest_qsvt/qsvt_tools/circuit.hpp>`. The helper must not use one omnibus translation unit because incidental include order would hide missing dependencies.

- [ ] Add `public_header_checks` while the three sampling headers are still in `qsvt_headers`.
- [ ] Configure and build the check target; record the expected failure from the broken sampling include as the red test.

```bash
cmake --preset=clion-clang-debug
cmake --build out/build/clion-clang-debug --target public_header_checks --parallel 4
```

Expected: compilation fails in a sampling header without relying on any unrelated source regression.

- [ ] Remove the three sampling prototypes from the public file set and delete them. Do not retain forwarding headers or deprecated declarations.
- [ ] Until Task 23 removes QuEST from backend-neutral declarations, make `QuEST::QuEST` a public dependency of the legacy `qsvt_tools` target because its current installed headers expose `Qureg`; the final split moves that dependency to executor targets only.
- [ ] Update the README roadmap to say the channel/stochastic layer follows the deterministic milestone and has no provisional public API.
- [ ] Replace the provisional stochastic class/API snippet in `AGENTS.md` with the approved staged boundary: deterministic typed DAG and QuEST executor first, then a separately designed channel layer and stochastic QSVT.
- [ ] Correct the contributor guide's classic JSON example to include the required `pyqsp-wx-symmetric` or `pyqsp-wx-laurent` convention tag; retain paper-native generalized `phi`/`psi` without `lambda`.
- [ ] Build all supported public headers independently and run the existing focused deterministic tests.

```bash
cmake --build out/build/clion-clang-debug \
  --target public_header_checks unit_tests_gates unit_tests_qsvt unit_tests_hadamard \
  --parallel 4
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_gates
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_qsvt
./out/build/clion-clang-debug/test/qsvt_tools/unit_tests_hadamard
git diff --check
```

- [ ] Commit.

```text
build: quarantine unsupported sampling headers
```

