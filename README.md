# QuEST-QSVT: Quantum Singular Value Transformation

A modern C++ implementation of Quantum Singular Value Transformation (QSVT) and its integration with the QuEST quantum simulator.

## Overview

QuEST-QSVT provides tools for implementing and simulating quantum algorithms based on QSVT, a powerful technique for implementing transformations on quantum systems. This library enables:

- Creation of quantum circuits implementing Generalized QSVT
- Block-encoding of arbitrary matrices
- Hermitianization of non-Hermitian matrices
- Pauli decomposition for efficient quantum implementation
- Integration with the QuEST quantum simulator
- Quantum Signal Processing (QSP) polynomial approximations
- Matrix padding and efficient encoding strategies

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
- **utils**: Supporting utilities
  - Matrix operations and transformations
  - Discrete Cosine Transform (DCT)
  - Conversion utilities for different data formats
  - MATLAB data loader for interoperability

## Installation

### Prerequisites

- C++23 compatible compiler (GCC 11+, Clang 15+, MSVC 19.30+)
- CMake 3.21+ (with presets support)
- Eigen3 for matrix operations
- Autodiff (included as submodule)
- Optim (included as submodule)
- spdlog for logging (included as submodule)
- matio for Matlab interopt

### Building from Source

```bash
# Configure the project (select appropriate preset for your platform)
cmake --preset=unix-clang-debug

# Build
cmake --build out/build/unix-clang-debug

# Run tests
ctest --preset=test-unix-clang-debug
```

## Usage Examples

### Creating and Applying a QSVT Circuit

```cpp
#include "qsvt.hpp"

// Create a matrix to transform
Eigen::MatrixXcd matrix = ... ;

// Define QSVT angle parameters
std::vector<std::pair<double, double>> angles = ... ;

// Create a quantum register with QuEST
Qureg qureg = createQureg(num_qubits);

// Apply QSVT to the quantum register
bool success = qsvt_tools::apply_gqsvt(qureg, matrix, angles);

// Use the resulting quantum state...

// Clean up
destroyQureg(qureg);
```

## Documentation

Comprehensive API documentation is available in the Doxygen-generated documentation. Build the documentation with:

```bash
cmake --build out/build/unix-clang-debug --target QuEST-QSVT-docs
```

Then open `out/build/unix-clang-debug/docs/html/index.html` in your browser.

## References and Theory

Quantum Singular Value Transformation (QSVT) is a quantum algorithm framework introduced by Gilyén et al.[1]. It generalizes several quantum algorithms and provides a unified approach to quantum transformations.

[1] A. Gilyén, Y. Su, G. H. Low, and N. Wiebe. "Quantum singular value transformation and beyond: exponential improvements for quantum matrix arithmetics." *Proceedings of the 51st Annual ACM SIGACT Symposium on Theory of Computing* (2019).

## License

This project is licensed under the MIT License - see the LICENSE file for details.