# QuEST-QSVT manual

This is the entry point for the current QuEST-QSVT documentation. Production
code and tests define implementation behavior; the mathematical pages cite the
theory used to interpret that behavior. Public installed APIs are identified
explicitly, while build-tree and source-private details are labelled as such.

Start with [Getting started](guides/getting_started.md) for a supported build,
installed-package, and first-circuit path.

## Researcher and theory path

Read these pages in order when the mathematical convention and theorem
premises matter:

1. [Mathematical foundations](theory/mathematical_foundations.md)
2. [QSP conventions](theory/qsp_conventions.md)
3. [Polynomial approximation and synthesis](theory/polynomial_approximation_and_synthesis.md)
4. [Standard QSVT](theory/qsvt.md)
5. [Generalized QSVT](theory/gqsvt.md)
6. [Guarantees and numerics](theory/guarantees_and_numerics.md)

## Library and C++ user path

- [Circuit-to-QuEST walkthrough](guides/circuit_to_quest.md) — build, freeze,
  inspect, prepare, and execute a two-qubit Bell-state circuit.
- [C++ API guide](guides/cpp_api.md) — installed targets, circuit construction,
  transforms, and prepared execution.
- [QSP synthesis guide](guides/qsp_synthesis.md) — polynomial admission,
  classic phases, and generalized controls.
- [FFT interpolation](guides/fft_interpolation.md) — explicit Chebyshev grids,
  bounded approximation search, and synthesis composition.
- [Reciprocal approximation](guides/reciprocal_approximation.md) — physical
  inverse promises, explicit constructors, and actual-target admission.
- [Interval library guide](intervals.md) — strict directed rounding, interval
  values, parsing, formatting, and supported operations.

## CLI operator path

- [QSVT command-line workflows](guides/qsvt_cli.md) — `solve` and `embedded`.
- [Hadamard overlap workflows](guides/hadamard.md) — standard, matrix-vector,
  and inverse-QSVT overlap reports.
- [File formats](reference/file_formats.md) — matrix, state, block-encoding,
  phase/control, polynomial, and inverse-catalog data.
- [CLI options and error boundaries](reference/cli_and_errors.md) — option
  compatibility, MPI restrictions, and structured failure domains.

## Architecture path

- [System overview](architecture/system_overview.md)
- [Circuit expressions](architecture/circuit_expressions.md)
- [Circuit freezing and storage](architecture/circuit_freezing_and_storage.md)
- [Transforms and analysis](architecture/transforms_and_analysis.md)
- [QuEST execution](architecture/quest_execution.md)
- [IO and drivers](architecture/io_and_drivers.md)

## Contributor and verifier path

- [CMake options, presets, and targets](reference/cmake_and_targets.md)
- [Testing, oracles, and benchmarks](reference/testing_oracles_and_benchmarks.md)
- [Approximation comparison campaigns](development/approximation_comparison.md)
- [Analytic filter comparison prototypes](development/analytic_filter_comparison.md)
- [Reciprocal comparison prototypes](development/reciprocal_comparison.md)
- [Profiling QSP and QSVT](development/profiling.md)
- [Correctness and evidence](development/correctness_and_evidence.md)
- [Documentation maintenance](development/documentation.md)

The generated Doxygen API is produced by the `quest-qsvt-docs` target. In the
documentation preset its entry page is
`out/build/unix-clang-docs/docs/html/index.html`.
