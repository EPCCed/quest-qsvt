# Getting started

QuEST-QSVT can be built in two forms. The backend-neutral form provides the
libraries that construct, freeze, inspect and analyse circuits and transforms.
The QuEST-enabled form adds preparation and execution on QuEST, diagnostics,
Hadamard-test workflows and the two command-line programs. An application
needs only the smaller form unless it executes circuits.

## Prerequisites

The project requires a C++23 compiler and CMake 3.28 or later. CMake locates
dependencies through their installed package configurations and find modules;
it never downloads them.

For development, enter either of the two equivalent pinned environments:

```bash
devenv shell      # or: nix develop
```

The environment provides CMake, Ninja, the native libraries, QuEST, the Python
tools used to generate reference data, and the documentation tools. On macOS it
uses Clang 23 with libc++ and LLVM OpenMP; on Linux it uses GCC 16.2 and
libstdc++ from the pinned Nixpkgs revision, and provides `clang-tools`
(`clang-format`, `clang-tidy`, `clangd`). Interactive development shells set
`hardeningDisable = [ "all" ]` and `NIX_ENFORCE_NO_NATIVE = "0"` so `-O0`
debug builds (`-Werror`), sanitizers, and `-march=native` builds work cleanly
while packaged Nix derivations retain full hardening. Network access is needed
only to fetch missing Nix inputs; configuring, building, testing and generating
documentation then work offline. Nix and devenv pin their inputs in
`flake.lock` and `devenv.lock` respectively. Update them together and
deliberately, with `nix flake update nixpkgs` and `devenv update nixpkgs`, and
review both lockfile changes.

If your Git checkout has unhydrated Git LFS pointer files, run `git lfs pull`
before running the CLI tests or regenerating the Pennylane inverse catalog.

The pinned environment supports Apple Silicon macOS (`aarch64-darwin`),
`x86_64-linux` and `aarch64-linux`; the selected Nixpkgs revision no longer
supports Intel macOS. On systems without Nix or devenv (including HPC clusters),
use the Spack 1.2+ environments below or plain CMake with site-provided
dependencies.

### QuEST variants

The environment's QuEST 4.3 package is built from the `cmake-packaging` branch
of `eessmann/QuEST` at commit `503552065045eaf89baba85e6cd6aad728525554`. By
default it is a double-precision CPU build with OpenMP and without MPI or BMI2;
NUMA support is enabled on Linux. OpenMP, MPI, NUMA and BMI2 can be selected in
the Nix configuration, and CUDA and cuQuantum are available on Linux. Use a
fresh CMake build directory whenever the QuEST variant changes.

For example, an untracked `devenv.local.nix` selects the MPI variant as
follows:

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
x86-64 and NUMA requires Linux. The additional CMake options cannot override
the precision, the dependency-download policy, backend restrictions or the
named `enable*` options. ADIOS2 is not included in the Nix package.

### GPU builds on Linux

The flake provides a GPU development shell and a matching QuEST package, which
enable CUDA, cuQuantum, MPI and subcommunicators together:

```bash
nix develop .#gpu
nix build .#quest-gpu     # builds the package alone
```

Without an explicit CUDA architecture the package uses the Nixpkgs defaults,
since a Nix build cannot detect the host GPU. Both `nix develop` and
`nix develop .#gpu` read the flake configuration and ignore
`devenv.local.nix`. For `devenv shell` on, for example, an RTX 4080, use:

```nix
{
  quest-qsvt.quest = {
    enableCuda = true;
    enableCuQuantum = true;
    enableMpi = true;
    enableSubcomm = true;
    cudaArchitectures = "89";
  };
  env.QUEST_NVIDIA_DRIVER_DIR = "/usr/lib64";
}
```

GPU programs are run through `quest-with-nvidia <command>`, which locates the
host NVIDIA driver (the directory containing `libcuda.so.1`) in the usual
places, or in `QUEST_NVIDIA_DRIVER_DIR` when that variable is set, and makes
its libraries available to the command. Keep the GPU build in its own
directory:

