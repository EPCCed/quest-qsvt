# Task 5 implementation report

## Outcome

Implemented the user-guide, reference, correctness-evidence, and compiled
example layer for the documentation overhaul. The Task 5 commit uses
`docs(guides): cover workflows formats and verification`.

The change contains five guides, four references, one development-evidence
page, three exact compiled examples, and the minimal documentation/install
consumer wiring needed to compile those sources. It does not change production
source, public API, runtime behavior, README/navigation, the final documentation
index, or archive material.

## Deliverables

- `docs/guides/getting_started.md` gives core-only and QuEST-enabled configure,
  build, test, install, and first-circuit routes.
- `docs/guides/qsp_synthesis.md` covers tagged classic phases, generalized
  controls, polynomial admission and basis parameters, numerical evidence, and
  a synthesis-to-transform example.
- `docs/guides/qsvt_cli.md` distinguishes original-space solve from raw embedded
  execution, including catalog/custom scale, routes, state/output semantics,
  postselection, ownership, and MPI restrictions.
- `docs/guides/cpp_api.md` maps installed capability targets, strong factory
  boundaries, errors, content identity, accounting, and prepared QuEST
  lifetimes.
- `docs/guides/hadamard.md` documents standard, matrix-vector, and inverse-QSVT
  overlap workflows, report fields, scaling, catalog behavior, postselection,
  modulus pass, and distributed reporting.
- `docs/reference/cmake_and_targets.md` inventories options, presets, all
  installed target markers, build-tree-only target markers, installed
  executables, developer targets, and package data.
- `docs/reference/file_formats.md` is the canonical dense/CSR/CSC matrix,
  state-vector, serialized block-encoding, tagged QSP/GQSP/polynomial JSON, and
  inverse-catalog reference.
- `docs/reference/cli_and_errors.md` records the option compatibility matrix and
  component-specific error domains.
- `docs/reference/testing_oracles_and_benchmarks.md` separates ordinary CTest,
  fixture-backed IO, compile failures, installed consumers, offline and locked
  live oracles, catalog generation, MPI acceptance, benchmarks, and
  unregistered developer programs.
- `docs/development/correctness_and_evidence.md` defines the evidence hierarchy,
  numerical and transform reasoning, ownership/resource claims, verification
  selection, and completion-reporting standard.

## Exact examples and consumer wiring

The checked examples are:

- `docs/examples/circuit_core.cpp` for expression, freeze, storage, and
  recording;
- `docs/examples/qsp_synthesis.cpp` for NLFT classic synthesis and standard
  transform admission; and
- `docs/examples/quest_executor.cpp` for nested environment, prepared owner,
  register, execution, and teardown lifetimes.

Each guide block is preceded by a `documentation-example` marker and matches
its complete source bytes including the trailing newline. The build-tree
documentation CMake file adds the core/synthesis targets in both architectural
configurations and the executor target only with QuEST. The existing installed
core consumer compiles both backend-neutral files; the QuEST consumer compiles
the executor file. The documentation source scanner therefore receives the
actual enabled target source set rather than a hand-maintained example list.

## Audited contracts

- The installed package always exports 12 namespaced targets; QuEST-enabled
  packages add executor, diagnostics, and Hadamard. The ten IO/driver aliases
  documented as build-tree-only are absent from package exports.
- QuEST is conditional, while intervals remain required. Core-only and
  QuEST-enabled package configurations were independently configured and
  consumed.
- Matrix dtype dispatch, dense/sparse representation detection, one-based
  sparse normalization, pointer/index checks, and explicit driver densification
  follow the reader implementation.
- State IO requires one-dimensional `/state/vector`, mandatory length/dtype
  metadata, complex-128 or real-64 aliases, and exact length agreement. The
  unchecked `Eigen::Index` representability limitation is stated.
- Stored block encodings validate metadata and geometry at IO, then rely on the
  projected-encoding factory for numerical oracle/isometry admission.
- JSON documents the two supported tagged classic conventions, paper-native
  `phi`/`psi`, rejection of obsolete generalized keys, all six polynomial
  bases, exact parameter handling, and Laurent minimum-order behavior.
- The 21-family inverse catalog, covering-bucket selection, requested-to-looser
  retry order, explicit-QSP precedence, and reciprocal scale are documented.
