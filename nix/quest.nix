{ lib, stdenv, fetchFromGitHub, cmake, ninja, pkg-config, openmp, mpi, numactl, cudaPackages
, enableOpenmp ? true, enableMpi ? false
, enableNuma ? stdenv.hostPlatform.isLinux, enableBmi2 ? false
, enableCuda ? false, enableCuQuantum ? false, enableSubcomm ? false
, cudaArchitectures ? null
, extraCmakeOptions ? {}
}:
let
  buildStdenv = if enableCuda then cudaPackages.backendStdenv else stdenv;
  architectures = if cudaArchitectures != null then cudaArchitectures
    else if enableCuda then cudaPackages.flags.cmakeCudaArchitecturesString else null;
  # The package is an installed shared library, with external dependencies only.
  fixed = {
    BUILD_SHARED_LIBS = true;
    QUEST_ENABLE_INSTALL = true;
    QUEST_ENABLE_PACKAGING = false;
    QUEST_FLOAT_PRECISION = 2;
    QUEST_ENABLE_HIP = false;
    QUEST_ENABLE_ADIOS2 = false;
    QUEST_DOWNLOAD_ADIOS2 = false;
    QUEST_TESTS_DOWNLOAD_CATCH2 = false;
  };
  configurable = {
    QUEST_ENABLE_OMP = enableOpenmp;
    QUEST_ENABLE_MPI = enableMpi;
    QUEST_ENABLE_NUMA = enableNuma;
    QUEST_ENABLE_BMI2 = enableBmi2;
    QUEST_ENABLE_CUDA = enableCuda;
    QUEST_ENABLE_CUQUANTUM = enableCuQuantum;
    QUEST_ENABLE_SUBCOMM = enableSubcomm;
  } // lib.optionalAttrs enableMpi {
    # MPI wrappers make their library directory implicit to CMake. Explicitly
    # retain it for dlopen consumers too, whose executable need not link MPI.
    CMAKE_INSTALL_RPATH = lib.makeLibraryPath [ mpi ];
  } // lib.optionalAttrs enableCuda {
    CMAKE_CUDA_ARCHITECTURES = architectures;
    CMAKE_CUDA_RUNTIME_LIBRARY = "Shared";
  } // lib.optionalAttrs enableCuQuantum {
    CUQUANTUM_cuStateVec_INCLUDE_DIR = "${lib.getOutput "include" cudaPackages.cuquantum}/include";
    CUQUANTUM_cuStateVec_LIBRARY = "${lib.getLib cudaPackages.cuquantum}/lib/libcustatevec.so";
  };
  forbidden = builtins.attrNames (fixed // configurable) ++ [ "CMAKE_CUDA_ARCHITECTURES" ];
  options = {
    CMAKE_INSTALL_RPATH_USE_LINK_PATH = true;
    QUEST_BUILD_MIN_EXAMPLE = false;
    QUEST_BUILD_EXAMPLES = false;
    QUEST_BUILD_TESTS = false;
    QUEST_INSTALL_BINARIES = false;
  } // extraCmakeOptions // configurable // fixed;
in
assert lib.assertMsg (builtins.all (name: !(builtins.elem name forbidden)) (builtins.attrNames extraCmakeOptions))
  "Use QuEST's typed enable* overrides; precision, downloads and deferred backends cannot be overridden.";
assert lib.assertMsg (!enableNuma || stdenv.hostPlatform.isLinux) "QuEST NUMA requires Linux.";
assert lib.assertMsg (!enableBmi2 || stdenv.hostPlatform.isx86_64) "QuEST BMI2 requires x86_64.";
assert lib.assertMsg (!enableCuda || stdenv.hostPlatform.isLinux) "QuEST CUDA requires Linux.";
assert lib.assertMsg (!enableCuQuantum || enableCuda) "QuEST cuQuantum requires CUDA.";
assert lib.assertMsg (!enableSubcomm || enableMpi) "QuEST subcommunicators require MPI.";
assert lib.assertMsg (cudaArchitectures == null || (builtins.isString cudaArchitectures && cudaArchitectures != "" && enableCuda))
  "cudaArchitectures must be a nonempty CMake architecture string and requires CUDA.";
assert lib.assertMsg (cudaArchitectures != "native") "Use explicit CUDA architectures; Nix builds cannot probe a host GPU.";
buildStdenv.mkDerivation {
  pname = "quest";
  version = "4.3.0";
  src = fetchFromGitHub {
    owner = "eessmann";
    repo = "QuEST";
    # cmake-packaging: installed dependency discovery and subcommunicator exports.
    rev = "503552065045eaf89baba85e6cd6aad728525554";
    hash = "sha256-q2ZvDK57q5kjOxOYFivUexH8ARN8Q5zCf5HVUG+FwSY=";
  };
  __structuredAttrs = true;
  strictDeps = true;
  nativeBuildInputs = [ cmake ninja pkg-config ]
    # FindMPI interrogates the compiler wrappers, in addition to linking MPI.
    ++ lib.optional enableMpi mpi
    ++ lib.optional enableCuda cudaPackages.cuda_nvcc;
  buildInputs = lib.optionals (enableOpenmp && buildStdenv.cc.isClang) [ openmp ]
    ++ lib.optional enableMpi mpi
    ++ lib.optional (enableNuma && enableOpenmp) numactl
    ++ lib.optionals enableCuda [ cudaPackages.cuda_cudart cudaPackages.libcublas ]
    ++ lib.optional enableCuQuantum cudaPackages.cuquantum;
  propagatedBuildInputs = lib.optional enableSubcomm mpi;
  cmakeFlags = lib.mapAttrsToList (name: value:
    if builtins.isBool value then lib.cmakeBool name value
    else "-D${name}=${toString value}"
  ) options;
  passthru = {
    inherit enableOpenmp enableMpi enableNuma enableBmi2 enableCuda enableCuQuantum enableSubcomm options;
    # The environment follows the package actually selected, including overrides.
    cmakeDependencies = lib.optional enableMpi mpi
      ++ lib.optionals enableCuda [ cudaPackages.cuda_cudart cudaPackages.libcublas ]
      ++ lib.optional enableCuQuantum cudaPackages.cuquantum
      ++ lib.optional (enableOpenmp && buildStdenv.cc.isClang) openmp;
    developmentTools = lib.optional enableCuda cudaPackages.cuda_nvcc;
  };
  meta = { license = lib.licenses.mit; platforms = lib.platforms.unix; };
}