```bash
cmake --preset debug -B out/build/debug-gpu
cmake --build out/build/debug-gpu
quest-with-nvidia ./out/build/debug-gpu/src/driver/qsvt/qsvt_bin --help
```

Other flakes can construct the same environment with `lib.mkEnvironment`,
passing `system`, `questOptions` and optionally a `packageOverrides`
function. The exported `packages.<system>.quest` also accepts the usual
`.override { enableMpi = true; }`. For a QuEST backend outside these variants,
supply an externally built QuEST package to CMake.

An IDE should be started from the development shell, or use its direnv or
devenv integration, so that it sees the same compiler and dependencies.
`CMakeUserPresets.json.example` shows how personal presets inherit the shared
ones; copy it to the untracked `CMakeUserPresets.json` if required.

For CLion, open Settings › Build, Execution, Deployment › Toolchains, add a
System toolchain, and choose Add environment › From file with
`tools/clion-devenv.sh`, or with `tools/clion-devenv.fish` if your login shell
is fish, since CLion sources the file with the login shell. CLion then loads
the devenv environment before running CMake, builds, programs and the
debugger, and the presets in `CMakePresets.json` and `CMakeUserPresets.json`
can be used with that toolchain. The first load evaluates the environment and
may take some time.

### Spack environments (1.2+)

For systems without Nix or devenv (local workstations and HPC clusters), the
`envs/` directory provides Spack 1.2+ environments backed by `envs/common.yaml`
and an in-tree Package API v2.7 repository (`envs/repo/spack_repo/quest_qsvt/`
supplying `stdexec`, `hpx@2.0.0`, `quest@4.3.0`, `glaze@9.0.0`, `h5pp@1.11.3`,
`pocketfft`, `doxygen-awesome-css`, `py-pyqsp`, and `py-nlft-qsp`). Each
environment materializes a `link: run` view under `envs/<name>/.spack-env/view`.

- `envs/gcc16`: Self-contained GCC 16.2 environment using Spack 1.2+ spec groups
  (`compiler` and `deps`) and a `%gcc16` toolchain matrix, including docs and
  IO Python dependencies.
- `envs/hpc`: Lean cluster environment without a `compiler` spec group; uses the
  site compiler detected by `spack compiler find` / `~/.spack/packages.yaml`
  (switch `quest` to `+openmp +mpi +subcomm` for multi-node MPI).
- `envs/hpc-gpu`: Template for NVIDIA GPU + MPI clusters (`quest@4.3.0 +openmp +mpi +subcomm +cuda`;
  configure site `cuda`/`mpi` externals, `cuda_arch`, and optional `CUQUANTUM_ROOT`).

Provision and activate the GCC 16.2 environment:

```bash
source ~/spack/share/spack/setup-env.sh
spack -e envs/gcc16 install
spack env activate envs/gcc16
```

Once activated, the standard presets (`debug`, `release`, `docs`) and the local
presets in `CMakeUserPresets.json.example` (`local-debug`, `local-release`)
build directly against the Spack view compiler and dependencies without extra
flags. Alternatively, use `spack-gcc-debug`, `spack-gcc-release`,
`spack-gcc-docs`, `spack-hpc-release`, or `local-spack-*` to point CMake at the
view without activating the environment first.

### Site-provided dependencies

Nix is not required. On a cluster, load the site's compiler and library
modules and use the ordinary presets, which honour `CC` and `CXX`; the `gcc-*`
and `clang-*` presets select a compiler explicitly:

```bash
cmake --preset release \
  -DCMAKE_PREFIX_PATH="/site/quantum;/site/numerics" \
  -DQuEST_DIR=/site/quantum/lib/cmake/QuEST
cmake --build --preset release
ctest --preset release
```

The example paths stand for the prefixes provided by the site modules;
package-specific `<Package>_ROOT` or `<Package>_DIR` variables are also
accepted, as is an ordinary toolchain file. Missing packages are reported at
configuration time.

