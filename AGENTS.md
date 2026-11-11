# AGENTS.md

Guidance for coding agents contributing to QuEST-QSVT.

## Project and authority

QuEST-QSVT is a C++23 implementation of QSP, standard QSVT, and generalized
QSVT. The shipped architecture consists of a backend-neutral immutable circuit
and transform layer plus optional QuEST 4.3 preparation, execution,
diagnostics, Hadamard workflows, and CLI programs.

Use these authorities in order:

1. production code and tests for implemented behavior;
2. the [active manual](docs/index.md) for supported theory, architecture, and
   workflows;
3. primary papers for mathematical claims; and
4. `docs/history/` only as historical provenance.

Do not present source-private symbols or build-tree IO/driver targets as
installed API.

## Configure, build, and test

Check `CMakeUserPresets.json` first when it exists. Otherwise use
`CMakePresets.json`.

```bash
# Clang or GCC debug builds
cmake --preset=unix-clang-debug
cmake --preset=unix-gcc-debug
cmake --build out/build/unix-clang-debug
ctest --preset=test-unix-clang-debug

# Documentation, rendered contracts, and fixture-backed IO
cmake --preset=unix-clang-docs
cmake --build --preset=build-unix-clang-docs \
  --target documentation_checks quest-qsvt-docs public_header_checks
ctest --preset=test-unix-clang-docs

# Backend-neutral configuration: QuEST must not be discovered
cmake --preset=unix-clang-debug \
  -B out/build/unix-clang-debug-core \
  -Dquest_qsvt_ENABLE_QUEST=OFF
cmake --build out/build/unix-clang-debug-core \
  --target public_header_checks \
           documentation_example_circuit_core \
           documentation_example_qsp_synthesis
```

Use `devenv shell` or `nix develop` for the pinned development environment.
macOS uses Clang 23 with libc++ and LLVM OpenMP; Linux uses the default
GCC/libstdc++ environment. CMake only discovers installed packages and never
downloads dependencies. HPC operators may supply packages and compiler
wrappers through `CC`, `CXX`, `CMAKE_PREFIX_PATH`, and package-specific roots.
The `system-debug`, `system-release`, and `system-docs` presets honor that
environment. Existing Unix GCC/Clang, Windows MSVC/Clang, and `nix-release`
presets remain available. The current interval target requires strict
directed rounding: GNU, Clang, and AppleClang are supported, while the retained
MSVC presets are not supported by that target.

Use fresh build directories when changing compiler, C++ standard library, or
QuEST variant. Keep both Nix lockfiles consistent; do not update dependencies
as a side effect of entering a shell. autodiff 1.1.2 and h5pp 1.11.3 are
external packages. Installed QuEST-QSVT consumers must discover autodiff
separately; the installation does not provide a standalone autodiff package.
HPX 2.0 is a required public dependency, including backend-neutral builds.
The Nix environment supplies HPX's pinned external stdexec headers and jemalloc.
QSP uses explicit sequenced or HPX execution; OpenMP remains independently
optional for QuEST and Pauli decomposition.

`quest_qsvt::intervals` is a required public dependency.
`quest_qsvt_ENABLE_INTERVALS=OFF` is intentionally rejected. QuEST, IO tests,
MPI tests, benchmarks, and documentation checks have separate options; use the
[CMake target reference](docs/reference/cmake_and_targets.md) rather than
guessing availability.

Useful focused targets and binaries include:

```bash
cmake --build out/build/unix-clang-debug \
  --target unit_tests_circuit_core unit_tests_quest_executor \
           unit_tests_qsvt unit_tests_encoding unit_tests_compat

./out/build/unix-clang-debug/test/qsvt_tools/unit_tests_circuit_core
./out/build/unix-clang-debug/test/qsvt_tools/unit_tests_quest_executor
./out/build/unix-clang-debug/test/qsvt_tools/unit_tests_qsvt_transforms
./out/build/unix-clang-debug/test/qsvt_tools/unit_tests_encoding
./out/build/unix-clang-debug/test/qsp_tools/unit_tests_qsp_solvers
./out/build/unix-clang-debug/test/driver/qsvt/unit_tests_qsvt_driver
./out/build/unix-clang-debug/test/driver/hadamard/unit_tests_hadamard_driver

./out/build/unix-clang-debug/src/driver/qsvt/qsvt_bin --help
./out/build/unix-clang-debug/src/driver/qsvt/qsvt_bin solve --help
./out/build/unix-clang-debug/src/driver/qsvt/qsvt_bin embedded --help
./out/build/unix-clang-debug/src/driver/hadamard/hadamard_test_bin --help
```

QSP oracle and inverse-catalog validation are maintainer checks, not ordinary
unit tests:

```bash
cmake --build out/build/unix-clang-debug --target qsp_oracle_validate
cmake --build out/build/unix-clang-debug \
  --target pennylane_inverse_catalog_validate
```

