{ lib, runCommand, cmake, ninja, coreutils, hpx, hwloc, openssl, asio, fmt, cmakePrefixPath }:

# Configure without a compiler or Nix setup-hook search paths. Campaign builds
# retain CMAKE_PREFIX_PATH explicitly but do not inherit CMAKE_LIBRARY_PATH.
runCommand "cmake-dependency-prefixes" {} ''
  ${coreutils}/bin/env -i LANG=C LC_ALL=C TZ=UTC \
    ${cmake}/bin/cmake -S ${./tests/cmake-dependency-prefixes} -B build -G Ninja \
      -DCMAKE_MAKE_PROGRAM=${ninja}/bin/ninja \
      -DCMAKE_PREFIX_PATH=${lib.escapeShellArg (builtins.replaceStrings [ ":" ] [ ";" ] cmakePrefixPath)} \
      -DHPX_DIR=${hpx}/lib/cmake/HPX \
      -DHwloc_ROOT=${lib.getDev hwloc} \
      -DHPX_ASIO_ROOT=${lib.getDev asio} \
      -DEXPECT_HWLOC_LIBRARY_DIR=${lib.getLib hwloc}/lib \
      -DEXPECT_OPENSSL_LIBRARY_DIR=${lib.getLib openssl}/lib \
      -DEXPECT_FMT_LIBRARY_DIR=${lib.getLib fmt}/lib
  mkdir -p "$out"
  cp build/CMakeCache.txt "$out/"
''
