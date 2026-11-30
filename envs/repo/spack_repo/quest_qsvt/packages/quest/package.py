# Copyright Spack Project Developers. See COPYRIGHT file for details.
#
# SPDX-License-Identifier: (Apache-2.0 OR MIT)

import os
import sys

from spack_repo.builtin.build_systems.cmake import CMakePackage, generator
from spack_repo.builtin.build_systems.cuda import CudaPackage

from spack.package import *


class Quest(CMakePackage, CudaPackage):
    """A multithreaded, distributed, GPU-accelerated simulator of quantum computers."""

    homepage = "https://quest.qtechtheory.org"
    url = "https://github.com/eessmann/QuEST/archive/503552065045eaf89baba85e6cd6aad728525554.tar.gz"

    license("MIT")

    version(
        "4.3.0",
        sha256="d9b6f53f489d6f71d2941cd6013831e5615ed7a0ad3897c8d6e03115597256ea",
        url="https://github.com/eessmann/QuEST/archive/503552065045eaf89baba85e6cd6aad728525554.tar.gz",
    )

    generator("ninja")

    variant("openmp", default=True, description="Build with OpenMP")
    variant("mpi", default=False, description="Enable MPI distribution")
    variant("numa", default=sys.platform.startswith("linux"), description="Enable NUMA support")
    variant("bmi2", default=False, description="Enable BMI2 instructions")
    variant("cuquantum", default=False, description="Enable cuQuantum support")
    variant("subcomm", default=False, description="Enable subcommunicators")
    variant(
        "precision",
        default="2",
        description="Set floating-point precision",
        values=("1", "2", "4"),
        multi=False,
    )

    depends_on("c", type="build")
    depends_on("cxx", type="build")
    depends_on("cmake@3.22:", type="build")
    depends_on("pkgconf", type="build")

    depends_on("mpi", when="+mpi", type=("build", "link", "run"))
    depends_on("numactl", when="+numa +openmp")
    depends_on("llvm-openmp", when="+openmp %apple-clang")

    conflicts("+numa", when="platform=darwin")
    conflicts("+bmi2", when="target=aarch64:")
    conflicts("+cuda", when="platform=darwin")
    conflicts("+cuquantum", when="~cuda")
    conflicts("+subcomm", when="~mpi")

    def cmake_args(self):
        spec = self.spec
        args = [
            self.define("BUILD_SHARED_LIBS", True),
            self.define("QUEST_ENABLE_INSTALL", True),
            self.define("QUEST_ENABLE_PACKAGING", False),
            self.define_from_variant("QUEST_FLOAT_PRECISION", "precision"),
            self.define("QUEST_ENABLE_HIP", False),
            self.define("QUEST_ENABLE_ADIOS2", False),
            self.define("QUEST_DOWNLOAD_ADIOS2", False),
            self.define("QUEST_TESTS_DOWNLOAD_CATCH2", False),
            self.define("QUEST_BUILD_MIN_EXAMPLE", False),
            self.define("QUEST_BUILD_EXAMPLES", False),
            self.define("QUEST_BUILD_TESTS", False),
            self.define("QUEST_INSTALL_BINARIES", False),
            self.define("CMAKE_INSTALL_RPATH_USE_LINK_PATH", True),
            self.define_from_variant("QUEST_ENABLE_OMP", "openmp"),
            self.define_from_variant("QUEST_ENABLE_MPI", "mpi"),
            self.define_from_variant("QUEST_ENABLE_NUMA", "numa"),
            self.define_from_variant("QUEST_ENABLE_BMI2", "bmi2"),
            self.define_from_variant("QUEST_ENABLE_CUDA", "cuda"),
            self.define_from_variant("QUEST_ENABLE_CUQUANTUM", "cuquantum"),
            self.define_from_variant("QUEST_ENABLE_SUBCOMM", "subcomm"),
        ]
        if spec.satisfies("+cuda"):
            args.append(self.define("CMAKE_CUDA_RUNTIME_LIBRARY", "Shared"))
            cuda_arch = spec.variants["cuda_arch"].value
            if cuda_arch != ("none",):
                args.append(self.define("CMAKE_CUDA_ARCHITECTURES", ";".join(cuda_arch)))
        if spec.satisfies("+cuquantum"):
            cuquantum_root = os.environ.get("CUQUANTUM_ROOT")
            if cuquantum_root:
                args.append(
                    self.define(
                        "CUQUANTUM_cuStateVec_INCLUDE_DIR",
                        join_path(cuquantum_root, "include"),
                    )
                )
                for libdir in ("lib64", "lib"):
                    candidate = join_path(cuquantum_root, libdir, "libcustatevec.so")
                    if os.path.exists(candidate):
                        args.append(self.define("CUQUANTUM_cuStateVec_LIBRARY", candidate))
                        break
        return args
