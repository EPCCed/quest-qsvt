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
- **Unified matrix ingestion** for HDF5/NumPy inputs (dense and SciPy sparse layouts)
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
- **io/**: Matrix ingestion utilities
  - `matrix_reader/`: Unified loaders for HDF5 `.h5` and NumPy `.npz`
  - Dense and sparse (CSR/CSC) pathways with dtype/shape validation via h5pp, cnpy, and range-v3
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
- **cnpy**: NumPy `.npz` archive reader

**Resolved via vcpkg/system packages**
- **Boost (interval, multiprecision)**: Robust numeric intervals and high-precision arithmetic
- **Catch2**: Unit test framework
- **fmt**: Safe formatting primitives
- **spdlog**: Structured logging
- **HDF5**: Low-level library used by h5pp
- **zlib**: Compression backend for `.npz` archives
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

The main binary is `qsvt_bin` under your build preset directory.

```bash
# Run GQSVT with explicit inputs
./out/build/unix-clang-debug/src/qsvt_bin \
  --matrix datasets/hubbard.h5 \
  --angles configs/angles.json \
  --polynomial configs/polynomial.json \
  --init-state plus \
  --verbose

# NPZ matrices are also supported
./out/build/unix-clang-debug/src/qsvt_bin --matrix datasets/laplacian.npz --angles configs/angles.json --polynomial configs/poly.json --init-state random

# Load an explicit state vector and capture the result
./out/build/unix-clang-debug/src/qsvt_bin \
  --matrix datasets/hubbard.h5 \
  --angles configs/angles.json \
  --polynomial configs/polynomial.json \
  --state-file snapshots/input_state.h5 \
  --state-output snapshots/final_state.h5

# Quiet mode (errors only); preset states still apply
./out/build/unix-clang-debug/src/qsvt_bin --matrix datasets/hubbard.h5 --angles configs/angles.json --polynomial configs/polynomial.json --init-state zero --quiet
```

`--state-file` reads a normalised HDF5 dataset at `/state/vector` (matching the qubit count) to seed the simulation. Alternatively, `--init-state` prepares the register using built-in presets (`zero`, `plus`, `random`). When `--state-output` is supplied the final amplitudes are written back to the same HDF5 layout for post-processing.

### C++ API

```cpp
#include "matrix_loader.hpp"
#include "qsvt.hpp"

// Initialize QuEST environment
initQuESTEnv();

auto matrix_handle = utils::loader::read_npz_matrix("matrix.npz");
if (!matrix_handle) {
    spdlog::error("Matrix load failed: {}", matrix_handle.error());
    return 1;
}

std::vector<std::pair<double, double>> angles = {
    {0.1, 0.2}, {0.3, 0.4}, /* ... */ };

std::visit([&](auto const& mat) {
    int num_qubits = static_cast<int>(std::ceil(std::log2(mat.cols())));
    Qureg qureg = createQureg(num_qubits);
    initZeroState(qureg);

    if (!qsvt_tools::apply_gqsvt(qureg, mat, angles)) {
        spdlog::error("GQSVT application failed");
    } else {
        reportQureg(qureg);
    }

    destroyQureg(qureg);
}, matrix_handle.value());

finalizeQuESTEnv();
```

### Input File Formats

**HDF5 (`.h5`)**
- Root `/matrix` group with attribute `shape = [rows, cols]`
- Attribute `dtype` (`float32`, `float64`, `complex64`, `complex128`) and optional `format` (`dense`, `csr`, `csc`)
- Dense matrices live in `/matrix/dense` (row-major dataset)
- Sparse matrices follow SciPy CSR/CSC layout via `/matrix/data`, `/matrix/indices`, `/matrix/indptr`
- Optional attribute `index_base=1` toggles one-based sparse indices (auto-adjusted on load)

**NumPy archives (`.npz`)**
- Dense case: archive member containing the matrix buffer (`dense.npy` by convention)
- Sparse case: SciPy-compatible members `data`, `indices`, `indptr`, `shape` plus optional `dtype`
- Automatically detects CSR vs CSC from metadata or pointer lengths

**Angles and polynomial data (`.json`)**
- Structured JSON payloads parsed via glaze (schema: arrays of `[theta, phi]` pairs and coefficient lists)
- CLI accepts `--angles` and `--polynomial` pointing to these files; glaze-backed loaders are staged under the IO module alongside the matrix readers

Legacy MATLAB `.mat` ingestion remains available through `utils::load_matlab_data`, but new tooling standardises on HDF5/NumPy inputs.

## Documentation

API docs are generated via Doxygen. Build and open:

```bash
cmake --build out/build/unix-clang-debug --target quest-qsvt-docs
open out/build/unix-clang-debug/docs/html/index.html   # macOS
# or xdg-open on Linux, explorer on Windows
```

The docs cover all public headers with detailed descriptions of QSVT, QSP,
Chebyshev utilities, block‑encoding, Hermitianisation, solvers, and transforms.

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
