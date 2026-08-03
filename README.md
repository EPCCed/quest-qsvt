# QuEST‑QSVT: Quantum Singular Value Transformation Simulator

A high‑performance C++23 implementation of Quantum Singular Value Transformation (QSVT) and Quantum Signal Processing (QSP) algorithms built on the QuEST quantum simulator.

## Overview

QuEST-QSVT provides a comprehensive framework for simulating polynomial transformations of matrices using quantum algorithms. The project enables research and development in quantum linear algebra, Hamiltonian simulation, and quantum machine learning through:

- **Generalized QSVT** implementation with robust angle-finding
- **Block-encoding** of arbitrary matrices with automatic padding
- **Hermitianization** for non-Hermitian matrix processing
- **Pauli decomposition** for efficient quantum circuit implementation
- **QuEST integration** for high-performance quantum simulation
- **Quantum Signal Processing** with polynomial approximations
- **Unified HDF5 matrix ingestion** for dense and SciPy sparse layouts
- **Convention-tagged QSP inputs** supporting py-qsp `Wx` phases, GQSP pairs, or polynomial definitions
- **Immutable circuit DAGs** with exact-content sharing and structural projectors
- **State-vector snapshots** for deterministic seeding and result capture via HDF5
- **Modern C++23** design with template metaprogramming
- **Comprehensive testing** and benchmarking framework

## Components

The project is organized into several components:

- **qsvt_tools**: Core implementation of QSVT algorithms
  - Block-encoding and hermitianization
  - Immutable circuit DAG with lazy sequence, adjoint, control, and shift nodes
  - Exact-content-canonicalized payloads with separately retained admission evidence
  - Pauli decomposition for efficient implementation
  - Matrix compatibility utilities
  - Encoding techniques for arbitrary matrices
- **qsp_tools**: Quantum Signal Processing polynomial approximation
  - Remez algorithm implementation for polynomial approximation
  - QSP phase parameter optimization
