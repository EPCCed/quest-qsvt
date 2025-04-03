# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Build Commands
- Configure: `cmake --preset=unix-clang-debug` or preferred preset from CMakePresets.json
- Build: `cmake --build out/build/unix-clang-debug`
- Run tests: `ctest --preset=test-unix-clang-debug`
- Run single test: `cd out/build/unix-clang-debug && ctest -R "unittests.test_name"`

## Code Style
- Use C++23 features when appropriate
- Follow indentation with 4 spaces
- Use namespaces for organizing code (e.g., qsvt_tools, qsp_tools)
- Prefer `snake_case` for variables/functions and `PascalCase` for classes
- Use Doxygen-style comments for public API functions
- Always check optional returns with has_value() or nullopt checks
- Place opening braces on their own line for functions, same line for control structures
- Use Eigen for matrix/vector operations
- Place a trailing newline at end of all files
- Use const correctness and explicit types when applicable
- Error handling: prefer std::optional for operations that can fail gracefully