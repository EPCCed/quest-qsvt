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

The main binary is `qsvt_bin` under your build preset directory. Supply a single JSON file via `--qsp` (alias `--angles`) to describe either phase angles or a polynomial to be solved for you.

```bash
# Run GQSVT with precomputed θ/ψ pairs
./out/build/unix-clang-debug/src/driver/qsvt_bin \
  --matrix datasets/hubbard.h5 \
  --qsp configs/gqsp_angles.json \
  --init-state plus \
  --verbose

# Derive phase angles from a polynomial definition
./out/build/unix-clang-debug/src/driver/qsvt_bin \
  --matrix datasets/hubbard.h5 \
  --qsp configs/polynomial_laurent.json \
  --init-state random \
  --postselection auto

# Load an explicit full-register state vector and capture the result
./out/build/unix-clang-debug/src/driver/qsvt_bin \
  --matrix datasets/hubbard.h5 \
  --qsp configs/gqsp_angles.json \
  --state-file snapshots/input_state.h5 \
  --state-output snapshots/final_state.h5 \
  --postselection odd \
  --quiet

# Load only the data-register vector and let the driver embed it
./out/build/unix-clang-debug/src/driver/qsvt_bin \
  --matrix datasets/hubbard.h5 \
  --qsp configs/gqsp_angles.json \
  --data-state-file snapshots/b_vector.h5 \
  --state-output snapshots/final_state.h5 \
  --postselection odd

# Disable postselection explicitly
./out/build/unix-clang-debug/src/driver/qsvt_bin \
  --matrix datasets/hubbard.h5 \
  --qsp configs/gqsp_angles.json \
  --init-state plus \
  --no-postselection

# Opt in to fallback phases when the built-in default inverse polynomial
# cannot be solved by NLFT at runtime
./out/build/unix-clang-debug/src/driver/qsvt_bin \
  --matrix datasets/hubbard.h5 \
  --qsp src/polynomials/default_inverse_2507.15537_kappa2_degree15_monomial_scaled.json \
  --init-state plus \
  --allow-precomputed-fallback
```

Choose exactly one state-initialisation source:
- `--state-file`: full-register amplitudes (length must match `2^total_qubits` exactly).
- `--data-state-file`: data-register amplitudes only. The driver embeds index `i` at full-register index `(i << 2) | 0b10` (odd right-isometry branch), zero-filling the rest.
- `--init-state`: built-in preset (`zero`, `plus`, `random`).

`--state-file` and `--data-state-file` both read a normalised HDF5 dataset at `/state/vector`. The dataset must expose `length` and `dtype` attributes (`complex128` or `real64`). When `--state-output` is supplied, final amplitudes are written with `dtype=complex128`.

`--postselection` controls GQSVT extraction:
- `auto` (default): `odd` for precomputed GQSP payloads, `none` for QSP-angle payloads, and `none` for NLFT-solved polynomial payloads.
- `odd` / `even`: force the corresponding C24/C25 extraction branch.
- `none`: run the full projected unitary without extraction.
Use `--no-postselection` as a shortcut for `--postselection none`.

Polynomial solving is solver-first. For the built-in default inverse polynomial, precomputed fallback phases are only used when `--allow-precomputed-fallback` is explicitly set.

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
        qsvt::driver::detail::compute_required_qubits(dense);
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
  Supported bases are `Monomial`, `Chebyshev`, `Hermite`, `Laguerre`, `Jacobi`, and `Laurent`. Polynomial payloads are solved on the fly via the nonlinear Fourier transform (NLFT) solver to obtain GQSP phases.
  Legacy `phi` is still accepted as an alias for `theta` in GQSP angle JSON files.

**Angle convention map (driver, qsvt_tools, qsp_tools)**  
- `qsvt_tools` applies rotations as `R(theta_x, phi_z, lambda)`; angle pairs are stored as `(theta_x, phi_z)`.
- `QSPPhaseAngles` JSON (`angles`) is mapped to `(theta_x=pi/2, phi_z=angle_k)` for each entry.
- `GQSPPhaseAngles` JSON uses `theta -> theta_x`, `psi -> phi_z`, and `lambda -> lambda`.
- `qsp_tools::solvers::NLFTSolver` returns the arXiv:2503.03026 convention: `theta` is the Z-phase sequence and `psi` is the X-rotation sequence. The driver converts solver output with `(theta_x, phi_z) = (psi, theta)` before calling `apply_gqsvt`.
- If you need arXiv:2308.01501 (MW) parameterization, use `qsp_tools::solvers::export_mw_gqsp(...)`.

**pyqsp / external convention interoperability**

| External source | Driver expectation | Gauge-equivalent or semantic |
|---|---|---|
| `pyqsp`/QSPPACK `Wx`-style phase list | Pass as `{"angles":[...]}`; mapped directly to `(pi/2, phi_k)` | Directly compatible |
| `Wz`-style parameterizations | Convert to driver convention first (basis/gauge change) | Gauge-equivalent, but conversion required |
| Reversed/sign-flipped phase lists without endpoint/gauge conversion | Do not pass directly | Semantically different circuit |

Precomputed angle sets are spectrum-specific artifacts. Reusing fixed angles across different matrices can degrade accuracy significantly, even when global conditioning summaries (for example similar `alpha`/`kappa`) look close.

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
