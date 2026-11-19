# System overview and target boundaries

QuEST-QSVT is deliberately split at the simulator boundary. Phase synthesis,
projected encodings, immutable circuits, transform routing, and analytical
reports are backend-neutral. QuEST enters only when a circuit is prepared,
executed, diagnosed empirically, or embedded in a Hadamard workflow. IO and the
two command-line drivers are application integration layers rather than part of
the installed library surface.

![Installed, build-tree, and developer-only targets occupy distinct boundaries.](../figures/architecture_target_boundaries.svg)

The separation matters for both consumers and maintainers: a build configured
with `quest_qsvt_ENABLE_QUEST=OFF` must construct and test the deterministic
core without discovering QuEST, while a QuEST-enabled build adds native
execution without changing the circuit or transform model.

QSP numerical tasking is an installed, executor-aware boundary. The caller
supplies a concrete supported HPX executor, and one statically assembled
future/dataflow graph spans optional Remez approximation, target preparation,
certified disc-norm admission, Weiss completion, inverse NLFT,
numerical lowering, and publication after submitted work drains. Additional
reconstruction diagnostics and response certificates run only when selected.
Numerical success, optional analysis, and explicit certified acceptance have
separate outcomes; see the [synthesis guide](../guides/qsp_synthesis.md).
A sequenced executor preserves the same graph and evidence contract without
starting a worker runtime; the build-tree drivers own a stock local HPX runtime
when more than one QSP worker is requested.

Graph observation is separately statically selected. Ordinary calls instantiate
`NoopObserver`; a Caliper-enabled QSVT driver instantiates the same numerical
graph with `CaliperObserver`. The run-time choice occurs once at the CLI edge,
not inside Remez, norm, Weiss, or NLFT. Profiler support therefore does not
replace template dispatch with virtual calls or callable erasure.

## Installed library surface

The installed package exports CMake targets in the `quest_qsvt::` namespace.
The table below names the actual export groups rather than treating every
build-tree alias as installable.

| Layer | Exported targets | Responsibility |
|---|---|---|
| Build policy and configuration | `quest_qsvt_options`, `quest_qsvt_warnings`, `qsvt_config` | Compile features, warnings, and generated version/configuration data used by the package. |
| Numerical foundation | `utilities`, `intervals` | Shared Eigen helpers, conversions, DCT/matrix utilities, and strict directed-rounding interval operations. |
| QSP foundation | `qsp_phase_conventions`, `qsp_utils`, `qsp_solver` | Tagged phase conventions, polynomial/critical-point/NLFT machinery, and phase solvers. |
| Backend-neutral QSVT | `circuit_core`, `transforms`, `analysis` | Immutable circuit values, projected encodings and transform construction, and guarantee/error reports. |
| Supported aggregate | `qsvt_tools` | Convenience link surface over the backend-neutral targets present in the configuration and, when enabled, the QuEST targets below. |
| QuEST-conditional | `quest_executor`, `quest_diagnostics`, `hadamard` | Native preparation/execution, empirical transform diagnostics, and coherent overlap workflows. These targets are absent when QuEST is disabled. |

`qsp_tools` has a public build-tree alias and umbrella header, but is not in the
package export list. Consumers of an installed package should use the exported
QSP foundation targets instead of assuming that every in-tree aggregate is
installed. Likewise, `qsvt_tools` is an aggregate link target; its constituent
targets remain the clearer dependency declaration for a component-specific
consumer.

Public header installation is driven by target `FILE_SET`s. Source-private
builders, arena records, preparation transactions, and application traits are
not installed merely because a public type is implemented with them.

## Build-tree integration surface

The application layers have namespaced aliases for convenient in-tree use but
are not exported as installed libraries:

| Build-tree alias | Role |
|---|---|
| `quest_qsvt::qsp_tools` | In-tree umbrella over QSP utilities and solvers. |
| `quest_qsvt::io_manager` | Umbrella over matrix, JSON, state-vector, and serialized block-encoding IO. |
| `quest_qsvt::matrix_reader` | Dense and CSR/CSC HDF5 matrix admission. |
| `quest_qsvt::json_reader` | Tagged phase/control and polynomial JSON input plus inverse-catalog access. |
| `quest_qsvt::state_vector_io` | HDF5 state-vector read/write. |
| `quest_qsvt::block_encoding_io` | Serialized canonical block-encoding read/write. |
| `quest_qsvt::convert` | QuEST-dependent conversion helpers. |
| `quest_qsvt::cli_driver` | Shared CLI parsing, polynomial, catalog, and environment helpers. |
| `quest_qsvt::qsvt_driver` | `solve` and `embedded` orchestration. |
| `quest_qsvt::hadamard_driver` | `standard`, `matvec`, and `qsvt-inverse` orchestration. |

The lower HDF5 reader helpers `reader_common` and `h5_reader` are internal
implementation libraries. The driver libraries are object-library integration
seams, not a promised embedding API.

With QuEST enabled, the build installs the executable programs `qsvt_bin` and
`hadamard_test_bin`. Installing an executable does not export the corresponding
driver object library as a CMake target. The inverse-family HDF5 catalog is
installed as package data in both backend configurations.

