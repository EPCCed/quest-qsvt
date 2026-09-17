from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest import mock

from campaign_test_fixtures import (
    fixture_corpus_contract,
    make_fixture,
    provenance_hash,
    write_compile_contract_index,
)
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
    overlay = source / "benchmarks" / "baseline_overlay" / "CPM.cmake"
    overlay.parent.mkdir(parents=True)
    overlay.write_text("function(CPMAddPackage)\n  message(FATAL_ERROR offline)\nendfunction()\n")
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
    overlay = method_root / "benchmarks" / "baseline_overlay" / "CPM.cmake"
    overlay_hash = hashlib.sha256(overlay.read_bytes()).hexdigest()
    for config in manifest["configurations"]:
        if config["id"] != "baseline":
            config["implementation"]["git_commit"] = commit
        method = config["provenance"]["method"]
        method["harness_source_sha256"] = harness_hash
        method["baseline_adapter_cmake_sha256"] = adapter_hash
        method["baseline_build_overlay"] = {
            "base_commit": runner.contract.BASELINE_COMMIT,
            "patch_path": "benchmarks/baseline_overlay/CPM.cmake",
            "patch_sha256": overlay_hash,
            "allowed_modified_paths": ["cmake/CPM.cmake"],
        }
        config["provenance_sha256"] = provenance_hash(config["provenance"])


