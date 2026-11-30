# Copyright Spack Project Developers. See COPYRIGHT file for details.
#
# SPDX-License-Identifier: (Apache-2.0 OR MIT)

from spack_repo.builtin.build_systems.cmake import CMakePackage

from spack.package import *


class Glaze(CMakePackage):
    """Extremely fast, in-memory JSON and interface library for modern C++."""

    homepage = "https://github.com/stephenberry/glaze"
    url = "https://github.com/stephenberry/glaze/archive/refs/tags/v9.0.0.tar.gz"

    license("MIT")

    version("9.0.0", sha256="dd7b033c5bf6e4308615bb7834c541291d5b20f64121d9a68222a39414635517")

    variant("ssl", default=False, description="Enable OpenSSL support")

    depends_on("cxx", type="build")
    depends_on("cmake@3.21:", type="build")
    depends_on("openssl", when="+ssl", type=("build", "link", "run"))

    def cmake_args(self):
        return [
            self.define_from_variant("glaze_ENABLE_SSL", "ssl"),
            self.define("glaze_BUILD_EXAMPLES", False),
            self.define("BUILD_TESTING", False),
            self.define("glaze_DEVELOPER_MODE", False),
            self.define("FETCHCONTENT_FULLY_DISCONNECTED", True),
        ]