- **io/**: Data ingestion and serialisation utilities
  - `matrix_reader/`: HDF5 loaders for dense and sparse (CSR/CSC) payloads via h5pp
  - `json_reader/`: Glaze-backed parser for QSP/GQSP phase inputs and polynomial payloads
  - `state_vector/`: HDF5 helpers for reading/writing register snapshots
- **utils**: Supporting utilities
  - Matrix operations and transformations
  - Discrete Cosine Transform (DCT)
  - Conversion utilities for different data formats
  - Legacy MATLAB `.mat` loader for interoperability

## Build & Install

### Prerequisites

- C++23 compiler: GCC 13+ or Clang 16+
- CMake 3.28+ (presets in `CMakePresets.json`)
- vcpkg (set `VCPKG_ROOT` env var)
- MPI (optional; enables distributed simulation)

### Dependencies

**Vendored in `extern/`**
- **autodiff**: Dual-number automatic differentiation for QSP solvers
- **CLI11**: Composable command-line parsing
- **Eigen3**: Linear algebra backend
- **glaze**: JSON serialization and reflection for angle/polynomial payloads
- **h5pp**: High-level HDF5 convenience API
- **range-v3**: Lazy range algorithms and views

**Resolved via vcpkg/system packages**
- **Boost (multiprecision, MP11, Hana)**: Numerical and metaprogramming support
- **Boost.UUID**: UUIDv4 temporary test sandboxes
- **Catch2**: Unit test framework
- **fmt**: Safe formatting primitives
- **spdlog**: Structured logging
- **HDF5**: Low-level library used by h5pp
- **pocketfft**: FFT routines backing DCT/FFT utilities
- **QuEST**: Quantum simulator runtime (add to CMAKE_PREFIX_PATH or install via package manager)

### Configure, Build, Test (via presets)

Choose a preset for your platform and compiler:

```bash
# Configure (examples)
cmake --preset=unix-clang-debug     # macOS/Linux with Clang
cmake --preset=unix-gcc-debug       # Linux with GCC
cmake --preset=windows-clang-debug  # Windows with Clang

# Build
cmake --build out/build/unix-clang-debug

# Run tests
ctest --preset=test-unix-clang-debug

# Build the backend-neutral core without discovering or linking QuEST
cmake --preset=unix-clang-debug -B out/build/unix-clang-debug-core \
  -Dquest_qsvt_ENABLE_QUEST=OFF
cmake --build out/build/unix-clang-debug-core \
  --target qsvt_circuit_core unit_tests_circuit_core public_header_checks
```

Supported configure presets:
- Debug: `unix-clang-debug`, `unix-gcc-debug`, `windows-clang-debug`
- Release: `unix-clang-release`, `unix-gcc-release`, `windows-clang-release`

The public QSP/transform targets require the strict directed-rounding
`quest_qsvt::intervals` target. Configuring with
`quest_qsvt_ENABLE_INTERVALS=OFF` is therefore rejected before targets are
created. Making intervals optional requires a future `qsp_utils`/transforms
component split. The retained MSVC presets are not supported by this full
target set until either that split or verified MSVC directed-rounding support
is implemented.

The installed target boundary is `quest_qsvt::circuit_core`,
`quest_qsvt::transforms`, `quest_qsvt::analysis`, and the supported
`quest_qsvt::qsvt_tools` aggregate in both modes. When
`quest_qsvt_ENABLE_QUEST=ON` (the default), the package additionally exports
`quest_qsvt::quest_executor`, `quest_qsvt::quest_diagnostics`, and
`quest_qsvt::hadamard`. Those concrete targets, and the ON-mode
`quest_qsvt::qsvt_tools` aggregate through them, bring QuEST into the dependency
closure. A core-only installed package neither searches for QuEST nor exports
those three targets. QuEST-enabled consumer projects must enable both C and C++
because `QuEST::QuEST` publicly requires C11 and C++17; compatibility is checked
by compiling and linking the real executor consumer rather than a separate
configure-time API probe.

## Usage

### Command‑line

The main binary is `qsvt_bin` under your build preset directory. It requires an explicit workflow subcommand.

```bash
# Default workflow: solve a full-rank square system A x = b in original space
./out/build/unix-clang-debug/src/driver/qsvt/qsvt_bin solve \
  --matrix datasets/system.h5 \
  --rhs-state-file snapshots/b_vector.h5 \
  --solution-output snapshots/x_vector.h5 \
  --state-output snapshots/x_state.h5

# Use the native classic-QSVT path instead of the generalized path
./out/build/unix-clang-debug/src/driver/qsvt/qsvt_bin solve \
  --matrix datasets/system.h5 \
  --rhs-state-file snapshots/b_vector.h5 \
  --method classic \
  --solution-output snapshots/x_vector.h5

# Use a preset right-hand side instead of loading b from disk
./out/build/unix-clang-debug/src/driver/qsvt/qsvt_bin solve \
  --matrix datasets/system.h5 \
  --qsp configs/qsp_angles.json \
  --init-state plus \
  --method classic

# Expert workflow: operate on an embedded register directly
./out/build/unix-clang-debug/src/driver/qsvt/qsvt_bin embedded \
  --matrix datasets/system.h5 \
  --qsp configs/gqsp_angles.json \
  --data-state-file snapshots/b_vector.h5 \
  --method generalized \
  --postselection none \
  --state-output snapshots/final_register.h5

# Request a tighter Pennylane inverse approximation bucket when --qsp is omitted
./out/build/unix-clang-debug/src/driver/qsvt/qsvt_bin solve \
  --matrix datasets/system.h5 \
  --rhs-state-file snapshots/b_vector.h5 \
  --inverse-max-error 0.001
```

`solve` is the main workflow:
- Input matrix is the original-space matrix `A`.
- Input vector is the original-space right-hand side `b`.
- Output vector is the original-space solution `x`.
- `solve` currently supports full-rank square matrices only.
- Choose exactly one solve source:
  - `--rhs-state-file`: original-space `b` from `/state/vector`; it need not be normalized.
  - `--init-state`: built-in preset (`zero`, `plus`, `random`).
- `--solution-output` writes the reconstructed solution vector `x`.
- `--state-output` writes the normalized solution state `x / ||x||`.
- If `--qsp` is omitted in `solve`, the driver selects a vendored Pennylane inverse family by matrix condition number and solves it with NLFT.
- `solve` does not expose postselection; embedding and extraction are internal.

`embedded` is the expert/raw workflow:
- Choose exactly one embedded-state source:
  - `--state-file`: full-register amplitudes (length must match `2^total_qubits` exactly).
  - `--data-state-file`: data-register amplitudes only; the driver embeds automatically.
  - `--init-state`: built-in raw-register preset (`zero`, `plus`, `random`).
- Choose exactly one operator source:
  - `--matrix`: construct the canonical block encoding from the original matrix.
  - `--embedded-operator-file`: load a serialized canonical block encoding directly.
- `--postselection` only applies to the embedded generalized path.

For a square `2^n x 2^n` problem:
- `--method generalized` uses `n + 3` qubits.
- `--method classic` uses `n + 2` qubits.

`--state-file`, `--data-state-file`, and `--rhs-state-file` all read `/state/vector` with `length` and `dtype` attributes (`complex128` or `real64`).

Polynomial solving is solver-first. When `solve` omits `--qsp`, the driver selects a vendored Pennylane inverse family by matrix condition number, uses that family’s reciprocal scale during reconstruction, and only relaxes within looser epsilon buckets of the same `kappa` family if NLFT synthesis fails.

### C++ API

```cpp
#include "backend/quest_executor.hpp"
#include "circuit/stats.hpp"
#include "matrix_reader.hpp"
#include "qsp_phase_convention.hpp"
#include "standard_qsvt.hpp"

// Keep one continuously active environment around every prepared owner.
initQuESTEnv();
auto const succeeded = [&] {
    Eigen::MatrixXcd dense = Eigen::MatrixXcd::Identity(2, 2);
    auto phases = qsp_tools::solvers::make_pyqsp_wx_symmetric_phases<double>(
            std::array{0.1, 0.2, 0.1});
    if (!phases) {
        spdlog::error("Invalid py-qsp phase sequence");
        return false;
    }

    auto transform = qsvt_tools::create_qsvt_transform(dense, *phases);
    if (!transform) {
        spdlog::error("QSVT transform admission failed: {}",
                      transform.error().detail);
        return false;
    }

    qsvt_tools::backend::quest::QuESTExecutor executor;
    auto prepared = executor.prepare(transform->circuit());
    if (!prepared || !prepared->required_qubits()) {
        spdlog::error("QSVT preparation failed");
        return false;
    }

    Qureg qureg = createQureg(*prepared->required_qubits());
    initZeroState(qureg);
    auto execution = prepared->execute(qureg);
    if (execution) {
        reportQureg(qureg);
    }
    destroyQureg(qureg);
    return execution.has_value();
}(); // The prepared plan is destroyed here, while QuEST is still active.
finalizeQuESTEnv();
return succeeded ? 0 : 1;
```

### Input File Formats

**Matrices (HDF5)**  
- Root `/matrix` group with attribute `shape = [rows, cols]`
- Attribute `dtype` (`float32`, `float64`, `complex64`, `complex128`) and optional `format` (`dense`, `csr`, `csc`)
- Dense matrices reside in `/matrix/dense` (row-major dataset)
- Sparse matrices follow SciPy CSR/CSC layout via `/matrix/data`, `/matrix/indices`, `/matrix/indptr`
- Optional attribute `index_base = 1` toggles one-based sparse indices (auto-adjusted on load)

**QSP input (`.json`)**  
Provide one of the following structures for `--qsp`:
- py-qsp symmetric `Wx`: `{ "convention": "pyqsp-wx-symmetric", "angles": [theta0, theta1, ...] }`
- py-qsp Laurent `Wx`: `{ "convention": "pyqsp-wx-laurent", "angles": [theta0, theta1, ...] }`
- Generalized QSP: `{ "phi": [...], "psi": [...] }`
- Polynomial definition:
  ```json
  {
    "coefficients": [1.0, 0.0, -0.5],
    "basis": "Chebyshev",
    "parameters": [],
    "minimum_order": 0
  }
  ```
  Supported bases are `Monomial`, `Chebyshev`, `Hermite`, `Laguerre`, `Jacobi`, and `Laurent`. Polynomial payloads are solved on the fly via the nonlinear Fourier transform (NLFT) solver:
  - classic mode exports native QSP `Wx` angles
  - generalized mode exports generalized control gates

**Angle convention map (driver, qsvt_tools, qsp_tools)**  
- Untagged classic arrays are rejected. Classic sequences must be non-empty, finite, and tagged with their response convention.
- `pyqsp-wx-symmetric` uses py-qsp phase order and the `imag(U00)` response; its phase list must be symmetric modulo `2 pi`.
- `pyqsp-wx-laurent` uses py-qsp phase order and the X-basis expectation response. Lowering adds `pi/2` to the first phase before the single shared `Wx`-to-projector conversion.
- Generalized mode does not accept classic QSP angle JSON directly; supply a paper-native `phi`/`psi` payload or a polynomial payload instead.
- Generalized input is paper-native and carries only `phi` and `psi`; the former `lambda` field is rejected.
- `qsp_tools::solvers::NLFTSolver` returns the strong symmetric py-qsp type for classic synthesis and route-aware controls for generalized synthesis.

**pyqsp / external convention interoperability**

| External source | Driver expectation | Gauge-equivalent or semantic |
|---|---|---|
| py-qsp symmetric `Wx` phase list | Tag as `pyqsp-wx-symmetric` | `imag(U00)` response; phase order preserved |
| py-qsp Laurent `Wx` phase list | Tag as `pyqsp-wx-laurent` | X-basis response lowered by the named first-phase gauge |
| `Wz`-style parameterizations | Convert to driver convention first (basis/gauge change) | Gauge-equivalent, but conversion required |
| Reversed/sign-flipped phase lists without endpoint/gauge conversion | Do not pass directly | Semantically different circuit |

Precomputed angle sets are spectrum-specific artifacts. Reusing fixed angles across different matrices can degrade accuracy significantly, even when global conditioning summaries (for example similar `alpha`/`kappa`) look close.

**Circuit storage and execution**

`Circuit` is a shared handle to a public read-only DAG. Copy, adjoint, control,
and qubit shift add only scalar graph nodes; they do not copy dense matrices.
Payload descriptors retain their own validation and numerical-environment
evidence, while exact finite numerical content is eligible for sharing.
Matrix/vector content includes kind, dimensions, and exact canonical value
bits; Pauli content includes kind and the exact string; coordinate-projector
content includes kind, dimension, and the factory-sorted basis indices. Signed
zero is normalized. A two-lane digest is only a lookup prefilter, and every
match receives the corresponding full exact comparison; a coordinate digest
hit still confirms the exact dimension and complete index sequence.

Freezing canonicalizes content within one build domain without flattening O(1)
imports. QuEST preparation canonicalizes again across the complete traversal
and assigns first-encounter `ContentId` values. These IDs are local to one
preparation and MPI rank: they are never serialized, exchanged, or compared
between ranks. `NativeMatrixKey` contains `ContentId`, representation, and
orientation. The separate tagged `ApplicationKey` alternatives remain
disjoint: dense and diagonal each contain `ContentId` and orientation;
structured projectors contain `ContentId`, normalized phase, orientation,
view, and transform; coordinate projectors contain `ContentId`, normalized
phase, orientation, and transform; Pauli applications contain `ContentId`,
normalized phase, orientation, and mode; and inline gates contain gate ordinal,
orientation, normalized parameter count, and parameter words. UUIDs would
identify allocations rather than equal values and are therefore unsuitable for
this cache. Canonical coordinate projectors execute through QuEST phase
primitives without a dense matrix.

A prepared execution owner retains its native-matrix cache and an arity-indexed
structured-scratch pool for warm reuse, then releases every native resource
when that owner leaves its active-environment scope. One-shot execution helpers
destroy their temporary prepared owner before returning.

The degree-100, `1024 x 1024` standard-QSVT model uses a `2048 x 2048`
complex-double block-encoding payload: `67,108,864` bytes, exactly `64 MiB`.
A fully expanded 201-occurrence operation vector would retain `12.5625 GiB`
of matrix coefficients. The immutable circuit instead keeps that one `64 MiB`
modeled dense-content contribution plus graph, descriptor/evidence, and scalar
metadata; `64 MiB` is not a claim about actual allocation size, total
persistent storage, or process RSS. Independently frozen imports can retain
separate physical allocations for one exact value, so `CircuitStorageStats`
reports exact-content categories and content bytes selected by retained
identity separately. Its bounded byte model excludes shared-pointer control
blocks, content-object shells, allocator metadata, and unmodeled container
capacity. Coordinate-projector logical category bytes use
`basis_indices.size() * sizeof(std::size_t)`, while physically retained content
and the persistent total use
`basis_indices.capacity() * sizeof(std::size_t)`; basis-index spare capacity is
therefore charged only to the physical view. These modeled quantities are not
allocator-accurate allocation counts or process RSS. Inspect persistent storage
with `circuit::storage_stats(transform.circuit())`, then prepare once with
`backend::quest::QuESTExecutor::prepare(...)` and inspect the returned
`PreparedCircuit::stats()`.

Memory reports deliberately keep distinct quantities separate:

- persistent immutable-DAG host bytes;
- the ten prepared shared-program host-capacity categories (implementation
  object, lowered program, native bindings, application metadata, execution
  workspaces, native-cache owners and lookup, scratch entries, and coordinate
  cover and workspace) and their total prepared host model;
- native host element bytes and, where QuEST exposes enough information, the
  modeled native-device element bytes;
- resident and largest structured-scratch bytes;
- the Qureg's logical amplitude bytes; and
- externally measured process peak RSS.

The shared main/continuation program, transform-owner shells, and projector
elements are checked, non-overlapping breakdowns of the corresponding prepared
aggregate, not additional memory to add a second time.
The Qureg figure is a single-node state-vector model,
`numAmps * sizeof(qcomp)`; it excludes allocator overhead, distributed or
device copies, and the different storage model of a density-matrix register.
Allocator overhead and backend-private storage make RSS a separate empirical
observation, so the driver never presents a synthetic sum as process memory.
The complete identity, MPI, storage-accounting, temporary-directory, and test
access contracts are documented in
[`docs/content_identity_and_test_infrastructure.md`](docs/content_identity_and_test_infrastructure.md).

Opt-in Catch2 benchmarks cover degrees 1, 16, 64, and 128. Degree 8105 stays
out of dense simulation: the ordinary executor suite freezes, records, measures
persistent storage, and checks exact coordinate-cover preparation once. Its
opt-in preparation timing case uses three explicit cold samples instead of
Catch2's adaptive benchmark calibration. The strict-unitary proof microbenchmark
is a separate explicit slow case; in particular, neither Task 23 command below
selects its 512 by 512 cubic proof workload.

```bash
cmake --preset=unix-clang-debug -Dquest_qsvt_ENABLE_BENCHMARKS=ON
cmake --build out/build/unix-clang-debug --target circuit_benchmarks
./out/build/unix-clang-debug/test/qsvt_tools/circuit_benchmarks \
  '[task23_benchmark][dag_scaling]'
./out/build/unix-clang-debug/test/qsvt_tools/circuit_benchmarks \
  '[task23_benchmark][degree8105]'
# Deliberately slow and outside the Task 23 benchmark filters:
./out/build/unix-clang-debug/test/qsvt_tools/circuit_benchmarks \
  '[slow][unitary_proof]'
```

**External oracle validation**

- Default C++ tests stay offline and consume the committed fixtures under `test/data/qsp_oracles`.
- Classic `Wx` validation uses both `pyqsp` and `LorenzoLaneve/nlft-qsp`.
- Generalized validation uses `LorenzoLaneve/nlft-qsp`, plus the committed Pennylane inverse catalog generated from `inverse.h5`.
- Live oracle drift checks are opt-in:
  - `cmake --build out/build/<preset> --target qsp_oracle_validate`
  - `cmake --build out/build/<preset> --target qsp_oracle_regen`
  - `cmake --build out/build/<preset> --target pennylane_inverse_catalog_validate`
  - `cmake --build out/build/<preset> --target pennylane_inverse_catalog_regen`

**State vectors (HDF5)**  
- Dataset `/state/vector` containing either `complex128` amplitudes or `real64` values (auto-promoted to complex)
- Attribute `length` (64-bit integer) must match both dataset length and simulated register size
- Attribute `dtype` must be `complex128` or `real64`
- Files written by the simulator use `complex128` amplitudes and preserve the attribute schema

Legacy MATLAB `.mat` ingestion remains available through `utils::load_matlab_data`, but new tooling standardises on HDF5 inputs.

## Documentation

API docs are generated via Doxygen. Build and open:

```bash
cmake --build out/build/unix-clang-debug --target quest-qsvt-docs
open out/build/unix-clang-debug/docs/html/index.html   # macOS
# or xdg-open on Linux, explorer on Windows
```

The docs cover all public headers with detailed descriptions of QSVT, QSP,
Chebyshev utilities, block‑encoding, Hermitianization, solvers, and transforms.
For exact payload identity, rank-local QuEST caching, UUIDv4 test sandboxes, and
the responsibility-based QSVT test layout, see
[`docs/content_identity_and_test_infrastructure.md`](docs/content_identity_and_test_infrastructure.md).

### Hadamard Overlap Test Docs

For the extended Hadamard overlap-test module and dedicated driver, see:

- `docs/hadamard_overlap.md` (theory, equations, and implementation details)
- `docs/hadamard_driver.md` (CLI interface, input/output contracts, runtime behavior)
- `docs/state_loading.md` (full-register vs data-register state loading and embedding conventions)

## Theoretical Background

### Quantum Singular Value Transformation (QSVT)

QSVT is a meta-algorithm that enables polynomial transformations of the singular values of a block-encoded matrix. Given a matrix A with block encoding U_A and a target polynomial P(x), QSVT constructs a quantum circuit that implements P(A) with optimal query complexity.

#### Core Principles:

1. **Block Encoding**: For matrix A with spectral norm α, constructs unitary U such that:
   \f[
   U = \begin{bmatrix}
            \frac{A}{\alpha} & \sqrt{\text{I} - \frac{1}{\alpha^2} A^{\dagger}A} \\
            \sqrt{\text{I} - \frac{1}{\alpha^2} AA^{\dagger}} & -\frac{A^{\dagger}}{\alpha}
        \end{bmatrix}
   \f]

2. **Hermitianization**: Converts non-Hermitian matrices into Hermitian form:
   \f[
   H = \begin{bmatrix}
          0 & A \\
          A^{\dagger} & 0
        \end{bmatrix}
   \f]

3. **Quantum Signal Processing (QSP)**: Applies polynomial transformations using alternating controlled rotations and oracle queries.

### Generalized QSVT (GQSVT)

This implementation supports Generalized QSVT extensions:
    - Non-square matrices with automatic dimension handling
    - Enhanced numerical stability through robust angle-finding
    - Complex polynomial transformations
    - Integration with modern quantum simulation frameworks

### Performance Characteristics

- **Query Complexity**: \f$\mathcal{O}(d)\f$ for degree-d polynomial transformation
- **Space Complexity**: \f$\mathcal{O}(\log{n})\f$ qubits for n×n matrix
- **Simulation Scale**: Supports matrices up to ~20 qubits \f$(1M\times1M)\f$

## Roadmap: Deterministic Core, Then Channels and Stochastic QSVT

The current milestone completes the backend-neutral immutable
deterministic circuit DAG and its dedicated QuEST executor while preserving
deterministic QSP/QSVT semantics. The circuit registry remains unitary;
route-level projection and postselection stay in transform metadata and
high-level execution.

A separately designed channel layer and stochastic QSVT follow only after the
deterministic API is complete. No provisional public channel, sampling,
stochastic-ensemble, density-matrix-policy, or random-number API is supported in
this milestone; future replacements will be designed against the completed
deterministic core rather than adapted from the removed prototypes.

### Planned Enhancement

Based on recent advances in stochastic quantum algorithms, we plan to implement **Stochastic Quantum Signal Processing** that will provide:

#### Key Benefits
- **~50% reduction** in average query complexity
- **Quadratic error suppression** \f$(\varepsilon → \mathcal{O}(\varepsilon^{2}))\f$
- **Enhanced simulation capabilities** for quantum algorithm research

#### Mathematical Foundation

The stochastic approach replaces deterministic polynomial transformations with probabilistic mixtures using the **Mixing Lemma (Hastings-Campbell)**:

For target unitary \f$V\f$ and ensemble \f${U_j}\f$ with probabilities \f${p_j}\f$, the quantum channel \f$\Lambda(\rho) = \sum_j p_j U_j \rho U_{j}^{\dagger}\f$ satisfies:

\f[
  \left\|\mathcal{\Lambda} - \mathcal{V}\right\|_{\diamond} ≤ a^{2} + 2b
\f]
where \f$a = \text{max}_j \left\|U_j - V\right\|\f$ and \f$b = \left\|\sum_j p_j U_j - V\right\|\f$.

#### Implementation Strategy

**Polynomial Ensemble Construction**: For target function \f$F(x)\f$ with Chebyshev expansion, construct polynomials:
\f[
  P_j(x) = \sum_{n=0}^{d/2} c_n T_n(x) + c_{(d/2+j)} T_{(d/2+j)}(x)
\f]
with probability distribution \f$p_j \propto \left|c_{(d/2+j)}\right|\f$.

**Technical Implementation**: 
- Leverage QuEST's density matrix support for quantum channels
- Implement statistical sampling for expectation value estimation
- Provide benchmarking against deterministic QSVT

| Metric | Deterministic | Stochastic                 | Improvement   |
|--------|---------|----------------------------|---------------|
| Avg Query Complexity | \f$d\f$ | \f$d/2 + \mathcal{O}(1)\f$ | \f$\approx 2\times\f$ speedup |
| Error Scaling | \f$\mathcal{O}(\varepsilon)\f$ | \f$\mathcal{O}(\varepsilon)\f$ | Same accuracy |

## References

1. A. Gilyén, Y. Su, G. H. Low, and N. Wiebe. "Quantum singular value transformation and beyond: exponential improvements for quantum matrix arithmetics." *STOC* (2019).
2. J. Martyn and B. C. Rall. "Halving the cost of quantum algorithms with randomization." *arXiv:2306.09169* (2023).
3. Haah. "Product decomposition of periodic functions in quantum signal processing." *Quantum* 3, 190 (2019).
4. Y. Dong et al. "Efficient phase-factor evaluation in quantum signal processing." *Phys. Rev. A* 103, 042419 (2021).

## License

This project is licensed under the MIT License - see the LICENSE file for details.
