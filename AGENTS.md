# AGENTS.md

Guidance for coding agents (Claude Code, OpenAI Codex CLI, etc.) contributing to this repository.

## Project Overview

QuEST-QSVT is a modern C++23 implementation of Quantum Singular Value Transformation (QSVT) and Quantum Signal Processing (QSP) integrated with the QuEST quantum simulator. The project implements quantum algorithms for matrix transformations using block-encoding techniques.

## Build System and Common Commands

Use CMake presets (see `CMakePresets.json`) for a reproducible, cross‑platform setup:

```bash
# Configure (choose appropriate preset for your platform)
cmake --preset=unix-clang-debug     # macOS/Linux with Clang
cmake --preset=unix-gcc-debug       # Linux with GCC
cmake --preset=windows-debug        # Windows with MSVC

# Build
cmake --build out/build/unix-clang-debug

# Run tests
ctest --preset=test-unix-clang-debug

# Build documentation (Doxygen)
cmake --build out/build/unix-clang-debug --target quest-qsvt-docs

# Run the main application
./out/build/unix-clang-debug/src/qsvt_bin -i path/to/input.mat
```

Available configure presets:
- Debug: `unix-clang-debug`, `unix-gcc-debug`, `windows-debug`
- Release: `unix-clang-release`, `unix-gcc-release`, `windows-release`

Notes:
- vcpkg is required; ensure `VCPKG_ROOT` is set for configure.
- The primary binary is `src/qsvt_bin` under the chosen preset build dir.

## Code Architecture

The codebase is organized into several key components:

### Core Libraries

