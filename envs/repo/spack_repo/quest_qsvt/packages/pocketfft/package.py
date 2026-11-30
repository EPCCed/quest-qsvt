# Copyright Spack Project Developers. See COPYRIGHT file for details.
#
# SPDX-License-Identifier: (Apache-2.0 OR MIT)

from spack_repo.builtin.build_systems.generic import Package

from spack.package import *


class Pocketfft(Package):
    """Header-only C++ pocketfft library."""

    homepage = "https://gitlab.mpcdf.mpg.de/mtr/pocketfft"
    url = "https://github.com/mreineck/pocketfft/archive/0fa0ef591e38c2758e3184c6c23e497b9f732ffa.tar.gz"

    license("BSD-3-Clause")

    version(
        "2023.09.25",
        sha256="1cfd0494ac6fe88e034579cb655b0ef9731b39a0432558e50fe41c4abd6d8684",
        url="https://github.com/mreineck/pocketfft/archive/0fa0ef591e38c2758e3184c6c23e497b9f732ffa.tar.gz",
    )

    def install(self, spec, prefix):
        mkdirp(prefix.include)
        install("pocketfft_hdronly.h", prefix.include)
        mkdirp(prefix.share.licenses.pocketfft)
        install("LICENSE.md", prefix.share.licenses.pocketfft)
