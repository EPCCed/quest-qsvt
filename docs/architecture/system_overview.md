# System overview

QuEST-QSVT is divided at the simulator. Phase synthesis, projected encodings,
immutable circuits, the choice of transform route and analytical reports do not
depend on any backend; QuEST is needed only to prepare, execute or empirically
diagnose a circuit, or to embed it in a Hadamard workflow. The IO libraries and
the two command-line programs are applications built on the library, not part
of its installed interface.

![Installed, build-tree, and developer-only targets occupy distinct boundaries.](../figures/architecture_target_boundaries.svg)

The division matters to users and maintainers alike: a build with
`quest_qsvt_ENABLE_QUEST=OFF` must build and test the deterministic core without
looking for QuEST, and a QuEST-enabled build adds native execution without
changing the model of circuits or transforms.

The installed QSP interface schedules its work on an executor supplied by the
caller, one of the supported HPX executors. A single graph of futures and
dataflow operations, assembled statically, covers the optional Remez
approximation, preparation of the target, certified disc-norm admission, Weiss
completion, the inverse NLFT, numerical lowering, and publication of the result
once all submitted work has finished; reconstruction diagnostics and response
certificates run only when requested. Numerical success, optional analysis and
certified acceptance have separate outcomes, as described in the
[synthesis guide](../guides/qsp_synthesis.md). The sequenced executor runs the
same graph, with the same evidence, without starting a runtime; the
command-line programs start a local HPX runtime of their own when more than one
QSP worker is requested.

The observer of the graph is also chosen statically. Ordinary calls use
`NoopObserver`, and a QSVT driver built with Caliper support instantiates the
same graph with `CaliperObserver`. The choice is made once, when the command
line is parsed, and not inside the Remez, norm, Weiss or NLFT stages, so
profiling support introduces neither virtual calls nor type-erased callables.

## The installed library

The installed package exports CMake targets in the `quest_qsvt::` namespace,
grouped as follows; not every alias in the build tree is installed.

| Layer | Exported targets | Responsibility |
|---|---|---|
| Build policy and configuration | `quest_qsvt_options`, `quest_qsvt_warnings`, `qsvt_config` | Compile features, warnings, and generated version/configuration data used by the package. |
| Numerical foundation | `utilities`, `intervals` | Shared Eigen helpers, conversions, DCT/matrix utilities, and strict directed-rounding interval operations. |
| QSP foundation | `qsp_phase_conventions`, `qsp_utils`, `qsp_solver` | Tagged phase conventions, polynomial/critical-point/NLFT machinery, and phase solvers. |
| Backend-neutral QSVT | `circuit_core`, `transforms`, `analysis` | Immutable circuit values, projected encodings and transform construction, and guarantee/error reports. |
| Supported aggregate | `qsvt_tools` | Convenience link surface over the backend-neutral targets present in the configuration and, when enabled, the QuEST targets below. |
| QuEST-conditional | `quest_executor`, `quest_diagnostics`, `hadamard` | Native preparation/execution, empirical transform diagnostics, and coherent overlap workflows. These targets are absent when QuEST is disabled. |

`qsp_tools` has an alias and an umbrella header in the build tree but is not
exported; users of an installed package should link the exported QSP targets.
`qsvt_tools` is exported as an aggregate, but a project that uses only some
components states its dependencies more clearly by linking those components.

The installed headers are those listed in each target's `FILE_SET`. Internal
builders, storage records, preparation stages and application traits are not
installed merely because public types are implemented with them.

## Build-tree targets

The application layers have namespaced aliases for use within the build tree,
but are not exported:

| Build-tree alias | Role |
|---|---|
| `quest_qsvt::qsp_tools` | In-tree umbrella over QSP utilities and solvers. |
| `quest_qsvt::io_manager` | Umbrella over matrix, JSON, state-vector, and serialized block-encoding IO. |
| `quest_qsvt::matrix_reader` | Dense and CSR/CSC HDF5 matrix admission. |
| `quest_qsvt::json_reader` | Tagged phase/control and polynomial JSON input plus inverse-catalogue access. |
| `quest_qsvt::state_vector_io` | HDF5 state-vector read/write. |
| `quest_qsvt::block_encoding_io` | Serialized canonical block-encoding read/write. |
| `quest_qsvt::convert` | QuEST-dependent conversion helpers. |
| `quest_qsvt::cli_driver` | Shared CLI parsing, polynomial, catalogue, and environment helpers. |
| `quest_qsvt::qsvt_driver` | `solve` and `embedded` orchestration. |
| `quest_qsvt::hadamard_driver` | `standard`, `matvec`, and `qsvt-inverse` orchestration. |

