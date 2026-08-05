# QuEST-QSVT

QuEST-QSVT is a C++23 implementation of Quantum Signal Processing (QSP),
standard Quantum Singular Value Transformation (QSVT), and generalized QSVT.
It provides a backend-neutral immutable circuit and transform layer, optional
QuEST 4.3 preparation and execution, and repository CLI workflows for linear
solves, embedded simulations, and Hadamard overlap estimation.

Projectors and postselection belong to transform execution metadata rather
than the unitary circuit registry.

## Supported configurations

- C++23 with GNU, Clang, or AppleClang strict directed-rounding support;
- backend-neutral core with `quest_qsvt_ENABLE_QUEST=OFF`;
- QuEST-enabled execution, diagnostics, drivers, and Hadamard workflows with
  `quest_qsvt_ENABLE_QUEST=ON`; and
- optional documentation, fixture-backed IO, MPI, and benchmark checks.

The interval target is a required public dependency. Configuring
`quest_qsvt_ENABLE_INTERVALS=OFF` is rejected. The MSVC presets remain visible
but are not supported by the current strict directed-rounding target. Most
presets use vcpkg and require `VCPKG_ROOT`; `nix-release` uses its supplied
toolchain instead.

## Quick start: backend-neutral core

With CMake 3.30 or newer, Ninja, Clang, and `VCPKG_ROOT` configured:

```bash
cmake --preset=unix-clang-docs \
  -B out/build/unix-clang-docs-core \
  -Dquest_qsvt_ENABLE_QUEST=OFF
cmake --build out/build/unix-clang-docs-core \
  --target documentation_example_circuit_core \
           documentation_example_qsp_synthesis \
           public_header_checks
./out/build/unix-clang-docs-core/test/documentation/documentation_example_circuit_core
```

For a QuEST-enabled build, provide a discoverable QuEST package and use the
preset's default `quest_qsvt_ENABLE_QUEST=ON` configuration. The complete
setup, install, and first-program paths are in
[Getting started](docs/guides/getting_started.md).

## Supported installed boundary

The installed package exports backend-neutral targets for configuration,
utilities, intervals, QSP conventions and synthesis, circuit construction,
transforms, analysis, and the `quest_qsvt::qsvt_tools` aggregate. A
QuEST-enabled install additionally exports `quest_qsvt::quest_executor`,
`quest_qsvt::quest_diagnostics`, and `quest_qsvt::hadamard`.

IO readers and driver libraries are build-tree integration targets, not
installed consumer APIs. See the authoritative
[target inventory](docs/reference/cmake_and_targets.md) for exact target names
and availability.

## Executables

QuEST-enabled builds provide:

- `qsvt_bin solve` for full-rank square linear-system workflows;
- `qsvt_bin embedded` for explicit block-encoded register workflows; and
- `hadamard_test_bin` with `standard`, `matvec`, and `qsvt-inverse`
  subcommands.

```bash
./out/build/unix-clang-debug/src/driver/qsvt/qsvt_bin --help
./out/build/unix-clang-debug/src/driver/qsvt/qsvt_bin solve --help
./out/build/unix-clang-debug/src/driver/qsvt/qsvt_bin embedded --help
./out/build/unix-clang-debug/src/driver/hadamard/hadamard_test_bin --help
```

## Documentation

- [Active theory, architecture, guides, and references](docs/index.md)
- [Documentation build and validation](docs/development/documentation.md)
- Generated Doxygen API after a docs build:
  `out/build/unix-clang-docs/docs/html/index.html`

```bash
cmake --preset=unix-clang-docs
cmake --build --preset=build-unix-clang-docs \
  --target documentation_checks quest-qsvt-docs public_header_checks
```

Historical plans, roadmaps, and dated audits are archived separately and are
excluded from the active manual and generated API.

## License

See `LICENSE.md` in the repository root.
