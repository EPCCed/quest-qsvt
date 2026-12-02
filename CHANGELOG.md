# Changelog

Notable changes to QuEST-QSVT are recorded here. Before 1.0, each minor
release may make documented source-breaking changes; see
[CMake options, presets and targets](docs/reference/cmake_and_targets.md) for
the package compatibility policy.

## 0.5.0 (2026-11-29)

This is the first public release of QuEST-QSVT, a C++23 library and set of
command-line programs for quantum signal processing (QSP) and the quantum
singular value transformation (QSVT), in both its standard and generalized
forms. Earlier versions were developed privately and are not documented here.

### What the release provides

- **Circuits and transforms.** A backend-neutral, immutable circuit layer:
  payloads are admitted through validating factories, composed as
  capability-typed expressions and frozen into segmented graphs. Standard and
  generalized QSVT transforms act on projected block encodings, and an
  analysis layer reports the error and guarantees of a transform.
- **QSP synthesis.** Classic phases and generalized (GQSP) controls are
  computed by Weiss completion and the inverse nonlinear Fourier transform.
  Contractivity admission is mandatory; certified response analysis is
  optional. Synthesis runs on an explicit sequenced or HPX parallel executor.
- **Polynomial approximation.** Certified Remez and barycentric Remez
  exchange, Chebyshev interpolation with bounded degree search, reciprocal
  approximation on gapped domains, sign, window and spectral filters,
  Jacobi–Anger expansions for Hamiltonian simulation, and constrained minimax
  approximation by simplex and active-set methods. Bounds are computed with a
  directed-rounding interval library.
- **QuEST execution.** An optional QuEST 4.3 backend provides transactional
  preparation, prepared execution, diagnostics and Hadamard overlap
  estimation. The default QuEST build is CPU/OpenMP; CUDA, cuQuantum and MPI
  variants are available on Linux.
- **Command-line programs.** `qsvt_bin solve` solves full-rank square linear
  systems and `qsvt_bin embedded` exposes the raw block-encoded register.
  `hadamard_test_bin` estimates `standard`, `matvec` and `qsvt-inverse`
  overlaps. An inverse-phase catalogue of 21 families, covering condition
  numbers from 5 to 1500 and errors from 0.1 to 0.001, is installed for the
  solve workflow.
- **Package and documentation.** `find_package(quest_qsvt 0.5 CONFIG)`
  provides backend-neutral targets and, in QuEST-enabled installations,
  `quest_qsvt::quest_executor`, `quest_qsvt::quest_diagnostics` and
  `quest_qsvt::hadamard`. The [manual](docs/index.md) covers theory,
  architecture, guides and references, and the `docs` preset builds the
  Doxygen API documentation.

### Getting started

QuEST-QSVT needs a C++23 compiler with strict directed-rounding support (GCC,
Clang or AppleClang; MSVC is not supported), CMake 3.28 or newer, Ninja and
the dependencies listed in the [README](README.md), among them HPX 2.0,
Eigen 5 and Boost 1.90. CMake never downloads dependencies; the Nix flake and
devenv environment provide all of them:

```bash
devenv shell      # or: nix develop
cmake --workflow --preset debug
```

[Getting started](docs/guides/getting_started.md) covers GPU, HPC and
site-provided dependencies, installation and a first circuit.

### Tested configuration

This release was validated on x86_64 Linux with GCC 16.2 from the pinned
environment. The QuEST-enabled debug build passes its 779 tests, the release
build its 769 tests and the backend-neutral build its 552 tests, each without
compiler warnings, and the Doxygen build is free of warnings. The environment
also defines aarch64 Linux and Apple silicon macOS (Clang with libc++)
configurations.

### Known limitations

- **C++ module scanning.** The library is built with module scanning disabled.
  With scanning enabled, as it is by default for C++20 and later targets from
  CMake 3.28, GCC 16 fails with an internal compiler error in the HPX and
  stdexec headers used by the QSP solver. Set `CMAKE_CXX_SCAN_FOR_MODULES` to
  `OFF` in projects that use the package; `find_package(quest_qsvt)` warns
  when scanning is enabled.
- **Certification from the command line.** `qsvt_bin` uses synthesized phases
  or controls when synthesis completes cleanly, but has no options for
  response analysis or certified acceptance; these are available through the
  library.
- **Very small solve outputs.** `qsvt_bin solve` rejects an extracted solution
  block whose norm is at most 1e-15, below the rounding floor of the simulated
  state, rather than writing a normalized result.
- **Distributed execution.** With distributed QuEST execution, QSP synthesis
  is limited to one worker.
- **Compatibility.** The package uses `SameMinorVersion` compatibility, so a
  0.5 installation does not satisfy a request for 0.4, and the reverse.

### Licence

QuEST-QSVT is released under the MIT licence; see [LICENSE.md](LICENSE.md).