The lower-level HDF5 helpers `reader_common` and `h5_reader` are internal, and
the driver libraries exist to build the programs rather than to be embedded in
other applications.

With QuEST enabled, the programs `qsvt_bin` and `hadamard_test_bin` are
installed, but their driver libraries are not exported. The HDF5 file of
inverse families is installed as package data in both forms of the build.

## Tests and developer tools

Tests and developer tools are not installed. The test programs are built under
`test/` (see [Testing](../reference/testing.md)), and the external QSP reference
results are regenerated by the `qsp_oracle_regen` target. The MPI test must be
enabled explicitly and requires an MPI-enabled QuEST and a launcher able to
start two ranks. Tests that need internal QSVT headers obtain them through the
`qsvt_test_support` target; those headers are not a supported interface.

## Dependencies

Configuring the project currently looks for more packages than the installed
backend-neutral libraries use. The dependency setup finds HPX, OpenMP, the
numerical and formatting libraries, Glaze, the selected Eigen FFT backend,
optionally Caliper, and, when enabled, QuEST (with MPI only if that QuEST was
built with it), before the individual targets are defined. HDF5 and h5pp are
found by `quest_qsvt_find_io_dependencies()`, which `src/io`, `test/io` and
`test/driver` call; since `src/io` is always added, configuring the project
requires HDF5 and h5pp even when the IO tests and QuEST are disabled. The
installed package configuration requires fewer dependencies, and QuEST only in
its QuEST-enabled form.

This is a limitation of the build system, whose dependency discovery is less
finely divided than its targets; it does not mean that a backend-neutral
application uses HDF5, Glaze, Caliper or QuEST at run time. HPX is different:
its executor and future types appear in the installed QSP interface, and it is
a required dependency of the package. OpenMP, when found, remains the optional
parallel path for Pauli decomposition in `qsvt_transforms` and is no longer the
QSP scheduler. The backend-neutral form is tested with the `core-debug` preset;
making `src/io` optional is left for future work.

## Data flow

![Inputs become admitted values, immutable transforms, prepared resources, and outputs without moving backend concerns into the deterministic core.](../figures/architecture_data_flow.svg)

An application proceeds through a sequence of validated stages:

1. An HDF5 matrix or a serialized block encoding supplies the operator, and
   tagged JSON supplies classic phases, generalized controls or a polynomial;
   the solve workflows may instead select a built-in inverse family.
2. A polynomial is converted to the appropriate internal form and synthesized
   into phases or generalized controls, and an input matrix is padded and
   turned into a validated projected unitary encoding.
3. Construction of a standard or generalized transform resolves a route and
   produces an immutable circuit, with its logical layouts, postselection,
   normalization, query counts and guarantee.
4. Static analysis reads this metadata without altering the transform; the
   optional QuEST diagnostics are a separate, empirical step that must be
   enabled explicitly.
5. QuEST preparation lowers the circuit and creates the native resources, held
   by objects that can be moved but not copied; preparing a transform also
   compiles its projector layouts and stage ranges.
6. The caller initialises a QuEST register from a validated state, executes the
   prepared program, applies any requested postselection and conditioning, and
   writes a state, a reconstructed solution or an overlap report.

Route metadata never becomes a probabilistic node of the circuit. Projection,
conditioning and overlap readout remain operations on QuEST registers, so the
circuit layer stays unitary.

## Where to read next

- [Transforms and analysis](transforms_and_analysis.md) follows a projected
  encoding through every standard and generalized route.
- [QuEST execution](quest_execution.md) describes preparation, native
  ownership, transform stages, diagnostics, MPI and accounting.
- [IO and drivers](io_and_drivers.md) describes the workflows of the programs
  and their rules on inputs.
- [Circuit expressions and capabilities](circuit_expressions.md) and
  [Circuit freezing and storage](circuit_freezing_and_storage.md) describe the
  immutable circuits on which transforms are built.

## Sources in the code

The statements about exports and installation were checked against `CMakeLists.txt`,
`cmake/PackageProject.cmake`, `cmake/quest_qsvtConfig.cmake.in`, and every leaf
`CMakeLists.txt` under `src/{qsp_tools,qsvt_tools,io,driver}`. Dependency
discovery was checked against `ProjectOptions.cmake`. The backend-neutral
aggregate and conditional QuEST links were checked against
`src/qsvt_tools/CMakeLists.txt`.

Those about tests were checked against `test/CMakeLists.txt` and the
suite files beneath `test/`.
