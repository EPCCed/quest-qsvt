# AGENTS.md

Guidance for coding agents (Claude Code, OpenAI Codex CLI, etc.) contributing to this repository.

## Project Overview

QuEST-QSVT is a modern C++23 implementation of Quantum Singular Value Transformation (QSVT) and Quantum Signal Processing (QSP) integrated with the QuEST quantum simulator. The project implements quantum algorithms for matrix transformations using block-encoding techniques.

## Build System and Common Commands

Use CMake presets for a reproducible, cross‑platform setup. Check `CMakeUserPresets.json` first if it exists, and prefer presets defined there when they fit the task; otherwise fall back to `CMakePresets.json`:

```bash
# Configure (choose appropriate preset for your platform)
cmake --preset=unix-clang-debug     # macOS/Linux with Clang
cmake --preset=unix-gcc-debug       # Linux with GCC
cmake --preset=windows-clang-debug  # Windows with Clang
cmake --preset=unix-clang-debug -Dquest_qsvt_ENABLE_IO_TESTS=ON  # enable fixture-backed IO tests
cmake --preset=unix-clang-debug -Dquest_qsvt_ENABLE_BENCHMARKS=ON # opt-in circuit benchmarks

# Configure a backend-neutral build which must not discover QuEST
cmake --preset=unix-clang-debug -B out/build/unix-clang-debug-core \
  -Dquest_qsvt_ENABLE_QUEST=OFF -DBUILD_TESTING=ON

# Build
cmake --build out/build/unix-clang-debug

# Run tests
ctest --preset=test-unix-clang-debug

# Exercise the final target boundary
cmake --build out/build/unix-clang-debug \
  --target unit_tests_circuit_core unit_tests_quest_executor \
           unit_tests_qsvt unit_tests_encoding unit_tests_compat

# Build documentation (Doxygen)
cmake --build out/build/unix-clang-debug --target quest-qsvt-docs

# Validate/regenerate committed QSP oracle fixtures (when `uv` is available)
cmake --build out/build/unix-clang-debug --target qsp_oracle_validate
cmake --build out/build/unix-clang-debug --target qsp_oracle_regen

# Inspect the CLI workflows
./out/build/unix-clang-debug/src/driver/qsvt/qsvt_bin --help
./out/build/unix-clang-debug/src/driver/qsvt/qsvt_bin solve --help
./out/build/unix-clang-debug/src/driver/qsvt/qsvt_bin embedded --help
./out/build/unix-clang-debug/src/driver/hadamard/hadamard_test_bin --help
```

Available configure presets:
- Debug: `unix-clang-debug`, `unix-gcc-debug`, `windows-debug`, `windows-clang-debug`
- Release: `unix-clang-release`, `unix-gcc-release`, `windows-release`, `windows-clang-release`, `nix-release`

Notes:
- Most presets inherit the vcpkg toolchain; ensure `VCPKG_ROOT` is set before configure. `nix-release` is the exception.
- `quest_qsvt::intervals` is a required public dependency of `qsp_utils` and
  transforms. `quest_qsvt_ENABLE_INTERVALS=OFF` is intentionally rejected;
  making it optional requires a future component split. The MSVC presets are
  retained but are not supported by the current strict directed-rounding
  target.
- The primary CLI is `src/driver/qsvt/qsvt_bin`, which now requires an explicit workflow subcommand (`solve` or `embedded`); `src/driver/hadamard/hadamard_test_bin` provides the overlap-test workflows.

## Code Architecture

The codebase is organized into several key components:

### Core Libraries