- Solve and embedded state/output/postselection semantics remain separate;
  solve preserves absolute generalized success mass until physical
  reconstruction. Distributed solve/output/verbose restrictions are explicit.
- Prepared examples and prose destroy Quregs and prepared owners before QuEST
  finalization. Cold/warm behavior and bounded accounting are not promoted to
  allocator or RSS claims.
- No unsupported performance numbers were added. Benchmark discussion is
  limited to commands, measured stages, telemetry schema, and the requirement
  to record host/configuration provenance.

## Verification commands and results

- Exact example source check through the documentation validator helper:
  `exact documentation examples: 3/3`.
- `clang-format --dry-run --Werror docs/examples/*.cpp`: passed after final
  formatting, followed by a fresh exact-block comparison.
- QuEST-enabled build-tree examples: all three targets compiled and all three
  executables returned success.
- Core-only build-tree examples: circuit and synthesis targets compiled and
  both executables returned success.
- The core-only package was installed to a temporary prefix. Its consumer
  configured successfully, compiled the original two consumer targets plus the
  two exact examples, and all four executables returned success.
- The QuEST-enabled package was installed to a separate temporary prefix. Its
  consumer configured successfully, compiled the original executor consumer
  and exact executor example, and both executables returned success.
- Focused CTest filter covering QSP solver, HDF5/JSON/state IO, QSVT driver and
  CLI, and Hadamard driver and CLI: 102 of 102 tests passed in 9.33 seconds.
  This includes committed/offline QSP fixture consumption and representative
  inverse-catalog synthesis.
- `python docs/figures/render.py --check`: passed outside the sandbox for all
  committed figure pairs.
- Fresh warning-fatal `quest-qsvt-docs` and
  `documentation_doxygen_output_checks` builds passed in both the QuEST-enabled
  and core-only configurations after the final Markdown/example edit.
- The configured active-Markdown validator confirmed all three Task 5 example
  blocks and links before reaching pre-Task-6 repository gaps. The complete
  contract remains intentionally unavailable until Task 6 adds `docs/index.md`
  and removes existing placeholder markers/forbidden roadmap text; the current
  validator also sees Markdown/SVG files in the renderer's ignored
  `node_modules` tree. Task 5 did not change that contract or create the final
  index.
- Final forbidden-placeholder and control-character scans over Task 5 Markdown
  were clean.
- `git -c lfs.storage=/tmp/quest-qsvt-docs-lfs diff --check`: passed.

## Oracle and catalog drift retained as evidence

The locked live QSP validator was invoked as
`cmake --build out/build/unix-clang-docs --target qsp_oracle_validate
pennylane_inverse_catalog_validate -j1`. It resolved its declared `uv`
environment and ran, but `qsp_oracle_validate` failed exact comparison because
regeneration under the current Python 3.14 toolchain changes floating-point
spellings and a small number of external phase/sample values. The first failed
target stopped Ninja before the catalog command. No fixture was regenerated.

The catalog validator was then invoked separately as
`cmake --build out/build/unix-clang-docs --target
pennylane_inverse_catalog_validate -j1`. It ran and failed exact comparison.
Its temporary regeneration differs from committed generated tables, including
large coefficient/content differences in high-kappa shards and broad formatting
differences. No generated catalog source was changed.

A base-input audit compared `pyproject.toml`, `uv.lock`, both validator and
generator pairs, committed QSP fixtures, `inverse.h5`, and all compiled catalog
sources with base `a301da68e2a079cc1a8bf74d19a662bf090b7ceb`; it produced no
changed paths. The validators were not rerun in a separate base worktree, but
they therefore ran against base-identical scripts, dependencies, fixtures,
dataset, and generated production inputs. These are existing data-provenance
failures outside the documentation-only Task 5 scope; ordinary C++ tests using
the committed fixtures and representative catalog families are green.

## Environment notes

- Initial sandboxed Catch discovery could not write its runtime listing, and
  fixture generation could not download locked HDF5 dependencies. Re-running
  the focused build with approved external access resolved both environmental
  constraints.
- The installed autodiff config placed under the `lib64` prefix references a
  `lib` sibling. Installed-consumer verification therefore selected the
  repository's vendored `autodiff_DIR`, matching the dependency package used by
  the project build; the Task 5 examples and quest-qsvt exports themselves then
  compiled and ran.
- Mermaid verification required the approved out-of-sandbox run so Chromium
  could launch. No figure source or SVG changed.
