# QuEST‑QSVT: Quantum Singular Value Transformation Simulator

A high‑performance C++23 implementation of Quantum Singular Value Transformation (QSVT) and Quantum Signal Processing (QSP) algorithms built on the QuEST quantum simulator.

## Overview

QuEST-QSVT provides a comprehensive framework for simulating polynomial transformations of matrices using quantum algorithms. The project enables research and development in quantum linear algebra, Hamiltonian simulation, and quantum machine learning through:

- **Generalized QSVT** implementation with robust angle-finding
- **Block-encoding** of arbitrary matrices with automatic padding
- **Hermitianisation** for non-Hermitian matrix processing
- **Pauli decomposition** for efficient quantum circuit implementation
- **QuEST integration** for high-performance quantum simulation
- **Quantum Signal Processing** with polynomial approximations
- **Unified HDF5 matrix ingestion** for dense and SciPy sparse layouts
- **JSON-driven QSP inputs** supporting phase lists, GQSP pairs, or polynomial definitions
- **State-vector snapshots** for deterministic seeding and result capture via HDF5
- **Modern C++23** design with template metaprogramming
- **Comprehensive testing** and benchmarking framework

## Components

The project is organized into several components:

- **qsvt_tools**: Core implementation of QSVT algorithms
  - Block-encoding and hermitianization
  - Circuit implementation with parameterized rotation gates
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
- **Boost (interval, multiprecision)**: Robust numeric intervals and high-precision arithmetic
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
cmake --preset=windows-debug        # Windows with MSVC

# Build
cmake --build out/build/unix-clang-debug

# Run tests
ctest --preset=test-unix-clang-debug
```

Available configure presets:
- Debug: `unix-clang-debug`, `unix-gcc-debug`, `windows-debug`
- Release: `unix-clang-release`, `unix-gcc-release`, `windows-release`

## Usage

### Command‑line

The main binary is `qsvt_bin` under your build preset directory. If you omit a subcommand, `qsvt_bin` defaults to `solve`.

```bash
# Default workflow: solve a full-rank square system A x = b in original space
./out/build/unix-clang-debug/src/driver/qsvt_bin \
  --matrix datasets/system.h5 \
  --qsp src/polynomials/default_inverse_2507.15537_kappa2_degree15_monomial_scaled.json \
  --rhs-state-file snapshots/b_vector.h5 \
  --solution-output snapshots/x_vector.h5 \
  --state-output snapshots/x_state.h5

# Use the native classic-QSVT path instead of the generalized path
./out/build/unix-clang-debug/src/driver/qsvt_bin solve \
  --matrix datasets/system.h5 \
  --qsp src/polynomials/default_inverse_2507.15537_kappa2_degree15_monomial_scaled.json \
  --rhs-state-file snapshots/b_vector.h5 \
  --method classic \
  --solution-output snapshots/x_vector.h5

# Use a preset right-hand side instead of loading b from disk
./out/build/unix-clang-debug/src/driver/qsvt_bin solve \
  --matrix datasets/system.h5 \
  --qsp configs/qsp_angles.json \
  --init-state plus \
  --method classic

# Expert workflow: operate on an embedded register directly
./out/build/unix-clang-debug/src/driver/qsvt_bin embedded \
  --matrix datasets/system.h5 \
  --qsp configs/gqsp_angles.json \
  --data-state-file snapshots/b_vector.h5 \
  --method generalized \
  --postselection none \
  --state-output snapshots/final_register.h5

# Opt in to fallback phases when the built-in default inverse polynomial
# cannot be solved by NLFT at runtime
./out/build/unix-clang-debug/src/driver/qsvt_bin solve \
  --matrix datasets/system.h5 \
  --qsp src/polynomials/default_inverse_2507.15537_kappa2_degree15_monomial_scaled.json \
  --rhs-state-file snapshots/b_vector.h5 \
  --allow-precomputed-fallback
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

Polynomial solving is solver-first. For the built-in default inverse polynomial:
- precomputed fallback phases are only used when `--allow-precomputed-fallback` is explicitly set;
- the driver rejects matrices outside the polynomial’s supported normalized singular-value interval instead of returning a misleading answer.

### C++ API

