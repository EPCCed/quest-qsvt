from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest import mock

from campaign_test_fixtures import make_fixture, provenance_hash
import campaign_validation as contract
import run_nlft_openmp_campaign as runner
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
    def test_build_identity_changes_with_configuration_or_manifest_semantics(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            configuration = manifest["configurations"][1]

            identity = runner.build_identity_sha256(manifest, configuration)
            changed = json.loads(json.dumps(manifest))
            changed["configurations"][1]["provenance"]["build"][
                "release_flags"
            ].append("-fno-exceptions")

            self.assertNotEqual(
                identity,
                runner.build_identity_sha256(
                    changed, changed["configurations"][1]
                ),
            )

    def test_compile_contract_rejects_missing_extra_or_contradictory_flags(self) -> None:
        expected = ["-O3", "-DNDEBUG", "-std=c++23", "-arch", "arm64", "-frounding-math"]
        valid = [
            "/exact/clang++",
            *expected,
            "-c",
            "/method/nlft_bench_harness.cpp",
            "-o",
            "harness.o",
        ]

        observed = runner.validate_compile_argv(
            [*valid[:-4], "-fcolor-diagnostics", *valid[-4:]],
            expected_release_flags=expected,
            expected_compiler=Path("/exact/clang++"),
            openmp_enabled=False,
        )
        self.assertEqual(observed["effective_release_flags"], expected)

        for label, mutation in {
            "missing": [item for item in valid if item != "-frounding-math"],
            "extra": [*valid[:-4], "-ffast-math", *valid[-4:]],
            "contradictory": [*valid[:-4], "-O0", *valid[-4:]],
            "disable-openmp": [*valid[:-4], "-fno-openmp", *valid[-4:]],
            "undefine-ndebug": [*valid[:-4], "-U", "NDEBUG", *valid[-4:]],
            "disable-sanitizer": [
                *valid[:-4],
                "-fno-sanitize=address",
                *valid[-4:],
            ],
            "architecture": [*valid[:-4], "-march=native", *valid[-4:]],
            "cpu": [*valid[:-4], "-mcpu=apple-m4", *valid[-4:]],
            "debug": [*valid[:-4], "-gline-tables-only", *valid[-4:]],
            "tune": [*valid[:-4], "-mtune=native", *valid[-4:]],
            "fp-contract": [*valid[:-4], "-ffp-contract=fast", *valid[-4:]],
            "exceptions": [*valid[:-4], "-fno-exceptions", *valid[-4:]],
            "rtti": [*valid[:-4], "-fno-rtti", *valid[-4:]],
            "standard-library": [*valid[:-4], "-stdlib=libstdc++", *valid[-4:]],
            "llvm-backend": [*valid[:-4], "-mllvm", "-enable-gvn-hoist", *valid[-4:]],
            "clang-driver": [*valid[:-4], "-Xclang", "-fexperimental-library", *valid[-4:]],
            "unclassified-codegen": [
                *valid[:-4],
                "-fexperimental-new-codegen",
                *valid[-4:],
            ],
            "standard-includes": [
                *valid[:-4],
                "-nostdinc++",
                *valid[-4:],
            ],
        }.items():
            with self.subTest(label=label), self.assertRaises(CampaignRunError):
                runner.validate_compile_argv(
                    mutation,
                    expected_release_flags=expected,
                    expected_compiler=Path("/exact/clang++"),
                    openmp_enabled=False,
                )

    def test_openmp_semantics_retain_their_compile_argv_position(self) -> None:
        argv = [
            "/exact/clang++",
            "-O3",
            "-fopenmp=libomp",
            "-DNDEBUG",
            "-std=c++23",
            "-c",
            "harness.cpp",
        ]

        observed = runner.validate_compile_argv(
            argv,
            expected_release_flags=["-O3", "-DNDEBUG", "-std=c++23"],
            expected_compiler=Path("/exact/clang++"),
            openmp_enabled=True,
        )

        self.assertEqual(
            observed["semantic_flags"],
            ["-O3", "-fopenmp=libomp", "-DNDEBUG", "-std=c++23"],
        )

        apple = runner.validate_compile_argv(
            [
                "/exact/clang++",
                "-O3",
                "-Xpreprocessor",
                "-fopenmp",
                "-DNDEBUG",
                "-c",
                "harness.cpp",
            ],
            expected_release_flags=["-O3", "-DNDEBUG"],
            expected_compiler=Path("/exact/clang++"),
            openmp_enabled=True,
        )
        self.assertEqual(apple["openmp_flags"], ["-Xpreprocessor", "-fopenmp"])

    def test_baseline_description_does_not_claim_candidate_task_cutoffs(self) -> None:
        description = runner.expected_build_description(
            configuration_id="baseline",
            build_identity="a" * 64,
            openmp_enabled=False,
        )

        self.assertIsNone(description["cutoffs"])
        self.assertFalse(description["openmp_compiled"])
        self.assertFalse(description["uses_openmp"])

    def test_linkage_inspection_invokes_otool_with_one_argv(self) -> None:
        completed = subprocess.CompletedProcess(
            ["otool"], 0, "binary:\n\t/usr/lib/libc++.dylib (compatibility)\n", ""
        )
        with mock.patch.object(
            runner.subprocess, "run", return_value=completed
        ) as invoked:
            self.assertIsNone(runner.inspect_openmp_linkage(Path("/tmp/harness")))
        invoked.assert_called_once_with(
            ["otool", "-L", "/tmp/harness"],
            check=True,
            capture_output=True,
            text=True,
        )

    def test_package_identity_digest_is_root_independent_and_complete(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)

            def layout(name: str) -> tuple[Path, Path, Path]:
                base = root / name
                build = base / "adapter-build"
                source_build = base / "source-build"
                install = base / "install"
                for relative, content in {
                    "include/quest_qsvt/api.hpp": "api\n",
                    "lib/libquest_qsvt.a": "library\n",
                    "lib/cmake/quest_qsvt/quest_qsvtConfig.cmake": "config\n",
                }.items():
                    path = install / relative
                    path.parent.mkdir(parents=True, exist_ok=True)
                    path.write_text(content)
                for directory in (build, source_build):
                    directory.mkdir(parents=True)
                    (directory / "CMakeCache.txt").write_text("cache\n")
                    (directory / "compile_commands.json").write_text("[]\n")
                return build, source_build, install

            first = layout("first")
            second = layout("second")
            first_identity = runner._package_identity("baseline", *first)
            second_identity = runner._package_identity("baseline", *second)

            self.assertEqual(
                runner._identity_sha256(first_identity),
                runner._identity_sha256(second_identity),
            )
            labels = {label for label, _ in first_identity}
            self.assertIn("install/include/quest_qsvt/api.hpp", labels)
            self.assertIn("install/lib/libquest_qsvt.a", labels)
            self.assertIn("source-build/compile_commands.json", labels)
            self.assertIn("adapter-build/compile_commands.json", labels)

    def test_build_stamp_binds_executable_dependency_and_described_backend(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            build_root = root / "candidate-build"
            build_root.mkdir()
            executable = build_root / "nlft_bench_harness"
            build_identity = "2" * 64
            description = {
                "schema_version": "0.1.0",
                "build_identity_sha256": build_identity,
                "api_generation": "0.4",
                "project_version": "0.4.0",
                "openmp_compiled": True,
                "uses_openmp": True,
                "cutoffs": {
                    "nlft_coefficients": 2048,
                    "weiss_pointwise": 16384,
                    "weiss_residual_pairs": 65536,
                },
                "cplusplus": 202302,
            }

            def write_description(value: dict[str, object]) -> None:
                encoded = json.dumps(value, sort_keys=True, separators=(",", ":"))
                executable.write_text(
                    "#!/bin/sh\n"
                    "test \"$1\" = \"--describe-build\" || exit 7\n"
                    f"printf '%s\\n' '{encoded}'\n"
                )
                executable.chmod(0o755)

            write_description(description)
            compiler = root / "clang++"
            compiler.write_bytes(b"fixture compiler\n")
            compiler_config = root / "target.cfg"
            compiler_config.write_text("-target arm64-apple-darwin\n")
            compile_argv = [
                str(compiler),
                "-O3",
                "-fopenmp=libomp",
                "-c",
                "nlft_bench_harness.cpp",
            ]
            (build_root / "compile_commands.json").write_text(
                json.dumps(
                    [
                        {
                            "file": "nlft_bench_harness.cpp",
                            "arguments": compile_argv,
                        }
                    ]
                )
            )
            (build_root / "CMakeCache.txt").write_text("CMAKE_BUILD_TYPE=Release\n")
            (build_root / "quest_qsvtConfig.cmake").write_text("set(version 0.4.0)\n")
            (build_root / "quest_qsvtConfigVersion.cmake").write_text("0.4.0\n")
            dependency_status = root / "vcpkg" / "status"
            dependency_status.parent.mkdir()
            dependency_status.write_text("dependency graph\n")
            linked_openmp = root / "libomp.dylib"
            linked_openmp.write_bytes(b"fixture openmp runtime\n")
            stamp_path = root / "build-stamp.json"
            manifest_sha = "1" * 64
            compiler_contract = {
                "compiler": compiler,
                "c_compiler": compiler,
                "expected_compiler_identity": {
                    "id": "Clang",
                    "version": "22.1.8",
                    "target": "arm64-apple-darwin",
                },
                "compiler_identity_inspector": lambda _: {
                    "id": "Clang",
                    "version": "22.1.8",
                    "target": "arm64-apple-darwin",
                },
                "compiler_configuration_discoverer": lambda _: [compiler_config],
            }
            record = runner.publish_build_stamp(
                destination=stamp_path,
                configuration_id="candidate_openmp_4",
                manifest_sha256=manifest_sha,
                build_identity_sha256=build_identity,
                implementation_commit="3" * 40,
                method_commit="4" * 40,
                harness_source_sha256="5" * 64,
                executable=executable,
                build_directory=build_root,
                baseline_install_prefix=None,
                expected_release_flags=["-O3"],
                openmp_enabled=True,
                **compiler_contract,
                dependency_status=dependency_status,
                expected_dependency_sha256=hashlib.sha256(dependency_status.read_bytes()).hexdigest(),
                linkage_inspector=lambda _: linked_openmp,
            )

            with self.assertRaisesRegex(CampaignRunError, "dependency.*manifest"):
                runner.publish_build_stamp(
                    destination=root / "bad-stamp.json",
                    configuration_id="candidate_openmp_4",
                    manifest_sha256=manifest_sha,
                    build_identity_sha256=build_identity,
                    implementation_commit="3" * 40,
                    method_commit="4" * 40,
                    harness_source_sha256="5" * 64,
                    executable=executable,
                    build_directory=build_root,
                    baseline_install_prefix=None,
                    expected_release_flags=["-O3"],
                    openmp_enabled=True,
                    **compiler_contract,
                    dependency_status=dependency_status,
                    expected_dependency_sha256="8" * 64,
                    linkage_inspector=lambda _: linked_openmp,
                )

            runner.verify_build_stamp(
                stamp_path,
                configuration_id="candidate_openmp_4",
                executable=executable,
                **compiler_contract,
                build_directory=build_root,
                baseline_install_prefix=None,
                dependency_status=dependency_status,
                manifest_sha256=manifest_sha,
                build_identity_sha256=build_identity,
                expected_release_flags=["-O3"],
                openmp_enabled=True,
                linkage_inspector=lambda _: linked_openmp,
            )
            self.assertEqual(record["executable"]["sha256"], hashlib.sha256(executable.read_bytes()).hexdigest())

            changed_identity = {
                **compiler_contract,
                "compiler_identity_inspector": lambda _: {
                    "id": "Clang",
                    "version": "22.1.8",
                    "target": "x86_64-apple-darwin",
                },
            }
            with self.assertRaisesRegex(CampaignRunError, "compiler identity"):
                runner.verify_build_stamp(
                    stamp_path,
                    configuration_id="candidate_openmp_4",
                    executable=executable,
                    **changed_identity,
                    build_directory=build_root,
                    baseline_install_prefix=None,
                    dependency_status=dependency_status,
                    manifest_sha256=manifest_sha,
                    build_identity_sha256=build_identity,
                    expected_release_flags=["-O3"],
                    openmp_enabled=True,
                    linkage_inspector=lambda _: linked_openmp,
                )

            rewritten = json.loads(stamp_path.read_text())
            rewritten["package"]["identity_files"] = []
            stamp_path.write_text(json.dumps(rewritten) + "\n")
            with self.assertRaisesRegex(CampaignRunError, "package"):
                runner.verify_build_stamp(
                    stamp_path,
                    configuration_id="candidate_openmp_4",
                    executable=executable,
                    **compiler_contract,
                    build_directory=build_root,
                    baseline_install_prefix=None,
                    dependency_status=dependency_status,
                    manifest_sha256=manifest_sha,
                    build_identity_sha256=build_identity,
                    expected_release_flags=["-O3"],
                    openmp_enabled=True,
                    linkage_inspector=lambda _: linked_openmp,
                )
            stamp_path.write_text(json.dumps(record, indent=2, sort_keys=True) + "\n")

            original_commands = (build_root / "compile_commands.json").read_text()
            (build_root / "compile_commands.json").write_text(
                original_commands.replace('"-O3"', '"-O0"')
            )
            with self.assertRaisesRegex(CampaignRunError, "Release flags"):
                runner.verify_build_stamp(
                    stamp_path,
                    configuration_id="candidate_openmp_4",
                    executable=executable,
                    **compiler_contract,
                    build_directory=build_root,
                    baseline_install_prefix=None,
                    dependency_status=dependency_status,
                    manifest_sha256=manifest_sha,
                    build_identity_sha256=build_identity,
                    expected_release_flags=["-O3"],
                    openmp_enabled=True,
                    linkage_inspector=lambda _: linked_openmp,
                )
            (build_root / "compile_commands.json").write_text(original_commands)

            def verify() -> None:
                runner.verify_build_stamp(
                    stamp_path,
                    configuration_id="candidate_openmp_4",
                    executable=executable,
                    **compiler_contract,
                    build_directory=build_root,
                    baseline_install_prefix=None,
                    dependency_status=dependency_status,
                    manifest_sha256=manifest_sha,
                    build_identity_sha256=build_identity,
                    expected_release_flags=["-O3"],
                    openmp_enabled=True,
                    linkage_inspector=lambda _: linked_openmp,
                )

            original_executable = executable.read_bytes()
            mutations = [
                ("executable", executable, b"#!/bin/sh\nexit 0\n"),
                ("dependency", dependency_status, b"changed dependency graph\n"),
                ("compiler", compiler, b"changed compiler\n"),
                ("configuration", compiler_config, b"-target x86_64\n"),
                ("package", build_root / "quest_qsvtConfig.cmake", b"set(version 9)\n"),
                ("OpenMP", linked_openmp, b"changed runtime\n"),
            ]
            for label, path, changed_bytes in mutations:
                with self.subTest(label=label):
                    original = path.read_bytes()
                    path.write_bytes(changed_bytes)
                    with self.assertRaisesRegex(CampaignRunError, label):
                        verify()
                    path.write_bytes(original)
                    if path == executable:
                        executable.chmod(0o755)

            for field, value in {
                "build_identity_sha256": "9" * 64,
                "cutoffs": {
                    "nlft_coefficients": 1024,
                    "weiss_pointwise": 16384,
                    "weiss_residual_pairs": 65536,
                },
                "uses_openmp": False,
            }.items():
                with self.subTest(describe_field=field):
                    changed = {**description, field: value}
                    write_description(changed)
                    with self.assertRaises(CampaignRunError):
                        verify()
                    executable.write_bytes(original_executable)
                    executable.chmod(0o755)

            with self.assertRaisesRegex(CampaignRunError, "configuration"):
                runner.verify_build_stamp(
                    stamp_path,
                    configuration_id="candidate_openmp_off",
                    executable=executable,
                    **compiler_contract,
                    build_directory=build_root,
                    baseline_install_prefix=None,
                    dependency_status=dependency_status,
                    manifest_sha256=manifest_sha,
                    build_identity_sha256=build_identity,
                    expected_release_flags=["-O3"],
                    openmp_enabled=True,
                    linkage_inspector=lambda _: linked_openmp,
                )

            for label, inspector in {
                "missing linkage": lambda _: None,
                "different linkage": lambda _: root / "other-libomp.dylib",
            }.items():
                with self.subTest(label=label), self.assertRaises(CampaignRunError):
                    runner.verify_build_stamp(
                        stamp_path,
                        configuration_id="candidate_openmp_4",
                        executable=executable,
                        **compiler_contract,
                        build_directory=build_root,
                        baseline_install_prefix=None,
                        dependency_status=dependency_status,
                        manifest_sha256=manifest_sha,
                        build_identity_sha256=build_identity,
                        expected_release_flags=["-O3"],
                        openmp_enabled=True,
                        linkage_inspector=inspector,
                    )

            with self.assertRaisesRegex(CampaignRunError, "described build"):
                runner.verify_build_stamp(
                    stamp_path,
                    configuration_id="candidate_openmp_4",
                    executable=executable,
                    **compiler_contract,
                    build_directory=build_root,
                    baseline_install_prefix=None,
                    dependency_status=dependency_status,
                    manifest_sha256=manifest_sha,
                    build_identity_sha256=build_identity,
                    expected_release_flags=["-O3"],
                    openmp_enabled=True,
                    linkage_inspector=lambda _: linked_openmp,
                    description_runner=lambda _: {
                        **description,
                        "uses_openmp": False,
                    },
                )

    def test_baseline_build_is_owned_and_installed_before_exact_adapter(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            method_root, commit = _make_method_repository(root)
            _configure_manifest(manifest, method_root, commit)
            manifest_path = root / "manifest.json"
            manifest_path.write_text(json.dumps(manifest) + "\n")
            context = runner.BuildContext(
                manifest_path=manifest_path,
                manifest=manifest,
                configuration=manifest["configurations"][0],
                implementation_source=method_root,
                method_source=method_root,
            )

            commands = runner.build_configuration_commands(
                context,
                build_directory=root / "baseline-campaign-build",
            )

            self.assertEqual(len(commands), 4)
            self.assertIn("-Dquest_qsvt_ENABLE_INSTALL=ON", commands[0])
            self.assertNotIn("-DBUILD_TESTING=ON", commands[0])
            self.assertEqual(commands[0].count("-DBUILD_TESTING=OFF"), 1)
            self.assertIn("-DCMAKE_EXPORT_COMPILE_COMMANDS=ON", commands[0])
            self.assertIn("-DCMAKE_DISABLE_FIND_PACKAGE_MPI=TRUE", commands[0])
            self.assertEqual(commands[1][-4:], ["--target", "install", "--parallel", "1"])
            self.assertTrue(any("-Dquest_qsvt_DIR=" in item for item in commands[2]))
            self.assertEqual(commands[3][-4:], ["--target", "nlft_bench_harness_0_3", "--parallel", "1"])

            owned_install = root / "baseline-campaign-build-install"
            owned_install.mkdir()
            (owned_install / "stale-package").write_text("stale\n")
            with self.assertRaisesRegex(CampaignRunError, "fresh"):
                runner.require_fresh_baseline_directories(
                    build_directory=root / "baseline-campaign-build",
                    adapter_source=root / "baseline-campaign-build-adapter-source",
                    install_prefix=owned_install,
                )

            for child in owned_install.iterdir():
                child.unlink()
            owned_install.rmdir()
            with mock.patch.object(
                runner, "_verify_dependency_status"
            ), mock.patch.object(
                runner, "materialize_baseline_adapter"
            ), mock.patch.object(
                runner, "_require_clean_commit"
            ) as clean, mock.patch.object(
                runner, "publish_build_stamp"
            ), mock.patch.object(
                runner.subprocess,
                "run",
                return_value=subprocess.CompletedProcess([], 0),
            ):
                self.assertEqual(
                    runner.configure_build(
                        context,
                        build_directory=root / "baseline-campaign-build",
                        build_stamp=root / "stamp.json",
                    ),
                    0,
                )
            self.assertEqual(clean.call_count, 2)

    def test_atomic_delta_merge_resumes_missing_keys_and_preserves_prior_bytes(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path = root / "manifest.json"
            manifest_path.write_text(json.dumps(manifest) + "\n")
            output = root / "results.jsonl"
            first, second = rows[0], rows[1]
            output.write_text(json.dumps(first, sort_keys=True) + "\n")
            missing = runner.missing_result_keys(
                manifest,
                configuration_id="baseline",
                existing={
                    (
                        first["implementation"]["label"],
                        first["case_id"],
                        first["scope"],
                    )
                },
            )
            self.assertEqual(
                missing,
                [
                    ("baseline", "case_000", "completion_inverse"),
                    ("baseline", "case_000", "validated_roundtrip"),
                    ("baseline", "case_000", "solver"),
                ],
            )
            with self.assertRaisesRegex(CampaignRunError, "unknown case"):
                runner.missing_result_keys(
                    manifest,
                    configuration_id="baseline",
                    existing=set(),
                    case_id="missing-case",
                )
            with self.assertRaisesRegex(CampaignRunError, "unknown scope"):
                runner.missing_result_keys(
                    manifest,
                    configuration_id="baseline",
                    existing=set(),
                    scope="kernel",
                )
            delta = root / "delta.jsonl"
            delta.write_text(json.dumps(second, sort_keys=True) + "\n")

            runner.merge_result_delta(
                manifest_path=manifest_path,
                output=output,
                delta=delta,
                expected_key=(
                    second["implementation"]["label"],
                    second["case_id"],
                    second["scope"],
                ),
                expected_build_stamp_sha256="b" * 64,
            )
            merged = output.read_bytes()
            self.assertEqual(len(merged.splitlines()), 2)

            delta.write_text("not json\n")
            with self.assertRaises(CampaignRunError):
                runner.merge_result_delta(
                    manifest_path=manifest_path,
                    output=output,
                    delta=delta,
                    expected_key=("baseline", "case_000", "validated_roundtrip"),
                    expected_build_stamp_sha256="b" * 64,
                )
            self.assertEqual(output.read_bytes(), merged)

    def test_selected_run_publishes_once_and_failure_preserves_resumable_output(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path = root / "manifest.json"
            manifest_path.write_text(json.dumps(manifest) + "\n")
            output = root / "results.jsonl"
            configuration = manifest["configurations"][0]
            harness = root / "fake-harness"
            harness.write_text("#!/bin/sh\nexit 0\n")
            harness.chmod(0o755)
            build_stamp = root / "build-stamp.json"
            build_stamp.write_text(
                '{"compile":{"compiler_configuration_files":[]},'
                '"package":{"root":"."}}\n'
            )
            build_stamp_sha = hashlib.sha256(build_stamp.read_bytes()).hexdigest()
            for row in rows:
                if row["implementation"]["label"] == "baseline":
                    row["build_stamp_sha256"] = build_stamp_sha
            existing = rows[0]
            original = (json.dumps(existing, sort_keys=True) + "\n").encode()
            output.write_bytes(original)
            context = runner.RunContext(
                manifest_path=manifest_path,
                manifest=manifest,
                configuration=configuration,
                corpus_path=root / "corpus.json",
                harness=harness,
                build_directory=root / "baseline-build",
                baseline_install_prefix=root / "baseline-install",
                build_stamp=build_stamp,
                build_stamp_sha256=build_stamp_sha,
                output=output,
                environment=os.environ.copy(),
            )
            selected = {
                (row["case_id"], row["scope"]): row
                for row in rows
                if row["implementation"]["label"] == "baseline"
            }
            calls = 0

            def fail_second(command: list[str], **_: object) -> subprocess.CompletedProcess[str]:
                nonlocal calls
                calls += 1
                delta_path = Path(command[command.index("--output") + 1])
                case = command[command.index("--case-id") + 1]
                scope = command[command.index("--scope") + 1]
                delta_path.write_text(json.dumps(selected[(case, scope)]) + "\n")
                return subprocess.CompletedProcess(command, 9 if calls == 2 else 0)

            with mock.patch.object(runner, "_verify_context_build") as verified, mock.patch.object(
                runner.subprocess, "run", side_effect=fail_second
            ):
                self.assertEqual(runner.run_configuration(context), 9)
            self.assertEqual(verified.call_count, 3)
            self.assertEqual(output.read_bytes(), original)

            completed_keys: list[tuple[str, str]] = []

            def succeed(command: list[str], **_: object) -> subprocess.CompletedProcess[str]:
                delta_path = Path(command[command.index("--output") + 1])
                case = command[command.index("--case-id") + 1]
                scope = command[command.index("--scope") + 1]
                completed_keys.append((case, scope))
                delta_path.write_text(json.dumps(selected[(case, scope)]) + "\n")
                return subprocess.CompletedProcess(command, 0)

            with mock.patch.object(runner, "_verify_context_build") as verified, mock.patch.object(
                runner.subprocess, "run", side_effect=succeed
            ):
                self.assertEqual(runner.run_configuration(context), 0)
            self.assertEqual(verified.call_count, 5)
            self.assertEqual(
                completed_keys,
                [
                    ("case_000", "completion_inverse"),
                    ("case_000", "validated_roundtrip"),
                    ("case_000", "solver"),
                ],
            )
            self.assertEqual(len(output.read_text().splitlines()), 4)

    def test_resume_repairs_a_missing_terminal_newline_in_staging_only(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path = root / "manifest.json"
            manifest_path.write_text(json.dumps(manifest) + "\n")
            output = root / "results.jsonl"
            configuration = manifest["configurations"][0]
            harness = root / "fake-harness"
            harness.write_text("#!/bin/sh\nexit 0\n")
            harness.chmod(0o755)
            build_stamp = root / "build-stamp.json"
            build_stamp.write_text(
                '{"compile":{"compiler_configuration_files":[]},'
                '"package":{"root":"."}}\n'
            )
            build_stamp_sha = hashlib.sha256(build_stamp.read_bytes()).hexdigest()
            for row in rows:
                if row["implementation"]["label"] == "baseline":
                    row["build_stamp_sha256"] = build_stamp_sha
            output.write_text(json.dumps(rows[0], sort_keys=True))
            context = runner.RunContext(
                manifest_path=manifest_path,
                manifest=manifest,
                configuration=configuration,
                corpus_path=root / "corpus.json",
                harness=harness,
                build_directory=root / "baseline-build",
                baseline_install_prefix=root / "baseline-install",
                build_stamp=build_stamp,
                build_stamp_sha256=build_stamp_sha,
                output=output,
                environment=os.environ.copy(),
            )
            selected = {
                (row["case_id"], row["scope"]): row
                for row in rows
                if row["implementation"]["label"] == "baseline"
            }

            def succeed(command: list[str], **_: object) -> subprocess.CompletedProcess[str]:
                delta_path = Path(command[command.index("--output") + 1])
                key = (
                    command[command.index("--case-id") + 1],
                    command[command.index("--scope") + 1],
                )
                delta_path.write_text(json.dumps(selected[key]) + "\n")
                return subprocess.CompletedProcess(command, 0)

            with mock.patch.object(runner, "_verify_context_build"), mock.patch.object(
                runner.subprocess, "run", side_effect=succeed
            ):
                self.assertEqual(runner.run_configuration(context), 0)
            self.assertTrue(output.read_bytes().endswith(b"\n"))
            self.assertEqual(len(output.read_text().splitlines()), 4)

    def test_final_build_mutation_preserves_the_published_output(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path = root / "manifest.json"
            manifest_path.write_text(json.dumps(manifest) + "\n")
            output = root / "results.jsonl"
            original = (json.dumps(rows[0], sort_keys=True) + "\n").encode()
            output.write_bytes(original)
            harness = root / "fake-harness"
            harness.write_bytes(b"stable executable\n")
            harness.chmod(0o755)
            stamp = root / "build-stamp.json"
            stamp.write_text("{}\n")
            stamp_sha = hashlib.sha256(stamp.read_bytes()).hexdigest()
            selected = {
                (row["case_id"], row["scope"]): {
                    **row,
                    "build_stamp_sha256": stamp_sha,
                }
                for row in rows
                if row["implementation"]["label"] == "baseline"
            }
            existing = selected[("case_000", "inverse_only")]
            output.write_text(json.dumps(existing, sort_keys=True) + "\n")
            original = output.read_bytes()
            context = runner.RunContext(
                manifest_path=manifest_path,
                manifest=manifest,
                configuration=manifest["configurations"][0],
                corpus_path=root / "corpus.json",
                harness=harness,
                build_directory=root / "baseline-build",
                baseline_install_prefix=root / "baseline-install",
                build_stamp=stamp,
                build_stamp_sha256=stamp_sha,
                output=output,
                environment=os.environ.copy(),
            )

            def execute(command: list[str], **_: object) -> subprocess.CompletedProcess[str]:
                delta = Path(command[command.index("--output") + 1])
                key = (
                    command[command.index("--case-id") + 1],
                    command[command.index("--scope") + 1],
                )
                delta.write_text(json.dumps(selected[key]) + "\n")
                return subprocess.CompletedProcess(command, 0)

            real_load = contract.load_campaign
            complete_validations = 0

            def validate_then_mutate(*args: object, **kwargs: object) -> object:
                nonlocal complete_validations
                loaded = real_load(*args, **kwargs)
                if len(loaded.rows) == 4:
                    complete_validations += 1
                    if complete_validations == 2:
                        harness.write_bytes(b"mutated executable\n")
                return loaded

            def verify(_: runner.RunContext) -> None:
                if harness.read_bytes() != b"stable executable\n":
                    raise CampaignRunError("build changed before publication")

            with mock.patch.object(
                runner, "_verify_context_build", side_effect=verify
            ), mock.patch.object(
                runner.contract, "load_campaign", side_effect=validate_then_mutate
            ), mock.patch.object(runner.subprocess, "run", side_effect=execute):
                with self.assertRaisesRegex(CampaignRunError, "before publication"):
                    runner.run_configuration(context)

            self.assertEqual(output.read_bytes(), original)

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
                "configure_release_flags": ["-O3", "-DNDEBUG"],
                "release_flags": [
                    "-O3",
                    "-DNDEBUG",
                    "-std=c++23",
                    "-arch",
                    "arm64",
                    "-frounding-math",
                ],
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
            build_identity="a" * 64,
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
        self.assertIn("-DCMAKE_C_FLAGS_RELEASE=-O3 -DNDEBUG", command)
        self.assertIn("-DCMAKE_CXX_FLAGS_RELEASE=-O3 -DNDEBUG", command)
        self.assertFalse(
            any(
                "CMAKE_C_FLAGS_RELEASE" in item and "-std=c++23" in item
                for item in command
            )
        )

        template = (
            Path(__file__).parent / "baseline_adapter" / "CMakeLists.txt.in"
        ).read_text()
        self.assertIn("quest_qsvt::quest_qsvt_options", template)
        self.assertIn("CXX_VISIBILITY_PRESET hidden", template)

        candidate = build_candidate_configure_command(
            implementation_source=Path("/tmp/candidate"),
            build_directory=Path("/tmp/candidate-build"),
            provenance={
                **provenance,
                "build": {**provenance["build"], "openmp_enabled": True},
            },
            build_identity="a" * 64,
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
            self.assertEqual(
                manifest["configurations"][0]["provenance"]["method"][
                    "tolerances"
                ]["solver_response_linf"],
                5.0e-8,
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
            stamp = root / "build-stamp.json"
            stamp.write_text('{"compile":{"compiler_configuration_files":[]},"package":{"root":"."}}\n')
            build_root = root / "candidate-build"
            harness = build_root / "test" / "qsp_tools" / "nlft_bench_harness"
            harness.parent.mkdir(parents=True)
            harness.write_text("#!/bin/sh\nexit 0\n")
            harness.chmod(0o755)

            with mock.patch.object(runner, "verify_build_stamp"), mock.patch.object(
                runner, "_verify_dependency_status"
            ):
                context = load_run_context(
                    manifest_path=manifest_path,
                    configuration_id="candidate_openmp_4",
                    implementation_source=method_root,
                    method_source=method_root,
                    harness=harness,
                    build_directory=build_root,
                    baseline_install_prefix=None,
                    build_stamp=stamp,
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
                    build_directory=root / "candidate-build",
                    baseline_install_prefix=None,
                    build_stamp=root / "missing-stamp.json",
                    output=root / "raw.jsonl",
                )


if __name__ == "__main__":
    unittest.main()
