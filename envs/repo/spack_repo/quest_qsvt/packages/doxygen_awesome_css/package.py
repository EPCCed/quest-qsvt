# Copyright Spack Project Developers. See COPYRIGHT file for details.
#
# SPDX-License-Identifier: (Apache-2.0 OR MIT)

import glob

from spack_repo.builtin.build_systems.generic import Package

from spack.package import *


class DoxygenAwesomeCss(Package):
    """Custom CSS theme for Doxygen HTML documentation."""

    homepage = "https://jothepro.github.io/doxygen-awesome-css/"
    url = "https://github.com/jothepro/doxygen-awesome-css/archive/d52eafe3e9303399fda15661f3d7bb8fe3d7eabc.tar.gz"

    license("MIT")

    version(
        "2.4.1",
        sha256="6d58bfc1546cab9ce606494a3df857271b9cc712db9b9b77a9abf0567d61c17d",
        url="https://github.com/jothepro/doxygen-awesome-css/archive/d52eafe3e9303399fda15661f3d7bb8fe3d7eabc.tar.gz",
    )

    def install(self, spec, prefix):
        target_dir = join_path(prefix.share, "doxygen-awesome-css")
        mkdirp(target_dir)
        for pattern in ("*.css", "*.js", "LICENSE"):
            for path in glob.glob(pattern):
                install(path, target_dir)

    def setup_run_environment(self, env):
        env.set("DOXYGEN_AWESOME_CSS_DIR", join_path(self.prefix.share, "doxygen-awesome-css"))