```cpp
#include "matrix_reader.hpp"
#include "qsvt.hpp"
#include "qsvt_driver.hpp"

// Initialise QuEST
initQuESTEnv();

auto matrix_result = utils::reader::read_h5_matrix("matrix.h5");
if (!matrix_result) {
    spdlog::error("Matrix load failed: {}", matrix_result.error());
    return 1;
}

Eigen::MatrixXcd dense =
        qsvt::driver::detail::convert_to_dense(matrix_result.value());

auto const qubits_expected =
        qsvt::driver::detail::compute_required_qubits(
                dense, qsvt::driver::QSVTMethod::Generalized);
if (!qubits_expected) {
    spdlog::error("{}", qubits_expected.error());
    return 1;
}

Qureg qureg = createQureg(qubits_expected.value());
initZeroState(qureg);

std::vector<std::pair<double, double>> angles = {
    {0.1, 0.2}, {0.3, 0.4}, /* ... */ };

if (!qsvt_tools::apply_gqsvt(qureg, dense, angles)) {
    spdlog::error("GQSVT application failed");
} else {
    reportQureg(qureg);
}

destroyQureg(qureg);
finalizeQuESTEnv();
```

### Input File Formats

**Matrices (HDF5)**  
- Root `/matrix` group with attribute `shape = [rows, cols]`
- Attribute `dtype` (`float32`, `float64`, `complex64`, `complex128`) and optional `format` (`dense`, `csr`, `csc`)
- Dense matrices reside in `/matrix/dense` (row-major dataset)
- Sparse matrices follow SciPy CSR/CSC layout via `/matrix/data`, `/matrix/indices`, `/matrix/indptr`
- Optional attribute `index_base = 1` toggles one-based sparse indices (auto-adjusted on load)

**QSP input (`.json`)**  
Provide one of the following structures for `--qsp` / `--angles`:
- QSP phase list: `{ "angles": [theta0, theta1, ...] }`
- Generalised QSP: `{ "theta": [...], "psi": [...], "lambda": 0.0 }`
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
  Legacy `phi` is still accepted as an alias for `theta` in GQSP angle JSON files.

**Angle convention map (driver, qsvt_tools, qsp_tools)**  
- `QSPPhaseAngles` JSON (`angles`) is the native classic-QSVT `Wx` phase list.
- Classic mode accepts `QSPPhaseAngles` JSON directly.
- Generalized mode does not accept classic QSP angle JSON directly; supply GQSP angles or a polynomial payload instead.
- `GQSPPhaseAngles` JSON uses `theta -> theta_x`, `psi -> phi_z`, and `lambda -> lambda`.
- `qsp_tools::solvers::NLFTSolver` uses the shared reflection synthesis described in arXiv:2505.12615 and exports either classic `Wx` QSP angles or generalized control gates depending on the requested method.
- If you need arXiv:2308.01501 (MW) parameterization, use `qsp_tools::solvers::export_mw_gqsp(...)`.

**pyqsp / external convention interoperability**

| External source | Driver expectation | Gauge-equivalent or semantic |
|---|---|---|
| `pyqsp`/QSPPACK `Wx`-style phase list | Pass as `{"angles":[...]}` in classic mode | Directly compatible |
| `Wz`-style parameterizations | Convert to driver convention first (basis/gauge change) | Gauge-equivalent, but conversion required |
| Reversed/sign-flipped phase lists without endpoint/gauge conversion | Do not pass directly | Semantically different circuit |

Precomputed angle sets are spectrum-specific artifacts. Reusing fixed angles across different matrices can degrade accuracy significantly, even when global conditioning summaries (for example similar `alpha`/`kappa`) look close.

**External oracle validation**

- Default C++ tests stay offline and consume the committed fixtures under `test/data/qsp_oracles`.
- Classic `Wx` validation uses both `pyqsp` and `LorenzoLaneve/nlft-qsp`.
- Generalized validation uses `LorenzoLaneve/nlft-qsp`, with the built-in default inverse action sampled through that package's QSVT solver because its public `gqsp_solve` path rejects the near-boundary reciprocal fit.
- Live oracle drift checks are opt-in:
  - `cmake --build out/build/<preset> --target qsp_oracle_validate`
  - `cmake --build out/build/<preset> --target qsp_oracle_regen`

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
Chebyshev utilities, block‑encoding, Hermitianisation, solvers, and transforms.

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

2. **Hermitianisation**: Converts non-Hermitian matrices into Hermitian form:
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

## Roadmap: Stochastic QSVT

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
