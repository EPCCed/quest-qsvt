# Copyright Spack Project Developers. See COPYRIGHT file for details.
#
# SPDX-License-Identifier: (Apache-2.0 OR MIT)

from spack_repo.builtin.build_systems.cmake import CMakePackage, generator

from spack.package import *


class H5pp(CMakePackage):
    """A C++17 wrapper for HDF5 with simple syntax and Eigen3/fmt/spdlog integration."""

    homepage = "https://github.com/DavidAce/h5pp"
    url = "https://github.com/DavidAce/h5pp/archive/refs/tags/v1.11.3.tar.gz"

    license("MIT")

    version("1.11.3", sha256="9ae034ebaeaf4cad7b35b0a750848193861e17948ec3ab97544c2cb350a270c6")

    generator("ninja")

    depends_on("c", type="build")
    depends_on("cxx", type="build")
    depends_on("cmake@3.20:", type="build")
    depends_on("hdf5@1.14: +hl")
    depends_on("eigen@5.0.1:")
    depends_on("fmt@12:")
    depends_on("spdlog@1.16:")

    def patch(self):
        # Bundled find modules predate Eigen 5 and modern fmt/spdlog targets.
        # Use upstream configs both while building and in installed consumers.
        for pkg in ("Eigen3", "fmt", "spdlog"):
            filter_file(
                f"find_package({pkg} REQUIRED)",
                f"find_package({pkg} CONFIG REQUIRED)",
                "cmake/SetupDependencies.cmake",
                string=True,
            )
            filter_file(
                f"find_dependency({pkg} REQUIRED)",
                f"find_dependency({pkg} CONFIG REQUIRED)",
                "cmake/h5ppDeps.cmake.in",
                string=True,
            )
        filter_file(
            "find_package(ZLIB ${HDF5_ZLIB_REQUIRED} QUIET BYPASS_PROVIDER)",
            "find_package(ZLIB ${HDF5_ZLIB_REQUIRED} MODULE QUIET BYPASS_PROVIDER)",
            "cmake/HDF5TargetUtils.cmake",
            string=True,
        )

    def cmake_args(self):
        return [
            self.define("H5PP_ENABLE_EIGEN3", True),
            self.define("H5PP_ENABLE_FMT", True),
            self.define("H5PP_ENABLE_SPDLOG", True),
            self.define("H5PP_BUILD_EXAMPLES", False),
            self.define("H5PP_ENABLE_TESTS", False),
        ]
