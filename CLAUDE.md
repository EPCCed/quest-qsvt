# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project Overview

This is a C++23 quantum computing library implementing Quantum Singular Value Transformation (QSVT) algorithms integrated with the QuEST quantum simulator. The project uses CMake 3.28+ with modern practices and vcpkg for dependency management.

## Build Commands

### Configure the project (macOS/Linux)
```bash
# Debug build with Clang
cmake --preset=unix-clang-debug

# Release build with Clang
cmake --preset=unix-clang-release

# Debug build with GCC
cmake --preset=unix-gcc-debug
```

### Build
```bash
# Build after configuring
cmake --build out/build/unix-clang-debug -j

# Build specific target
cmake --build out/build/unix-clang-debug --target qsvt_bin
```

### Run tests
```bash
# Run all tests
ctest --preset=test-unix-clang-debug

# Run tests with verbose output
ctest --preset=test-unix-clang-debug -V

# Run a specific test
ctest --preset=test-unix-clang-debug -R "test_name"
```

### Generate documentation
```bash
cmake --build out/build/unix-clang-debug --target QuEST-QSVT-docs
```

## Code Architecture

The project consists of three main libraries:

### qsvt_tools
Core QSVT implementation providing:
- Block-encoding of matrices into quantum circuits
- Hermitianization for non-Hermitian matrices
- Circuit construction with parameterized quantum gates
- Pauli decomposition for efficient quantum implementation
- Matrix compatibility checking and encoding strategies

Key interfaces:
- `apply_gqsvt()` - Main entry point for applying QSVT to quantum registers
- `BlockEncoding` - Handles matrix block-encoding
- `Circuit` - Quantum circuit representation and manipulation
- `PauliDecomposer` - Decomposes matrices into Pauli operators

### qsp_tools
Quantum Signal Processing implementation:
- Remez algorithm for polynomial approximation
- QSP phase optimization for desired polynomial transformations

### utils
Supporting utilities:
- Matrix operations and transformations
- Discrete Cosine Transform (DCT) implementation
- Data conversion utilities
- MATLAB file loader for interoperability
- Custom formatters for logging

## Testing Structure

Tests use Catch2 v3 and are organized to mirror the source structure:
- Unit tests for each component in `test/qsp_tools/`, `test/qsvt_tools/`, `test/utils/`
- Integration tests with QuEST in `test/quest_test.cpp`
- Test data in `test/data/` including MATLAB files
- Custom test runner initializes QuEST environment

## Key Dependencies

- **Eigen3** (≥3.4.0) - Matrix operations
- **Boost** (≥1.80) - Various utilities
- **QuEST** - Quantum simulation backend
- **matio** - MATLAB file I/O
- **autodiff** - Automatic differentiation (submodule)
- **spdlog** - Logging (submodule)
- **OpenMP** - Parallelization

## Code Style

- C++23 standard
- Chromium-based clang-format style with 4-space continuation indent
- Comprehensive clang-tidy checks enabled
- Header files in `include/` subdirectories
- Implementation files in `src/` subdirectories
- All code in `qsvt_tools` namespace

## Important Build Options

Enable with `-Dquest_qsvt_OPTION_NAME=ON`:
- `ENABLE_SANITIZER_ADDRESS` - Memory error detection
- `ENABLE_SANITIZER_UNDEFINED` - Undefined behavior detection
- `ENABLE_CLANG_TIDY` - Static analysis
- `ENABLE_COVERAGE` - Code coverage reporting
- `WARNINGS_AS_ERRORS` - Strict compilation

## Development Notes

- The project requires `VCPKG_ROOT` environment variable to be set
- Build outputs are in `out/build/<preset-name>/`
- The main executable is `qsvt_bin`
- Use parallel builds (`-j`) for faster compilation
- Tests can be run individually using regex patterns with `-R`