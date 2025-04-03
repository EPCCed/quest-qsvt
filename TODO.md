# RR-QSVT MVP Release Todo List

This document outlines the necessary tasks to prepare the RR-QSVT project for public release as a Minimum Viable Product (MVP).

## Documentation
- [ ] **Create a LICENSE file**: Choose an appropriate open-source license (MIT, Apache 2.0, etc.)
- [ ] **Complete the README**: Add installation instructions, prerequisites, and troubleshooting sections
- [ ] **Create basic user documentation**: Add detailed usage examples beyond the simple ones in the README
- [ ] **Add inline documentation**: Improve code comments, especially in key classes/functions
- [ ] **Fix the dates in file headers**: Some files have dates in 2025 (e.g., "Created by erich on 12/02/2025")
- [ ] **Create CONTRIBUTING.md**: Guidelines for potential contributors

## Code & Architecture
- [ ] **Expand main.cpp**: Currently minimal, should demonstrate main library features
- [ ] **Create practical examples**: Add 2-3 example applications that solve real-world QSVT problems
- [ ] **Improve error handling**: Add more descriptive error messages and logging
- [ ] **Add version information**: Define clear versioning (semver) and add version constants
- [ ] **Check for memory leaks**: Ensure QuEST resources are properly cleaned up
- [ ] **Polish public API**: Review and simplify public interfaces for user friendliness

## Testing & Quality Assurance
- [ ] **Increase test coverage**: Add missing tests for edge cases
- [ ] **Add integration tests**: Test full workflows from input to output
- [ ] **Add benchmarking tests**: Measure performance for different matrix sizes
- [ ] **Add validation tests**: Compare results with analytical solutions where possible
- [ ] **Enable code coverage tools**: Configure gcov/lcov or similar tools

## Build & Deployment
- [ ] **Set up CI/CD pipeline**: Create GitHub Actions workflows for:
  - [ ] Automated builds for multiple platforms (Linux, macOS, Windows)
  - [ ] Test execution on all platforms
  - [ ] Documentation generation
  - [ ] Code quality checks
- [ ] **Setup pre-commit hooks**: For code formatting and basic quality checks
- [ ] **Create release automation**: Scripts to generate releases with proper versioning
- [ ] **Package management**: Setup package registration for Nix/Conan or similar

## DevOps & Project Infrastructure
- [ ] **Set up issue templates**: Bug report, feature request, etc.
- [ ] **Create PR templates**: Standardize pull request format
- [ ] **Add CODEOWNERS file**: Define code ownership for PRs and reviews
- [ ] **Set up automated code quality checks**: clang-tidy, cppcheck, etc.
- [ ] **Security scanning**: Add SAST or dependency scanning

## Features for MVP
- [ ] **Command-line interface**: Add proper CLI with argument parsing
- [ ] **Configuration file support**: Allow loading parameters from config files
- [ ] **Logging system**: Implement comprehensive logging with different levels
- [ ] **Performance optimizations**: Identify and optimize critical paths
- [ ] **Error recovery**: Add mechanisms to recover from non-critical errors

## User Experience
- [ ] **Add progress indicators**: For long-running operations
- [ ] **Improve output formatting**: Make results more readable and possibly exportable
- [ ] **Create visualization tools**: Simple visualizations of quantum states or circuits
- [ ] **Add debugging helpers**: Tools to help users troubleshoot their QSVT applications

## Compatibility & Dependencies
- [ ] **Document all dependencies**: Create a complete list with version requirements
- [ ] **Minimize external dependencies**: Review and potentially reduce dependencies
- [ ] **Test with QuEST v4**: Ensure compatibility with the latest QuEST version
- [ ] **Check C++23 compatibility**: Ensure code works with different compilers (GCC, Clang, MSVC)

## Priority Tasks (Do These First)
1. Create LICENSE file
2. Expand example code and documentation
3. Set up CI/CD pipeline
4. Add missing tests
5. Polish public API and error handling