- **qsvt_tools/**: Main QSVT implementation
  - `qsvt.hpp`: Top-level API for GQSVT operations
  - `circuit.hpp`: Quantum circuit representation and gate operations
  - `encoding/`:
    - `block_encoding.hpp`: Block-encoding and matrix padding utilities
    - `hermitianisation.hpp`: Dilation to Hermitian form
  - `gates.hpp`: Quantum gate implementations
  - `pauli_decomposer.hpp`: Pauli decomposition for efficient quantum implementation
  - `compatibility.hpp`: QSPPACK interop helpers

- **qsp_tools/**: Quantum Signal Processing and utilities
  - `qsp_solver.hpp`: Phase optimization solvers (Fixed Point, Newton, L-BFGS)
  - `remez.hpp`: Remez algorithm for polynomial approximation
  - `utils/include/`: Critical points, golden search, Chebyshev, NLFT, polynomial tools

- **utils/**: Supporting utilities
  - `matlab_loader.hpp`: Load matrices and angles from MATLAB .mat files
  - `dct.hpp`: Discrete Cosine Transform implementations
  - `conversion.hpp`: Data format conversion utilities
  - `matrices.hpp`: Matrix operation utilities
  - `function_info.hpp`: Concepts, traits, and result‑type deduction

### External Dependencies

Dependencies are managed via vcpkg (see `vcpkg.json`):
- Eigen3 (≥3.4.0): Matrix operations
- Catch2 (≥3.8.0): Testing framework
- CLI11 (≥2.3.2): Command line parsing
- Boost libraries: Advanced numerical operations
- matio (≥1.5.28): MATLAB file I/O
- QuEST: Quantum state simulator (external submodule)
- autodiff: Automatic differentiation (external submodule)

### Key Design Patterns

1. **Template-heavy design**: Heavy use of C++23 templates and concepts for compile-time optimization
2. **RAII resource management**: QuEST quantum registers are managed with RAII patterns
3. **Error handling**: Uses `std::optional` and `std::expected` for error propagation
4. **Functional composition**: Components are designed for composability (e.g., encoding → hermitianization → circuit creation)

## Testing Framework

Tests are organized by component (Catch2):
- Unit tests use Catch2 framework
- Component-specific test suites in `test/{component}/`
- Integration tests in `test/quest_test.cpp`
- Performance tests for FFT/DCT operations

Run tests:
```bash
# Run all tests
ctest --preset=test-unix-clang-debug

# Run specific component test binaries (paths vary by preset)
./out/build/unix-clang-debug/test/qsvt_tools/unit_tests_qsvt
./out/build/unix-clang-debug/test/qsp_tools/unit_tests_qsp_solvers
./out/build/unix-clang-debug/test/utils/unit_tests_utils
./out/build/unix-clang-debug/test/qsp_tools/unit_tests_chebyshev
```

Guidelines for agents:
- Prefer adding focused unit tests alongside changes.
- Do not widen test matrix or fix unrelated tests unless requested.

## Development Workflow

1. Matrix Input: Load matrices and angles from MATLAB `.mat` via `utils::load_matlab_data()`.
2. Block Encoding: Matrices are padded to powers of two and block‑encoded.
3. Hermitianisation: Non‑Hermitian inputs are dilated to Hermitian form.
4. Circuit Generation: Build GQSVT sequences with parameterised rotations.
5. Simulation: Execute circuits on the QuEST simulator.

Key integration points:
- QuEST simulator integration requires proper initialization/cleanup (`initQuESTEnv()`, `finalizeQuESTEnv()`)
- Matrix compatibility checks ensure dimensions work with quantum register sizes
- Pauli decomposition enables efficient quantum gate sequences

## Input/Output Format

CLI expects MATLAB `.mat` containing:
- `matrix`: Complex matrix to transform (Eigen::MatrixXcd)
- `angles`: Vector of \f$(\theta, \phi)\f$ angle pairs for GQSP phases

Example usage:
```cpp
auto data = utils::load_matlab_data("input.mat");
bool success = qsvt_tools::apply_gqsvt(qureg, data->matrix, data->angles);
```

The main binary is `qsvt_bin` (under `out/build/<preset>/src`).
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

## Roadmap: Stochastic QSVT Implementation

### Planned Enhancement: Stochastic Quantum Signal Processing

Based on recent theoretical advances (Martyn and Rall, "Halving the cost of quantum algorithms with randomization"), we plan to implement stochastic QSVT that achieves:

#### Performance Improvements
- **~50% reduction** in average query complexity
- **Quadratic error suppression** \f$(\varepsilon → \mathcal{O}(\varepsilon^{2}))\f$ through randomized compilation
- **Enhanced simulation capabilities** for studying quantum algorithm performance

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

#### Implementation Strategy

**Phase 1**: Core infrastructure extension
- `StochasticPolynomialEnsemble` class for ensemble management
- `StochasticQSVTChannel` for density matrix quantum channels
- Integration with existing block encoding framework

**Phase 2**: Quantum channel implementation
- Leverage QuEST's density matrix support (`createDensityQureg`)
- Implement channel application: \f$\Lambda(\rho) = \sum_j p_j P_j \rho P_j^{\dagger}\f$
- Statistical sampling and expectation value estimation

**Phase 3**: Advanced features
- Adaptive sampling strategies
- Parallelization across multiple quantum states
- Benchmarking against deterministic implementation

#### Expected Outcomes

| Metric | Deterministic QSVT | Stochastic QSVT | Improvement |
|--------|-------------------|-----------------|-------------|
| Average Query Complexity | \f$d\f$ | \f$d/2 + \mathcal{O}(1)\f$ | \f$\approx 2\times\f$ speedup |
| Error Scaling | \f$\mathcal{O}(\varepsilon)\f$ | \f$\mathcal{O}(\varepsilon)\f$ | Same accuracy |
| Memory Usage | Single circuit | Ensemble storage | Modest increase |

#### Technical Implementation

```cpp
// Planned API extensions
namespace qsvt_tools::stochastic {
  class StochasticQSVTChannel {
    // Apply stochastic channel to density matrix
    auto apply_channel(Qureg& density_qureg, size_t num_samples, std::mt19937& rng) const -> bool;
    
    // Estimate expectation value via sampling
    template<typename Observable>
    auto estimate_expectation(Observable const& obs, size_t num_samples, std::mt19937& rng) const 
        -> std::pair<double, double>; // mean, std_dev
  };
}
```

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
