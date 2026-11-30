# Copyright Spack Project Developers. See COPYRIGHT file for details.
#
# SPDX-License-Identifier: (Apache-2.0 OR MIT)

from spack_repo.builtin.build_systems.generic import Package

from spack.package import *


class Stdexec(Package):
    """Pinned header-only stdexec dependency for HPX 2.0."""

    homepage = "https://github.com/NVIDIA/stdexec"
    url = "https://github.com/NVIDIA/stdexec/archive/04de75de5807e73a229acf047c6976575e313359.tar.gz"

    license("Apache-2.0 WITH LLVM-exception")

    version(
        "2025.03.04",
        sha256="99228c650c893ba814daa18aae4b577f72b8add9bcb2debd452a5ed317028039",
        url="https://github.com/NVIDIA/stdexec/archive/04de75de5807e73a229acf047c6976575e313359.tar.gz",
    )

    patch("HPX_StdexecCudaStdAtomic.patch", when="@2025.03.04")

    def install(self, spec, prefix):
        install_tree("include", prefix.include)
        mkdirp(prefix.share.licenses.stdexec)
        install("LICENSE.txt", prefix.share.licenses.stdexec)