## Architecture boundaries

- `src/qsvt_tools/` contains the installed circuit core, projected encodings,
  standard/generalized transforms, analysis, and conditional QuEST execution,
  diagnostics, and Hadamard APIs.
- `src/qsp_tools/` contains installed phase conventions, polynomial and
  interval-assisted numerical utilities, Weiss/inverse-NLFT synthesis, and
  solver APIs. The `qsp_tools` aggregate itself is build-tree-only.
- `src/intervals/` and `src/utils/` provide installed numerical foundations.
- `src/io/` contains HDF5 matrix/state/block-encoding readers and Glaze JSON
  readers used by repository drivers. These targets are build-tree integration
  seams and are not installed consumer APIs.
- `src/driver/` contains build-tree driver libraries and the QuEST-conditional
  `qsvt_bin` and `hadamard_test_bin` programs.

The exact installed and build-tree target lists are maintained in
`docs/reference/cmake_and_targets.md` and checked against CMake configuration.
Do not rename public targets or change the installation layout without an
explicit compatibility task.

Circuit values are admitted through factories, composed as capability-typed
expressions, and frozen into immutable segmented graphs. Projected layouts,
route selection, projection, continuation, and postselection are transform
metadata and execution stages, not unitary DAG nodes. QuEST preparation owns
native resources transactionally and returns move-only prepared owners; every
prepared owner and `Qureg` must be destroyed before `finalizeQuESTEnv()`.

Payload descriptors retain admission evidence independently of immutable
exact content. Freeze-local sharing, traversal keys, preparation-local
`ContentId`, native-matrix keys, and application keys have different domains.
Use [Circuit freezing and storage](docs/architecture/circuit_freezing_and_storage.md)
and [QuEST execution](docs/architecture/quest_execution.md) before changing
identity, accounting, traversal, or prepared-resource code.

## Testing rules

- Add focused Catch2 tests beside the changed component. Do not widen the test
  matrix or repair unrelated failures unless requested.
- Test public behavior through supported targets. Production-private QSVT
  headers are available only through the exact non-installed
  `qsvt_circuit_test_access`, `qsvt_executor_test_access`,
  `qsvt_transform_test_access`, and `qsvt_hadamard_test_access` targets.
  Do not add test-side `target_include_directories()` or expose a private
  header through a public production target.
- Compile installed public headers through their target `FILE_SET`s and
  `public_header_checks`; do not maintain a separate hand-written include
  inventory.
- Create filesystem fixtures with move-only
  `test::support::TempDirectory::create()` and named `child()` paths. Do not
  invent fixed paths or another temporary-file owner. Move assignment
  transfers only after destination cleanup succeeds.
- Fixture-backed HDF5/JSON/state tests require
  `quest_qsvt_ENABLE_IO_TESTS=ON`. MPI and circuit benchmarks remain opt-in;
  benchmarks are not registered with ordinary CTest.
- `unit_tests_qsvt` and `unit_tests_compat` are aggregate build targets, not
  CTest tests. Installed-consumer directories are standalone CMake
  projects exercised by `install_tree.consumer_and_data_contract`.

## Documentation rules

- Public API comments belong in installed headers and use brief, accurate
  Doxygen. Keep source-private entities unpublished.
- Active manual pages live under `docs/theory`, `docs/architecture`,
  `docs/guides`, `docs/reference`, and `docs/development`, rooted at
  `docs/index.md`. Historical plans, roadmaps, and audits live under
  `docs/history` and are excluded from active navigation and Doxygen.
- Mathematical claims cite primary sources and name implementation/test
  evidence. Empirical claims must be dated and reproducible.
- Reader-facing flows use Mermaid; low-level arena topology may use Graphviz.
  Commit source and matching SVG. Ordinary builds consume committed figures.
- Documentation examples under `docs/examples/` are exact-byte checked against
  manual code blocks and compiled through consumer fixtures.
- Run `documentation_checks`, warning-fatal `quest-qsvt-docs`, figure
  `--check`, and `git diff --check` for documentation changes.

## Coding guidelines

- Make minimal, targeted changes and preserve unrelated work.
- Use modern C++23 best practices and idioms, including concepts, constrained
  templates, value semantics, and RAII ownership.
- Use a functional, declarative programming style: compose transformations,
  prefer immutable values, and isolate mutation and side effects at boundaries.
  Prefer STL algorithms and range-v3 views and algorithms over hand-written
  imperative loops. Use HPX algorithms with explicit execution policies for
  sequenced or parallel execution.
- Use `{fmt}` for formatting and spdlog for logging.
- Prefer `constexpr` computation and metaprogramming for work determined at
  compile time. Use Boost.Mp11 (`boost::mp11`) for type-level algorithms and
  Boost.Hana (`boost::hana`) for heterogeneous compile-time programming.
- Prefer static polymorphism and compile-time dispatch through concepts,
  templates, and overloads over dynamic polymorphism and virtual dispatch.
