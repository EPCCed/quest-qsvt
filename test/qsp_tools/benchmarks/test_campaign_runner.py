from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

from campaign_test_fixtures import make_fixture, provenance_hash
import campaign_validation as contract
from run_nlft_openmp_campaign import (
    CampaignRunError,
    build_harness_command,
    build_baseline_adapter_configure_command,
    build_candidate_configure_command,
    build_configuration_commands,
    load_run_context,
    load_build_context,
    materialize_baseline_adapter,
    materialize_manifest,
    source_bundle_sha256,
    verify_compile_flags,
)


HARNESS_FILES = (
    "nlft_bench_harness.cpp",
    "nlft_bench_campaign.hpp",
    "nlft_bench_io.hpp",
    "nlft_bench_models.hpp",
)


def _git(root: Path, *args: str) -> str:
    return subprocess.run(
        ["git", *args],
        cwd=root,
        check=True,
        capture_output=True,
        text=True,
    ).stdout.strip()


def _make_method_repository(root: Path) -> tuple[Path, str]:
    source = root / "method"
    source.mkdir()
    for name in HARNESS_FILES:
        (source / name).write_text(f"// {name}\n")
    adapter = source / "benchmarks" / "baseline_adapter" / "CMakeLists.txt.in"
    adapter.parent.mkdir(parents=True)
    adapter.write_text(
        "cmake_minimum_required(VERSION 3.28)\n"
        "# quest_qsvt::quest_qsvt_warnings\n"
    )
    harness = source / "nlft_bench_harness"
    harness.write_text("#!/bin/sh\nexit 0\n")
    harness.chmod(0o755)
    _git(source, "init", "-q")
    _git(source, "config", "user.email", "campaign@example.invalid")
    _git(source, "config", "user.name", "Campaign Test")
    _git(source, "add", ".")
    _git(source, "-c", "commit.gpgsign=false", "commit", "-qm", "fixture")
    return source, _git(source, "rev-parse", "HEAD")


def _configure_manifest(
    manifest: dict[str, object], method_root: Path, commit: str
) -> None:
    manifest["source_commits"]["candidate"] = commit
    harness_hash = source_bundle_sha256(method_root)
    adapter = method_root / "benchmarks" / "baseline_adapter" / "CMakeLists.txt.in"
    adapter_hash = hashlib.sha256(adapter.read_bytes()).hexdigest()
    for config in manifest["configurations"]:
        if config["id"] != "baseline":
            config["implementation"]["git_commit"] = commit
        method = config["provenance"]["method"]
        method["harness_source_sha256"] = harness_hash
        method["baseline_adapter_cmake_sha256"] = adapter_hash
        config["provenance_sha256"] = provenance_hash(config["provenance"])


