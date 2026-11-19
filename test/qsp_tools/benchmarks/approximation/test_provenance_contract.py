"""Reject cross-source and stale native descriptions before any campaign child."""
from copy import deepcopy
import unittest
import approximation_campaign as campaign


class SourceBuildAssociation(unittest.TestCase):
    def test_compiled_identity_must_match_clean_source_and_cmake_paths(self):
        source = {"repository_root": "/source", "commit": "a"*40,
                  "tree": "b"*40, "clean": True}
        cache = {"CMAKE_HOME_DIRECTORY": "/source", "CMAKE_CACHEFILE_DIR": "/build",
                 "CMAKE_GENERATOR": "Ninja", "CMAKE_CXX_COMPILER": "/tools/c++"}
        description = {"source_directory": "/source", "build_directory": "/build",
                       "source_commit": source["commit"], "source_tree": source["tree"],
                       "source_clean_at_configure": True, "compiler": "Clang 22.1.0",
                       "hpx": "1.11.0", "fft_backend": "Eigen::FFT",
                       "identity_scope": "configure_time_source_identity"}
        association = campaign.validate_source_build_association(
            source, cache, description, "/source", "/build")
        self.assertEqual(association["source_commit"], source["commit"])
        self.assertFalse(association["controlled_rebuild_attested"])
        changes = [
            ("source", "clean", False),
            ("source", "repository_root", "/different-source"),
            ("cache", "CMAKE_HOME_DIRECTORY", "/different-source"),
            ("cache", "CMAKE_CACHEFILE_DIR", "/different-build"),
            ("cache", "CMAKE_GENERATOR", "Unix Makefiles"),
            ("description", "source_directory", "/different-source"),
            ("description", "build_directory", "/different-build"),
            ("description", "source_commit", "c"*40),
            ("description", "source_tree", "d"*40),
            ("description", "source_clean_at_configure", False),
            ("description", "compiler", ""),
            ("description", "hpx", ""),
            ("description", "fft_backend", ""),
            ("description", "identity_scope", "complete_native_attestation"),
        ]
        for owner, key, value in changes:
            with self.subTest(owner=owner, key=key):
                inputs = deepcopy({"source": source, "cache": cache,
                                   "description": description})
                inputs[owner][key] = value
                with self.assertRaises(ValueError):
                    campaign.validate_source_build_association(
                        inputs["source"], inputs["cache"], inputs["description"],
                        "/source", "/build")


if __name__ == "__main__":
    unittest.main()