The library requires fmt 12 or later, spdlog 1.16, Eigen 5.0.1, Boost 1.90,
HPX 2.0, range-v3 0.12, autodiff 1.1.2, h5pp 1.11.3, HDF5 with its C and
high-level libraries, glaze and the pocketfft header (minimum versions in each
case). The QuEST-enabled drivers also use CLI11 2.6.2. The tests use Catch2
3.8, and the IO tests and reference-data generators use Python 3.12. The
documentation requires Doxygen and Doxygen Awesome CSS; regenerating figures
requires the renderers described in
[Documentation](../development/documentation.md).

HPX is required in every configuration because its executor types appear in
the public QSP interface. The Nix environment provides HPX 2.0.0 linked with
jemalloc, together with the stdexec headers at revision
`04de75de5807e73a229acf047c6976575e313359`, HDF5 1.14.6, FFTW 3.3.11 in all
three precisions for the optional FFT backend, and Caliper for optional
profiling. A site-provided HPX must come with its matching stdexec and
allocator libraries; when moving from HPX 1.11, rebuild HPX and everything
that uses it with the same compiler, in a fresh build directory. The
application remains responsible for starting and stopping the HPX runtime and
for its thread pools.

The interval library is always built, since the QSP utilities and transforms
depend on it.

## Configuring, building and testing

Inside the development shell or a site environment,

```bash
cmake --workflow --preset debug
```

configures, builds and runs the tests; it is equivalent to

```bash
cmake --preset debug
cmake --build --preset debug
ctest --preset debug
```

The `core-debug` preset builds and tests the backend-neutral form without
looking for QuEST, and the `docs` preset adds the Doxygen documentation and the
IO reader tests. Use a separate build directory for each compiler, C++
standard library, QuEST variant or choice of form. The presets and options are
listed in [CMake options, presets and targets](../reference/cmake_and_targets.md)
and the test programs in [Testing](../reference/testing.md).

## A first circuit

The following program, `docs/examples/circuit_core.cpp`, builds a single-gate
expression, freezes it into an immutable circuit, and inspects both its storage
model and its recorded instruction sequence.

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

An expression is a transient value. `freeze()` is where it is checked: the
register is validated, the structure resolved, and the result is either a
`UnitaryCircuit` or a build error describing the failure. `CircuitStorageStats`
is a model of the bytes the circuit retains; it is not a measurement of
process memory.

The guide examples are built when `quest_qsvt_BUILD_EXAMPLES` is enabled:

```bash
cmake --preset debug -Dquest_qsvt_BUILD_EXAMPLES=ON
cmake --build --preset debug --target example_circuit_core
./out/build/debug/docs/examples/example_circuit_core
```

## Where to go next

- [From circuit to QuEST](circuit_to_quest.md) follows one circuit from
  construction to prepared execution.
- [QSP synthesis](qsp_synthesis.md) computes phases or controls for a
  polynomial.
- The [C++ API guide](cpp_api.md) and
  [Transforms and analysis](../architecture/transforms_and_analysis.md) cover
  building transforms in C++.
- The [QSVT command-line guide](qsvt_cli.md) solves square linear systems and
  runs embedded registers.
- The [Hadamard guide](hadamard.md) estimates overlaps.
- [File formats](../reference/file_formats.md) specifies the input files.

## Installing and using the package

Installation produces a CMake package:

```bash
cmake --install out/build/debug --prefix out/install/local
```

A project then calls `find_package(quest_qsvt CONFIG REQUIRED)` and links the
namespaced targets it needs. A backend-neutral installation exports no QuEST
targets and sets `quest_qsvt_WITH_QUEST` to false; a QuEST-enabled
installation exports the three QuEST libraries, installs both programs and sets
the variable to true. The form is fixed when the package is built and cannot be
changed by the consuming project.

The package's public dependencies must also be available to the consuming
project. In particular, autodiff 1.1.2 must be installed separately, as
QuEST-QSVT does not install its own copy. When the consuming project is built
with the Nix compiler wrapper and uses no C++ modules, set
`CMAKE_CXX_SCAN_FOR_MODULES=OFF`, as the main project does: Clang's module
scanner does not receive the wrapper's include flags.