class CampaignRunnerTests(unittest.TestCase):
    def test_source_bundle_hash_is_name_and_byte_stable(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for name in HARNESS_FILES:
                (root / name).write_text(f"// {name}\n")
            expected = hashlib.sha256()
            for name in HARNESS_FILES:
                expected.update(name.encode())
                expected.update(b"\0")
                expected.update((root / name).read_bytes())

            self.assertEqual(source_bundle_sha256(root), expected.hexdigest())

    def test_baseline_adapter_is_materialized_exactly_from_the_hashed_template(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            method_root, _ = _make_method_repository(root)
            destination = root / "adapter-project"

            materialized = materialize_baseline_adapter(method_root, destination)

            template = (
                method_root / "benchmarks" / "baseline_adapter" / "CMakeLists.txt.in"
            )
            self.assertEqual(materialized.name, "CMakeLists.txt")
            self.assertEqual(materialized.read_bytes(), template.read_bytes())
            self.assertIn(
                "quest_qsvt::quest_qsvt_warnings", materialized.read_text()
            )

    def test_baseline_adapter_configure_command_uses_exact_recorded_compiler(self) -> None:
        provenance = {
            "compiler": {
                "c_executable": "/exact/toolchain/clang",
                "cxx_executable": "/exact/toolchain/clang++",
            },
            "build": {
                "cmake_generator": "Ninja",
                "vcpkg_toolchain_file": "/exact/vcpkg.cmake",
                "vcpkg_installed_dir": "/exact/vcpkg-installed",
                "vcpkg_target_triplet": "arm64-osx",
                "dependency_manifest_dir": "/exact/dependency-manifest",
            },
        }

        command = build_baseline_adapter_configure_command(
            adapter_source=Path("/tmp/adapter"),
            build_directory=Path("/tmp/build"),
            install_prefix=Path("/tmp/install"),
            method_source=Path("/tmp/method"),
            provenance=provenance,
        )

        self.assertIn("-DCMAKE_C_COMPILER=/exact/toolchain/clang", command)
        self.assertIn("-DCMAKE_CXX_COMPILER=/exact/toolchain/clang++", command)
        self.assertIn("-DVCPKG_INSTALLED_DIR=/exact/vcpkg-installed", command)
        self.assertIn("-DVCPKG_TARGET_TRIPLET=arm64-osx", command)
        self.assertIn("-DVCPKG_MANIFEST_DIR=/exact/dependency-manifest", command)
        self.assertIn(
            "-Dquest_qsvt_DIR=/tmp/install/lib/cmake/quest_qsvt", command
        )
        self.assertIn("-DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=TRUE", command)
        self.assertIn("-DCMAKE_BUILD_TYPE=Release", command)

        candidate = build_candidate_configure_command(
            implementation_source=Path("/tmp/candidate"),
            build_directory=Path("/tmp/candidate-build"),
            provenance={
                **provenance,
                "build": {**provenance["build"], "openmp_enabled": True},
            },
        )
        self.assertIn("-DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=FALSE", candidate)
        self.assertIn("-DVCPKG_INSTALLED_DIR=/exact/vcpkg-installed", candidate)
        self.assertIn("-DVCPKG_TARGET_TRIPLET=arm64-osx", candidate)
        self.assertIn("-DVCPKG_MANIFEST_DIR=/exact/dependency-manifest", candidate)

    def test_manifest_build_commands_cover_openmp_off_and_enabled_candidates(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            method_root, commit = _make_method_repository(root)
            _configure_manifest(manifest, method_root, commit)
            manifest_path = root / "manifest.json"
            manifest_path.write_text(json.dumps(manifest) + "\n")

            for configuration_id, expected_openmp in (
                ("candidate_openmp_off", "TRUE"),
                ("candidate_openmp_4", "FALSE"),
            ):
                with self.subTest(configuration=configuration_id):
                    context = load_build_context(
                        manifest_path=manifest_path,
                        configuration_id=configuration_id,
                        implementation_source=method_root,
                        method_source=method_root,
                    )
                    configure, build = build_configuration_commands(
                        context,
                        build_directory=root / f"build-{configuration_id}",
                    )
                    self.assertIn(
                        f"-DCMAKE_DISABLE_FIND_PACKAGE_OpenMP={expected_openmp}",
                        configure,
                    )
                    self.assertIn(
                        "-DVCPKG_INSTALLED_DIR=/opt/campaign/vcpkg-installed",
                        configure,
                    )
                    self.assertEqual(build[-4:], ["--target", "nlft_bench_harness", "--parallel", "1"])

    def test_baseline_and_candidate_compile_flags_must_match_recorded_common_flags(self) -> None:
        recorded = ["-O3", "-DNDEBUG", "-std=c++23", "-frounding-math"]
        candidate = (
            "/tool/clang++ -O3 -DNDEBUG -std=c++23 -frounding-math "
            "-fopenmp -c nlft_bench_harness.cpp"
        )
        baseline = (
            "/tool/clang++ -O3 -DNDEBUG -std=c++23 -frounding-math "
            "-c nlft_bench_harness.cpp"
        )

        self.assertEqual(
            verify_compile_flags(candidate, baseline, recorded),
            tuple(recorded),
        )
        with self.assertRaisesRegex(CampaignRunError, "baseline.*-frounding-math"):
            verify_compile_flags(
                candidate,
                baseline.replace(" -frounding-math", ""),
                recorded,
            )

    def test_manifest_materializer_derives_all_cases_and_fixed_configurations(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            source_manifest, _ = make_fixture(root, case_count=62)
            method_root, commit = _make_method_repository(root)
            context_path = root / "provenance.json"
            baseline = source_manifest["configurations"][0]
            context = {
                "schema_version": "0.1.0",
                "campaign_id": "campaign-2026-08-13",
                "candidate_commit": commit,
                "openmp_runtime": source_manifest["openmp_runtime"],
                "host": baseline["provenance"]["host"],
                "compiler": baseline["provenance"]["compiler"],
                "build_common": {
                    key: value
                    for key, value in baseline["provenance"]["build"].items()
                    if key not in {"openmp_enabled", "openmp_cmake_flag"}
                },
                "timing_scopes": baseline["provenance"]["method"]["timing_scopes"],
                "tolerances": baseline["provenance"]["method"]["tolerances"],
            }
            context_path.write_text(json.dumps(context) + "\n")
            destination = root / "materialized.json"

            manifest = materialize_manifest(
                corpus_path=root / "corpus.json",
                corpus_record_path="corpus.json",
                context_path=context_path,
                method_source=method_root,
                output=destination,
            )

            self.assertEqual(len(manifest["cases"]), 62)
            self.assertEqual(len(manifest["configurations"]), 7)
            for configuration in manifest["configurations"]:
                self.assertEqual(set(configuration), contract._CONFIGURATION_KEYS)
            self.assertEqual(
                [item["id"] for item in manifest["configurations"]],
                [item[0] for item in contract.CONFIGURATIONS],
            )
            self.assertEqual(manifest["expected_invalid"], {"case_061": "noncontractive"})
            self.assertEqual(
                manifest["configurations"][0]["implementation"]["git_commit"],
                contract.BASELINE_COMMIT,
            )
            contract._validate_manifest(manifest, destination)
            manifest["configurations"][0]["openmp_available_duplicate"] = False
            with self.assertRaises(contract.ValidationError):
                contract._validate_manifest(manifest, destination)

    def test_failed_manifest_materialization_preserves_existing_destination(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            source_manifest, _ = make_fixture(root, case_count=62)
            method_root, commit = _make_method_repository(root)
            baseline = source_manifest["configurations"][0]
            context = {
                "schema_version": "0.1.0",
                "campaign_id": "campaign-2026-08-13",
                "candidate_commit": commit,
                "openmp_runtime": source_manifest["openmp_runtime"],
                "host": baseline["provenance"]["host"],
                "compiler": baseline["provenance"]["compiler"],
                "build_common": {
                    key: value
                    for key, value in baseline["provenance"]["build"].items()
                    if key not in {"openmp_enabled", "openmp_cmake_flag"}
                },
                "timing_scopes": {},
                "tolerances": baseline["provenance"]["method"]["tolerances"],
            }
            context_path = root / "invalid-context.json"
            context_path.write_text(json.dumps(context) + "\n")
            destination = root / "manifest.json"
            destination.write_text("existing\n")

            with self.assertRaises(CampaignRunError):
                materialize_manifest(
                    corpus_path=root / "corpus.json",
                    corpus_record_path="corpus.json",
                    context_path=context_path,
                    method_source=method_root,
                    output=destination,
                )

            self.assertEqual(destination.read_text(), "existing\n")

    def test_candidate_command_is_derived_only_from_validated_manifest(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            method_root, commit = _make_method_repository(root)
            _configure_manifest(manifest, method_root, commit)
            manifest_path = root / "manifest.json"
            manifest_path.write_text(json.dumps(manifest) + "\n")
            output = root / "raw.jsonl"

            context = load_run_context(
                manifest_path=manifest_path,
                configuration_id="candidate_openmp_4",
                implementation_source=method_root,
                method_source=method_root,
                harness=method_root / "nlft_bench_harness",
                output=output,
            )
            command = build_harness_command(
                context, case_id="case_000", scope="solver"
            )

            self.assertEqual(context.environment["OMP_DYNAMIC"], "FALSE")
            self.assertEqual(context.environment["OMP_NUM_THREADS"], "4")
            self.assertIn("--corpus-record-path", command)
            self.assertIn(manifest["corpus"]["path"], command)
            self.assertIn("--requested-threads", command)
            self.assertEqual(command[-4:], ["--case-id", "case_000", "--scope", "solver"])

    def test_dirty_implementation_source_is_rejected_before_execution(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            method_root, commit = _make_method_repository(root)
            _configure_manifest(manifest, method_root, commit)
            manifest_path = root / "manifest.json"
            manifest_path.write_text(json.dumps(manifest) + "\n")
            (method_root / "dirty.txt").write_text("uncommitted\n")

            with self.assertRaisesRegex(CampaignRunError, "dirty"):
                load_run_context(
                    manifest_path=manifest_path,
                    configuration_id="candidate_openmp_4",
                    implementation_source=method_root,
                    method_source=method_root,
                    harness=method_root / "nlft_bench_harness",
                    output=root / "raw.jsonl",
                )


if __name__ == "__main__":
    unittest.main()
