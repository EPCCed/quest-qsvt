# Getting started

QuEST-QSVT has two usable boundaries. The backend-neutral libraries construct,
freeze, inspect, and analyse deterministic circuits and transforms. A
QuEST-enabled build adds preparation, execution, diagnostics, Hadamard
workflows, and the two command-line programs. Choose the smallest boundary
that fits the application.

## Prerequisites

The project requires a C++23 compiler and CMake 3.28 or newer, including for
the checked presets. CMake discovers installed dependencies with
standard package configurations and find modules; it never downloads them.

For local development, enter either of the equivalent pinned environments:

```bash
devenv shell
# Alternatively: nix develop
```

The shell supplies CMake, Ninja, native libraries, QuEST, Python oracle tools,
and documentation tools. macOS uses Clang 22 with libc++22 and LLVM OpenMP;
Linux uses the pinned Nixpkgs default GCC and libstdc++. Network access is
needed to realize missing Nix inputs, but normal configure, build, test, and
documentation commands use the resulting environment without downloading
dependencies. Dependency updates are explicit and must keep both lockfiles
consistent. The shared environment checks the Nixpkgs revision and source hash
in `devenv.lock` against `flake.lock` before shell entry. Maintainers update
inputs explicitly with `devenv update nixpkgs` and `nix flake update nixpkgs`,
review both locks, and run `python nix/check-locks.py` before committing them.
If the branch moves between updates, align both locks to the same reviewed
revision; a mismatch deliberately prevents shell entry.

The locked environment supports Apple Silicon macOS (`aarch64-darwin`) and
both `x86_64-linux` and `aarch64-linux`. The selected Nixpkgs revision no
longer supports Intel macOS. Plain CMake remains usable with independently
provided compatible dependencies on other supported compiler platforms.

The shell's QuEST package follows `v4.3-release` at a locked commit. The
default is double-precision CPU execution with OpenMP, without MPI or BMI2;
NUMA is enabled on Linux. OpenMP, MPI, NUMA, and BMI2 can be selected in the
Nix configuration. A different QuEST build must use a fresh CMake build
directory.

For example, an ignored `devenv.local.nix` can select the MPI variant:

```nix
{
  quest-qsvt.quest = {
    enableOpenmp = true;
    enableMpi = true;
    enableBmi2 = false;
    extraCmakeOptions.QUEST_BUILD_EXAMPLES = true;
  };
}
```

`enableNuma` defaults to true on Linux and false on macOS. BMI2 requires
x86-64; NUMA requires Linux. The extra settings cannot override precision,
dependency-download policy, backend restrictions, or the named `enable*`
options. GPU and ADIOS2 variants are outside the provided Nix package.

Flake consumers can call `lib.mkEnvironment` with `system`, `questOptions`,
and an optional `packageOverrides` function. The returned `shell` has the
same dependency policy as devenv. The exported `packages.<system>.quest`
also supports the usual Nix `.override { enableMpi = true; }` interface.
Supply an external operator-built QuEST package to plain CMake when using a
backend outside the Nix package's CPU/MPI scope.

Launch an IDE from the development shell so it inherits the compiler and
dependency environment. `CMakeUserPresets.json.example` supplies portable
local preset examples; copy it to the ignored `CMakeUserPresets.json` when
needed. No personal installation prefix is required.

### Operator-provided dependencies on HPC

Nix is optional when building the project. Load the site's compiler and
dependency modules, then use `system-debug`, `system-release`, or
`system-docs`. These presets honor `CC` and `CXX`; the compiler-specific
presets remain available when explicitly selecting GCC or Clang.

```bash
cmake --preset=system-release \
  -DCMAKE_PREFIX_PATH="/site/quantum;/site/numerics" \
  -DQuEST_DIR=/site/quantum/lib/cmake/QuEST
cmake --build --preset=build-system-release
ctest --preset=test-system-release
```

Replace the example paths with the module-provided prefixes. Package-specific
`<Package>_ROOT` or `<Package>_DIR` settings are also accepted. An operator
may provide an ordinary compiler toolchain file. The project requires no
dependency-manager toolchain, network access, or writes to installed packages.
Missing packages fail during configuration.

The native package requirements are fmt 12+, spdlog 1.16+, Eigen 5.0.1+,
Boost 1.90+, HPX 1.11+, range-v3 0.12+, autodiff 1.1.2, h5pp 1.11.3, HDF5 with its C
and high-level libraries, glaze, and the pocketfft header. QuEST-enabled
drivers also use CLI11 2.6.2+; tests use Catch2 3.8+ and Python 3.12+.
The Nix environment pins HDF5 1.14.6 and supplies HPX, FFTW 3.3.11 in all
three precisions for the optional FFT backend, and Caliper for optional
profiling. HPX is required even for backend-neutral builds because its
executor types are public. Documentation requires Doxygen and
installed Doxygen Awesome CSS. Figure regeneration additionally requires the
pinned renderers described in [documentation development](../development/documentation.md).

The interval implementation is a required dependency of QSP utilities and
transforms. A configuration with `quest_qsvt_ENABLE_INTERVALS=OFF` is rejected
deliberately. QuEST itself is conditional.

## Configure, build, and test

For the compiler supplied by the development shell or site environment:

```bash
cmake --preset=system-debug
cmake --build --preset=build-system-debug
ctest --preset=test-system-debug
```

The documentation preset also enables fixture-backed IO tests:

```bash
cmake --preset=system-docs
cmake --build --preset=build-system-docs
ctest --preset=test-system-docs
```

To prove that the deterministic core does not discover or link QuEST, give it
a separate build directory:

```bash
cmake --preset=system-debug \
  -B out/build/system-debug-core \
  -Dquest_qsvt_ENABLE_QUEST=OFF \
  -DBUILD_TESTING=ON
cmake --build out/build/system-debug-core
ctest --test-dir out/build/system-debug-core --output-on-failure
```

Do not reuse one build directory while changing the compiler, C++ runtime,
QuEST variant, or QuEST boundary. Separate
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
cmake --build out/build/system-debug \
  --target documentation_example_circuit_core
./out/build/system-debug/test/documentation/documentation_example_circuit_core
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
cmake --install out/build/system-debug --prefix out/install/local
```

A consumer uses `find_package(quest_qsvt CONFIG REQUIRED)` and links one of the
documented namespaced targets. A core-only package exports no QuEST targets and
sets `quest_qsvt_WITH_QUEST` false. A QuEST-enabled package exports the three
QuEST-bearing libraries, installs both executables, and sets the variable true.
The package retains the configuration boundary with which it was built; a
consumer cannot turn QuEST on after installation.

Public dependencies must also be discoverable when configuring the consumer.
In particular, autodiff 1.1.2 is supplied separately; QuEST-QSVT no longer
installs a standalone autodiff package. Its own exported target names and
header layout are unchanged, including the installed pocketfft header.

The standalone consumer fixtures use ordinary C++ translation units and set
`CMAKE_CXX_SCAN_FOR_MODULES=OFF`, matching the main project. Use the same
setting for a non-module consumer built with the Nix compiler wrapper:
Clang's separate module scanner does not inherit the wrapper's include flags.

The installed-consumer fixtures in `test/install/` compile the same examples
used by these guides. They are the executable check for header layout,
transitive dependencies, exported names, and the conditional QuEST boundary.
