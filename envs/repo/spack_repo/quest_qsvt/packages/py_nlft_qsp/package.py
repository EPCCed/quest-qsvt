# Copyright Spack Project Developers. See COPYRIGHT file for details.
#
# SPDX-License-Identifier: (Apache-2.0 OR MIT)

from spack_repo.builtin.build_systems.python import PythonPackage

from spack.package import *


class PyNlftQsp(PythonPackage):
    """Python package for Nonlinear Fourier Transform QSP phase synthesis."""

    homepage = "https://github.com/LorenzoLaneve/nlft-qsp"
    url = "https://github.com/LorenzoLaneve/nlft-qsp/archive/9c039ab89ddb820cc598a1e5bb7fd89593bd234e.tar.gz"

    license("MIT")

    version(
        "1.0.4",
        sha256="948ebc1fe62ca639dc2fa4d4fd943ab54b58debba8c7839faed21a96e5e4174f",
        url="https://github.com/LorenzoLaneve/nlft-qsp/archive/9c039ab89ddb820cc598a1e5bb7fd89593bd234e.tar.gz",
    )

    depends_on("python@3.10:", type=("build", "run"))
    depends_on("py-setuptools", type="build")
    depends_on("py-numpy", type="run")
    depends_on("py-scipy", type="run")
    depends_on("py-matplotlib", type="run")
    depends_on("py-mpmath", type="run")
