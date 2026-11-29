# AGENTS.md

Guidance for coding agents contributing to QuEST-QSVT.

## Project and authority

QuEST-QSVT is a C++23 implementation of QSP, standard QSVT, and generalized
QSVT. The shipped architecture consists of a backend-neutral immutable circuit
and transform layer plus optional QuEST 4.3 preparation, execution,
diagnostics, Hadamard workflows, and CLI programs.

Use these authorities in order:

1. production code and tests for implemented behavior;
2. the [manual](docs/index.md) for supported theory, architecture, and
   workflows; and
3. primary papers for mathematical claims.

Do not present source-private symbols or build-tree IO/driver targets as
installed API.

## Configure, build, and test

Work inside `devenv shell` or `nix develop`; the presets take the compiler and
packages from that environment. Personal presets belong in the untracked
`CMakeUserPresets.json`.

```bash
cmake --workflow --preset debug        # configure, build, ctest
cmake --workflow --preset core-debug   # backend-neutral: QuEST must not be found

cmake --preset docs                    # Doxygen + IO reader tests
cmake --build --preset docs --target quest-qsvt-docs
ctest --preset docs
```

Other presets: `release`, `gcc-debug`, `gcc-release`, `clang-debug`,
`clang-release`. Binaries live under `out/build/<preset>/`, for example
`out/build/debug/test/qsp_tools/unit_tests_qsp_solvers` and
`out/build/debug/src/driver/qsvt/qsvt_bin`.

macOS uses Clang 23 with libc++ and LLVM OpenMP; Linux uses the default
GCC/libstdc++ environment. CMake only discovers installed packages and never
downloads dependencies. HPC operators may supply packages and compiler
wrappers through `CC`, `CXX`, `CMAKE_PREFIX_PATH`, and package-specific roots.
The interval target requires strict directed rounding: GNU, Clang, and
AppleClang are supported; MSVC is not.

Use fresh build directories when changing compiler, C++ standard library, or
QuEST variant. Keep both Nix lockfiles consistent; do not update dependencies
as a side effect of entering a shell. autodiff 1.1.2 and h5pp 1.11.3 are
external packages; installed consumers must discover autodiff separately.
HPX 2.0 is a required public dependency, including backend-neutral builds.
QSP uses explicit sequenced or HPX execution; OpenMP remains independently
optional for QuEST and Pauli decomposition. MPI is linked only when the QuEST
package was built with it.

`quest_qsvt::intervals` is always built and is a public dependency of the QSP
utilities and transforms. See the [CMake reference](docs/reference/cmake_and_targets.md) for every option.

Regenerate committed reference data only deliberately:
`qsp_oracle_regen` (external QSP fixtures) and
`pennylane_inverse_catalog_regen` (compiled inverse catalog).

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

The installed and build-tree target lists are maintained in
`docs/reference/cmake_and_targets.md`. Do not rename public targets or change
the installation layout without an explicit compatibility task.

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

- Tests check behaviour: numerical results against independent references,
  public validation and typed failures, and CLI workflows. Do not add
  meta-tests (of the build, documentation, header self-containment, install
  layout, or test helpers) or tests of the OS or dependencies.
- Register programs with `quest_qsvt_add_test()` in the suite's
  `CMakeLists.txt`; see [Testing](docs/reference/testing.md). Use `QUEST` for
  programs that need a QuEST environment and `HEAVY` for template-heavy QSP
  code.
- Tests that need production-private QSVT headers link `qsvt_test_support`;
  never expose a private header through a production target.
- Create filesystem fixtures with `test::support::TempDirectory::create()` and
  `child()`; do not invent fixed paths.
- IO reader tests need `quest_qsvt_ENABLE_IO_TESTS=ON`; the MPI test needs
  `quest_qsvt_ENABLE_MPI_TESTS=ON` and an MPI-enabled QuEST.
- Do not widen the test matrix or repair unrelated failures unless requested.

## Documentation rules

- Public API comments belong in installed headers and use brief, accurate
  Doxygen. Keep source-private entities unpublished.
- Manual pages live under `docs/theory`, `docs/architecture`, `docs/guides`,
  `docs/reference`, and `docs/development`, rooted at `docs/index.md`.
- Write in British academic English with Oxford spelling: `-ize` (matching
  identifiers such as `normalize` and `generalized`) but `analyse`,
  `behaviour`, `centre`, `catalogue` and `modelled`. Prefer plain, precise
  prose to jargon; keep identifiers in backticks unchanged.
- Mathematical claims cite primary sources. Empirical claims must be dated and
  reproducible.
- Reader-facing flows use Mermaid; low-level arena topology may use Graphviz.
  Commit the source and the SVG produced by `python docs/figures/render.py`.
- Guide examples in `docs/examples/` are built with
  `-Dquest_qsvt_BUILD_EXAMPLES=ON`; keep guide code blocks in step with them.
- Check documentation changes with a warning-free `quest-qsvt-docs` build and
  `git diff --check`.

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

- Issue tracker: Beads (`bd`), as described above.
- Triage labels: `needs-triage`, `needs-info`, `ready-for-agent`,
  `ready-for-human`, and `wontfix`; apply with `bd label add <id> <label>`.
  Use Beads status and dependencies, not labels, to track progress.
- Domain language: root `GLOSSARY.md`.
