# Copyright Spack Project Developers. See COPYRIGHT file for details.
#
# SPDX-License-Identifier: (Apache-2.0 OR MIT)

from spack_repo.builtin.build_systems.python import PythonPackage

from spack.package import *


class PyPyqsp(PythonPackage):
    """Python package for generating quantum signal processing phase angles."""

    homepage = "https://github.com/ichuang/pyqsp"
    pypi = "pyqsp/pyqsp-0.2.0.tar.gz"

    license("MIT")

    version("0.2.0", sha256="5b4901a88f98467a84838470a97ccba9853649a2227ad5bcb2cdefc662ec6d5e")

    depends_on("python@3.10:", type=("build", "run"))
    depends_on("py-setuptools", type="build")
    depends_on("py-numpy", type="run")
    depends_on("py-scipy", type="run")
    depends_on("py-matplotlib", type="run")
