# Getting started

QuEST-QSVT has two usable boundaries. The backend-neutral libraries construct,
freeze, inspect, and analyse deterministic circuits and transforms. A
QuEST-enabled build adds preparation, execution, diagnostics, Hadamard
workflows, and the two command-line programs. Choose the smallest boundary
that fits the application.

## Prerequisites

The project requires a C++23 compiler and CMake 3.28 or newer. The checked
presets use CMake 3.30 features and, except for `nix-release`, use the vcpkg
toolchain selected through `VCPKG_ROOT`. Dependencies are discovered during
configuration; `quest_qsvt_FETCH_DEPS` is off by default and is not a complete
substitute for a prepared dependency environment.

The interval implementation is a required dependency of QSP utilities and
transforms. A configuration with `quest_qsvt_ENABLE_INTERVALS=OFF` is rejected
deliberately. QuEST itself is conditional.

## Configure, build, and test

For a normal Clang debug build on Linux or macOS:

```bash
cmake --preset=unix-clang-debug
cmake --build out/build/unix-clang-debug
ctest --preset=test-unix-clang-debug
```

The documentation preset also enables fixture-backed IO tests:

```bash
cmake --preset=unix-clang-docs
cmake --build out/build/unix-clang-docs
ctest --preset=test-unix-clang-docs
```

To prove that the deterministic core does not discover or link QuEST, give it
a separate build directory:

```bash
cmake --preset=unix-clang-debug \
  -B out/build/unix-clang-debug-core \
  -Dquest_qsvt_ENABLE_QUEST=OFF \
  -DBUILD_TESTING=ON
cmake --build out/build/unix-clang-debug-core
ctest --test-dir out/build/unix-clang-debug-core --output-on-failure
```

Do not reuse one build directory while toggling the QuEST boundary. Separate
directories make dependency discovery and the exported target set auditable.
The full preset and option inventory is in [CMake and targets](../reference/cmake_and_targets.md).

## First backend-neutral circuit

This complete example builds one expression, freezes it into an immutable
circuit, and inspects both its bounded storage model and its recording. It is
compiled from the exact source below in both the project build and the
core-only installed-package consumer.

<!-- documentation-example: docs/examples/circuit_core.cpp -->
```cpp
#include <circuit.hpp>
#include <gates.hpp>

#include <utility>

int main() {
	using namespace qsvt_tools;

	auto expression = circuit::gate(gates::PauliX{circuit::Qubit{0U}});
	auto frozen =
			circuit::freeze(std::move(expression), circuit::RegisterShape{1U});
	if (!frozen) {
		return 1;
	}

	auto const stats = circuit::storage_stats(*frozen);
	auto recording = circuit::record(*frozen);
	if (!stats.complete || stats.overflow || stats.logical_gate_count != 1U ||
	    circuit::required_qubits(*frozen) != 1U || !recording ||
	    recording->instructions().size() != 1U ||
	    recording->instructions().front().gate != "pauli_x") {
		return 2;
	}

	return 0;
}
```

The expression is a transient value. `freeze()` is the admission boundary: it
checks the declared register, resolves circuit structure, and returns either a
`UnitaryCircuit` or a typed build error. `CircuitStorageStats` is an explicit
bounded byte model, not process RSS or general allocator accounting.

Build the checked example directly:

```bash
cmake --build out/build/unix-clang-debug \
  --target documentation_example_circuit_core
./out/build/unix-clang-debug/test/documentation/documentation_example_circuit_core
```

## Choose the next workflow

- To follow one circuit from typed construction through prepared execution,
  work through [Circuit to QuEST](circuit_to_quest.md).
- To synthesise phases or controls from a polynomial, continue with
  [QSP synthesis](qsp_synthesis.md).
- To build transforms in C++, see the [C++ API guide](cpp_api.md) and the
  architecture page on [transforms and guarantees](../architecture/transforms_and_analysis.md).
- To solve a square system or exercise a raw embedded register, use the
  [QSVT CLI guide](qsvt_cli.md).
- To estimate overlaps, use the [Hadamard guide](hadamard.md).
- Before creating inputs, read the exact [file formats](../reference/file_formats.md).

## Install and consume

Installation exports a CMake package rather than a collection of guessed
library filenames:

```bash
cmake --install out/build/unix-clang-debug --prefix out/install/local
```

A consumer uses `find_package(quest_qsvt CONFIG REQUIRED)` and links one of the
documented namespaced targets. A core-only package exports no QuEST targets and
sets `quest_qsvt_WITH_QUEST` false. A QuEST-enabled package exports the three
QuEST-bearing libraries, installs both executables, and sets the variable true.
The package retains the configuration boundary with which it was built; a
consumer cannot turn QuEST on after installation.

The installed-consumer fixtures in `test/install/` compile the same examples
used by these guides. They are the executable check for header layout,
transitive dependencies, exported names, and the conditional QuEST boundary.