## Developer-only boundaries

Tests and developer tools intentionally sit outside both installed surfaces.
Component test executables are assembled under `test/`; the ordinary CTest
suite excludes the opt-in `circuit_benchmarks`. QSP oracle fixtures have
explicit `qsp_oracle_validate` and `qsp_oracle_regen` targets. MPI acceptance is
opt-in and requires both an MPI-enabled QuEST package and a usable two-rank
launcher.

Private QSVT headers are admitted to tests only through four exact,
non-installed seams:

- `qsvt_circuit_test_access`;
- `qsvt_executor_test_access`;
- `qsvt_transform_test_access`; and
- `qsvt_hadamard_test_access`.

The test layout contract rejects a production target that exposes these
headers or a test that recreates their include paths. These seams are an
implementation verification device, not a supported API.

## Dependency boundary and configuration

The top-level configure currently discovers a wider set of packages than the
installed backend-neutral runtime surface directly exposes. The project-wide
dependency setup locates HPX, OpenMP, MPI, numerical and formatting libraries,
Glaze, the selected Eigen FFT backend, optional Caliper, and conditionally
QuEST before all leaf targets have been selected. The `find_package(HDF5)` and
`find_package(h5pp)` calls are routed
through `quest_qsvt_find_io_dependencies()`, which is called by `src/io`,
`test/io`, and `test/driver`. Because `src/io` is added unconditionally, a
top-level configure still requires HDF5 and h5pp even when IO tests and QuEST
are disabled. The installed package configuration has a narrower set of
consumer dependencies, and the QuEST dependency is conditional.

This is an honest build-system limitation: target architecture is more finely
factored than configure-time discovery. It must not be read as a claim that a
core consumer uses HDF5, Glaze, Caliper, or QuEST at runtime. HPX is different:
its executor and future types are part of the installed QSP API and are a
required package dependency. OpenMP, when found, remains the optional public
parallel path for Pauli decomposition in `qsvt_transforms`; it is no longer the
QSP scheduler. The backend-neutral configuration is tested with
`quest_qsvt_ENABLE_QUEST=OFF`; making `src/io` optional is separate
build-system work.

## End-to-end data flow

![Inputs become admitted values, immutable transforms, prepared resources, and outputs without moving backend concerns into the deterministic core.](../figures/architecture_data_flow.svg)

The application path is a sequence of explicit admission boundaries:

1. Matrix HDF5 or a serialized block encoding supplies the operator. Tagged
   JSON supplies classic QSP phases, generalized controls, or a polynomial;
   the solve workflows may instead select a vendored inverse family.
2. Polynomial input is converted to the appropriate internal polynomial and
   synthesized into phases or generalized controls. An input matrix is padded
   and converted into an admitted projected-unitary encoding.
3. Standard or generalized transform construction resolves a route and
   publishes an immutable circuit together with logical layouts,
   postselection, normalization, query counts, and guarantee metadata.
4. Static analysis reads that metadata without changing the transform.
   Optional QuEST diagnostics are a separate, explicitly enabled empirical
   path.
5. QuEST preparation lowers the immutable circuit and publishes move-only,
   resident native resources. Transform preparation separately compiles
   projector layouts and stage ranges.
6. The caller initializes a QuEST register from an admitted state, executes
   the prepared program, applies requested postselection/conditioning, and
   writes a state, reconstructed solution, or overlap report.

At no point does route metadata become a probabilistic node in the immutable
circuit registry. Projection, conditioning, and overlap readout remain
high-level QuEST operations. This keeps the circuit layer unitary.

## Where to read next

- [Transforms and analysis](transforms_and_analysis.md) follows projected
  encoding admission through every standard and generalized route.
- [QuEST execution](quest_execution.md) describes preparation transactions,
  native ownership, transform stages, diagnostics, MPI, and accounting.
- [IO and drivers](io_and_drivers.md) maps the application pipelines and their
  source exclusivity rules.
- [Circuit expressions and capabilities](circuit_expressions.md) and
  [Circuit freezing and storage](circuit_freezing_and_storage.md) define the
  immutable core beneath transforms.

## Implementation evidence

Export and install claims were checked against `CMakeLists.txt`,
`cmake/PackageProject.cmake`, `cmake/quest_qsvtConfig.cmake.in`, and every leaf
`CMakeLists.txt` under `src/{qsp_tools,qsvt_tools,io,driver}`. Dependency
discovery was checked against `ProjectOptions.cmake`. The backend-neutral
aggregate and conditional QuEST links were checked against
`src/qsvt_tools/CMakeLists.txt`.

Developer-only boundaries were checked against `test/CMakeLists.txt`,
`test/qsvt_tools/CMakeLists.txt`, the component leaf files beneath
`test/qsvt_tools/`, and
`test/qsvt_tools/cmake/TestLayoutContract.cmake`. Installed-versus-build-tree
inventory is also checked against the package export list by a root-deferred
configure-time guard in `test/documentation/CMakeLists.txt`.