class CampaignRunnerTests(unittest.TestCase):
    def setUp(self) -> None:
        self._real_campaign_loader = contract.load_campaign
        self._campaign_loader_patch = mock.patch.object(
            runner.contract,
            "load_campaign",
            side_effect=self._load_fixture_campaign,
        )
        self._manifest_loader_patch = mock.patch.object(
            runner,
            "_load_validated_manifest",
            side_effect=self._load_fixture_manifest,
        )
        self._campaign_loader_patch.start()
        self._manifest_loader_patch.start()

    def tearDown(self) -> None:
        self._manifest_loader_patch.stop()
        self._campaign_loader_patch.stop()

    def _load_fixture_campaign(
        self,
        manifest_path: str | Path,
        results_path: str | Path,
        *,
        allow_partial: bool = False,
        compile_contract_index_path: str | Path | None = None,
    ) -> contract.Campaign:
        manifest_file = Path(manifest_path)
        manifest = json.loads(manifest_file.read_text())
        valid_index = compile_contract_index_path
        expected_build_stamps: dict[str, str] | None = None
        if valid_index is None:
            expected_build_stamps = {
                configuration_id: "b" * 64
                for configuration_id, _, _ in contract.CONFIGURATIONS
            }
            seen: set[str] = set()
            try:
                for line in Path(results_path).read_text().splitlines():
                    row = json.loads(line)
                    configuration_id = row.get("implementation", {}).get("label")
                    if (
                        configuration_id in expected_build_stamps
                        and configuration_id not in seen
                    ):
                        expected_build_stamps[configuration_id] = row.get(
                            "build_stamp_sha256", "b" * 64
                        )
                        seen.add(configuration_id)
            except (AttributeError, json.JSONDecodeError, OSError):
                pass
        return self._real_campaign_loader(
            manifest_file,
            results_path,
            allow_partial=allow_partial,
            compile_contract_index_path=valid_index,
            _expected_corpus=fixture_corpus_contract(manifest),
            _expected_snapshot=manifest["corpus"]["snapshot"],
            _expected_build_stamps=expected_build_stamps,
        )

    @staticmethod
    def _load_fixture_manifest(
        path: str | Path,
    ) -> tuple[Path, dict[str, object]]:
        manifest_file = Path(path).resolve()
        manifest = json.loads(manifest_file.read_text())
        validated = contract._validate_manifest(
            manifest,
            manifest_file,
            expected_corpus=fixture_corpus_contract(manifest),
            expected_snapshot=manifest["corpus"]["snapshot"],
        )
        return manifest_file, validated

    def test_live_host_identity_is_derived_and_must_match_manifest(self) -> None:
        expected = {
            "cpu_model": "Apple M4 Pro",
            "cpu_arch": "arm64",
            "logical_cores": 11,
            "os_name": "macOS",
            "os_version": "26.6.1",
            "kernel_version": "25.6.0",
        }
        inspector = lambda: expected.copy()

        self.assertEqual(runner.verify_live_host(expected, inspector), expected)
        for field, changed_value in {
            "cpu_model": "Apple M3",
            "cpu_arch": "x86_64",
            "logical_cores": 8,
            "os_version": "26.5",
            "kernel_version": "25.5.0",
        }.items():
            with self.subTest(field=field), self.assertRaisesRegex(
                CampaignRunError, "host identity"
            ):
                runner.verify_live_host(
                    expected,
                    lambda field=field, value=changed_value: {
                        **expected,
                        field: value,
                    },
                )

    def test_linux_host_identity_uses_allocation_affinity(self) -> None:
        """Catches reporting node-wide CPUs instead of the allocated CPU set."""
        files = {
            Path("/proc/cpuinfo"): (
                "processor : 0\nmodel name : AMD EPYC 9654\n"
                "processor : 1\nmodel name : AMD EPYC 9654\n"
            ),
            Path("/etc/os-release"): (
                'NAME="Rocky Linux"\nVERSION_ID="9.4"\n'
            ),
        }

        observed = runner.inspect_live_host(
            platform_name="linux",
            text_reader=lambda path: files[path],
            affinity_reader=lambda: {4, 6, 8, 10},
            machine_reader=lambda: "x86_64",
            kernel_release_reader=lambda: "5.14.0-427.el9.x86_64",
        )

        self.assertEqual(
            observed,
            {
                "cpu_model": "AMD EPYC 9654",
                "cpu_arch": "x86_64",
                "logical_cores": 4,
                "os_name": "Rocky Linux",
                "os_version": "9.4",
                "kernel_version": "5.14.0-427.el9.x86_64",
            },
        )
        with self.assertRaisesRegex(CampaignRunError, "affinity"):
            runner.inspect_live_host(
                platform_name="linux",
                text_reader=lambda path: files[path],
                affinity_reader=set,
                machine_reader=lambda: "x86_64",
                kernel_release_reader=lambda: "5.14.0",
            )

    def test_darwin_host_identity_keeps_exact_kernel_interfaces(self) -> None:
        """Catches a Linux portability branch weakening Darwin provenance."""
        outputs = {
            ("/usr/sbin/sysctl", "-n", "machdep.cpu.brand_string"): "Apple M4 Pro",
            ("/usr/sbin/sysctl", "-n", "hw.machine"): "arm64",
            ("/usr/bin/sw_vers", "-productVersion"): "26.6.1",
        }

        observed = runner.inspect_live_host(
            platform_name="darwin",
            command_output=lambda command, _label: outputs[tuple(command)],
            cpu_count_reader=lambda: 11,
            kernel_release_reader=lambda: "25.6.0",
        )

        self.assertEqual(
            observed,
            {
                "cpu_model": "Apple M4 Pro",
                "cpu_arch": "arm64",
                "logical_cores": 11,
                "os_name": "macOS",
                "os_version": "26.6.1",
                "kernel_version": "25.6.0",
            },
        )

    def test_linux_host_identity_accepts_ppc64le_cpu_fields_not_ordinals(self) -> None:
        """Catches treating the lowercase processor ordinal as a CPU model."""
        files = {
            Path("/proc/cpuinfo"): (
                "processor : 0\ncpu : POWER9, altivec supported\nmodel : 2.3\n"
            ),
            Path("/etc/os-release"): 'NAME="Red Hat Enterprise Linux"\nVERSION_ID="9.4"\n',
        }
        observed = runner.inspect_live_host(
            platform_name="linux",
            text_reader=lambda path: files[path],
            affinity_reader=lambda: {0, 2, 4, 6},
            machine_reader=lambda: "ppc64le",
            kernel_release_reader=lambda: "5.14.0-427.el9.ppc64le",
        )
        self.assertEqual(observed["cpu_model"], "POWER9, altivec supported")
        self.assertEqual(observed["cpu_arch"], "ppc64le")
        self.assertEqual(observed["logical_cores"], 4)

    def test_parallel_environment_is_sanitized_and_exact_per_route(self) -> None:
        base = {"PATH": "/usr/bin", "LANG": "C", "UNRELATED": "value"}
        disabled = runner.campaign_environment(base, requested_threads=None)
        self.assertEqual(disabled["OMP_DYNAMIC"], "FALSE")
        self.assertNotIn("OMP_NUM_THREADS", disabled)
        self.assertFalse(any(key.startswith("KMP_") for key in disabled))

        enabled = runner.campaign_environment(base, requested_threads=4)
        self.assertEqual(enabled["OMP_DYNAMIC"], "FALSE")
        self.assertEqual(enabled["OMP_NUM_THREADS"], "4")
        runner.verify_campaign_environment(enabled, requested_threads=4)

        for key in (
            "OMP_SCHEDULE",
            "OMP_PROC_BIND",
            "KMP_AFFINITY",
            "KMP_SETTINGS",
            "GOMP_CPU_AFFINITY",
            "GOMP_SPINCOUNT",
            "LD_PRELOAD",
            "LD_LIBRARY_PATH",
            "LD_PROFILE",
            "DYLD_INSERT_LIBRARIES",
            "DYLD_LIBRARY_PATH",
            "DYLD_FRAMEWORK_PATH",
            "CFLAGS",
            "C_INCLUDE_PATH",
            "CMAKE_PREFIX_PATH",
            "CMAKE_C_COMPILER_LAUNCHER",
            "CMAKE_CXX_COMPILER_LAUNCHER",
            "CMAKE_C_LINKER_LAUNCHER",
            "CMAKE_CXX_LINKER_LAUNCHER",
            "CMAKE_PROJECT_INCLUDE_BEFORE",
            "CCC_OVERRIDE_OPTIONS",
            "CLANG_CONFIG_FILE",
            "GCC_COMPARE_DEBUG",
            "COMPILER_PATH",
            "CXXFLAGS",
            "CPPFLAGS",
            "LDFLAGS",
            "LIBRARY_PATH",
            "PKG_CONFIG_PATH",
            "CPATH",
            "CPLUS_INCLUDE_PATH",
            "SDKROOT",
            "MACOSX_DEPLOYMENT_TARGET",
        ):
            with self.subTest(key=key), self.assertRaisesRegex(
                CampaignRunError, "environment"
            ):
                runner.campaign_environment({**base, key: "injected"}, 4)

        suffixed_nix = "NIX_CFLAGS_COMPILE_arm64_apple_darwin"
        with self.assertRaisesRegex(CampaignRunError, "environment"):
            runner.campaign_environment({**base, suffixed_nix: "-ffast-math"}, 4)
        captured = runner.campaign_environment(
            {**base, suffixed_nix: "-fno-fast-math"},
            4,
            {suffixed_nix: "-fno-fast-math"},
        )
        self.assertEqual(captured[suffixed_nix], "-fno-fast-math")
        with self.assertRaisesRegex(CampaignRunError, "unsupported variable"):
            runner.campaign_environment(base, 4, {"CFLAGS": "-O3"})

        with self.assertRaisesRegex(CampaignRunError, "OMP_NUM_THREADS"):
            runner.verify_campaign_environment(
                {**enabled, "OMP_NUM_THREADS": "8"}, requested_threads=4
            )
        with self.assertRaisesRegex(CampaignRunError, "unexpected.*OMP"):
            runner.verify_campaign_environment(
                {**enabled, "OMP_WAIT_POLICY": "active"}, requested_threads=4
            )

    def test_openmp_runtime_version_is_derived_from_the_linked_library(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            library = root / "Cellar" / "libomp" / "22.1.0" / "lib" / "libomp.dylib"
            library.parent.mkdir(parents=True)
            library.write_bytes(b"runtime")

            observed = runner.inspect_openmp_runtime_identity(library)

            self.assertEqual(observed["name"], "libomp")
            self.assertEqual(observed["version"], "22.1.0")
            self.assertEqual(observed["absolute_path"], str(library.resolve()))
            self.assertEqual(
                observed["sha256"], hashlib.sha256(b"runtime").hexdigest()
            )
            unknown = root / "libomp.dylib"
            unknown.write_bytes(b"runtime")
            with self.assertRaisesRegex(CampaignRunError, "version"):
                runner.inspect_openmp_runtime_identity(unknown)

    def test_linux_openmp_runtime_identity_supports_libgomp_and_libomp(self) -> None:
        """Catches retaining Homebrew path semantics for Linux runtimes."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for filename, name, version in (
                ("libgomp.so.1.0.0", "libgomp", "1.0.0"),
                ("libomp.so.5", "libomp", "5"),
            ):
                with self.subTest(filename=filename):
                    library = root / filename
                    library.write_bytes(filename.encode())
                    observed = runner.inspect_openmp_runtime_identity(
                        library, platform_name="linux"
                    )
                    self.assertEqual(observed["name"], name)
                    self.assertEqual(observed["version"], version)
                    self.assertEqual(
                        observed["absolute_path"], str(library.resolve())
                    )
                    self.assertEqual(
                        observed["sha256"],
                        hashlib.sha256(filename.encode()).hexdigest(),
                    )

            unknown = root / "libiomp5.so"
            unknown.write_bytes(b"runtime")
            with self.assertRaisesRegex(CampaignRunError, "runtime"):
                runner.inspect_openmp_runtime_identity(
                    unknown, platform_name="linux"
                )

    def test_linux_linkage_inspection_resolves_one_openmp_runtime(self) -> None:
        """Catches accepting unresolved or ambiguous ELF OpenMP dependencies."""
        runtime = Path("/usr/lib64/libgomp.so.1")
        completed = subprocess.CompletedProcess(
            ["ldd"],
            0,
            (
                "linux-vdso.so.1 (0x00007fff)\n"
                f"libgomp.so.1 => {runtime} (0x00007f00)\n"
                "libm.so.6 => /usr/lib64/libm.so.6 (0x00007e00)\n"
            ),
            "",
        )
        with mock.patch.object(
            runner.subprocess, "run", return_value=completed
        ) as invoked:
            observed = runner.inspect_openmp_linkage(
                Path("/tmp/harness"), platform_name="linux"
            )
        self.assertEqual(observed, runtime)
        invoked.assert_called_once_with(
            ["ldd", "/tmp/harness"],
            check=True,
            capture_output=True,
            text=True,
        )

        for label, output in {
            "unresolved": "libgomp.so.1 => not found\n",
            "ambiguous": (
                "libgomp.so.1 => /usr/lib64/libgomp.so.1 (0x1)\n"
                "libomp.so.5 => /usr/lib64/libomp.so.5 (0x2)\n"
            ),
        }.items():
            with self.subTest(label=label), mock.patch.object(
                runner.subprocess,
                "run",
                return_value=subprocess.CompletedProcess(
                    ["ldd"], 0, output, ""
                ),
            ), self.assertRaisesRegex(CampaignRunError, label):
                runner.inspect_openmp_linkage(
                    Path("/tmp/harness"), platform_name="linux"
                )

    def test_dependency_provenance_rehashes_every_declared_file(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            first = root / "eigen" / "include" / "Eigen" / "Core"
            second = root / "fmt" / "lib" / "libfmt.a"
            first.parent.mkdir(parents=True)
            second.parent.mkdir(parents=True)
            first.write_text("header\n")
            second.write_text("library\n")
            roots = [
                {"id": "dependency_0", "absolute_path": str((root / "eigen").resolve())},
                {"id": "dependency_1", "absolute_path": str((root / "fmt").resolve())},
            ]
            files = [
                {"root_id": "dependency_0", "path": "include/Eigen/Core", "kind": "header", "sha256": hashlib.sha256(first.read_bytes()).hexdigest()},
                {"root_id": "dependency_1", "path": "lib/libfmt.a", "kind": "library", "sha256": hashlib.sha256(second.read_bytes()).hexdigest()},
            ]
            payload = {"roots": roots, "identity_files": files}
            build = {
                "dependency_provenance": {**payload, "canonical_sha256": runner._canonical_sha256(payload)},
                "dependency_set_sha256": runner._canonical_sha256(payload),
            }
            self.assertEqual(runner.verify_dependency_provenance(build), build["dependency_provenance"])
            second.write_text("mutated\n")
            with self.assertRaisesRegex(CampaignRunError, "dependency provenance"):
                runner.verify_dependency_provenance(build)

    def test_nix_wrapper_records_underlying_compiler_and_support_tree(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            wrapper = root / "wrapper" / "bin" / "clang++"
            support = root / "wrapper" / "nix-support"
            underlying = root / "clang" / "bin" / "clang++"
            wrapper.parent.mkdir(parents=True)
            support.mkdir(parents=True)
            underlying.parent.mkdir(parents=True)
            wrapper.write_text("wrapper\n")
            alias = root / "profile" / "bin" / "c++"
            alias.parent.mkdir(parents=True)
            alias.symlink_to(wrapper)
            underlying.write_text("compiler\n")
            (support / "orig-cc").write_text(str(root / "clang") + "\n")
            (support / "cc-cflags").write_text("-isystem /nix/store/libcxx/include\n")
            resolved, files = runner._compiler_wrapper_inputs(alias)
            self.assertEqual(resolved, underlying.resolve())
            self.assertEqual({path.name for path in files}, {"orig-cc", "cc-cflags"})

    def test_consumed_dependency_inputs_must_all_be_attested(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            header = root / "include" / "known.hpp"
            hidden = root / "include" / "hidden.hpp"
            header.parent.mkdir(parents=True)
            header.write_text("known\n")
            hidden.write_text("hidden\n")
            payload = {
                "roots": [{"id": "dependency_0", "absolute_path": str(root)}],
                "identity_files": [{"root_id": "dependency_0", "path": "include/known.hpp", "kind": "header", "sha256": hashlib.sha256(header.read_bytes()).hexdigest()}],
            }
            build = {
                "dependency_provenance": {**payload, "canonical_sha256": runner._canonical_sha256(payload)},
                "toolchain_provenance": {"environment": {}, "compilers": {}},
            }
            with self.assertRaisesRegex(CampaignRunError, "unattested"):
                runner.verify_dependency_usage_attested(
                    build=build, compilation_inputs=[header, hidden], link_argv=[]
                )

            outside = root.parent / f"{root.name}-outside.hpp"
            outside.write_text("outside\n")
            try:
                with self.assertRaisesRegex(CampaignRunError, "unattested"):
                    runner.verify_dependency_usage_attested(
                        build=build, compilation_inputs=[outside], link_argv=[]
                    )
            finally:
                outside.unlink(missing_ok=True)

    def test_consumed_symlinked_header_matches_its_attested_resolved_file(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            output = root / "out"
            development = root / "dev"
            header = output / "include" / "known.hpp"
            header.parent.mkdir(parents=True)
            header.write_text("known\n")
            development.mkdir()
            (development / "include").symlink_to(header.parent)
            payload = {
                "roots": [{"id": "dependency_0", "absolute_path": str(development)}],
                "identity_files": [{
                    "root_id": "dependency_0", "path": "include/known.hpp", "kind": "header",
                    "sha256": hashlib.sha256(header.read_bytes()).hexdigest(),
                }],
            }
            build = {
                "dependency_provenance": {**payload, "canonical_sha256": runner._canonical_sha256(payload)},
                "toolchain_provenance": {"environment": {}, "compilers": {}},
            }
            self.assertEqual(
                runner.verify_dependency_usage_attested(
                    build=build,
                    compilation_inputs=[development / "include" / "known.hpp"],
                    link_argv=[],
                ),
                [str(header.resolve())],
            )

    def test_linked_library_must_resolve_to_an_attested_file(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            library = root / "lib" / "libexample.so"
            library.parent.mkdir()
            library.write_text("library\n")
            payload = {
                "roots": [{"id": "dependency_0", "absolute_path": str(root)}],
                "identity_files": [{
                    "root_id": "dependency_0", "path": "lib/libexample.so", "kind": "library",
                    "sha256": hashlib.sha256(library.read_bytes()).hexdigest(),
                }],
            }
            build = {
                "dependency_provenance": {**payload, "canonical_sha256": runner._canonical_sha256(payload)},
                "toolchain_provenance": {"environment": {}, "compilers": {}},
            }
            self.assertEqual(
                runner.verify_dependency_usage_attested(
                    build=build,
                    compilation_inputs=[],
                    link_argv=["c++", f"-L{library.parent}", "-lexample"],
                    linked_libraries=[library],
                ),
                [str(library.resolve())],
            )
            hidden = root.parent / f"{root.name}-hidden.so"
            hidden.write_text("hidden\n")
            try:
                with self.assertRaisesRegex(CampaignRunError, "unattested"):
                    runner.verify_dependency_usage_attested(
                        build=build,
                        compilation_inputs=[],
                        link_argv=["c++"],
                        linked_libraries=[hidden],
                    )
            finally:
                hidden.unlink(missing_ok=True)

    def test_canonical_corpus_contract_pins_bytes_metadata_and_ordered_cases(self) -> None:
        document = {
            "schema_version": "0.1.0",
            "campaign_profile": "full",
            "seed": 1337,
            "cases": [{"case_id": item} for item in ("case-a", "case-b")],
        }
        ordered_hash = hashlib.sha256(
            json.dumps(["case-a", "case-b"], separators=(",", ":")).encode()
        ).hexdigest()
        expected = {
            "sha256": "a" * 64,
            "bytes": 123,
            "schema_version": "0.1.0",
            "profile": "full",
            "seed": 1337,
            "case_count": 2,
            "ordered_case_ids_sha256": ordered_hash,
        }

        observed = runner.validate_canonical_corpus_contract(
            document, sha256="a" * 64, byte_count=123, expected=expected
        )

        self.assertEqual(observed, expected)
        for field, value in {
            "sha256": "b" * 64,
            "byte_count": 124,
        }.items():
            kwargs = {"sha256": "a" * 64, "byte_count": 123}
            kwargs[field] = value
            with self.subTest(field=field), self.assertRaisesRegex(
                CampaignRunError, "canonical corpus"
            ):
                runner.validate_canonical_corpus_contract(
                    document, expected=expected, **kwargs
                )

        reordered = {**document, "cases": list(reversed(document["cases"]))}
        with self.assertRaisesRegex(CampaignRunError, "ordered case"):
            runner.validate_canonical_corpus_contract(
                reordered, sha256="a" * 64, byte_count=123, expected=expected
            )

    def test_qsvt_paper_snapshot_binds_head_tracked_references_and_untracked_corpus(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            repository = Path(tmp) / "qsvt-paper"
            data = repository / "data" / "benchmarks" / "nlft" / "snapshot"
            data.mkdir(parents=True)
            cpp = data / "cpp_results.jsonl"
            python = data / "python_results.jsonl"
            corpus = data / "corpus_full.json"
            cpp.write_text('{"cpp":1}\n')
            python.write_text('{"python":1}\n')
            _git(repository, "init", "-q")
            _git(repository, "config", "user.email", "campaign@example.invalid")
            _git(repository, "config", "user.name", "Campaign Test")
            _git(
                repository,
                "add",
                str(cpp.relative_to(repository)),
                str(python.relative_to(repository)),
            )
            _git(
                repository,
                "-c",
                "commit.gpgsign=false",
                "commit",
                "-qm",
                "references",
            )
            commit = _git(repository, "rev-parse", "HEAD")
            corpus.write_text('{"corpus":true}\n')
            snapshot = runner.inspect_qsvt_paper_snapshot(
                repository,
                corpus_path=corpus,
                expected_commit=commit,
                tracked_reference_paths=[cpp, python],
            )

            self.assertEqual(snapshot["git_commit"], commit)
            self.assertTrue(snapshot["repository_dirty"])
            self.assertFalse(snapshot["input_files_dirty"])
            self.assertEqual(snapshot["access_mode"], "read_only")
            self.assertEqual(
                [item["path"] for item in snapshot["tracked_reference_files"]],
                [str(cpp.relative_to(repository)), str(python.relative_to(repository))],
            )
            self.assertEqual(snapshot["untracked_corpus"]["bytes"], corpus.stat().st_size)
            self.assertEqual(
                [item["path"] for item in snapshot["repository_status"]],
                [str(corpus.relative_to(repository))],
            )

            cpp.write_text("changed\n")
            with self.assertRaisesRegex(CampaignRunError, "tracked reference"):
                runner.inspect_qsvt_paper_snapshot(
                    repository,
                    corpus_path=corpus,
                    expected_commit=commit,
                    tracked_reference_paths=[cpp, python],
                )
            cpp.write_text('{"cpp":1}\n')
            agents = repository / "AGENTS.md"
            agents.write_text("unrelated untracked file\n")
            with self.assertRaisesRegex(CampaignRunError, "unexpected.*dirty"):
                runner.inspect_qsvt_paper_snapshot(
                    repository,
                    corpus_path=corpus,
                    expected_commit=commit,
                    tracked_reference_paths=[cpp, python],
                )
            agents.unlink()
            unexpected = repository / "unexpected.txt"
            unexpected.write_text("unexpected\n")
            with self.assertRaisesRegex(CampaignRunError, "unexpected.*dirty"):
                runner.inspect_qsvt_paper_snapshot(
                    repository,
                    corpus_path=corpus,
                    expected_commit=commit,
                    tracked_reference_paths=[cpp, python],
                )
            unexpected.unlink()
            with self.assertRaisesRegex(CampaignRunError, "commit"):
                runner.inspect_qsvt_paper_snapshot(
                    repository,
                    corpus_path=corpus,
                    expected_commit="f" * 40,
                    tracked_reference_paths=[cpp, python],
                )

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
            "-o",
            "harness.o",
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
                "-o",
                "harness.o",
            ],
            expected_release_flags=["-O3", "-DNDEBUG"],
            expected_compiler=Path("/exact/clang++"),
            openmp_enabled=True,
        )
        self.assertEqual(apple["openmp_flags"], ["-Xpreprocessor", "-fopenmp"])

        libgomp = runner.validate_compile_argv(
            [
                "/exact/clang++",
                "-O3",
                "-fopenmp=libgomp",
                "-DNDEBUG",
                "-c",
                "harness.cpp",
                "-o",
                "harness.o",
            ],
            expected_release_flags=["-O3", "-DNDEBUG"],
            expected_compiler=Path("/exact/clang++"),
            openmp_enabled=True,
        )
        self.assertEqual(libgomp["openmp_flags"], ["-fopenmp=libgomp"])

    def test_compile_contract_records_definitions_includes_and_forced_inputs(self) -> None:
        argv = [
            "/exact/clang++",
            "-DORDERED_FIRST=1",
            "-D",
            "ORDERED_SECOND=2",
            "-I/source/include",
            "-I",
            "/dependency/include",
            "-isystem",
            "/system/include",
            "-include",
            "/source/forced.hpp",
            "-O3",
            "-DNDEBUG",
            "-std=c++23",
            "-c",
            "/source/nlft_bench_harness.cpp",
            "-o",
            "/build/harness.o",
        ]

        observed = runner.validate_compile_argv(
            argv,
            expected_release_flags=["-O3", "-DNDEBUG", "-std=c++23"],
            expected_compiler=Path("/exact/clang++"),
            openmp_enabled=False,
        )

        self.assertEqual(
            observed["definitions"],
            ["ORDERED_FIRST=1", "ORDERED_SECOND=2", "NDEBUG"],
        )
        self.assertEqual(
            observed["include_search"],
            [
                ["-I", "/source/include"],
                ["-I", "/dependency/include"],
                ["-isystem", "/system/include"],
            ],
        )
        self.assertEqual(
            observed["forced_inputs"], [["-include", "/source/forced.hpp"]]
        )
        self.assertEqual(
            observed["operation"],
            {
                "input": "/source/nlft_bench_harness.cpp",
                "output": "/build/harness.o",
            },
        )

    def test_compile_contract_rejects_unknown_or_opaque_arguments(self) -> None:
        common = [
            "/exact/clang++",
            "-O3",
            "-DNDEBUG",
            "-std=c++23",
            "-c",
            "/source/nlft_bench_harness.cpp",
            "-o",
            "/build/harness.o",
        ]
        for label, extra in {
            "unknown option": ["-Qunused-arguments"],
            "unknown paired option": ["--config", "/tmp/other.cfg"],
            "opaque response": ["@/tmp/flags.rsp"],
            "unexpected positional": ["other.cpp"],
        }.items():
            with self.subTest(label=label), self.assertRaises(CampaignRunError):
                runner.validate_compile_argv(
                    [*common[:-4], *extra, *common[-4:]],
                    expected_release_flags=["-O3", "-DNDEBUG", "-std=c++23"],
                    expected_compiler=Path("/exact/clang++"),
                    openmp_enabled=False,
                )

    def test_compile_contracts_match_across_all_routes_after_narrow_normalization(self) -> None:
        configuration_ids = [item[0] for item in contract.CONFIGURATIONS]
        common = {
            "contract_version": "0.2.0",
            "semantic_flags": ["-O3", "-DNDEBUG", "-std=c++23"],
            "effective_release_flags": ["-O3", "-DNDEBUG", "-std=c++23"],
            "definitions": ["COMMON=1", "NDEBUG"],
            "include_search": [
                ["-I", "<HARNESS>"],
                ["-I", "<QUEST_QSVT_HEADERS>"],
                ["-isystem", "<DEPENDENCIES>/include"],
            ],
            "forced_inputs": [["-include", "<HARNESS>/forced.hpp"]],
            "diagnostics": ["-Wall", "-Wextra"],
            "dependency_options": [],
            "operation": {
                "input": "<HARNESS>/nlft_bench_harness.cpp",
                "output": "<OBJECT>",
            },
        }
        stamps = {
            config_id: {
                "configuration_id": config_id,
                "compile": {"normalized_contract": json.loads(json.dumps(common))},
                "link": {
                    "openmp_runtime": (
                        None
                        if config_id in {"baseline", "candidate_openmp_off"}
                        else {
                            "name": "libomp",
                            "version": "22.1.0",
                            "absolute_path": "/opt/openmp/lib/libomp.so.5",
                            "sha256": "a" * 64,
                        }
                    ),
                    "normalized_contract": {
                        "driver": "c++",
                        "semantic_flags": [],
                        "libraries": ["<QUEST_QSVT_LIBRARIES>", "<DEPENDENCIES>"],
                        "output": "<EXECUTABLE>",
                    }
                },
            }
            for config_id in configuration_ids
        }

        digest = runner.compare_compile_contracts(
            stamps, expected_configuration_ids=configuration_ids
        )
        self.assertRegex(digest, r"[0-9a-f]{64}\Z")

        mutations = {
            "definition": ("definitions", ["COMMON=2", "NDEBUG"]),
            "definition order": ("definitions", ["NDEBUG", "COMMON=1"]),
            "include order": (
                "include_search",
                [
                    ["-I", "<QUEST_QSVT_HEADERS>"],
                    ["-I", "<HARNESS>"],
                    ["-isystem", "<DEPENDENCIES>/include"],
                ],
            ),
            "forced include": (
                "forced_inputs",
                [["-include", "<HARNESS>/different.hpp"]],
            ),
        }
        for label, (field, value) in mutations.items():
            with self.subTest(label=label):
                changed = json.loads(json.dumps(stamps))
                changed["candidate_openmp_4"]["compile"]["normalized_contract"][
                    field
                ] = value
                with self.assertRaisesRegex(CampaignRunError, "compile contract"):
                    runner.compare_compile_contracts(
                        changed, expected_configuration_ids=configuration_ids
                    )

        changed = json.loads(json.dumps(stamps))
        changed["candidate_openmp_8"]["link"]["normalized_contract"]["libraries"] = [
            "<QUEST_QSVT_LIBRARIES>",
            "-lunexpected",
        ]
        with self.assertRaisesRegex(CampaignRunError, "link contract"):
            runner.compare_compile_contracts(
                changed, expected_configuration_ids=configuration_ids
            )

        changed = json.loads(json.dumps(stamps))
        changed["candidate_openmp_8"]["link"]["openmp_runtime"][
            "absolute_path"
        ] = "/different/lib/libomp.so.5"
        changed["candidate_openmp_8"]["link"]["openmp_runtime"]["sha256"] = "b" * 64
        with self.assertRaisesRegex(CampaignRunError, "OpenMP runtime"):
            runner.compare_compile_contracts(
                changed, expected_configuration_ids=configuration_ids
            )

        missing = json.loads(json.dumps(stamps))
        del missing["candidate_openmp_11"]
        with self.assertRaisesRegex(CampaignRunError, "configuration set"):
            runner.compare_compile_contracts(
                missing, expected_configuration_ids=configuration_ids
            )

    def test_compile_contract_normalization_allows_only_declared_build_differences(self) -> None:
        dependency_temporary = tempfile.TemporaryDirectory()
        self.addCleanup(dependency_temporary.cleanup)
        dependencies = Path(dependency_temporary.name) / "dependencies"
        autodiff_header = (
            dependencies
            / "autodiff/include/autodiff/forward/dual.hpp"
        )
        autodiff_header.parent.mkdir(parents=True)
        autodiff_header.write_text("external autodiff\n")
        baseline_build = Path(dependency_temporary.name) / "baseline-build"
        candidate_build = Path(dependency_temporary.name) / "candidate-build"
        for build in (baseline_build, candidate_build):
            proxy = build / "nlft_bench_external_autodiff_include"
            proxy.mkdir(parents=True)
            (proxy / "autodiff").symlink_to(
                dependencies / "autodiff/include/autodiff",
                target_is_directory=True,
            )

        def record(argv: list[str], *, openmp: bool) -> dict[str, object]:
            return runner.validate_compile_argv(
                argv,
                expected_release_flags=["-O3", "-DNDEBUG", "-std=c++23"],
                expected_compiler=Path("/exact/clang++"),
                openmp_enabled=openmp,
            )

        baseline_project_includes = [
            "-I/method",
            "-isystem/install/include/quest_qsvt",
            "-isystem/install/include/quest_qsvt/third_party",
            "-isystem/install/include/quest_qsvt/utilities",
            "-isystem/install/include/quest_qsvt/qsp_tools",
            "-isystem/install/include/quest_qsvt/intervals",
            "-isystem/install/include/quest_qsvt/qsvt_tools",
            "-isystem/install/include",
        ]
        candidate_project_includes = [
            "-I/candidate/test/qsp_tools",
            f"-I{candidate_build / 'configured_files/include'}",
            "-I/candidate/src/utils/include",
            "-I/candidate/src/qsp_tools/solvers/include",
            "-I/candidate/src/qsp_tools/utils/include",
            f"-I{candidate_build / 'src/qsp_tools/utils/include'}",
            "-I/candidate/src/intervals/include",
            "-I/candidate/src/qsp_tools/conventions/include",
            "-I/candidate/src/qsvt_tools/include",
        ]
        baseline = record(
            [
                "/exact/clang++",
                "-DCOMMON=1",
                "-DQUEST_QSVT_BENCH_API_0_3=1",
                "-DQUEST_QSVT_BENCH_EXTERNAL_AUTODIFF_OVERRIDE=1",
                f'-DQUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256={"a" * 64}',
                *baseline_project_includes[:1],
                "-isystem",
                str(dependencies / "include"),
                "-isystem",
                str(dependencies / "include/eigen3"),
                *baseline_project_includes[1:],
                f"-I{baseline_build / 'nlft_bench_external_autodiff_include'}",
                "-include",
                "/method/forced.hpp",
                "-O3",
                "-DNDEBUG",
                "-std=c++23",
                "-Wall",
                "-c",
                "/method/nlft_bench_harness.cpp",
                "-o",
                str(baseline_build / "harness.o"),
            ],
            openmp=False,
        )
        candidate = record(
            [
                "/exact/clang++",
                "-DCOMMON=1",
                "-DQUEST_QSVT_BENCH_EXTERNAL_AUTODIFF_OVERRIDE=1",
                f'-DQUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256={"b" * 64}',
                *candidate_project_includes,
                "-isystem",
                str(dependencies / "include"),
                "-isystem",
                str(dependencies / "include/eigen3"),
                f"-I{candidate_build / 'nlft_bench_external_autodiff_include'}",
                "-include",
                "/candidate/test/qsp_tools/forced.hpp",
                "-O3",
                "-DNDEBUG",
                "-std=c++23",
                "-Wall",
                "-fopenmp=libomp",
                "-c",
                "/candidate/test/qsp_tools/nlft_bench_harness.cpp",
                "-o",
                str(candidate_build / "harness.o"),
            ],
            openmp=True,
        )

        baseline_normalized = runner.normalize_compile_contract(
            baseline,
            configuration_id="baseline",
            expected_build_identity="a" * 64,
            roots={
                "harness": Path("/method"),
                "source": Path("/baseline/source"),
                "build": baseline_build,
                "install": Path("/install"),
                "dependencies": dependencies,
            },
        )
        candidate_normalized = runner.normalize_compile_contract(
            candidate,
            configuration_id="candidate_openmp_4",
            expected_build_identity="b" * 64,
            roots={
                "harness": Path("/candidate/test/qsp_tools"),
                "source": Path("/candidate"),
                "build": candidate_build,
                "install": Path("/candidate/install"),
                "dependencies": dependencies,
            },
        )

        self.assertEqual(baseline_normalized, candidate_normalized)
        self.assertNotIn("QUEST_QSVT_BENCH_API_0_3", json.dumps(baseline_normalized))
        self.assertNotIn("a" * 64, json.dumps(baseline_normalized))
        self.assertEqual(
            baseline_normalized["include_search"],
            [
                ["-I", "<QUEST_QSVT_HEADERS>"],
                ["-isystem", "<DEPENDENCIES>/include"],
                ["-isystem", "<DEPENDENCIES>/include/eigen3"],
                [
                    "-I_AUTODIFF_PROXY",
                    "<DEPENDENCIES>/autodiff/include/autodiff",
                ],
            ],
        )

        unrelated_first = json.loads(json.dumps(candidate))
        unrelated_first["include_search"].insert(
            0, ["-I", str(dependencies / "unrelated/include")]
        )
        unrelated_normalized = runner.normalize_compile_contract(
            unrelated_first,
            configuration_id="candidate_openmp_4",
            expected_build_identity="b" * 64,
            roots={
                "harness": Path("/candidate/test/qsp_tools"),
                "source": Path("/candidate"),
                "build": candidate_build,
                "install": Path("/candidate/install"),
                "dependencies": dependencies,
            },
        )
        self.assertIn(
            ["-I", "<DEPENDENCIES>/unrelated/include"],
            unrelated_normalized["include_search"],
        )
        self.assertNotEqual(baseline_normalized, unrelated_normalized)

        missing_autodiff = json.loads(json.dumps(candidate))
        missing_autodiff["include_search"][-1] = [
            "-I", str(dependencies / "unrelated/include")
        ]
        with self.assertRaisesRegex(CampaignRunError, "autodiff"):
            runner.normalize_compile_contract(
                missing_autodiff,
                configuration_id="candidate_openmp_4",
                expected_build_identity="b" * 64,
                roots={
                    "harness": Path("/candidate/test/qsp_tools"),
                    "source": Path("/candidate"),
                    "build": candidate_build,
                    "install": Path("/candidate/install"),
                    "dependencies": dependencies,
                },
            )

        changed = json.loads(json.dumps(candidate))
        changed["definitions"].append("QUEST_QSVT_UNDECLARED_DIFFERENCE=1")
        self.assertNotEqual(
            baseline_normalized,
            runner.normalize_compile_contract(
                changed,
                configuration_id="candidate_openmp_4",
                expected_build_identity="b" * 64,
                roots={
                    "harness": Path("/candidate/test/qsp_tools"),
                    "source": Path("/candidate"),
                    "build": candidate_build,
                    "install": Path("/candidate/install"),
                    "dependencies": dependencies,
                },
            ),
        )

        roots = {
            "harness": Path("/candidate/test/qsp_tools"),
            "source": Path("/candidate"),
            "build": candidate_build,
            "install": Path("/candidate/install"),
            "dependencies": dependencies,
        }
        for label, mutate in {
            "extra": lambda values: [*values, ["-I", "/candidate/private"]],
            "missing": lambda values: values[1:],
            "reordered": lambda values: [values[1], values[0], *values[2:]],
            "changed kind": lambda values: [
                ["-isystem", values[0][1]], *values[1:]
            ],
        }.items():
            with self.subTest(project_include_mutation=label):
                changed = json.loads(json.dumps(candidate))
                changed["include_search"] = mutate(changed["include_search"])
                with self.assertRaisesRegex(CampaignRunError, "include layout"):
                    runner.normalize_compile_contract(
                        changed,
                        configuration_id="candidate_openmp_4",
                        expected_build_identity="b" * 64,
                        roots=roots,
                    )

        baseline_roots = {
            "harness": Path("/method"),
            "source": Path("/baseline/source"),
            "build": baseline_build,
            "install": Path("/install"),
            "dependencies": dependencies,
        }
        for label, mutate in {
            "qsp moved across dependency": lambda values: [
                values[0],
                values[1],
                values[6],
                *values[2:6],
                *values[7:],
            ],
        }.items():
            with self.subTest(baseline_layout_mutation=label):
                changed = json.loads(json.dumps(baseline))
                changed["include_search"] = mutate(changed["include_search"])
                with self.assertRaisesRegex(CampaignRunError, "include layout"):
                    runner.normalize_compile_contract(
                        changed,
                        configuration_id="baseline",
                        expected_build_identity="a" * 64,
                        roots=baseline_roots,
                    )

        hdf_polluted = json.loads(json.dumps(candidate))
        hdf_polluted["definitions"].append("H5_BUILT_AS_STATIC_LIB")
        with self.assertRaisesRegex(CampaignRunError, "HDF5"):
            runner.normalize_compile_contract(
                hdf_polluted,
                configuration_id="candidate_openmp_4",
                expected_build_identity="b" * 64,
                roots=roots,
            )

    def test_autodiff_proxy_must_be_real_build_owned_and_exact(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            dependency = root / "dependency"
            autodiff = dependency / "include/autodiff"
            header = autodiff / "forward/dual.hpp"
            header.parent.mkdir(parents=True)
            header.write_text("external autodiff\n")
            build = root / "build"
            build.mkdir()
            outside = root / "outside" / "nlft_bench_external_autodiff_include"
            outside.mkdir(parents=True)
            (outside / "autodiff").symlink_to(
                autodiff, target_is_directory=True
            )
            roots = {
                "harness": root / "harness",
                "source": root / "source",
                "build": build,
                "install": root / "install",
                "dependency_0": dependency,
            }

            with self.assertRaisesRegex(CampaignRunError, "outside the build"):
                runner._external_autodiff_proxy_identity(outside, roots)

            proxy = build / "nlft_bench_external_autodiff_include"
            proxy.symlink_to(outside, target_is_directory=True)
            with self.assertRaisesRegex(CampaignRunError, "proxy is missing"):
                runner._external_autodiff_proxy_identity(proxy, roots)
            proxy.unlink()
            proxy.mkdir()
            (proxy / "autodiff").symlink_to(autodiff, target_is_directory=True)
            (proxy / "extra").write_text("forbidden\n")
            with self.assertRaisesRegex(CampaignRunError, "inventory"):
                runner._external_autodiff_proxy_identity(proxy, roots)
            (proxy / "extra").unlink()

            different = dependency / "include/different_autodiff"
            different_header = different / "forward/dual.hpp"
            different_header.parent.mkdir(parents=True)
            different_header.write_text("different implementation\n")
            (proxy / "autodiff").unlink()
            (proxy / "autodiff").symlink_to(different, target_is_directory=True)
            self.assertEqual(
                runner._external_autodiff_proxy_identity(proxy, roots),
                "<DEPENDENCY_0>/include/different_autodiff",
            )

    def test_compile_database_expands_only_empty_in_tree_cmake_module_response(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            build = Path(tmp).resolve()
            response = build / "CMakeFiles" / "harness.cpp.o.modmap"
            response.parent.mkdir()
            response.write_bytes(b"")
            command = [
                "/exact/clang++",
                "-O3",
                f"@{response.relative_to(build)}",
                "-c",
                "/source/nlft_bench_harness.cpp",
                "-o",
                "CMakeFiles/harness.o",
            ]
            database = [
                {
                    "directory": str(build),
                    "file": "/source/nlft_bench_harness.cpp",
                    "arguments": command,
                }
            ]
            (build / "compile_commands.json").write_text(json.dumps(database))

            argv, responses = runner._harness_compile_argv(build)

            self.assertNotIn(f"@{response.relative_to(build)}", argv)
            self.assertEqual(
                responses,
                [
                    {
                        "path": "CMakeFiles/harness.cpp.o.modmap",
                        "sha256": hashlib.sha256(b"").hexdigest(),
                        "bytes": 0,
                    }
                ],
            )

            response.write_text("-ffast-math\n")
            with self.assertRaisesRegex(CampaignRunError, "non-empty"):
                runner._harness_compile_argv(build)

            response.write_bytes(b"")
            outside = build.parent / "outside.modmap"
            outside.write_bytes(b"")
            database[0]["arguments"] = [*command[:2], f"@{outside}", *command[3:]]
            (build / "compile_commands.json").write_text(json.dumps(database))
            with self.assertRaisesRegex(CampaignRunError, "outside build"):
                runner._harness_compile_argv(build)

    def test_link_contract_is_complete_and_rejects_unknown_driver_arguments(self) -> None:
        roots = {
            "harness": Path("/candidate/test/qsp_tools"),
            "source": Path("/candidate"),
            "build": Path("/candidate/build"),
            "install": Path("/candidate/install"),
            "dependencies": Path("/deps"),
        }
        argv = [
            "/exact/clang++",
            "-O3",
            "-DNDEBUG",
            "-arch",
            "arm64",
            "-Wl,-search_paths_first",
            "/candidate/build/CMakeFiles/harness.o",
            "-o",
            "/candidate/build/nlft_bench_harness",
            "/candidate/build/lib/libqsp_solver.a",
            "/candidate/build/lib/libqsp_utils.a",
            "/deps/arm64-osx/lib/libfmt.a",
            "-framework",
            "Accelerate",
        ]

        observed = runner.normalize_link_contract(
            argv,
            expected_compiler=Path("/exact/clang++"),
            roots=roots,
            expected_object=Path("/candidate/build/CMakeFiles/harness.o"),
        )

        self.assertEqual(observed["output"], "<EXECUTABLE>")
        self.assertEqual(observed["objects"], ["<HARNESS_OBJECT>"])
        self.assertEqual(
            observed["libraries"],
            [
                "<QUEST_QSVT_LIBRARY>/libqsp_solver.a",
                "<QUEST_QSVT_LIBRARY>/libqsp_utils.a",
                "<DEPENDENCY_LIBRARY>/arm64-osx/lib/libfmt.a",
                "-framework",
                "Accelerate",
            ],
        )
        self.assertEqual(
            observed["semantic_flags"],
            ["-O3", "-DNDEBUG", "-arch", "arm64", "-Wl,-search_paths_first"],
        )

        for definition in (["-UNDEBUG"], ["-D", "NDEBUG"], ["-U", "NDEBUG"]):
            with self.subTest(link_definition=definition):
                changed = [*argv[:2], *definition, *argv[3:]]
                accepted = runner.normalize_link_contract(
                    changed,
                    expected_compiler=Path("/exact/clang++"),
                    roots=roots,
                    expected_object=Path("/candidate/build/CMakeFiles/harness.o"),
                )
                self.assertEqual(
                    accepted["semantic_flags"][: 1 + len(definition)],
                    ["-O3", *definition],
                )

        for definition in (["-DOTHER"], ["-UOTHER"], ["-D", "OTHER"]):
            with self.subTest(rejected_link_definition=definition):
                changed = [*argv[:2], *definition, *argv[3:]]
                with self.assertRaisesRegex(CampaignRunError, "unclassified link"):
                    runner.normalize_link_contract(
                        changed,
                        expected_compiler=Path("/exact/clang++"),
                        roots=roots,
                        expected_object=Path("/candidate/build/CMakeFiles/harness.o"),
                    )

        with self.assertRaisesRegex(CampaignRunError, "aggregate qsp_tools"):
            runner.normalize_link_contract(
                [*argv[:-2], "/candidate/build/lib/libqsp_tools.a", *argv[-2:]],
                expected_compiler=Path("/exact/clang++"),
                roots=roots,
                expected_object=Path("/candidate/build/CMakeFiles/harness.o"),
            )

        with self.assertRaisesRegex(CampaignRunError, "unclassified link option"):
            runner.normalize_link_contract(
                [*argv[:-2], "--mystery-link-mode", *argv[-2:]],
                expected_compiler=Path("/exact/clang++"),
                roots=roots,
                expected_object=Path("/candidate/build/CMakeFiles/harness.o"),
            )

        for label, changed in {
            "replacement": [
                *argv[:6],
                "/candidate/build/CMakeFiles/different.o",
                *argv[7:],
            ],
            "additional": [
                *argv[:6],
                "/candidate/build/CMakeFiles/additional.o",
                *argv[6:],
            ],
        }.items():
            with self.subTest(link_object_mutation=label):
                with self.assertRaisesRegex(CampaignRunError, "harness object"):
                    runner.normalize_link_contract(
                        changed,
                        expected_compiler=Path("/exact/clang++"),
                        roots=roots,
                        expected_object=Path(
                            "/candidate/build/CMakeFiles/harness.o"
                        ),
                    )

    def test_link_command_is_discovered_from_the_exact_ninja_target(self) -> None:
        build = Path("/campaign/build")
        executable = build / "test/qsp_tools/nlft_bench_harness"
        output = (
            "/exact/clang++ -O3 -c /source/other.cpp -o other.o\n"
            ": && /exact/clang++ -O3 object.o -o "
            "test/qsp_tools/nlft_bench_harness /deps/libfmt.a && :\n"
        )
        completed = subprocess.CompletedProcess([], 0, output, "")
        with mock.patch.object(
            runner.subprocess, "run", return_value=completed
        ) as invoked:
            argv = runner.inspect_harness_link_argv(build, executable)

        invoked.assert_called_once_with(
            ["ninja", "-C", str(build), "-t", "commands", "nlft_bench_harness"],
            check=True,
            capture_output=True,
            text=True,
        )
        self.assertEqual(
            argv,
            [
                "/exact/clang++",
                "-O3",
                "object.o",
                "-o",
                "test/qsp_tools/nlft_bench_harness",
                "/deps/libfmt.a",
            ],
        )

        ambiguous = subprocess.CompletedProcess([], 0, output + output, "")
        with mock.patch.object(runner.subprocess, "run", return_value=ambiguous):
            with self.assertRaisesRegex(CampaignRunError, "exactly one"):
                runner.inspect_harness_link_argv(build, executable)

    def test_ninja_dependency_lookup_uses_build_relative_object_and_paths(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            build = Path(tmp).resolve()
            object_path = build / "test/qsp_tools/CMakeFiles/harness.dir/harness.cpp.o"
            output = (
                "test/qsp_tools/CMakeFiles/harness.dir/harness.cpp.o: #deps 2, deps mtime 1\n"
                "    /dependencies/include/external.hpp\n"
                "    generated/header.hpp\n"
            )
            with mock.patch.object(
                runner.subprocess,
                "run",
                return_value=subprocess.CompletedProcess([], 0, output, ""),
            ) as invoked:
                paths = runner.inspect_compilation_dependency_inputs(build, object_path)
            invoked.assert_called_once_with(
                [
                    "ninja", "-C", str(build), "-t", "deps",
                    "test/qsp_tools/CMakeFiles/harness.dir/harness.cpp.o",
                ],
                check=True,
                capture_output=True,
                text=True,
            )
            self.assertEqual(
                paths,
                [
                    Path("/dependencies/include/external.hpp"),
                    (build / "generated/header.hpp").resolve(),
                ],
            )

    def test_linux_openmp_link_contributions_normalize_without_hiding_drift(self) -> None:
        """Catches treating libgomp/libomp route-only flags as algorithmic drift."""
        roots = {
            "harness": Path("/campaign/method"),
            "source": Path("/campaign/source"),
            "build": Path("/campaign/build"),
            "install": Path("/campaign/install"),
            "dependencies": Path("/campaign/dependencies"),
        }
        compiler = Path("/exact/clang++")
        object_file = Path("/campaign/build/CMakeFiles/harness.o")
        common = [
            str(compiler),
            "-O3",
            str(object_file),
            "/campaign/build/lib/libqsp_solver.a",
            "-o",
            "/campaign/build/nlft_bench_harness",
        ]

        baseline = runner.normalize_link_contract(
            common,
            expected_compiler=compiler,
            roots=roots,
            expected_object=object_file,
        )
        libomp = runner.normalize_link_contract(
            [*common[:2], "-fopenmp=libomp", "-lomp", *common[2:]],
            expected_compiler=compiler,
            roots=roots,
            expected_object=object_file,
            openmp_runtime=Path("/campaign/dependencies/lib/libomp.so.5"),
        )
        libgomp = runner.normalize_link_contract(
            [*common[:2], "-fopenmp", "-pthread", "-lgomp", *common[2:]],
            expected_compiler=compiler,
            roots=roots,
            expected_object=object_file,
            openmp_runtime=Path("/campaign/dependencies/lib/libgomp.so.1"),
        )
        explicit_libgomp = runner.normalize_link_contract(
            [*common[:2], "-fopenmp=libgomp", "-lgomp", *common[2:]],
            expected_compiler=compiler,
            roots=roots,
            expected_object=object_file,
            openmp_runtime=Path("/campaign/dependencies/lib/libgomp.so.1"),
        )
        versioned_runtime = Path(
            "/campaign/dependencies/lib/libgomp.so.1.0.0"
        )
        exact_versioned = runner.normalize_link_contract(
            [*common[:2], str(versioned_runtime), *common[2:]],
            expected_compiler=compiler,
            roots=roots,
            expected_object=object_file,
            openmp_runtime=versioned_runtime,
        )
        runtime = Path("/campaign/dependencies/lib/libomp.so.5")
        runtime_directory = runtime.parent
        runtime_search_forms = (
            [f"-L{runtime_directory}"],
            ["-L", str(runtime_directory)],
            [f"-Wl,-rpath,{runtime_directory}"],
            ["-Xlinker", "-rpath", "-Xlinker", str(runtime_directory)],
        )

        self.assertEqual(libomp, baseline)
        self.assertEqual(libgomp, baseline)
        self.assertEqual(explicit_libgomp, baseline)
        self.assertEqual(exact_versioned, baseline)
        for search_form in runtime_search_forms:
            with self.subTest(openmp_runtime_search=search_form):
                observed = runner.normalize_link_contract(
                    [
                        *common[:2],
                        "-fopenmp=libomp",
                        "-lomp",
                        *search_form,
                        *common[2:],
                    ],
                    expected_compiler=compiler,
                    roots=roots,
                    expected_object=object_file,
                    openmp_runtime=runtime,
                )
                self.assertEqual(observed, baseline)
        wrong_directory = Path("/campaign/dependencies/unrelated")
        for search_form in (
            [f"-L{wrong_directory}"],
            ["-L", str(wrong_directory)],
            [f"-Wl,-rpath,{wrong_directory}"],
            ["-Xlinker", "-rpath", "-Xlinker", str(wrong_directory)],
            [f"-Wl,-rpath,{runtime_directory}:"],
            ["-Xlinker", "-rpath", "-Xlinker", f"{runtime_directory}:"],
        ):
            with self.subTest(unrelated_runtime_search=search_form):
                observed = runner.normalize_link_contract(
                    [
                        *common[:2],
                        "-fopenmp=libomp",
                        "-lomp",
                        *search_form,
                        *common[2:],
                    ],
                    expected_compiler=compiler,
                    roots=roots,
                    expected_object=object_file,
                    openmp_runtime=runtime,
                )
                self.assertNotEqual(observed, baseline)
        with self.assertRaisesRegex(CampaignRunError, "OpenMP link"):
            runner.normalize_link_contract(
                [*common[:2], "-pthread", *common[2:]],
                expected_compiler=compiler,
                roots=roots,
                expected_object=object_file,
                openmp_runtime=Path(
                    "/campaign/dependencies/lib/libgomp.so.1"
                ),
            )
        with self.assertRaisesRegex(CampaignRunError, "OpenMP link"):
            runner.normalize_link_contract(
                [*common[:2], "-lgomp", *common[2:]],
                expected_compiler=compiler,
                roots=roots,
                expected_object=object_file,
                openmp_runtime=Path(
                    "/campaign/dependencies/lib/libomp.so.5"
                ),
            )
        changed = runner.normalize_link_contract(
            [*common[:2], "-lunrelated", *common[2:]],
            expected_compiler=compiler,
            roots=roots,
            expected_object=object_file,
        )
        self.assertNotEqual(changed, baseline)

        common_compile = {"contract_version": "test"}
        stamps = {
            configuration_id: {
                "configuration_id": configuration_id,
                "compile": {"normalized_contract": common_compile},
                "link": {
                    "openmp_runtime": (
                        None
                        if configuration_id in {"baseline", "candidate_openmp_off"}
                        else {
                            "name": "libgomp",
                            "version": "1.0.0",
                            "absolute_path": "/opt/openmp/lib/libgomp.so.1.0.0",
                            "sha256": "a" * 64,
                        }
                    ),
                    "normalized_contract": (
                        baseline
                        if configuration_id in {"baseline", "candidate_openmp_off"}
                        else libgomp
                    )
                },
            }
            for configuration_id, _, _ in contract.CONFIGURATIONS
        }
        configuration_ids = [item[0] for item in contract.CONFIGURATIONS]
        self.assertRegex(
            runner.compare_compile_contracts(
                stamps, expected_configuration_ids=configuration_ids
            ),
            r"[0-9a-f]{64}\Z",
        )
        stamps["candidate_openmp_11"]["link"]["normalized_contract"] = changed
        with self.assertRaisesRegex(CampaignRunError, "link contract differs"):
            runner.compare_compile_contracts(
                stamps, expected_configuration_ids=configuration_ids
            )

    def test_compile_contract_preflight_binds_all_seven_stamp_files(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            manifest_path = root / "manifest.json"
            manifest_path.write_text(json.dumps(manifest, sort_keys=True) + "\n")
            locations: dict[str, runner.BuildLocation] = {}
            live_files: dict[str, dict[str, Path]] = {}
            original_bytes: dict[tuple[str, str], bytes] = {}
            common_compile = {
                "contract_version": "0.2.0",
                "semantic_flags": ["-O3", "-DNDEBUG"],
                "definitions": ["NDEBUG"],
                "include_search": [],
                "forced_inputs": [],
                "diagnostics": [],
                "dependency_options": [],
                "operation": {
                    "input": "<HARNESS>/nlft_bench_harness.cpp",
                    "output": "<OBJECT>",
                },
            }
            common_link = {
                "contract_version": "0.1.0",
                "driver": "c++",
                "semantic_flags": ["-O3"],
                "objects": ["<HARNESS_OBJECT>"],
                "libraries": [
                    "<QUEST_QSVT_LIBRARY>/libqsp_solver.a",
                    "<QUEST_QSVT_LIBRARY>/libqsp_utils.a",
                    "<QUEST_QSVT_LIBRARY>/libqsvt_transforms.a",
                ],
                "output": "<EXECUTABLE>",
            }
            manifest_sha = hashlib.sha256(manifest_path.read_bytes()).hexdigest()
            for configuration in manifest["configurations"]:
                config_id = configuration["id"]
                build = root / f"{config_id}-build"
                build.mkdir()
                executable = build / (
                    "nlft_bench_harness_0_3"
                    if config_id == "baseline"
                    else "test/qsp_tools/nlft_bench_harness"
                )
                executable.parent.mkdir(parents=True, exist_ok=True)
                executable.write_bytes(f"{config_id} executable\n".encode())
                executable.chmod(0o755)
                files = {
                    "executable": executable,
                    "compile database": build / "compile_commands.json",
                    "package": build / "quest_qsvtConfig.cmake",
                    "link command": build / "build.ninja",
                }
                for label, path in files.items():
                    if label != "executable":
                        path.parent.mkdir(parents=True, exist_ok=True)
                        path.write_text(f"{config_id} {label}\n")
                    original_bytes[(config_id, label)] = path.read_bytes()
                live_files[config_id] = files
                stamp = {
                    "schema_version": "0.1.0",
                    "configuration_id": config_id,
                    "manifest_sha256": manifest_sha,
                    "build_identity_sha256": runner.build_identity_sha256(
                        manifest, configuration
                    ),
                    "compile": {
                        "compiler_realpath": "/exact/clang++",
                        "compiler_sha256": "1" * 64,
                        "compiler_configuration_files": [],
                        "normalized_contract": json.loads(
                            json.dumps(common_compile)
                        )
                    },
                    "executable": {
                        "absolute_path": str(executable),
                        "sha256": hashlib.sha256(executable.read_bytes()).hexdigest(),
                    },
                    "toolchain": {},
                    "dependency": {},
                    "package": {"root": str(build), "identity_files": []},
                    "link": {
                        "openmp_runtime": configuration["provenance"]["runtime"][
                            "openmp_runtime"
                        ],
                        "normalized_contract": json.loads(json.dumps(common_link))
                    },
                    "describe": {},
                }
                path = root / f"{config_id}.stamp.json"
                path.write_text(json.dumps(stamp, sort_keys=True) + "\n")
                locations[config_id] = runner.BuildLocation(
                    stamp_path=path,
                    build_directory=build,
                    executable=executable,
                    baseline_install_prefix=(
                        root / "baseline-install"
                        if config_id == "baseline"
                        else None
                    ),
                )
            index = root / "compile-contract.json"

            attested: list[str] = []
            attested_overlays: list[tuple[str, object]] = []

            def attest(
                stamp_path: Path,
                *,
                configuration_id: str,
                expected_baseline_overlay: object,
                **_: object,
            ) -> dict[str, object]:
                attested.append(configuration_id)
                attested_overlays.append(
                    (configuration_id, expected_baseline_overlay)
                )
                for label, path in live_files[configuration_id].items():
                    if path.read_bytes() != original_bytes[(configuration_id, label)]:
                        raise CampaignRunError(f"{label} attestation mismatch")
                return json.loads(Path(stamp_path).read_text())

            published = runner.publish_compile_contract_index(
                manifest_path=manifest_path,
                build_locations=locations,
                destination=index,
                build_stamp_verifier=attest,
                host_inspector=lambda: manifest["configurations"][0][
                    "provenance"
                ]["host"],
                dependency_inspector=lambda build: build["dependency_provenance"],
                toolchain_inspector=lambda build: build["toolchain_provenance"],
                inherited_environment={},
            )

            self.assertEqual(
                list(published["build_stamps"]),
                [item[0] for item in contract.CONFIGURATIONS],
            )
            self.assertRegex(
                published["normalized_contract_sha256"], r"[0-9a-f]{64}\Z"
            )
            runner.verify_compile_contract_index(
                index_path=index,
                manifest_path=manifest_path,
                configuration_id="candidate_openmp_4",
                build_location=locations["candidate_openmp_4"],
                build_stamp_verifier=attest,
            )
            self.assertGreaterEqual(len(attested), 21)
            self.assertTrue(
                all(
                    overlay
                    == manifest["configurations"][0]["provenance"]["method"][
                        "baseline_build_overlay"
                    ]
                    for configuration_id, overlay in attested_overlays
                    if configuration_id == "baseline"
                )
            )
            self.assertTrue(
                all(
                    overlay is None
                    for configuration_id, overlay in attested_overlays
                    if configuration_id != "baseline"
                )
            )

            original = locations["candidate_openmp_8"].stamp_path.read_bytes()
            changed = json.loads(original)
            changed["compile"]["normalized_contract"]["definitions"].append(
                "MUTATED=1"
            )
            locations["candidate_openmp_8"].stamp_path.write_text(
                json.dumps(changed) + "\n"
            )
            with self.assertRaisesRegex(CampaignRunError, "stamp.*changed"):
                runner.verify_compile_contract_index(
                    index_path=index,
                    manifest_path=manifest_path,
                    configuration_id="candidate_openmp_4",
                    build_location=locations["candidate_openmp_4"],
                    build_stamp_verifier=attest,
                )
            locations["candidate_openmp_8"].stamp_path.write_bytes(original)

            changed = json.loads(locations["candidate_openmp_11"].stamp_path.read_text())
            changed["link"]["normalized_contract"]["libraries"].append(
                "-lunapproved"
            )
            locations["candidate_openmp_11"].stamp_path.write_text(
                json.dumps(changed) + "\n"
            )
            with self.assertRaisesRegex(CampaignRunError, "link contract"):
                runner.publish_compile_contract_index(
                    manifest_path=manifest_path,
                    build_locations=locations,
                    destination=root / "bad-index.json",
                    build_stamp_verifier=attest,
                    host_inspector=lambda: manifest["configurations"][0][
                        "provenance"
                    ]["host"],
                    dependency_inspector=lambda build: build["dependency_provenance"],
                    toolchain_inspector=lambda build: build["toolchain_provenance"],
                    inherited_environment={},
                )
            locations["candidate_openmp_11"].stamp_path.write_text(
                json.dumps(
                    {
                        **changed,
                        "link": {
                            **changed["link"],
                            "normalized_contract": {
                                **changed["link"]["normalized_contract"],
                                "libraries": [
                                    "<QUEST_QSVT_LIBRARY>/libqsp_solver.a",
                                    "<QUEST_QSVT_LIBRARY>/libqsp_utils.a",
                                    "<QUEST_QSVT_LIBRARY>/libqsvt_transforms.a",
                                ],
                            },
                        },
                    },
                    sort_keys=True,
                )
                + "\n"
            )

            with self.assertRaisesRegex(CampaignRunError, "environment"):
                runner.publish_compile_contract_index(
                    manifest_path=manifest_path,
                    build_locations=locations,
                    destination=root / "dirty-environment.json",
                    build_stamp_verifier=attest,
                    host_inspector=lambda: manifest["configurations"][0][
                        "provenance"
                    ]["host"],
                    dependency_inspector=lambda build: build["dependency_provenance"],
                    toolchain_inspector=lambda build: build["toolchain_provenance"],
                    inherited_environment={"OMP_NUM_THREADS": "4"},
                )

            for label in (
                "executable",
                "compile database",
                "package",
                "link command",
            ):
                with self.subTest(non_current_mutation=label):
                    path = live_files["candidate_openmp_8"][label]
                    original_file = path.read_bytes()
                    path.write_bytes(b"mutated live build input\n")
                    with self.assertRaisesRegex(CampaignRunError, "attestation"):
                        runner.verify_compile_contract_index(
                            index_path=index,
                            manifest_path=manifest_path,
                            configuration_id="candidate_openmp_4",
                            build_location=locations["candidate_openmp_4"],
                            build_stamp_verifier=attest,
                        )
                    path.write_bytes(original_file)
                    if label == "executable":
                        path.chmod(0o755)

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
            candidate_source = root / "candidate"
            harness_source = candidate_source / "test" / "qsp_tools"
            dependency_prefix = root / "dependencies"
            dependency_identity = dependency_prefix / "include" / "Eigen" / "Core"
            dependency_identity.parent.mkdir(parents=True)
            dependency_identity.write_text("dependency graph\n")
            autodiff_identity = (
                dependency_prefix / "include/autodiff/forward/dual.hpp"
            )
            autodiff_identity.parent.mkdir(parents=True)
            autodiff_identity.write_text("external autodiff\n")
            autodiff_proxy = build_root / "nlft_bench_external_autodiff_include"
            autodiff_proxy.mkdir()
            (autodiff_proxy / "autodiff").symlink_to(
                dependency_prefix / "include/autodiff", target_is_directory=True
            )
            compile_argv = [
                str(compiler),
                "-DQUEST_QSVT_BENCH_EXTERNAL_AUTODIFF_OVERRIDE=1",
                f"-DQUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256={build_identity}",
                f"-I{autodiff_proxy}",
                f"-I{harness_source}",
                f"-I{build_root / 'configured_files/include'}",
                f"-I{candidate_source / 'src/utils/include'}",
                f"-I{candidate_source / 'src/qsp_tools/solvers/include'}",
                f"-I{candidate_source / 'src/qsp_tools/utils/include'}",
                f"-I{build_root / 'src/qsp_tools/utils/include'}",
                f"-I{candidate_source / 'src/intervals/include'}",
                f"-I{candidate_source / 'src/qsp_tools/conventions/include'}",
                f"-I{candidate_source / 'src/qsvt_tools/include'}",
                f"-isystem{dependency_prefix / 'include'}",
                f"-isystem{dependency_prefix / 'include/eigen3'}",
                "-O3",
                "-fopenmp=libomp",
                "-c",
                str(harness_source / "nlft_bench_harness.cpp"),
                "-o",
                str(build_root / "nlft_bench_harness.o"),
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
            linked_openmp = root / "Cellar" / "libomp" / "22.1.0" / "lib" / "libomp.dylib"
            linked_openmp.parent.mkdir(parents=True)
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
                "expected_openmp_runtime": {
                    "name": "libomp",
                    "version": "22.1.0",
                    "absolute_path": str(linked_openmp.resolve()),
                    "sha256": hashlib.sha256(
                        linked_openmp.read_bytes()
                    ).hexdigest(),
                },
                "link_command_inspector": lambda build, binary: [
                    str(compiler),
                    "-O3",
                    "-fopenmp=libomp",
                    str(build / "nlft_bench_harness.o"),
                    "-o",
                    str(binary),
                    str(build / "libqsp_solver.a"),
                    str(build / "libqsp_utils.a"),
                    str(build / "libqsvt_transforms.a"),
                    str(linked_openmp),
                ],
            }
            dependency_payload = {
                "roots": [
                    {"id": "dependency_0", "absolute_path": str(dependency_prefix.resolve())},
                    {"id": "dependency_1", "absolute_path": str((root / "Cellar").resolve())},
                ],
                "identity_files": [
                    {
                        "root_id": "dependency_0", "path": "include/Eigen/Core", "kind": "header",
                        "sha256": hashlib.sha256(dependency_identity.read_bytes()).hexdigest(),
                    },
                    {
                        "root_id": "dependency_0", "path": "include/autodiff/forward/dual.hpp", "kind": "header",
                        "sha256": hashlib.sha256(autodiff_identity.read_bytes()).hexdigest(),
                    },
                    {
                        "root_id": "dependency_1", "path": "libomp/22.1.0/lib/libomp.dylib", "kind": "library",
                        "sha256": hashlib.sha256(linked_openmp.read_bytes()).hexdigest(),
                    },
                ],
            }
            toolchain_payload = {"environment": {}, "compilers": {}}
            build_provenance = {
                "dependency_provenance": {**dependency_payload, "canonical_sha256": runner._canonical_sha256(dependency_payload)},
                "dependency_set_sha256": runner._canonical_sha256(dependency_payload),
                "toolchain_provenance": {
                    **toolchain_payload,
                    "environment_sha256": runner._canonical_sha256({}),
                    "canonical_sha256": runner._canonical_sha256(toolchain_payload),
                },
            }
            compiler_contract["build_provenance"] = build_provenance
            compiler_contract["toolchain_inspector"] = lambda _: build_provenance["toolchain_provenance"]
            compiler_contract["dependency_input_inspector"] = lambda *_: [dependency_identity]
            compiler_contract["linked_library_inspector"] = lambda _: [linked_openmp]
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
                linkage_inspector=lambda _: linked_openmp,
            )

            runner.verify_build_stamp(
                stamp_path,
                configuration_id="candidate_openmp_4",
                executable=executable,
                **compiler_contract,
                build_directory=build_root,
                baseline_install_prefix=None,
                manifest_sha256=manifest_sha,
                build_identity_sha256=build_identity,
                expected_release_flags=["-O3"],
                openmp_enabled=True,
                linkage_inspector=lambda _: linked_openmp,
            )
            self.assertEqual(
                record["executable"]["sha256"],
                hashlib.sha256(executable.read_bytes()).hexdigest(),
            )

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
                    manifest_sha256=manifest_sha,
                    build_identity_sha256=build_identity,
                    expected_release_flags=["-O3"],
                    openmp_enabled=True,
                    linkage_inspector=lambda _: linked_openmp,
                )

            original_executable = executable.read_bytes()
            mutations = [
                ("executable", executable, b"#!/bin/sh\nexit 0\n"),
                ("dependency", dependency_identity, b"changed dependency graph\n"),
                ("compiler", compiler, b"changed compiler\n"),
                ("configuration", compiler_config, b"-target x86_64\n"),
                ("package", build_root / "quest_qsvtConfig.cmake", b"set(version 9)\n"),
                ("dependency", linked_openmp, b"changed runtime\n"),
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
            self.assertEqual(
                commands[3][-4:],
                ["--target", "nlft_bench_harness_0_3", "--parallel", "1"],
            )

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
                runner, "verify_dependency_provenance"
            ), mock.patch.object(
                runner, "materialize_baseline_adapter"
            ), mock.patch.object(
                runner, "materialize_baseline_source_overlay"
            ), mock.patch.object(
                runner, "verify_baseline_source_overlay"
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
                        host_inspector=lambda: context.configuration["provenance"][
                            "host"
                        ],
                        dependency_inspector=lambda build: build["dependency_provenance"],
                        toolchain_inspector=lambda build: build["toolchain_provenance"],
                        inherited_environment={},
                    ),
                    0,
                )
            self.assertEqual(clean.call_count, 2)

    def test_candidate_configure_rejects_an_occupied_build_directory(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            method_root, commit = _make_method_repository(root)
            _configure_manifest(manifest, method_root, commit)
            manifest_path = root / "manifest.json"
            manifest_path.write_text(json.dumps(manifest) + "\n")
            configuration = next(
                item
                for item in manifest["configurations"]
                if item["id"] == "candidate_openmp_off"
            )
            context = runner.BuildContext(
                manifest_path=manifest_path,
                manifest=manifest,
                configuration=configuration,
                implementation_source=method_root,
                method_source=method_root,
            )
            build_directory = root / "candidate-build"
            build_directory.mkdir()
            (build_directory / "stale-cache").write_text("stale\n")

            with mock.patch.object(
                runner, "verify_dependency_provenance"
            ), mock.patch.object(runner.subprocess, "run") as run:
                with self.assertRaisesRegex(
                    CampaignRunError, "candidate build directory must be fresh"
                ):
                    runner.configure_build(
                        context,
                        build_directory=build_directory,
                        build_stamp=root / "stamp.json",
                        host_inspector=lambda: configuration["provenance"]["host"],
                        dependency_inspector=lambda build: build["dependency_provenance"],
                        toolchain_inspector=lambda build: build["toolchain_provenance"],
                        inherited_environment={},
                    )
            run.assert_not_called()

    def test_atomic_delta_merge_resumes_missing_keys_and_preserves_prior_bytes(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path = root / "manifest.json"
            manifest_path.write_text(json.dumps(manifest) + "\n")
            index_path = write_compile_contract_index(root, manifest_path)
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
                compile_contract_index=index_path,
                expected_key=(
                    second["implementation"]["label"],
                    second["case_id"],
                    second["scope"],
                ),
                expected_build_stamp_sha256="b" * 64,
                before_publish=lambda: None,
            )
            merged = output.read_bytes()
            self.assertEqual(len(merged.splitlines()), 2)

            delta.write_text("not json\n")
            with self.assertRaises(CampaignRunError):
                runner.merge_result_delta(
                    manifest_path=manifest_path,
                    output=output,
                    delta=delta,
                    compile_contract_index=index_path,
                    expected_key=("baseline", "case_000", "validated_roundtrip"),
                    expected_build_stamp_sha256="b" * 64,
                    before_publish=lambda: None,
                )
            self.assertEqual(output.read_bytes(), merged)

    def test_resume_binds_all_existing_configurations_to_the_preflight_index(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path = root / "manifest.json"
            manifest_path.write_text(json.dumps(manifest) + "\n")
            output = root / "results.jsonl"
            baseline_row = rows[0]
            baseline_row["build_stamp_sha256"] = "d" * 64
            output.write_text(json.dumps(baseline_row) + "\n")
            index_path = write_compile_contract_index(
                root,
                manifest_path,
                {
                    "baseline": "b" * 64,
                    "candidate_openmp_off": "c" * 64,
                },
            )
            context = runner.RunContext(
                manifest_path=manifest_path,
                manifest=manifest,
                configuration=manifest["configurations"][1],
                corpus_path=root / "corpus.json",
                harness=root / "harness",
                build_directory=root / "build",
                baseline_install_prefix=None,
                build_stamp=root / "candidate.stamp.json",
                build_stamp_sha256="c" * 64,
                compile_contract_index=index_path,
                compile_contract_index_sha256=hashlib.sha256(
                    index_path.read_bytes()
                ).hexdigest(),
                output=output,
                environment={},
                qsvt_paper_snapshot=manifest["corpus"]["snapshot"],
            )

            with self.assertRaisesRegex(CampaignRunError, "indexed build stamp"):
                runner._existing_keys(context)

    def test_selected_run_publishes_each_completed_key_and_resumes_after_failure(self) -> None:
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
            index_path = write_compile_contract_index(
                root, manifest_path, {"baseline": build_stamp_sha}
            )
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
                compile_contract_index=index_path,
                compile_contract_index_sha256=hashlib.sha256(
                    index_path.read_bytes()
                ).hexdigest(),
                output=output,
                environment=os.environ.copy(),
                qsvt_paper_snapshot=manifest["corpus"]["snapshot"],
            )
            selected = {
                (row["case_id"], row["scope"]): row
                for row in rows
                if row["implementation"]["label"] == "baseline"
            }
            calls = 0
            checks: list[str] = []

            def fail_second(command: list[str], **_: object) -> subprocess.CompletedProcess[str]:
                nonlocal calls
                calls += 1
                delta_path = Path(command[command.index("--output") + 1])
                case = command[command.index("--case-id") + 1]
                scope = command[command.index("--scope") + 1]
                delta_path.write_text(json.dumps(selected[(case, scope)]) + "\n")
                return subprocess.CompletedProcess(command, 9 if calls == 2 else 0)

            with (
                mock.patch.object(
                    runner,
                    "_verify_campaign_inputs",
                    side_effect=lambda *_: checks.append("inputs"),
                ) as inputs_verified,
                mock.patch.object(
                    runner,
                    "_verify_context_build",
                    side_effect=lambda *_: checks.append("build"),
                ) as verified,
                mock.patch.object(
                    runner.subprocess, "run", side_effect=fail_second
                ),
            ):
                self.assertEqual(runner.run_configuration(context), 9)
            self.assertEqual(inputs_verified.call_count, 5)
            self.assertEqual(verified.call_count, 4)
            self.assertEqual(
                checks,
                [
                    "inputs",
                    "build",
                    "inputs",
                    "build",
                    "build",
                    "inputs",
                    "inputs",
                    "build",
                    "inputs",
                ],
            )
            published = [json.loads(line) for line in output.read_text().splitlines()]
            self.assertEqual(
                [(row["case_id"], row["scope"]) for row in published],
                [
                    ("case_000", "inverse_only"),
                    ("case_000", "completion_inverse"),
                ],
            )

            completed_keys: list[tuple[str, str]] = []

            def succeed(command: list[str], **_: object) -> subprocess.CompletedProcess[str]:
                delta_path = Path(command[command.index("--output") + 1])
                case = command[command.index("--case-id") + 1]
                scope = command[command.index("--scope") + 1]
                completed_keys.append((case, scope))
                delta_path.write_text(json.dumps(selected[(case, scope)]) + "\n")
                return subprocess.CompletedProcess(command, 0)

            with (
                mock.patch.object(
                    runner, "_verify_campaign_inputs"
                ) as inputs_verified,
                mock.patch.object(
                    runner, "_verify_context_build"
                ) as verified,
                mock.patch.object(runner.subprocess, "run", side_effect=succeed),
            ):
                self.assertEqual(runner.run_configuration(context), 0)
            self.assertEqual(inputs_verified.call_count, 6)
            self.assertEqual(verified.call_count, 6)
            self.assertEqual(
                completed_keys,
                [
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
            index_path = write_compile_contract_index(
                root, manifest_path, {"baseline": build_stamp_sha}
            )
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
                compile_contract_index=index_path,
                compile_contract_index_sha256=hashlib.sha256(
                    index_path.read_bytes()
                ).hexdigest(),
                output=output,
                environment=os.environ.copy(),
                qsvt_paper_snapshot=manifest["corpus"]["snapshot"],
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

            with (
                mock.patch.object(runner, "_verify_campaign_inputs"),
                mock.patch.object(runner, "_verify_context_build"),
                mock.patch.object(runner.subprocess, "run", side_effect=succeed),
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
            index_path = write_compile_contract_index(
                root, manifest_path, {"baseline": stamp_sha}
            )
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
                compile_contract_index=index_path,
                compile_contract_index_sha256=hashlib.sha256(
                    index_path.read_bytes()
                ).hexdigest(),
                output=output,
                environment=os.environ.copy(),
                qsvt_paper_snapshot=manifest["corpus"]["snapshot"],
            )

            def execute(command: list[str], **_: object) -> subprocess.CompletedProcess[str]:
                delta = Path(command[command.index("--output") + 1])
                key = (
                    command[command.index("--case-id") + 1],
                    command[command.index("--scope") + 1],
                )
                delta.write_text(json.dumps(selected[key]) + "\n")
                return subprocess.CompletedProcess(command, 0)

            real_load = self._load_fixture_campaign
            mutated = False

            def validate_then_mutate(*args: object, **kwargs: object) -> object:
                nonlocal mutated
                loaded = real_load(*args, **kwargs)
                if len(loaded.rows) == 2 and not mutated:
                    harness.write_bytes(b"mutated executable\n")
                    mutated = True
                return loaded

            def verify(_: runner.RunContext) -> None:
                if harness.read_bytes() != b"stable executable\n":
                    raise CampaignRunError("build changed before publication")

            with mock.patch.object(runner, "_verify_campaign_inputs"), mock.patch.object(
                runner, "_verify_context_build", side_effect=verify
            ), mock.patch.object(
                runner.contract, "load_campaign", side_effect=validate_then_mutate
            ), mock.patch.object(runner.subprocess, "run", side_effect=execute):
                with self.assertRaisesRegex(CampaignRunError, "before publication"):
                    runner.run_configuration(context)

            self.assertEqual(output.read_bytes(), original)

    def test_input_mutation_during_build_recheck_prevents_publication(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path = root / "manifest.json"
            manifest_path.write_text(json.dumps(manifest) + "\n")
            corpus_path = root / "corpus.json"
            corpus_bytes = corpus_path.read_bytes()
            output = root / "results.jsonl"
            harness = root / "fake-harness"
            harness.write_text("#!/bin/sh\nexit 0\n")
            harness.chmod(0o755)
            stamp = root / "build-stamp.json"
            stamp.write_text("{}\n")
            stamp_sha = hashlib.sha256(stamp.read_bytes()).hexdigest()
            index_path = write_compile_contract_index(
                root, manifest_path, {"baseline": stamp_sha}
            )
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
                corpus_path=corpus_path,
                harness=harness,
                build_directory=root / "baseline-build",
                baseline_install_prefix=root / "baseline-install",
                build_stamp=stamp,
                build_stamp_sha256=stamp_sha,
                compile_contract_index=index_path,
                compile_contract_index_sha256=hashlib.sha256(
                    index_path.read_bytes()
                ).hexdigest(),
                output=output,
                environment=os.environ.copy(),
                qsvt_paper_snapshot=manifest["corpus"]["snapshot"],
            )

            def execute(command: list[str], **_: object) -> subprocess.CompletedProcess[str]:
                delta = Path(command[command.index("--output") + 1])
                key = (
                    command[command.index("--case-id") + 1],
                    command[command.index("--scope") + 1],
                )
                delta.write_text(json.dumps(selected[key]) + "\n")
                return subprocess.CompletedProcess(command, 0)

            build_checks = 0

            def verify_build(_: runner.RunContext) -> None:
                nonlocal build_checks
                build_checks += 1
                if build_checks == 3:
                    corpus_path.write_bytes(b"mutated corpus\n")

            def verify_inputs(_: runner.RunContext) -> None:
                if corpus_path.read_bytes() != corpus_bytes:
                    raise CampaignRunError("corpus changed before publication")

            with mock.patch.object(
                runner, "_verify_campaign_inputs", side_effect=verify_inputs
            ), mock.patch.object(
                runner, "_verify_context_build", side_effect=verify_build
            ), mock.patch.object(runner.subprocess, "run", side_effect=execute):
                with self.assertRaisesRegex(CampaignRunError, "before publication"):
                    runner.run_configuration(
                        context,
                        case_id="case_000",
                        scope="completion_inverse",
                    )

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

    def test_stamped_baseline_overlay_is_rechecked_and_rejects_tampering(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            baseline = root / "baseline"
            (baseline / "cmake").mkdir(parents=True)
            (baseline / "cmake" / "CPM.cmake").write_text("download\n")
            (baseline / "source.cpp").write_text("production\n")
            _git(baseline, "init", "-q")
            _git(baseline, "config", "user.email", "campaign@example.invalid")
            _git(baseline, "config", "user.name", "Campaign Test")
            _git(baseline, "add", ".")
            _git(baseline, "-c", "commit.gpgsign=false", "commit", "-qm", "baseline")
            method = root / "method"
            patch = method / "benchmarks" / "baseline_overlay" / "CPM.cmake"
            patch.parent.mkdir(parents=True)
            patch.write_text("function(CPMAddPackage)\nendfunction()\n")
            overlay = {
                "base_commit": _git(baseline, "rev-parse", "HEAD"),
                "patch_path": "benchmarks/baseline_overlay/CPM.cmake",
                "patch_sha256": hashlib.sha256(patch.read_bytes()).hexdigest(),
                "allowed_modified_paths": ["cmake/CPM.cmake"],
            }
            build_root = root / "baseline-build"
            materialized = root / "baseline-build-materialized-source"
            runner.materialize_baseline_source_overlay(
                pristine_source=baseline, method_source=method,
                destination=materialized, overlay=overlay,
            )
            stamped = {
                "pristine_source": str(baseline.resolve()),
                "materialized_source": str(materialized.resolve()),
                "overlay": overlay,
            }
            runner._verify_stamped_baseline_overlay(
                stamped, build_root=build_root, expected_overlay=overlay
            )
            (materialized / "untracked-cache").write_text("forbidden\n")
            with self.assertRaisesRegex(CampaignRunError, "inventory"):
                runner._verify_stamped_baseline_overlay(
                    stamped, build_root=build_root, expected_overlay=overlay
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
                "dependency_prefixes": ["/exact/eigen", "/exact/boost"],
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
        self.assertIn("-DCMAKE_PREFIX_PATH=/exact/eigen;/exact/boost;/tmp/install", command)
        self.assertIn(
            "-Dquest_qsvt_DIR=/tmp/install/lib/cmake/quest_qsvt", command
        )
        self.assertIn("-DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=TRUE", command)
        self.assertIn("-DCMAKE_INSTALL_LIBDIR=lib", command)
        self.assertIn("-DCMAKE_BUILD_TYPE=Release", command)
        self.assertIn("-DCMAKE_CXX_SCAN_FOR_MODULES=OFF", command)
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
        self.assertLess(
            template.index("find_package(autodiff 1.1.2 EXACT CONFIG REQUIRED)"),
            template.index("find_package(quest_qsvt 0.3.0 EXACT CONFIG REQUIRED)"),
        )
        self.assertIn('BEFORE PRIVATE "-I${_external_autodiff_override}"', template)
        self.assertIn("CREATE_LINK", template)
        self.assertIn("QUEST_QSVT_BENCH_EXTERNAL_AUTODIFF_OVERRIDE=1", template)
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
        self.assertIn("-DCMAKE_PREFIX_PATH=/exact/eigen;/exact/boost", candidate)
        self.assertIn("-Dquest_qsvt_FETCH_DEPS=OFF", candidate)
        self.assertIn("-DCMAKE_INSTALL_LIBDIR=lib", candidate)
        self.assertIn("-DCMAKE_CXX_SCAN_FOR_MODULES=OFF", candidate)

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
                        "-DCMAKE_PREFIX_PATH=/nix/store/111-eigen;/nix/store/222-boost",
                        configure,
                    )
                    self.assertEqual(
                        build[-4:],
                        ["--target", "nlft_bench_harness", "--parallel", "1"],
                    )

    def test_manifest_materializer_derives_all_cases_and_fixed_configurations(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            source_manifest, _ = make_fixture(root, case_count=62)
            method_root, commit = _make_method_repository(root)
            context_path = root / "provenance.json"
            baseline = source_manifest["configurations"][0]
            context = {
                "schema_version": "0.2.0",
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
            corpus_expected = {
                "sha256": source_manifest["corpus"]["sha256"],
                "bytes": source_manifest["corpus"]["bytes"],
                "schema_version": source_manifest["corpus"]["schema_version"],
                "profile": source_manifest["corpus"]["profile"],
                "seed": source_manifest["corpus"]["seed"],
                "case_count": 62,
                "ordered_case_ids_sha256": source_manifest["corpus"][
                    "ordered_case_ids_sha256"
                ],
            }
            snapshot = source_manifest["corpus"]["snapshot"]

            manifest = materialize_manifest(
                corpus_path=root / "corpus.json",
                corpus_record_path="corpus.json",
                context_path=context_path,
                method_source=method_root,
                output=destination,
                qsvt_paper_repository=root,
                host_inspector=lambda: context["host"],
                dependency_inspector=lambda build: build["dependency_provenance"],
                toolchain_inspector=lambda build: build["toolchain_provenance"],
                inherited_environment={},
                canonical_corpus_expected=corpus_expected,
                snapshot_inspector=lambda *args, **kwargs: snapshot,
                enforce_canonical_snapshot_paths=False,
            )

            self.assertEqual(len(manifest["cases"]), 62)
            self.assertEqual(len(manifest["configurations"]), 7)
            for configuration in manifest["configurations"]:
                self.assertEqual(set(configuration), contract._CONFIGURATION_KEYS)
            self.assertEqual(
                [item["id"] for item in manifest["configurations"]],
                [item[0] for item in contract.CONFIGURATIONS],
            )
            self.assertEqual(
                manifest["expected_invalid"],
                {"case_061": "analytic_noncontractive"},
            )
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
            expected_manifest_corpus = {**corpus_expected, "path": "corpus.json"}
            contract._validate_manifest(
                manifest,
                destination,
                expected_corpus=expected_manifest_corpus,
                expected_snapshot=snapshot,
            )
            manifest["configurations"][0]["openmp_available_duplicate"] = False
            with self.assertRaises(contract.ValidationError):
                contract._validate_manifest(
                    manifest,
                    destination,
                    expected_corpus=expected_manifest_corpus,
                    expected_snapshot=snapshot,
                )

    def test_context_command_derives_and_validates_all_live_provenance(self) -> None:
        """Catches requiring hand-authored host, compiler, dependency, or runtime hashes."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            candidate, commit = _make_method_repository(root)
            c_compiler = root / "toolchain" / "clang"
            cxx_compiler = root / "toolchain" / "clang++"
            c_compiler.parent.mkdir()
            c_compiler.write_bytes(b"c compiler\n")
            cxx_compiler.write_bytes(b"cxx compiler\n")
            runtime = root / "lib" / "libgomp.so.1"
            runtime.parent.mkdir()
            runtime.write_bytes(b"runtime\n")
            installed = root / "installed"
            status = installed / "share" / "dependencies.lock"
            status.parent.mkdir(parents=True)
            status.write_text("dependency graph\n")
            fixture_root = root / "fixture"
            fixture_root.mkdir()
            fixture_manifest, _ = make_fixture(fixture_root, case_count=1)
            baseline = fixture_manifest["configurations"][0]["provenance"]
            host = {
                "cpu_model": "Linux Test CPU",
                "cpu_arch": "x86_64",
                "logical_cores": 11,
                "os_name": "Rocky Linux",
                "os_version": "9.5",
                "kernel_version": "5.14.0",
            }
            identity = {
                "id": "Clang",
                "version": "20.1.0",
                "target": "x86_64-unknown-linux-gnu",
            }
            runtime_identity = {
                "name": "libgomp",
                "version": "1",
                "absolute_path": str(runtime.resolve()),
                "sha256": hashlib.sha256(runtime.read_bytes()).hexdigest(),
            }
            destination = root / "context.json"

            def write_context(
                output: Path,
                identity_inspector=lambda _: identity,
            ) -> dict[str, object]:
                return runner.materialize_provenance_context(
                    campaign_id="nlft-linux-2026-08-14",
                    candidate_source=candidate,
                    c_executable=c_compiler,
                    cxx_executable=cxx_compiler,
                    dependency_roots=[("dependency_0", installed)],
                    dependency_identity_files=[("dependency_0", "metadata", "share/dependencies.lock")],
                    toolchain_environment={},
                    compiler_support_files={"c": [], "cxx": []},
                    openmp_runtime_library=runtime,
                    configure_release_flags=["-O3", "-DNDEBUG"],
                    release_flags=["-O3", "-DNDEBUG", "-std=c++23"],
                    output=output,
                    host_inspector=lambda: host,
                    compiler_identity_inspector=identity_inspector,
                    compiler_configuration_discoverer=lambda _: [],
                    runtime_inspector=lambda _: runtime_identity,
                    inherited_environment={},
                )

            context = write_context(destination)

            self.assertEqual(context["candidate_commit"], commit)
            self.assertEqual(context["host"], host)
            self.assertEqual(context["compiler"], {**identity,
                "c_executable": str(c_compiler.absolute()),
                "cxx_executable": str(cxx_compiler.absolute()),
            })
            self.assertEqual(context["openmp_runtime"], runtime_identity)
            self.assertEqual(
                context["build_common"]["dependency_set_sha256"],
                context["build_common"]["dependency_provenance"]["canonical_sha256"],
            )
            self.assertEqual(
                context["timing_scopes"], contract.TIMING_SCOPE_DEFINITIONS
            )
            self.assertEqual(context["tolerances"], contract.CORRECTNESS_TOLERANCES)
            self.assertEqual(
                json.loads(destination.read_text()), context
            )

            host["logical_cores"] = 10
            undersized = root / "undersized-context.json"
            with self.assertRaisesRegex(CampaignRunError, "logical_cores"):
                write_context(undersized)
            self.assertFalse(undersized.exists())
            host["logical_cores"] = 11

            collision_paths = {
                "candidate": candidate / "evidence" / "context.json",
                "C compiler": c_compiler,
                "C++ compiler": cxx_compiler,
                "runtime": runtime,
                "installed prefix": installed / "context.json",
                "installed status": status,
            }
            input_bytes = {
                path: path.read_bytes()
                for path in collision_paths.values()
                if path.is_file()
            }
            for label, collision in collision_paths.items():
                with self.subTest(collision=label), mock.patch.object(
                    runner, "_atomic_write_text"
                ) as publisher, self.assertRaisesRegex(
                    CampaignRunError, "output.*attested"
                ):
                    write_context(collision)
                publisher.assert_not_called()
                if collision in input_bytes:
                    self.assertEqual(collision.read_bytes(), input_bytes[collision])
                else:
                    self.assertFalse(collision.exists())

            original = destination.read_bytes()
            with self.assertRaisesRegex(CampaignRunError, "compiler identities"):
                write_context(
                    destination,
                    lambda path: (
                        identity
                        if path.name == "clang"
                        else {**identity, "version": "21.0.0"}
                    ),
                )
            self.assertEqual(destination.read_bytes(), original)

    def test_context_cli_requires_only_derivable_input_paths_and_flags(self) -> None:
        command = [
                "context",
                "--campaign-id", "campaign",
                "--candidate-source", "/candidate",
                "--c-compiler", "/toolchain/cc",
                "--cxx-compiler", "/toolchain/c++",
                "--dependency-prefix", "dependency_0=/dependencies/eigen",
                "--dependency-prefix", "dependency_1=/dependencies/boost",
                "--dependency-identity", "dependency_0=header:include/Eigen/Core",
                "--dependency-identity", "dependency_1=header:include/boost/hana.hpp",
                "--toolchain-env", "NIX_CFLAGS_COMPILE=-isystem /nix/store/libcxx/include",
                "--openmp-runtime", "/runtime/libgomp.so.1",
                "--configure-release-flag=-O3",
                "--release-flag=-O3",
                "--output", "/evidence/provenance-context.json",
        ]
        arguments = runner._parser().parse_args(command)
        self.assertEqual(arguments.operation, "context")
        self.assertEqual(arguments.configure_release_flag, ["-O3"])
        self.assertEqual(arguments.release_flag, ["-O3"])

        with tempfile.TemporaryDirectory() as tmp:
            destination = Path(tmp) / "context.json"
            rejected_command = [*command[:-1], str(destination)]
            for obsolete in (
                ["--vcpkg-toolchain", "/vcpkg/scripts/buildsystems/vcpkg.cmake"],
                ["--vcpkg-installed-dir", "/vcpkg_installed"],
                ["--vcpkg-triplet", "arm64-osx"],
            ):
                with self.subTest(obsolete=obsolete[0]), mock.patch("sys.stderr"), self.assertRaises(SystemExit):
                    runner._parser().parse_args([*rejected_command, *obsolete])
                self.assertFalse(destination.exists())

    def test_configure_cli_requires_the_build_stamp_it_will_publish(self) -> None:
        arguments = [
            "configure",
            "--manifest", "/evidence/manifest.json",
            "--configuration", "candidate_openmp_off",
            "--implementation-source", "/source",
            "--method-source", "/method",
            "--build-dir", "/build",
        ]
        with mock.patch("sys.stderr"), self.assertRaises(SystemExit):
            runner._parser().parse_args(arguments)
        parsed = runner._parser().parse_args(
            [*arguments, "--build-stamp", "/evidence/build-stamp.json"]
        )
        self.assertEqual(parsed.build_stamp, Path("/evidence/build-stamp.json"))

    def test_materialize_preflight_and_run_cli_match_the_hpc_runbook(self) -> None:
        materialize = runner._parser().parse_args(
            [
                "materialize",
                "--corpus",
                "/qsvt-paper/data/corpus.json",
                "--corpus-record-path",
                "data/corpus.json",
                "--context",
                "/evidence/provenance-context.json",
                "--method-source",
                "/candidate/test/qsp_tools/benchmarks",
                "--qsvt-paper-repository",
                "/qsvt-paper",
                "--output",
                "/evidence/manifest.json",
            ]
        )
        self.assertEqual(materialize.operation, "materialize")

        preflight_arguments = [
            "preflight",
            "--manifest",
            "/evidence/manifest.json",
            "--baseline-install-prefix",
            "/installs/baseline",
            "--output",
            "/evidence/compile-contract-index.json",
        ]
        for configuration_id, _, _ in contract.CONFIGURATIONS:
            preflight_arguments.extend(
                [
                    "--stamp",
                    f"{configuration_id}=/evidence/{configuration_id}.json",
                    "--build-dir",
                    f"{configuration_id}=/builds/{configuration_id}",
                ]
            )
        preflight = runner._parser().parse_args(preflight_arguments)
        self.assertEqual(preflight.operation, "preflight")
        self.assertEqual(len(preflight.stamp), len(contract.CONFIGURATIONS))

        run = runner._parser().parse_args(
            [
                "run",
                "--manifest",
                "/evidence/manifest.json",
                "--configuration",
                "candidate_openmp_4",
                "--implementation-source",
                "/candidate",
                "--method-source",
                "/candidate/test/qsp_tools/benchmarks",
                "--harness",
                "/builds/candidate_openmp_4/test/qsp_tools/nlft_bench_harness",
                "--build-dir",
                "/builds/candidate_openmp_4",
                "--build-stamp",
                "/evidence/candidate_openmp_4.json",
                "--compile-contract-index",
                "/evidence/compile-contract-index.json",
                "--output",
                "/evidence/raw_samples.jsonl",
            ]
        )
        self.assertEqual(run.operation, "run")
        self.assertEqual(run.configuration, "candidate_openmp_4")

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
                    qsvt_paper_repository=root,
                    host_inspector=lambda: context["host"],
                    dependency_inspector=lambda build: build["dependency_provenance"],
                    toolchain_inspector=lambda build: build["toolchain_provenance"],
                    inherited_environment={},
                    canonical_corpus_expected={
                        "sha256": source_manifest["corpus"]["sha256"],
                        "bytes": source_manifest["corpus"]["bytes"],
                        "schema_version": source_manifest["corpus"]["schema_version"],
                        "profile": source_manifest["corpus"]["profile"],
                        "seed": source_manifest["corpus"]["seed"],
                        "case_count": 62,
                        "ordered_case_ids_sha256": source_manifest["corpus"][
                            "ordered_case_ids_sha256"
                        ],
                    },
                    snapshot_inspector=lambda *args, **kwargs: source_manifest[
                        "corpus"
                    ]["snapshot"],
                    enforce_canonical_snapshot_paths=False,
                )

            self.assertEqual(destination.read_text(), "existing\n")

    def test_candidate_command_is_derived_only_from_validated_manifest(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            method_root, commit = _make_method_repository(root)
            _configure_manifest(manifest, method_root, commit)
            captured_toolchain = {
                "NIX_CFLAGS_COMPILE_arm64_apple_darwin": "-fno-fast-math"
            }
            for configuration in manifest["configurations"]:
                provenance = configuration["provenance"]
                toolchain = provenance["build"]["toolchain_provenance"]
                toolchain["environment"] = captured_toolchain
                toolchain["environment_sha256"] = runner._canonical_sha256(
                    captured_toolchain
                )
                toolchain["canonical_sha256"] = runner._canonical_sha256(
                    {
                        "environment": captured_toolchain,
                        "compilers": toolchain["compilers"],
                    }
                )
                configuration["provenance_sha256"] = provenance_hash(provenance)
            manifest_path = root / "manifest.json"
            manifest_path.write_text(json.dumps(manifest) + "\n")
            output = root / "raw.jsonl"
            stamp = root / "build-stamp.json"
            stamp.write_text(
                '{"compile":{"compiler_configuration_files":[]},'
                '"package":{"root":"."}}\n'
            )
            build_root = root / "candidate-build"
            harness = build_root / "test" / "qsp_tools" / "nlft_bench_harness"
            harness.parent.mkdir(parents=True)
            harness.write_text("#!/bin/sh\nexit 0\n")
            harness.chmod(0o755)

            with mock.patch.object(runner, "verify_build_stamp"), mock.patch.object(
                runner, "verify_compile_contract_index"
            ), mock.patch.object(runner, "verify_dependency_provenance"):
                context = load_run_context(
                    manifest_path=manifest_path,
                    configuration_id="candidate_openmp_4",
                    implementation_source=method_root,
                    method_source=method_root,
                    harness=harness,
                    build_directory=build_root,
                    baseline_install_prefix=None,
                    build_stamp=stamp,
                    compile_contract_index=stamp,
                    output=output,
                    host_inspector=lambda: manifest["configurations"][4][
                        "provenance"
                    ]["host"],
                    dependency_inspector=lambda build: build["dependency_provenance"],
                    toolchain_inspector=lambda build: build["toolchain_provenance"],
                    inherited_environment=captured_toolchain,
                    canonical_corpus_expected={
                        "sha256": manifest["corpus"]["sha256"],
                        "bytes": manifest["corpus"]["bytes"],
                        "schema_version": manifest["corpus"]["schema_version"],
                        "profile": manifest["corpus"]["profile"],
                        "seed": manifest["corpus"]["seed"],
                        "case_count": 1,
                        "ordered_case_ids_sha256": manifest["corpus"][
                            "ordered_case_ids_sha256"
                        ],
                    },
                    snapshot_inspector=lambda *args, **kwargs: manifest["corpus"][
                        "snapshot"
                    ],
                )
            command = build_harness_command(
                context, case_id="case_000", scope="solver"
            )

            self.assertEqual(context.environment["OMP_DYNAMIC"], "FALSE")
            self.assertEqual(context.environment["OMP_NUM_THREADS"], "4")
            self.assertEqual(
                context.environment[
                    "NIX_CFLAGS_COMPILE_arm64_apple_darwin"
                ],
                "-fno-fast-math",
            )
            self.assertIn("--corpus-record-path", command)
            self.assertIn(manifest["corpus"]["path"], command)
            self.assertIn("--requested-threads", command)
            self.assertEqual(command[-4:], ["--case-id", "case_000", "--scope", "solver"])

    def test_run_context_resolves_corpus_through_snapshot_repository(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            snapshot_root = root / "qsvt-paper"
            snapshot_root.mkdir()
            manifest, _ = make_fixture(snapshot_root, case_count=1)
            corpus_record_path = Path(
                "data/benchmarks/nlft/20260302T151100Z/corpus_full.json"
            )
            corpus_path = snapshot_root / corpus_record_path
            corpus_path.parent.mkdir(parents=True)
            (snapshot_root / "corpus.json").replace(corpus_path)
            manifest["corpus"]["path"] = corpus_record_path.as_posix()
            manifest["corpus"]["snapshot"]["untracked_corpus"]["path"] = (
                corpus_record_path.as_posix()
            )
            for item in manifest["corpus"]["snapshot"]["repository_status"]:
                if item["path"] == "corpus.json":
                    item["path"] = corpus_record_path.as_posix()

            method_root, commit = _make_method_repository(root)
            _configure_manifest(manifest, method_root, commit)
            evidence_root = root / "evidence"
            evidence_root.mkdir()
            manifest_path = evidence_root / "manifest.json"
            manifest_path.write_text(json.dumps(manifest) + "\n")
            stamp = evidence_root / "build-stamp.json"
            stamp.write_text("{}\n")
            build_root = root / "candidate-build"
            harness = build_root / "test" / "qsp_tools" / "nlft_bench_harness"
            harness.parent.mkdir(parents=True)
            harness.write_text("#!/bin/sh\nexit 0\n")
            harness.chmod(0o755)
            snapshot_checks = 0

            def inspect_snapshot(*_: object, **__: object) -> dict[str, object]:
                nonlocal snapshot_checks
                snapshot_checks += 1
                return manifest["corpus"]["snapshot"]

            def load_after_snapshot(
                path: str | Path,
            ) -> tuple[Path, dict[str, object]]:
                self.assertGreater(snapshot_checks, 0)
                return self._load_fixture_manifest(path)

            with mock.patch.object(
                runner, "_load_validated_manifest", side_effect=load_after_snapshot
            ), mock.patch.object(runner, "verify_build_stamp"), mock.patch.object(
                runner, "verify_compile_contract_index"
            ), mock.patch.object(runner, "verify_dependency_provenance"):
                context = load_run_context(
                    manifest_path=manifest_path,
                    configuration_id="candidate_openmp_4",
                    implementation_source=method_root,
                    method_source=method_root,
                    harness=harness,
                    build_directory=build_root,
                    baseline_install_prefix=None,
                    build_stamp=stamp,
                    compile_contract_index=stamp,
                    output=evidence_root / "raw.jsonl",
                    host_inspector=lambda: manifest["configurations"][4][
                        "provenance"
                    ]["host"],
                    dependency_inspector=lambda build: build["dependency_provenance"],
                    toolchain_inspector=lambda build: build["toolchain_provenance"],
                    inherited_environment={},
                    canonical_corpus_expected={
                        "sha256": manifest["corpus"]["sha256"],
                        "bytes": manifest["corpus"]["bytes"],
                        "schema_version": manifest["corpus"]["schema_version"],
                        "profile": manifest["corpus"]["profile"],
                        "seed": manifest["corpus"]["seed"],
                        "case_count": 1,
                        "ordered_case_ids_sha256": manifest["corpus"][
                            "ordered_case_ids_sha256"
                        ],
                    },
                    snapshot_inspector=inspect_snapshot,
                )

            self.assertEqual(snapshot_checks, 2)
            self.assertEqual(context.corpus_path, corpus_path.resolve())
            command = build_harness_command(context, dry_run=True)
            corpus_path_index = command.index("--corpus") + 1
            record_path_index = command.index("--corpus-record-path") + 1
            self.assertEqual(command[corpus_path_index], str(corpus_path.resolve()))
            self.assertEqual(command[record_path_index], corpus_record_path.as_posix())

            original_manifest = manifest_path.read_bytes()
            snapshot_checks = 0

            def mutate_during_validation(
                path: str | Path,
            ) -> tuple[Path, dict[str, object]]:
                validated = self._load_fixture_manifest(path)
                Path(path).write_bytes(original_manifest + b"\n")
                return validated

            with mock.patch.object(
                runner,
                "_load_validated_manifest",
                side_effect=mutate_during_validation,
            ), mock.patch.object(runner, "verify_build_stamp"), mock.patch.object(
                runner, "verify_compile_contract_index"
            ), mock.patch.object(runner, "verify_dependency_provenance"):
                with self.assertRaisesRegex(CampaignRunError, "manifest changed"):
                    load_run_context(
                        manifest_path=manifest_path,
                        configuration_id="candidate_openmp_4",
                        implementation_source=method_root,
                        method_source=method_root,
                        harness=harness,
                        build_directory=build_root,
                        baseline_install_prefix=None,
                        build_stamp=stamp,
                        compile_contract_index=stamp,
                        output=evidence_root / "raw.jsonl",
                        host_inspector=lambda: manifest["configurations"][4][
                            "provenance"
                        ]["host"],
                        dependency_inspector=lambda build: build["dependency_provenance"],
                        toolchain_inspector=lambda build: build["toolchain_provenance"],
                        inherited_environment={},
                        canonical_corpus_expected={
                            "sha256": manifest["corpus"]["sha256"],
                            "bytes": manifest["corpus"]["bytes"],
                            "schema_version": manifest["corpus"]["schema_version"],
                            "profile": manifest["corpus"]["profile"],
                            "seed": manifest["corpus"]["seed"],
                            "case_count": 1,
                            "ordered_case_ids_sha256": manifest["corpus"][
                                "ordered_case_ids_sha256"
                            ],
                        },
                        snapshot_inspector=inspect_snapshot,
                    )

    def test_run_snapshot_locator_rejects_duplicate_and_unknown_keys(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            manifest_path = Path(tmp) / "manifest.json"
            inspector = mock.Mock()

            manifest_path.write_text('{"corpus":{},"corpus":{}}\n')
            with self.assertRaisesRegex(CampaignRunError, "duplicate JSON key"):
                runner._inspect_run_snapshot(manifest_path, inspector)
            inspector.assert_not_called()

            manifest_path.write_text("{}\n")
            with self.assertRaisesRegex(CampaignRunError, "top-level keys"):
                runner._inspect_run_snapshot(manifest_path, inspector)
            inspector.assert_not_called()

    def test_snapshot_corpus_path_rejects_escape_and_noncanonical_paths(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            repository = root / "qsvt-paper"
            repository.mkdir()
            outside = root / "outside.json"
            outside.write_text("{}\n")

            def corpus(
                record_path: str, untracked_path: str | None = None
            ) -> dict[str, object]:
                return {
                    "path": record_path,
                    "snapshot": {
                        "repository_root": str(repository),
                        "untracked_corpus": {
                            "path": untracked_path or record_path
                        },
                    },
                }

            for record_path, untracked_path, message in (
                (str(outside.resolve()), str(outside.resolve()), "repository-relative"),
                ("../outside.json", "../outside.json", "outside qsvt-paper"),
                ("data/../corpus.json", "data/../corpus.json", "not canonical"),
                ("./corpus.json", "corpus.json", "not canonical"),
                ("data//corpus.json", "data/corpus.json", "not canonical"),
                ("data/./corpus.json", "data/corpus.json", "not canonical"),
            ):
                with self.subTest(record_path=record_path), self.assertRaisesRegex(
                    CampaignRunError, message
                ):
                    runner._snapshot_corpus_path(corpus(record_path, untracked_path))

            link = repository / "corpus.json"
            link.symlink_to(outside)
            with self.assertRaisesRegex(CampaignRunError, "outside qsvt-paper"):
                runner._snapshot_corpus_path(corpus("corpus.json"))

            link.unlink()
            inside = repository / "other.json"
            inside.write_text("{}\n")
            link.symlink_to(inside)
            with self.assertRaisesRegex(CampaignRunError, "not canonical"):
                runner._snapshot_corpus_path(corpus("corpus.json"))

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
                    compile_contract_index=root / "missing-index.json",
                    output=root / "raw.jsonl",
                    host_inspector=lambda: manifest["configurations"][4][
                        "provenance"
                    ]["host"],
                    dependency_inspector=lambda build: build["dependency_provenance"],
                    toolchain_inspector=lambda build: build["toolchain_provenance"],
                    inherited_environment={},
                    snapshot_inspector=lambda *args, **kwargs: manifest["corpus"][
                        "snapshot"
                    ],
                )


if __name__ == "__main__":
    unittest.main()