- **qsvt_tools/**: Deterministic circuit and transform implementation
  - `quest_qsvt::circuit_core`: backend-neutral immutable expression/DAG,
    values, freeze-local exact-content sharing, recording, and storage statistics
  - `quest_qsvt::transforms`: backend-neutral projected encodings and validated
    standard/generalized QSVT routes
  - `quest_qsvt::analysis`: backend-neutral guarantees and error analysis
  - `quest_qsvt::quest_executor`: QuEST 4.3 cold/prepared execution and native
    resource accounting (only with `quest_qsvt_ENABLE_QUEST=ON`)
  - `quest_qsvt::quest_diagnostics` and `quest_qsvt::hadamard`: QuEST-bearing
    diagnostics and overlap workflows (ON only)
  - `quest_qsvt::qsvt_tools`: supported aggregate over the targets available
    in the selected configuration
  - `qsvt.hpp`: top-level QSVT/GQSVT transform API
  - `circuit.hpp`: supported expression, immutable circuit, inspection, and
    storage-statistics umbrella
  - `encoding/`:
    - `block_encoding.hpp`: Block-encoding and matrix padding utilities
    - `hermitianization.hpp`: Dilation to Hermitian form
  - `gates.hpp`: Immutable gate-value umbrella
  - `pauli_decomposer.hpp`: Pauli decomposition for efficient quantum implementation

- **qsp_tools/**: Quantum Signal Processing and utilities
  - `qsp_solver.hpp`: Phase optimization solvers (Fixed Point, Newton, L-BFGS)
  - `remez.hpp`: Remez algorithm for polynomial approximation
  - `utils/include/`: Critical points, golden search, Chebyshev, NLFT, polynomial tools

- **io/**: Data ingestion and serialisation
  - `matrix_reader/`: HDF5 loaders (dense + CSR/CSC) with shared error taxonomy
  - `json_reader/`: Glaze-backed parser for QSP/GQSP phases and polynomial payloads
  - `state_vector/`: HDF5 helpers for `/state/vector` snapshots used by the CLI

- **utils/**: Supporting utilities
  - `matlab_loader.hpp`: Legacy MATLAB `.mat` loader kept for backwards compatibility
  - `dct.hpp`: Discrete Cosine Transform implementations
  - `conversion.hpp`: Data format conversion utilities
  - `matrices.hpp`: Matrix operation utilities
  - `function_info.hpp`: Concepts, traits, and result‑type deduction

### External Dependencies

**Vendored in `extern/`:**
- autodiff: Automatic differentiation primitives for QSP solvers
- CLI11: Command line parsing framework
- Eigen3: Core linear algebra backend
- glaze: JSON reflection/serialization for angles and polynomial payloads
- h5pp: High-level HDF5 convenience API built on HDF5
- range-v3: Lazy range algorithms used across loaders and solvers

**Resolved via vcpkg/system packages (see `vcpkg.json`):**
- Boost multiprecision, MP11, and Hana: numerical and metaprogramming support
- Boost.UUID: UUIDv4 temporary test sandboxes
- Catch2 ≥3.8: Unit testing
- fmt ≥12: Type-safe formatting
- spdlog ≥1.16: Logging
- HDF5 ≥1.14.6: Low-level storage for `.h5` ingestion
- pocketfft ≥2023-09-25: FFT backend for DCT utilities
- QuEST: Quantum simulator runtime (add to toolchain or provided by package manager)

### Key Design Patterns

1. **Template-heavy design**: Heavy use of C++23 templates and concepts for compile-time optimization
2. **RAII resource management**: QuEST quantum registers are managed with RAII patterns
3. **Error handling**: Uses `std::optional` and `std::expected` for error propagation
4. **Functional composition**: Components are designed for composability (e.g., encoding → hermitianization → circuit creation)

## Testing Framework

Tests are organized by component (Catch2):
- Unit tests use Catch2 framework
- Component-specific test suites in `test/{component}/`
- QSVT tests are split by responsibility under
  `test/qsvt_tools/{circuit,executor,encoding,transforms,pauli,hadamard,benchmarks,support,cmake}`;
  the root CMake file only dispatches to those leaves
- Driver tests in `test/driver/{qsvt,hadamard}/` cover CLI parsing for `qsvt_bin` (`solve`, `embedded`) and `hadamard_test_bin` (`standard`, `matvec`, `qsvt-inverse`)
- IO regression tests live in `test/io/` (HDF5 matrix fixtures, JSON parsing, state-vector I/O) and are enabled with `-Dquest_qsvt_ENABLE_IO_TESTS=ON`
- Integration tests in `test/quest_test.cpp`
- Opt-in circuit benchmarks in `circuit_benchmarks` (not registered with
  ordinary CTest)

Run tests:
```bash
# Run all tests
ctest --preset=test-unix-clang-debug

# Run specific component test binaries (paths vary by preset)
./out/build/unix-clang-debug/test/qsvt_tools/unit_tests_circuit_core
./out/build/unix-clang-debug/test/qsvt_tools/unit_tests_quest_executor
./out/build/unix-clang-debug/test/qsvt_tools/unit_tests_qsvt_transforms
./out/build/unix-clang-debug/test/qsvt_tools/unit_tests_encoding
./out/build/unix-clang-debug/test/qsp_tools/unit_tests_qsp_solvers
./out/build/unix-clang-debug/test/utils/unit_tests_utils
./out/build/unix-clang-debug/test/driver/qsvt/unit_tests_qsvt_driver
./out/build/unix-clang-debug/test/driver/hadamard/unit_tests_hadamard_driver
./out/build/unix-clang-debug/test/io/unit_tests_h5_loader   # when IO tests are enabled

# `unit_tests_qsvt` and `unit_tests_compat` are aggregate build targets.
cmake --build out/build/unix-clang-debug --target unit_tests_qsvt unit_tests_compat

# Opt-in Task 23 benchmarks; both are absent from ordinary CTest and exclude
# the separate slow strict-unitary proof microbenchmark.
./out/build/unix-clang-debug/test/qsvt_tools/circuit_benchmarks \
  '[task23_benchmark][dag_scaling]'
./out/build/unix-clang-debug/test/qsvt_tools/circuit_benchmarks \
  '[task23_benchmark][degree8105]'
```

Guidelines for agents:
- Prefer adding focused unit tests alongside changes.
- Do not widen test matrix or fix unrelated tests unless requested.
- Use header `FILE_SET`s for test helpers and one-consumer seams.
  Production-private QSVT headers are admitted only through the exact
  non-installed test-access targets; do not add test-side
  `target_include_directories()` calls or expose private headers through a
  public production target.
- Create filesystem fixtures with move-only `test::support::TempDirectory` and
  named `child()` paths. Do not invent fixed paths or another temporary-file
  owner. Move construction transfers ownership; move assignment transfers only
  after destination cleanup succeeds and otherwise preserves both owners.

### Payload content identity

Payload descriptors retain admission evidence independently from immutable
numerical content. Matrix/vector identity uses kind, dimensions, and exact
finite canonical value bits; Pauli identity uses kind and exact string;
coordinate-projector structural identity uses kind, dimension, and the
factory-sorted basis indices. Signed zero is normalized. The private two-lane
digest only narrows the lookup; a kind-specific exact comparison confirms every
match, including the coordinate dimension and complete index sequence.
Freezing shares equal content within its build domain, while QuEST
preparation canonicalizes across the complete traversal and assigns
first-encounter, rank-local `ContentId` values. They are not persistent
identifiers and are never serialized or compared across MPI ranks.

Do not conflate `NativeMatrixKey` with tagged `ApplicationKey`. Native matrices
key `ContentId`, representation, and orientation. The application alternatives
remain disjoint: dense and diagonal each contain `ContentId` and orientation;
structured projectors contain `ContentId`, normalized phase, orientation, view,
and transform; coordinate projectors contain `ContentId`, normalized phase,
orientation, and transform; Pauli applications contain `ContentId`, normalized
phase, orientation, and mode; and inline gates contain gate ordinal,
orientation, normalized parameter count, and parameter words. Typed pointers
may be used only as transient alias/lifetime keys. `CircuitStorageStats` is a
bounded byte model, not actual allocator accounting or process RSS.
Coordinate-projector logical category bytes use
`basis_indices.size() * sizeof(std::size_t)`, while physically retained content
and the persistent total use
`basis_indices.capacity() * sizeof(std::size_t)`, so basis-index spare capacity
is included only in the physical view. The model excludes control blocks,
content-object shells, allocator metadata, and unmodeled container capacity. See
`docs/content_identity_and_test_infrastructure.md` for the full contract.

## Development Workflow

1. Matrix Input: Ingest matrices via `utils::reader::read_h5_matrix()`. Legacy MATLAB loading remains available through `utils::load_matlab_data()` when required.
2. QSP Input: Parse phase lists, GQSP pairs, or polynomial payloads with `utils::reader::json::read_json_input()`. Polynomial payloads are solved with the NLFT solver before circuit construction.
3. Block Encoding: Matrices are padded to powers of two and block‑encoded.
4. Hermitianisation: Non‑Hermitian inputs are dilated to Hermitian form.
5. Circuit Generation: Build an immutable QSVT/GQSVT transform; route
   layouts and postselection remain transform metadata, not unitary DAG nodes.
6. Simulation & Snapshots: With QuEST enabled, prepare the circuit once,
   execute the retained owner while its QuEST environment is active, and
   destroy it before finalization.

Key integration points:
- QuEST simulator integration requires proper initialization/cleanup
  (`initQuESTEnv()`, `finalizeQuESTEnv()`); every `PreparedCircuit` or
  `PreparedTransform` must be destroyed before finalization
- Matrix compatibility checks ensure dimensions work with quantum register sizes
- Pauli decomposition enables efficient quantum gate sequences

## Input/Output Format

**Matrices (HDF5)**  
- Root `/matrix` group with `shape`, `dtype`, and optional `format` attributes  
- Dense payloads live in `/matrix/dense`; sparse matrices follow SciPy CSR/CSC datasets (`data`, `indices`, `indptr`, with optional `index_base`)  
- Load with `utils::reader::read_h5_matrix(path)`; the result is a `MatrixFormat` variant spanning dense and sparse Eigen types  
- Legacy MATLAB `.mat` files remain available via `utils::load_matlab_data()` when compatibility is required

**QSP input (`--qsp`)**
- py-qsp symmetric `Wx`: `{ "convention": "pyqsp-wx-symmetric", "angles": [theta0, theta1, ...] }`
- py-qsp Laurent `Wx`: `{ "convention": "pyqsp-wx-laurent", "angles": [theta0, theta1, ...] }`
- Generalised QSP payload: `{ "phi": [...], "psi": [...] }`
- Polynomial definition:
  ```json
  {
    "coefficients": [1.0, 0.0, -0.5],
    "basis": "Chebyshev",
    "parameters": [],
    "minimum_order": 0
  }
  ```
  Supported bases: `Monomial`, `Chebyshev`, `Hermite`, `Laguerre`, `Jacobi`, `Laurent`. Polynomial payloads are solved at runtime using the NLFT solver to obtain GQSP phases.

**State vectors (HDF5)**  
- Dataset `/state/vector` storing `complex128` amplitudes (or `real64`, which is promoted to complex)  
- Attributes `length` (64-bit) and `dtype` (string) are mandatory and validated on IO  
- Used by `--state-file` and `--state-output`, implemented in `utils::io::state_vector`

Example transform admission and prepared execution:
```cpp
auto matrix = utils::reader::read_h5_matrix("matrix.h5");
if (!matrix) {
    spdlog::error("matrix load failed: {}", matrix.error());
    return;
}

auto dense = qsvt::driver::detail::convert_to_dense(matrix.value());
auto phases = qsp_tools::solvers::make_pyqsp_wx_laurent_phases<double>(
        std::array{0.1, -0.2});
if (!phases) {
    spdlog::error("invalid tagged py-qsp phase sequence");
    return;
}

auto transform = qsvt_tools::create_qsvt_transform(dense, *phases);
if (!transform) {
    spdlog::error("transform admission failed: {}", transform.error().detail);
    return;
}

initQuESTEnv();
auto const succeeded = [&] {
    qsvt_tools::backend::quest::QuESTExecutor executor;
    auto prepared = executor.prepare(transform->circuit());
    if (!prepared || !prepared->required_qubits()) {
        return false;
    }

    Qureg qureg = createQureg(static_cast<int>(*prepared->required_qubits()));
    initZeroState(qureg);
    auto executed = prepared->execute(qureg);
    destroyQureg(qureg);
    return executed.has_value();
}(); // Prepared owner is gone before the environment is finalized.
finalizeQuESTEnv();
return succeeded ? EXIT_SUCCESS : EXIT_FAILURE;
```

The main binary is `qsvt_bin` (under `out/build/<preset>/src/driver/qsvt`).
## Theoretical Background

### Quantum Singular Value Transformation (QSVT)

QSVT is a meta-algorithm that enables polynomial transformations of the singular values of a block-encoded matrix. Given a matrix A with block encoding U_A and a target polynomial P(x), QSVT constructs a quantum circuit that implements P(A) with optimal query complexity.

#### Key Concepts:

1. **Block Encoding**: For matrix A with spectral norm α, constructs unitary U such that:
   \f[
   U = \begin{bmatrix}
   \frac{A}{\alpha} & \sqrt{\text{I} - \frac{1}{\alpha^2} A^{\dagger}A} \\
   \sqrt{\text{I} - \frac{1}{\alpha^2} AA^{\dagger}} & -\frac{A^{\dagger}}{\alpha}
   \end{bmatrix}
   \f]

2. **Hermitianisation**: Converts non-Hermitian matrices into Hermitian form for QSVT processing:
   \f[
   H = \begin{bmatrix}
   0 & A \\
   A^{\dagger} & 0
   \end{bmatrix}
   \f]

3. **Quantum Signal Processing (QSP)**: Core subroutine that applies polynomial transformations using alternating controlled rotations and oracle queries.

### Generalized QSVT (GQSVT)

The implementation supports Generalized QSVT, which extends standard QSVT to handle:
- Non-square matrices
- Complex polynomial transformations
- Robust angle-finding algorithms
- Enhanced numerical stability

## Performance Characteristics

### Query Complexity
- **Deterministic QSVT**: \f$\mathcal{O}(d)\f$ queries for degree-d polynomial
- **Space Complexity**: \f$\mathcal{O}(\log{n})\f$ qubits for n×n matrix
- **Classical Preprocessing**: Polynomial in matrix dimensions

### Simulation Scalability
- Supports matrices up to ~20 qubits \f$(1M\times1M)\f$ on typical hardware
- MPI parallelization for distributed simulation
- Memory-efficient state vector representation

## Roadmap: Deterministic Core, Then Channels and Stochastic QSVT

The current independently shippable milestone is limited to a backend-neutral,
immutable deterministic circuit DAG and a dedicated QuEST executor. Its
circuit registry remains unitary; route-level projection and postselection are
transform metadata and high-level execution operations.

A channel layer will be designed separately after the deterministic API is
complete. Only that later milestone may introduce probabilistic mixtures,
projection and postselection as channel operations, partial trace,
density-matrix execution, sampled trajectories, and stochastic-QSVT
certificates. There is no provisional public channel, stochastic ensemble,
density-matrix policy, or random-number API in this milestone. Do not restore or
adapt the removed sampling prototypes.

Martyn and Rall's "Halving the cost of quantum algorithms with randomization"
motivates stochastic QSVT as a future research direction, including a target of
roughly halving average query complexity while retaining the required accuracy.

#### Mathematical Foundation

**Mixing Lemma (Hastings-Campbell)**: For target unitary \f$V\f$ and ensemble \f${U_j}\f$ with probabilities \f${p_j}\f$, the quantum channel \f$\Lambda(\rho) = \sum_j p_j U_j \rho U_{j}^{\dagger}\f$ satisfies:

\f[
\left\|\mathcal{\Lambda} - \mathcal{V}\right\|_{\diamond} ≤ a^{2} + 2b
\f]

where \f$a = \text{max}_j \left\|U_j - V\right\|\f$ and \f$b = \left\|\sum_j p_j U_j - V\right\|\f$.

**Polynomial Ensemble Construction**: For target function \f$F(x)\f$ with Chebyshev expansion \f$F(x) = \sum_n c_n T_n(x)\f$, construct polynomials:

\f[
P_j(x) = \sum_{n=0}^{d/2} c_n T_n(x) + c_{(d/2+j)} T_{(d/2+j)}(x)
\f]

with probability distribution \f$p_j \propto \left|c_{(d/2+j)}\right|\f$.

#### Research Targets

| Metric | Deterministic QSVT | Stochastic QSVT | Improvement |
|--------|-------------------|-----------------|-------------|
| Average Query Complexity | \f$d\f$ | \f$d/2 + \mathcal{O}(1)\f$ | \f$\approx 2\times\f$ speedup |
| Error Scaling | \f$\mathcal{O}(\varepsilon)\f$ | \f$\mathcal{O}(\varepsilon)\f$ | Same accuracy |

### Future Extensions
1. **Noise-Aware Stochastic QSP**: Integration with QuEST's noise models
2. **Hardware-Specific Optimization**: Device-tailored sampling strategies
3. **Machine Learning Integration**: ML-optimized polynomial ensembles
4. **Distributed Computing**: Multi-simulator scaling

---

## Agent Contribution Guidelines

When making changes as an automated agent, follow these rules to keep diffs safe and reviewable:

- Scope: Make minimal, targeted changes. Avoid broad refactors unless asked.
- Style: Conform to existing code style (C++23, Eigen idioms, RAII). Prefer concepts/`requires` when appropriate.
- Docs: Prefer Doxygen comments in headers for public APIs. Keep brief and accurate. Don’t add license headers.
- Errors: Use `std::optional`/`std::expected` per existing patterns. Avoid exceptions in core paths.
- Numerics: Respect stability (use Clenshaw for Chebyshev, avoid ill‑conditioned conversions at high degree). Add notes to docs when relevant.
- Performance: Avoid unnecessary copies; use Eigen expressions and `.eval()` judiciously.
- Testing: Add or update focused tests next to the code you change. Use existing test presets to run.
- Build: Keep CMake target names and presets intact. Don’t rename public targets or change install layout.
- Docs Build: Use `quest-qsvt-docs` target for Doxygen.
- Paths: Use preset build paths in examples: `out/build/<preset>/...`.

If a task is ambiguous, propose a short plan in your PR or commit message (or update this file’s TODOs) and proceed incrementally.
