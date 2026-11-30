# Copyright Spack Project Developers. See COPYRIGHT file for details.
#
# SPDX-License-Identifier: (Apache-2.0 OR MIT)

import sys

from spack_repo.builtin.build_systems.cmake import CMakePackage, generator
from spack_repo.builtin.build_systems.cuda import CudaPackage
from spack_repo.builtin.build_systems.rocm import ROCmPackage
from spack_repo.builtin.packages.boost.package import Boost

from spack.package import *


class Hpx(CMakePackage, CudaPackage, ROCmPackage):
    """C++ runtime system for parallel and distributed applications."""

    homepage = "https://hpx.stellar-group.org/"
    url = "https://github.com/TheHPXProject/hpx/archive/refs/tags/v2.0.0.tar.gz"
    git = "https://github.com/TheHPXProject/hpx.git"

    license("BSL-1.0")

    version("2.0.0", sha256="c755ab893e9fdcbc896c6eb735ad411cc78b9314e916d87119c3cd5304928211")

    generator("ninja")

    cxxstds = ("20", "23")
    variant(
        "cxxstd",
        default="20",
        values=cxxstds,
        description="Use the specified C++ standard when building.",
    )
    variant(
        "malloc",
        default="jemalloc",
        description="Define which allocator will be linked in",
        values=("system", "jemalloc", "mimalloc", "tbbmalloc", "tcmalloc"),
    )
    variant(
        "max_cpu_count",
        default="auto",
        description="Max number of OS-threads for HPX applications",
        values=lambda x: isinstance(x, str) and (x.isdigit() or x == "auto"),
    )
    variant(
        "networking",
        values=any_combination_of("tcp", "mpi", "lci").with_default("none"),
        description="Support for networking through parcelports",
    )

    default_generic_coroutines = True
    if sys.platform.startswith("linux"):
        default_generic_coroutines = False
    variant(
        "generic_coroutines",
        default=default_generic_coroutines,
        description="Use Boost.Context as the underlying coroutines context switch implementation.",
    )
    variant("tools", default=False, description="Build HPX tools")
    variant("examples", default=False, description="Build examples")

    depends_on("c", type="build")
    depends_on("cxx", type="build")
    depends_on("cmake@3.22:", type="build")
    depends_on("python", type="build")

    depends_on("hwloc", type=("build", "link", "run"))
    depends_on("asio@1.12.0:", type=("build", "link", "run"))
    depends_on("stdexec@2025.03.04", type=("build", "link", "run"))
    depends_on(Boost.with_default_variants)
    depends_on("boost@1.90.0:")
    depends_on("boost +context", when="+generic_coroutines")
    for cxxstd in cxxstds:
        depends_on(f"boost cxxstd={cxxstd}", when=f"cxxstd={cxxstd}")
        depends_on(f"asio cxxstd={cxxstd}", when=f"cxxstd={cxxstd}")

    depends_on("jemalloc", when="malloc=jemalloc", type=("build", "link", "run"))
    depends_on("gperftools", when="malloc=tcmalloc")
    depends_on("mimalloc", when="malloc=mimalloc")
    depends_on("tbb", when="malloc=tbbmalloc")
    depends_on("mpi", when="networking=mpi")

    conflicts("+rocm", when="+cuda")
    conflicts("~generic_coroutines", when="platform=darwin")
    conflicts("~generic_coroutines", when="target=aarch64:")
    conflicts("~generic_coroutines", when="target=arm:")

    patch("hpx-external-stdexec.patch", when="@2.0.0:")

    def cmake_args(self):
        spec = self.spec
        max_cpu_count = spec.variants["max_cpu_count"].value
        args = [
            self.define_from_variant("HPX_WITH_CXX_STANDARD", "cxxstd"),
            self.define("HPX_WITH_CXX_MODULES", False),
            self.define_from_variant("HPX_WITH_MALLOC", "malloc"),
            self.define("Stdexec_ROOT", spec["stdexec"].prefix),
            self.define("BOOST_ROOT", spec["boost"].prefix),
            self.define("HWLOC_ROOT", spec["hwloc"].prefix),
            self.define("ASIO_ROOT", spec["asio"].prefix),
            self.define_from_variant("HPX_WITH_CUDA", "cuda"),
            self.define_from_variant("HPX_WITH_HIP", "rocm"),
            self.define_from_variant("HPX_WITH_TOOLS", "tools"),
            self.define_from_variant("HPX_WITH_EXAMPLES", "examples"),
            self.define("HPX_WITH_TESTS", self.run_tests),
            self.define("HPX_WITH_NETWORKING", "networking=none" not in spec),
            self.define("HPX_WITH_PARCELPORT_TCP", spec.satisfies("networking=tcp")),
            self.define("HPX_WITH_PARCELPORT_MPI", spec.satisfies("networking=mpi")),
            self.define("HPX_WITH_PARCELPORT_LCI", spec.satisfies("networking=lci")),
            self.define(
                "HPX_WITH_MAX_CPU_COUNT",
                "" if max_cpu_count == "auto" else max_cpu_count,
            ),
            self.define_from_variant("HPX_WITH_GENERIC_CONTEXT_COROUTINES", "generic_coroutines"),
            self.define("HPX_WITH_FETCH_ASIO", False),
            self.define("HPX_WITH_FETCH_BOOST", False),
            self.define("HPX_WITH_FETCH_HWLOC", False),
            self.define("HPX_WITH_FETCH_STDEXEC", False),
            self.define("HPX_WITH_FETCH_APEX", False),
            self.define("FETCHCONTENT_FULLY_DISCONNECTED", True),
            self.define("HPX_WITH_BOOST_ALL_DYNAMIC_LINK", True),
            self.define("BUILD_SHARED_LIBS", True),
            self.define("HPX_DATASTRUCTURES_WITH_ADAPT_STD_TUPLE", False),
            self.define("HPX_WITH_PKGCONFIG", False),
        ]
        if spec.satisfies("malloc=jemalloc"):
            args.append(self.define("JEMALLOC_ROOT", spec["jemalloc"].prefix))
        return args
