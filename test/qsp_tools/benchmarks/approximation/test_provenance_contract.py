"""Reject cross-source and stale native descriptions before any campaign child."""
from copy import deepcopy
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import approximation_campaign as campaign
import approximation_provenance as provenance


class SourceBuildAssociation(unittest.TestCase):
    def test_relative_link_files_are_hashed_and_later_mutations_are_rejected(self):
        with tempfile.TemporaryDirectory(prefix="approximation-link-input-") as temporary:
            root = Path(temporary)
            build = root/"build"
            archive = build/"src"/"libproject.a"
            archive.parent.mkdir(parents=True)
            archive.write_bytes(b"original project archive")
            shared = root/"libdependency.so"
            shared.write_bytes(b"external dependency")
            observed = provenance.capture_linked_files(
                ["src/libproject.a", str(shared), "-lm", "-Wl,-rpath,/dependency"], build)
            self.assertEqual({record["path"] for record in observed["files"]},
                             {str(archive.resolve()), str(shared.resolve())})
            self.assertEqual(observed["unresolved_tokens"], ["-Wl,-rpath,/dependency", "-lm"])
            for record in observed["files"]:
                self.assertEqual(record["sha256"], campaign.file_sha256(record["path"]))
            snapshot = {"repository_root": str(root), "clean": True}
            association = {"source_snapshot": snapshot, "files": observed["files"]}
            with patch.object(provenance.source_contract, "inspect_clean_source", return_value=snapshot):
                provenance.verify_build_association(association)
                archive.write_bytes(b"changed project archive")
                with self.assertRaisesRegex(ValueError, "build input changed"):
                    provenance.verify_build_association(association)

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
