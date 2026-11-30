# QuEST-QSVT

QuEST-QSVT is a C++23 implementation of Quantum Signal Processing (QSP),
standard Quantum Singular Value Transformation (QSVT), and generalized QSVT.
It provides a backend-neutral immutable circuit and transform layer, QSP phase
and control synthesis with numerical and certified analysis, optional QuEST 4.3
preparation and execution, and command-line workflows for linear solves,
embedded simulations, and Hadamard overlap estimation.

## Requirements

- A C++23 compiler with strict directed-rounding support: GCC, Clang, or
  AppleClang (MSVC is not supported).
- CMake 3.28 or newer and Ninja.
- HPX 2.0, Eigen 5, Boost 1.90, fmt, spdlog, range-v3, autodiff, glaze, HDF5,
  h5pp, and pocketfft (or FFTW); QuEST 4.3 and CLI11 for the QuEST-enabled
  build; Catch2 for the tests.

CMake only discovers installed packages and never downloads dependencies. The
pinned development environment provides all of them (via Nix or Spack 1.2+):

```bash
devenv shell                 # or: nix develop
# or without Nix/devenv (Spack 1.2+):
spack env activate envs/gcc16
```

If checking out from Git without automatic LFS hydration, pull the HDF5 test
fixtures once with `git lfs pull`.

macOS uses Clang with libc++ and LLVM OpenMP; Linux uses GCC and libstdc++.
The default QuEST package is a portable CPU/OpenMP build. Linux users can opt
into CUDA, cuQuantum, and MPI with `nix develop .#gpu`; see
[Getting started](docs/guides/getting_started.md) for Spack, GPU, HPC, and
operator-provided dependency setups.

## Build and test

```bash
cmake --workflow --preset debug
```

configures, builds, and runs the test suite in `out/build/debug`. Other presets:

| Preset | Purpose |
| --- | --- |
| `release` | Optimized build with debug information |
| `core-debug` | Backend-neutral core without QuEST |
| `docs` | Debug build plus Doxygen and the IO reader tests |
| `gcc-*`, `clang-*` | Force a specific compiler |
| `spack-gcc-debug`, `spack-gcc-release`, `spack-gcc-docs` | Build directly against `envs/gcc16/.spack-env/view` |
| `spack-hpc-release` | Build against `envs/hpc/.spack-env/view` using site `CC`/`CXX` |

Personal settings go in an untracked `CMakeUserPresets.json`; see
`CMakeUserPresets.json.example` (`local-debug` and `local-release` honor the
active `devenv`, Nix, or Spack environment, and `local-spack-*` target
`envs/gcc16` directly). Options and targets are listed in
[CMake options, presets, and targets](docs/reference/cmake_and_targets.md),
and the test layout in [Testing](docs/reference/testing.md).

## Command-line programs

QuEST-enabled builds provide:

- `qsvt_bin solve` for full-rank square linear systems;
- `qsvt_bin embedded` for explicit block-encoded register workflows; and
- `hadamard_test_bin` with `standard`, `matvec`, and `qsvt-inverse`
  subcommands.

```bash
./out/build/debug/src/driver/qsvt/qsvt_bin --help
./out/build/debug/src/driver/hadamard/hadamard_test_bin --help
```

See the [QSVT CLI guide](docs/guides/qsvt_cli.md) and the
[Hadamard guide](docs/guides/hadamard.md).

## Using the library

An installation exports a CMake package:

```cmake
find_package(quest_qsvt CONFIG REQUIRED)
target_link_libraries(app PRIVATE quest_qsvt::qsvt_tools)
```

The backend-neutral package exports configuration, utilities, intervals, QSP
conventions and synthesis, circuit construction, transforms, and analysis
targets. A QuEST-enabled package additionally exports
`quest_qsvt::quest_executor`, `quest_qsvt::quest_diagnostics`, and
`quest_qsvt::hadamard`. Start with the
[circuit-to-QuEST walkthrough](docs/guides/circuit_to_quest.md) and the
[C++ API guide](docs/guides/cpp_api.md).

## Documentation

The manual starts at [docs/index.md](docs/index.md): theory, architecture,
guides, and references. Build the Doxygen API with the `docs` preset:

```bash
cmake --preset docs
cmake --build --preset docs --target quest-qsvt-docs
```

The entry page is `out/build/docs/docs/html/index.html`.

## Licence

See `LICENSE.md` in the repository root.
