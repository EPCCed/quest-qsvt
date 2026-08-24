from __future__ import annotations

import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest import mock

import materialize_frozen_adapters as materializer


def _commit(repository: Path, content: str, message: str) -> str:
    (repository / "tracked.txt").write_text(content)
    subprocess.run(["git", "-C", str(repository), "add", "tracked.txt"], check=True)
    subprocess.run(
        [
            "git",
            "-C",
            str(repository),
            "-c",
            "user.name=Fixture",
            "-c",
            "user.email=fixture@example.invalid",
            "-c",
            "commit.gpgsign=false",
            "commit",
            "-qm",
            message,
        ],
        check=True,
    )
    return subprocess.run(
        ["git", "-C", str(repository), "rev-parse", "HEAD"],
        check=True,
        capture_output=True,
        text=True,
    ).stdout.strip()


class FrozenMaterializerTests(unittest.TestCase):
    def test_adapter_source_bundle_includes_cmake_validation_helpers(self) -> None:
        self.assertEqual(
            {str(path.resolve()) for path in materializer._source_files()},
            materializer.contract._expected_adapter_sources(
                materializer._ADAPTER_SOURCE
            ),
        )

    def test_materialize_one_returns_the_attested_dependency_identity(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            workspace = Path(temporary)
            identity = materializer.contract.frozen_identity("main-0.2")
            dependency_records = [
                {"path": "x64-linux/include/dependency.hpp", "kind": "file", "sha256": "a" * 64}
            ]

            def fake_run(command: list[str], **kwargs: object) -> subprocess.CompletedProcess[str]:
                if command[0] == str(materializer._TRUSTED_GIT) and "clone" in command:
                    Path(command[-1]).mkdir(parents=True)
                return subprocess.CompletedProcess(command, 0, "", "")

            def fake_stamp(**kwargs: object) -> dict[str, object]:
                executable = Path(kwargs["executable"])
                executable.write_bytes(b"adapter")
                return {
                    "build_id": "main-0.2-pocketfft",
                    "build_contract": {
                        "configure_release_flags": ["-O3", "-DNDEBUG"],
                        "release_flags": ["-O3", "-DNDEBUG"],
                        "interprocedural_optimization": False,
                        "shared_libraries": False,
                        "compiler_cache": "none",
                        "dependency_set_sha256": "d" * 64,
                    },
                }

            source_checks = mock.Mock()
            stamp_checks = mock.Mock()
            publication_checks = mock.Mock(wraps=materializer._publish_json)

            with (
                mock.patch.object(materializer, "_run", side_effect=fake_run),
                mock.patch.object(
                    materializer,
                    "_source_snapshot",
                    return_value={
                        "commit": identity["commit"],
                        "tree": identity["tree"],
                        "status": "",
                    },
                ),
                mock.patch.object(
                    materializer,
                    "_require_source_snapshot",
                    side_effect=source_checks,
                ),
                mock.patch.object(
                    materializer.contract,
                    "dependency_tree_records",
                    return_value=dependency_records,
                ),
                mock.patch.object(
                    materializer,
                    "_toolchain_evidence",
                    return_value={
                        "dependency_set_sha256": "d" * 64,
                        "vcpkg_toolchain_file": "/vcpkg/vcpkg.cmake",
                        "vcpkg_installed_dir": "/installed",
                        "vcpkg_triplet": "x64-linux",
                    },
                ),
                mock.patch.object(materializer, "_describe", return_value={}),
                mock.patch.object(materializer, "_dry_run_smoke"),
                mock.patch.object(
                    materializer,
                    "_publish_json",
                    side_effect=publication_checks,
                ),
                mock.patch.object(
                    materializer.contract,
                    "make_build_stamp",
                    side_effect=fake_stamp,
                ),
                mock.patch.object(
                    materializer.contract,
                    "validate_build_stamp",
                    side_effect=stamp_checks,
                ),
            ):
                result = materializer.materialize_one(
                    workspace=workspace,
                    repository=Path("/source"),
                    implementation_id="main-0.2",
                    identity_sha256="b" * 64,
                    vcpkg_root=Path("/vcpkg"),
                    vcpkg_installed=Path("/installed"),
                    triplet="x64-linux",
                    cxx=Path("/usr/bin/g++"),
                    cmake=Path("/usr/bin/cmake"),
                    ninja=Path("/usr/bin/ninja"),
                    jobs=2,
                    smoke_corpus=Path("/smoke-corpus.json"),
                    release_flags=["-O3", "-DNDEBUG"],
                    interprocedural_optimization=False,
                )

            self.assertEqual(result["dependency_set_sha256"], "d" * 64)
            self.assertEqual(result["configure_release_flags"], ["-O3", "-DNDEBUG"])
            self.assertEqual(stamp_checks.call_count, 2)
            self.assertEqual(publication_checks.call_count, 2)
            self.assertIn(
                "adapter smoke",
                [call.args[2] for call in source_checks.call_args_list],
            )

    def test_published_stamp_rejects_post_smoke_mutation(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            path = Path(temporary) / "build-stamp.json"
            value = {"stamp_version": 1, "identity": "a" * 64}
            materializer._publish_json(path, value)
            path.write_text('{"mutated":true}\n')
            with self.assertRaisesRegex(
                materializer.MaterializationError, "differing stamp"
            ):
                materializer._publish_json(path, value)

    def test_clean_source_snapshot_rejects_a_clean_checkout_switch(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            repository = Path(temporary) / "repository"
            subprocess.run(["git", "init", "-q", str(repository)], check=True)
            first = _commit(repository, "first\n", "first")
            second = _commit(repository, "second\n", "second")
            subprocess.run(
                ["git", "-C", str(repository), "checkout", "--detach", first],
                check=True,
                capture_output=True,
            )
            snapshot = materializer._source_snapshot(repository)
            subprocess.run(
                ["git", "-C", str(repository), "checkout", "--detach", second],
                check=True,
                capture_output=True,
            )
            with self.assertRaisesRegex(
                materializer.MaterializationError, "changed during"
            ):
                materializer._require_source_snapshot(
                    repository, snapshot, "project build"
                )

    def test_source_snapshot_ignores_path_git_wrapper_during_drift(self) -> None:
        """Catches a PATH Git wrapper hiding transient source mutation."""

        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            repository = root / "repository"
            subprocess.run(["git", "init", "-q", str(repository)], check=True)
            _commit(repository, "clean\n", "clean")
            snapshot = materializer._source_snapshot(repository)
            wrapper_dir = root / "wrapper"
            wrapper_dir.mkdir()
            wrapper = wrapper_dir / "git"
            wrapper.write_text(
                "#!/bin/sh\n"
                f"printf '%s\\n' '{snapshot['commit']}'\n"
            )
            wrapper.chmod(0o755)
            (repository / "tracked.txt").write_text("transient mutation\n")
            with self.assertRaisesRegex(
                materializer.MaterializationError, "clean"
            ):
                materializer._source_snapshot(
                    repository,
                    {
                        "PATH": str(wrapper_dir),
                        "LANG": "C",
                        "LC_ALL": "C",
                    },
                )

    def test_materialization_environment_rejects_ambient_build_injection(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            with mock.patch.dict(
                os.environ,
                {
                    "CXXFLAGS": "-O0",
                    "LDFLAGS": "-Wl,--wrap=malloc",
                    "CMAKE_PREFIX_PATH": "/ambient",
                    "CMAKE_CXX_COMPILER_LAUNCHER": "ccache",
                    "HPX_DIR": "/ambient/hpx",
                    "LD_PRELOAD": "/ambient/preload.so",
                },
                clear=False,
            ):
                environment = materializer._materialization_environment(
                    cxx=Path("/usr/bin/g++"),
                    cmake=Path("/usr/bin/cmake"),
                    ninja=Path("/usr/bin/ninja"),
                    temporary=root / "tmp",
                )
            for key in (
                "CXXFLAGS",
                "LDFLAGS",
                "CMAKE_PREFIX_PATH",
                "CMAKE_CXX_COMPILER_LAUNCHER",
                "HPX_DIR",
                "LD_PRELOAD",
            ):
                self.assertNotIn(key, environment)
            self.assertEqual(environment["LC_ALL"], "C")

    def test_build_directories_must_be_fresh_and_outside_source(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            source = root / "source"
            source.mkdir()
            materializer._prepare_fresh_directory(root / "fresh", source)
            occupied = root / "occupied"
            occupied.mkdir()
            (occupied / "cache").write_text("stale\n")
            with self.assertRaisesRegex(
                materializer.MaterializationError, "absent or empty"
            ):
                materializer._prepare_fresh_directory(occupied, source)
            with self.assertRaisesRegex(
                materializer.MaterializationError, "outside"
            ):
                materializer._prepare_fresh_directory(source / "build", source)

    def test_vcpkg_installed_root_rejects_a_symlink_before_resolution(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            installed = root / "installed"
            installed.mkdir()
            alias = root / "installed-alias"
            alias.symlink_to(installed, target_is_directory=True)
            with self.assertRaisesRegex(
                materializer.MaterializationError, "symlink"
            ):
                materializer._validated_dependency_root(alias)


if __name__ == "__main__":
    unittest.main()
