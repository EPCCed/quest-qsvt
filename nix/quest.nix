{ lib, stdenv, fetchFromGitHub, cmake, ninja, pkg-config, openmp, mpi, numactl
, enableOpenmp ? true, enableMpi ? false
, enableNuma ? stdenv.hostPlatform.isLinux, enableBmi2 ? false
, extraCmakeOptions ? {}
}:
let
  # These constraints define the supported double-precision CPU package.
  fixed = {
    QUEST_FLOAT_PRECISION = 2;
    QUEST_ENABLE_CUDA = false;
    QUEST_ENABLE_CUQUANTUM = false;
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
  };
  forbidden = builtins.attrNames (fixed // configurable);
  options = {
    BUILD_SHARED_LIBS = true;
    QUEST_BUILD_EXAMPLES = false;
    QUEST_BUILD_TESTS = false;
    QUEST_INSTALL_BINARIES = false;
  } // extraCmakeOptions // configurable // fixed;
in
assert lib.assertMsg (builtins.all (name: !(builtins.elem name forbidden)) (builtins.attrNames extraCmakeOptions))
  "Use QuEST's typed enable* overrides; precision, downloads and deferred backends cannot be overridden.";
assert lib.assertMsg (!enableNuma || stdenv.hostPlatform.isLinux) "QuEST NUMA requires Linux.";
assert lib.assertMsg (!enableBmi2 || stdenv.hostPlatform.isx86_64) "QuEST BMI2 requires x86_64.";
stdenv.mkDerivation {
  pname = "quest";
  version = "4.3.0";
  src = fetchFromGitHub {
    owner = "QuEST-Kit";
    repo = "QuEST";
    # Immutable v4.3-release baseline; update deliberately with compatibility checks.
    rev = "aa19534a914c92802faf5cbd9fca0de1cbcebb5c";
    hash = "sha256-dYwdxva+3x0OvYRPC2+wc0uXZ4UjT4LpPUcMMPk0Geg=";
  };
  nativeBuildInputs = [ cmake ninja pkg-config ];
  buildInputs = lib.optionals (enableOpenmp && stdenv.cc.isClang) [ openmp ]
    ++ lib.optional enableMpi mpi
    ++ lib.optional (enableNuma && enableOpenmp) numactl;
  cmakeFlags = lib.mapAttrsToList (name: value:
    if builtins.isBool value then lib.cmakeBool name value
    else "-D${name}=${toString value}"
  ) options;
  passthru = { inherit enableOpenmp enableMpi enableNuma enableBmi2 options; };
  meta = { license = lib.licenses.mit; platforms = lib.platforms.unix; };
}