- Follow Eigen expression discipline. Avoid unnecessary copies; use `.eval()`
  where lifetime or aliasing requires materialization.
- Follow existing `std::optional` and `std::expected` error paths; avoid adding
  exceptions to core control flow.
- Preserve numerical stability: prefer Clenshaw evaluation for Chebyshev data,
  avoid ill-conditioned high-degree basis conversion, and keep strict
  floating-point/interval assumptions explicit.
- Keep CMake target names, presets, and install destinations stable.
- Use preset build paths in commands and examples: `out/build/<preset>/...`.

When a task is ambiguous, state a short incremental plan and verify each public
boundary it changes.

<!-- BEGIN BEADS INTEGRATION v:1 profile:minimal hash:46cd31e7 -->
## Beads Issue Tracker

This project uses **bd (beads)** for issue tracking. Run `bd prime` to see full workflow context and commands.

### Quick Reference

```bash
bd ready              # Find available work
bd show <id>          # View issue details
bd update <id> --claim  # Claim work
bd close <id>         # Complete work
```

### Rules

- Use `bd` for ALL task tracking — do NOT use TodoWrite, TaskCreate, or markdown TODO lists
- Run `bd prime` for detailed command reference and session close protocol
- Use `bd remember` for persistent knowledge — do NOT use MEMORY.md files

**Architecture in one line:** issues live in a local Dolt DB; sync uses `refs/dolt/data` on your git remote; `.beads/issues.jsonl` is a passive export. See https://github.com/gastownhall/beads/blob/main/docs/core-concepts/sync-concepts.md for details and anti-patterns.

## Agent Context Profiles

The managed Beads block is task-tracking guidance, not permission to override repository, user, or orchestrator instructions.

- **Conservative (default)**: Use `bd` for task tracking. Do not run git commits, git pushes, or Dolt remote sync unless explicitly asked. At handoff, report changed files, validation, and suggested next commands.
- **Minimal**: Keep tool instruction files as pointers to `bd prime`; use the same conservative git policy unless active instructions say otherwise.
- **Team-maintainer**: Only when the repository explicitly opts in, agents may close beads, run quality gates, commit, and push as part of session close. A current "do not commit" or "do not push" instruction still wins.

## Session Completion

This protocol applies when ending a Beads implementation workflow. It is subordinate to explicit user, repository, and orchestrator instructions.

1. **File issues for remaining work** - Create beads for anything that needs follow-up
2. **Run quality gates** (if code changed) - Tests, linters, builds
3. **Update issue status** - Close finished work, update in-progress items
4. **Handle git/sync by active profile**:
   ```bash
   # Conservative/minimal/default: report status and proposed commands; wait for approval.
   git status

   # Team-maintainer opt-in only, unless current instructions forbid it:
   git pull --rebase
   bd dolt push
   git push
   git status
   ```
5. **Hand off** - Summarize changes, validation, issue status, and any blocked sync/commit/push step

**Critical rules:**
- Explicit user or orchestrator instructions override this Beads block.
- Do not commit or push without clear authority from the active profile or the current user request.
- If a required sync or push is blocked, stop and report the exact command and error.
<!-- END BEADS INTEGRATION -->

<!-- BEGIN BEADS CODEX SETUP: generated by bd setup codex -->
## Beads Issue Tracker

Use Beads (`bd`) for durable task tracking in repositories that include it. Use the `beads` skill at `.agents/skills/beads/SKILL.md` (project install) or `~/.agents/skills/beads/SKILL.md` (global install) for Beads workflow guidance, then use the `bd` CLI for issue operations.

### Quick Reference

```bash
bd ready                # Find available work
bd show <id>            # View issue details
bd update <id> --claim  # Claim work
bd close <id>           # Complete work
bd prime                # Refresh Beads context
```

### Rules

- Use `bd` for all task tracking; do not create markdown TODO lists.
- Run `bd prime` when Beads context is missing or stale. Codex 0.129.0+ can load Beads context automatically through native hooks; use `/hooks` to inspect or toggle them.
- Keep persistent project memory in Beads via `bd remember`; do not create ad hoc memory files.

**Architecture in one line:** issues live in a local Dolt DB; sync uses `refs/dolt/data` on your git remote; `.beads/issues.jsonl` is a passive export. See https://github.com/gastownhall/beads/blob/main/docs/core-concepts/sync-concepts.md for details and anti-patterns.
<!-- END BEADS CODEX SETUP -->

## Agent skills

### Issue tracker

Use Beads (`bd`) for all task tracking. Before issue work, read
[the tracker workflow](docs/agents/issue-tracker.md).

### Triage labels

Use the five canonical triage labels. Before triaging, read
[the label mapping](docs/agents/triage-labels.md).

### Domain docs

Use a single context: root `GLOSSARY.md` and `docs/adr/`. Before codebase
exploration, read [the domain doc rules](docs/agents/domain.md).
