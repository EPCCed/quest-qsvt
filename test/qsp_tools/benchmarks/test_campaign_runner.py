from __future__ import annotations

import copy
import hashlib
import json
import os
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

import run_nlft_openmp_campaign as runner
import campaign_validation as contract
import frozen_adapter_contract as frozen
from campaign_test_fixtures import make_fixture, make_row, write_campaign
from campaign_validation import load_campaign


def _expected_build_identity(
    manifest: dict[str, object],
    implementation: dict[str, object],
    build: dict[str, object],
) -> str:
    semantic_build = {
        key: value
        for key, value in build.items()
        if key not in {"binary_sha256", "build_stamp_sha256"}
    }
    return contract.canonical_sha256(
        {
            "schema_version": manifest["schema_version"],
            "campaign_id": manifest["campaign_id"],
            "implementation": implementation,
            "build": semantic_build,
        }
    )


def _expected_description(
    manifest: dict[str, object],
    implementation: dict[str, object],
    build: dict[str, object],
) -> dict[str, object]:
    api_generation = implementation["api_generation"]
    return {
        "api_generation": api_generation,
        "build_identity_sha256": _expected_build_identity(
            manifest, implementation, build
        ),
        "cplusplus": build["cplusplus"],
        "cutoffs": (
            {
                "nlft_coefficients": 2048,
                "weiss_pointwise": 16384,
                "weiss_residual_pairs": 65536,
            }
            if api_generation == "0.4"
            else None
        ),
        "fft_backend": build["fft_backend"],
        "openmp_compiled": build["provenance"]["build"]["openmp_enabled"],
        "project_version": f'{implementation["project_generation"]}.0',
        "schema_version": "0.4.0",
        "uses_openmp": build["task_runtime"] == "openmp",
    }


def _write_bound_stamp(
    stamp: Path,
    binary: Path,
    manifest: dict[str, object],
    implementation: dict[str, object],
    build: dict[str, object],
    description: dict[str, object],
) -> None:
    if implementation["id"] in frozen.implementation_capabilities():
        evidence = stamp.parent / f'.{build["id"]}-stamp-evidence'
        install = evidence / "install"
        package_contents = {
            "lib/cmake/quest_qsvt/quest_qsvtConfig.cmake": "config",
            "lib/cmake/quest_qsvt/quest_qsvtConfigVersion.cmake": "version",
            "lib/cmake/quest_qsvt/quest_qsvtTargets.cmake": "targets",
            "include/nlft.hpp": "header",
            "include/config/eigen.hpp": "#define EIGEN_POCKETFFT_DEFAULT",
            "lib/libqsp_utils.a": "library",
        }
        package_files = []
        for relative, content in package_contents.items():
            path = install / relative
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(content)
            package_files.append(path)
        adapter_source = evidence / "adapter.cpp"
        adapter_source.write_text("// fixture adapter\n")
        tool_files = {}
        for name in ("cxx", "cmake", "ninja", "vcpkg.cmake"):
            path = evidence / "tools" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(name)
            tool_files[name] = path
        digest = lambda path: hashlib.sha256(path.read_bytes()).hexdigest()
        toolchain = {
            "compiler_id": "GNU",
            "compiler_version": "16.1.1",
            "compiler_target": "x86_64-linux-gnu",
            "cxx_executable": str(tool_files["cxx"].resolve()),
            "cxx_sha256": digest(tool_files["cxx"]),
            "cmake_executable": str(tool_files["cmake"].resolve()),
            "cmake_version": "4.1.0",
            "cmake_sha256": digest(tool_files["cmake"]),
            "ninja_executable": str(tool_files["ninja"].resolve()),
            "ninja_version": "1.13.1",
            "ninja_sha256": digest(tool_files["ninja"]),
            "generator": "Ninja",
            "vcpkg_commit": "1" * 40,
            "vcpkg_clean": True,
            "vcpkg_toolchain_file": str(tool_files["vcpkg.cmake"].resolve()),
            "vcpkg_toolchain_sha256": digest(tool_files["vcpkg.cmake"]),
            "vcpkg_triplet": "x64-linux",
            "dependency_manifest_sha256": "2" * 64,
        }
        identity = frozen.frozen_identity(implementation["id"])
        record = frozen.make_build_stamp(
            build_id=build["id"],
            implementation_id=implementation["id"],
            implementation_commit=identity["commit"],
            implementation_tree=identity["tree"],
            source_clean_before=True,
            source_clean_after=True,
            install_prefix=install,
            package_version=identity["package_version"],
            package_files=package_files,
            adapter_sources=[adapter_source],
            configure_command=["cmake", "-S", str(evidence)],
            toolchain=toolchain,
            executable=binary,
            description=description,
        )
    else:
        record = {
            "schema_version": "0.4.0",
            "build_id": build["id"],
            "implementation_id": implementation["id"],
            "implementation_commit": implementation["git_commit"],
            "build_identity_sha256": description["build_identity_sha256"],
            "executable": {
                "absolute_path": str(binary.resolve()),
                "sha256": build["binary_sha256"],
            },
            "describe": description,
        }
    encoded = json.dumps(record, sort_keys=True, separators=(",", ":")) + "\n"
    stamp.write_text(encoded)
    build["build_stamp_sha256"] = hashlib.sha256(encoded.encode()).hexdigest()


def _bind_fixture_builds(
    manifest: dict[str, object],
    harnesses: dict[str, Path],
    stamps: dict[str, Path],
) -> object:
    implementations = {
        implementation["id"]: implementation
        for implementation in manifest["implementations"]
    }
    descriptions: dict[Path, dict[str, object]] = {}
    for build in manifest["builds"]:
        binary = harnesses[build["id"]]
        binary.write_bytes(f'fixture:{build["id"]}'.encode())
        build["binary_sha256"] = hashlib.sha256(binary.read_bytes()).hexdigest()
        implementation = implementations[build["implementation_id"]]
        description = _expected_description(manifest, implementation, build)
        _write_bound_stamp(
            stamps[build["id"]],
            binary,
            manifest,
            implementation,
            build,
            description,
        )
        descriptions[binary.resolve()] = description

    return lambda executable, environment: descriptions[executable.resolve()]


def _input_contract(
    root: Path, manifest: dict[str, object]
) -> dict[str, object]:
    executable = root / "input-generator"
    executable.write_bytes(b"fixture input generator")
    identity = {
        "commit": "e" * 40,
        "binary_sha256": hashlib.sha256(executable.read_bytes()).hexdigest(),
    }
    input_root = root / "inputs"
    inventory = input_root / manifest["corpus"]["sha256"] / "bundle.json"

    def prepare(*args: object) -> tuple[Path, dict[str, str]]:
        del args
        inventory.parent.mkdir(parents=True, exist_ok=True)
        inventory.write_bytes(b"fixture inventory\n")
        return input_root, dict(identity)

    return {
        "input_generator": executable,
        "input_preparer": prepare,
        "input_generator_attestor": lambda executable, environment: dict(identity),
        "input_bundle_attestor": lambda manifest, root, generator: None,
    }


class CampaignRunnerTests(unittest.TestCase):
    def test_linux_host_identity_uses_allocation_visible_affinity(self) -> None:
        files = {
            Path("/proc/cpuinfo"): "model name : Test CPU\n",
            Path("/etc/os-release"): 'NAME="Test Linux"\nVERSION_ID="1"\n',
        }
        host = runner.inspect_live_host(
            platform_name="linux",
            text_reader=lambda path: files[path],
            affinity_reader=lambda: {2, 4, 6},
            machine_reader=lambda: "x86_64",
            kernel_release_reader=lambda: "6.12.0",
        )
        self.assertEqual(host["logical_cores"], 3)
        self.assertEqual(host["cpu_model"], "Test CPU")
        self.assertEqual(host["os_name"], "Test Linux")

    def test_host_identity_fails_closed_on_empty_affinity_or_mismatch(self) -> None:
        files = {
            Path("/proc/cpuinfo"): "model name : Test CPU\n",
            Path("/etc/os-release"): 'NAME="Test Linux"\nVERSION_ID="1"\n',
        }
        with self.assertRaisesRegex(runner.CampaignRunError, "affinity"):
            runner.inspect_live_host(
                platform_name="linux",
                text_reader=lambda path: files[path],
                affinity_reader=set,
            )
        with self.assertRaisesRegex(runner.CampaignRunError, "host identity mismatch"):
            runner.verify_live_host(
                {"cpu_model": "expected"}, inspector=lambda: {"cpu_model": "other"}
            )

    def test_parallel_environment_rejects_ambient_runtime_and_build_variables(self) -> None:
        for key in ("OMP_NUM_THREADS", "HPX_NUM_THREADS", "CC", "LD_PRELOAD"):
            with self.subTest(key=key), self.assertRaisesRegex(
                runner.CampaignRunError, "not clean"
            ):
                runner.campaign_environment({key: "unsafe"}, {"kind": "sequenced"})

    def test_openmp_environment_is_derived_from_run_executor(self) -> None:
        executor = {
            "kind": "openmp",
            "requested_workers": 4,
            "effective_workers": 4,
            "scheduler": "libomp",
            "pool": "default",
        }
        environment = runner.campaign_environment({"PATH": "/bin"}, executor)
        self.assertEqual(environment["OMP_DYNAMIC"], "FALSE")
        self.assertEqual(environment["OMP_NUM_THREADS"], "4")
        self.assertEqual(environment["PATH"], "/bin")

    def test_hpx_and_sequenced_environment_do_not_fabricate_openmp_evidence(self) -> None:
        for kind, requested in (("hpx", 4), ("sequenced", None)):
            executor = {
                "kind": kind,
                "requested_workers": requested,
                "effective_workers": requested or 1,
                "scheduler": "local-priority-fifo" if kind == "hpx" else None,
                "pool": "default" if kind == "hpx" else None,
            }
            environment = runner.campaign_environment({"PATH": "/bin"}, executor)
            self.assertNotIn("OMP_NUM_THREADS", environment)

    def test_manifest_loading_retains_corpus_and_provenance_validation(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path, _ = write_campaign(root, manifest, rows[:1])
            loaded = runner.load_validated_manifest(manifest_path)
            self.assertEqual(loaded["schema_version"], "0.4.0")

            changed = copy.deepcopy(manifest)
            changed["builds"][0]["provenance"]["build"]["cmake_generator"] = (
                "Unix Makefiles"
            )
            manifest_path, _ = write_campaign(root, changed, rows[:1])
            with self.assertRaisesRegex(runner.CampaignRunError, "Ninja"):
                runner.load_validated_manifest(manifest_path)

    def test_live_vcpkg_and_runtime_provenance_must_match_exactly(self) -> None:
        expected = {"git_commit": "a" * 40, "toolchain_sha256": "b" * 64}
        self.assertEqual(
            runner.verify_live_identity(expected, inspector=lambda: copy.deepcopy(expected)),
            expected,
        )
        with self.assertRaisesRegex(runner.CampaignRunError, "identity mismatch"):
            runner.verify_live_identity(
                expected,
                inspector=lambda: {
                    "git_commit": "a" * 40,
                    "toolchain_sha256": "c" * 64,
                },
            )

    def test_binary_and_build_stamp_hashes_are_attested(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            binary = root / "harness"
            stamp = root / "build-stamp.json"
            binary.write_bytes(b"binary")
            stamp.write_bytes(b"stamp")
            build = {
                "binary_sha256": hashlib.sha256(b"binary").hexdigest(),
                "build_stamp_sha256": hashlib.sha256(b"stamp").hexdigest(),
            }
            runner.verify_build_artifacts(build, binary=binary, build_stamp=stamp)
            binary.write_bytes(b"changed")
            with self.assertRaisesRegex(runner.CampaignRunError, "binary"):
                runner.verify_build_artifacts(build, binary=binary, build_stamp=stamp)

    def test_build_description_json_is_strict_and_type_safe(self) -> None:
        valid = {
            "api_generation": "0.4",
            "build_identity_sha256": "a" * 64,
            "cplusplus": 202302,
            "cutoffs": {
                "nlft_coefficients": 2048,
                "weiss_pointwise": 16384,
                "weiss_residual_pairs": 65536,
            },
            "fft_backend": "pocketfft",
            "openmp_compiled": True,
            "project_version": "0.4.0",
            "schema_version": "0.4.0",
            "uses_openmp": True,
        }
        self.assertEqual(
            runner.parse_build_description(json.dumps(valid)), valid
        )
        malformed = {
            "malformed": "{",
            "duplicate": '{"schema_version":"0.4.0","schema_version":"0.4.0"}',
            "unknown": json.dumps({**valid, "unknown": 1}),
            "missing": json.dumps(
                {key: value for key, value in valid.items() if key != "cplusplus"}
            ),
            "boolean-cplusplus": json.dumps({**valid, "cplusplus": True}),
            "unknown-cutoff": json.dumps(
                {**valid, "cutoffs": {**valid["cutoffs"], "unknown": 1}}
            ),
        }
        for label, encoded in malformed.items():
            with self.subTest(label=label), self.assertRaises(
                runner.CampaignRunError
            ):
                runner.parse_build_description(encoded)

    def test_build_description_endpoint_runs_under_the_supplied_environment(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            executable = Path(tmp) / "describe-harness"
            description = {
                "api_generation": "0.4",
                "build_identity_sha256": "a" * 64,
                "cplusplus": 202302,
                "cutoffs": {
                    "nlft_coefficients": 2048,
                    "weiss_pointwise": 16384,
                    "weiss_residual_pairs": 65536,
                },
                "fft_backend": "pocketfft",
                "openmp_compiled": True,
                "project_version": "0.4.0",
                "schema_version": "0.4.0",
                "uses_openmp": True,
            }
            executable.write_text(
                "#!/usr/bin/env python3\n"
                "import os, sys\n"
                "if sys.argv != [sys.argv[0], '--describe-build']:\n"
                "    raise SystemExit(7)\n"
                "if os.environ.get('CONTRACT_MARKER') != 'present':\n"
                "    raise SystemExit(8)\n"
                f"print({json.dumps(json.dumps(description))})\n"
            )
            executable.chmod(0o755)

            actual = runner.run_build_description(
                executable,
                {"PATH": os.environ["PATH"], "CONTRACT_MARKER": "present"},
            )

        self.assertEqual(actual, description)

    def test_input_generator_description_is_strict_and_nonzero(self) -> None:
        valid = {
            "generator_commit": "a" * 40,
            "schema_version": "nlft-input-bundle-1",
        }
        self.assertEqual(
            runner.parse_input_generator_description(json.dumps(valid)), valid
        )
        for encoded in (
            "{}",
            '{"generator_commit":"' + "a" * 40 + '","generator_commit":"'
            + "a" * 40
            + '","schema_version":"nlft-input-bundle-1"}',
            json.dumps({**valid, "unknown": 1}),
            json.dumps({**valid, "generator_commit": "0" * 40}),
            json.dumps({**valid, "schema_version": "other"}),
        ):
            with self.subTest(encoded=encoded), self.assertRaises(
                runner.CampaignRunError
            ):
                runner.parse_input_generator_description(encoded)

    def test_input_inventory_binds_generator_complete_files_and_live_hashes(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            generator = {"commit": "a" * 40, "binary_sha256": "b" * 64}
            corpus_sha = manifest["corpus"]["sha256"]
            bundle = root / "inputs" / corpus_sha
            case = manifest["cases"][0]
            for scope in contract.SCOPES:
                input_path = runner._input_file(
                    root / "inputs", corpus_sha, case["case_id"], scope
                )
                input_path.parent.mkdir(parents=True, exist_ok=True)
                input_path.write_bytes(f"input:{scope}".encode())
                reference_sha = None
                reference_authority = None
                if scope == "forward_only":
                    reference = runner._input_file(
                        root / "inputs",
                        corpus_sha,
                        case["case_id"],
                        scope,
                        "reference",
                    )
                    reference.write_bytes(b"reference")
                    reference_sha = hashlib.sha256(reference.read_bytes()).hexdigest()
                    reference_authority = "independent-direct-recurrence-v1"
                evidence = {
                    "schema_version": "nlft-input-1",
                    "identity": {
                        "corpus_sha256": corpus_sha,
                        "case_id": case["case_id"],
                        "scope_id": scope,
                        "degree": case["degree"],
                    },
                    "input_sha256": hashlib.sha256(input_path.read_bytes()).hexdigest(),
                    "reference_sha256": reference_sha,
                    "reference_authority": reference_authority,
                    "resource_policy": (
                        {
                            "policy_id": runner._common_policy_id(case["degree"]),
                            "admitted": True,
                            "logical_work": 1,
                            "work_limit": 1 << 33,
                            "workspace_limit_bytes": 1 << 30,
                        }
                        if scope == "inverse_only"
                        else None
                    ),
                    "expected_failure": None,
                    "generator_commit": generator["commit"],
                    "generator_binary_sha256": generator["binary_sha256"],
                }
                input_path.with_suffix(".evidence.json").write_text(
                    json.dumps(evidence, separators=(",", ":")) + "\n"
                )
            files = sorted(
                (path for path in bundle.rglob("*") if path.is_file()), key=str
            )
            case_ids = [case["case_id"]]
            entry_ids = [
                f"{case['case_id']}|{case['degree']}|{scope}"
                for scope in contract.SCOPES
            ]
            inventory = {
                "schema_version": "nlft-input-bundle-1",
                "corpus_sha256": corpus_sha,
                "ordered_case_ids_sha256": contract.canonical_sha256(case_ids),
                "ordered_entry_ids_sha256": contract.canonical_sha256(entry_ids),
                "entry_count": len(entry_ids),
                "files": [
                    {
                        "path": path.relative_to(bundle).as_posix(),
                        "sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
                    }
                    for path in files
                ],
                "generator_commit": generator["commit"],
                "generator_binary_sha256": generator["binary_sha256"],
            }
            (bundle / "bundle.json").write_text(
                json.dumps(inventory, separators=(",", ":")) + "\n"
            )
            runner.attest_input_bundle(manifest, root / "inputs", generator)

            victim = next(path for path in files if path.suffix == ".qnlft")
            original = victim.read_bytes()
            victim.write_bytes(b"mutated")
            with self.assertRaisesRegex(runner.CampaignRunError, "live bytes"):
                runner.attest_input_bundle(manifest, root / "inputs", generator)
            victim.write_bytes(original)
            extra = bundle / "extra"
            extra.write_bytes(b"extra")
            with self.assertRaisesRegex(runner.CampaignRunError, "extras"):
                runner.attest_input_bundle(manifest, root / "inputs", generator)

    def test_input_evidence_policy_and_failure_shapes_fail_closed(self) -> None:
        valid_resource = {
            "policy_id": runner._common_policy_id(10),
            "admitted": True,
            "logical_work": 1,
            "work_limit": 1 << 33,
            "workspace_limit_bytes": 1 << 30,
        }
        base = {
            "reference_sha256": None,
            "reference_authority": None,
            "resource_policy": valid_resource,
            "expected_failure": None,
        }
        runner._validate_input_evidence_shape(base, "inverse_only", 10)

        for mutation in (
            {**base, "resource_policy": {**valid_resource, "admitted": None}},
            {**base, "resource_policy": {**valid_resource, "logical_work": 0}},
            {**base, "resource_policy": {**valid_resource, "work_limit": float(1 << 33)}},
            {
                **base,
                "resource_policy": {**valid_resource, "admitted": False},
                "expected_failure": {
                    "stage": "admission",
                    "code": "InvalidPolynomial",
                    "admission": False,
                },
            },
            {
                **base,
                "reference_sha256": "a" * 64,
                "reference_authority": None,
            },
        ):
            with self.subTest(mutation=mutation), self.assertRaises(
                runner.CampaignRunError
            ):
                runner._validate_input_evidence_shape(mutation, "inverse_only", 10)

    def test_input_json_rejects_unknown_encoding_and_trailing_bytes(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "evidence.json"
            path.write_text('{"value":1}\n')
            self.assertEqual(
                runner._strict_json_file(path, 1024, "fixture"), {"value": 1}
            )
            for encoded in ('{ "value":1}\n', '{"value":1}\n\n', '{"value":1}x'):
                path.write_text(encoded)
                with self.subTest(encoded=encoded), self.assertRaises(
                    runner.CampaignRunError
                ):
                    runner._strict_json_file(path, 1024, "fixture")

    def test_matching_stamp_and_live_description_are_bound_to_manifest(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            implementation = manifest["implementations"][1]
            build = manifest["builds"][1]
            binary = root / "harness"
            stamp = root / "build-stamp.json"
            binary.write_bytes(b"campaign harness")
            build["binary_sha256"] = hashlib.sha256(binary.read_bytes()).hexdigest()
            description = _expected_description(manifest, implementation, build)
            _write_bound_stamp(
                stamp, binary, manifest, implementation, build, description
            )

            runner.attest_build_contract(
                manifest,
                implementation,
                build,
                binary,
                stamp,
                {"PATH": "/bin", "OMP_DYNAMIC": "FALSE", "OMP_NUM_THREADS": "1"},
                description_runner=lambda executable, environment: description,
            )

    def test_stamp_and_live_description_mismatches_fail_closed(self) -> None:
        mismatch_fields = (
            ("schema", "schema_version", "0.3.0"),
            ("api", "api_generation", "0.3"),
            ("project", "project_version", "0.3.0"),
            ("openmp-compiled", "openmp_compiled", False),
            ("openmp-routing", "uses_openmp", False),
            ("cutoff", "cutoffs", None),
            ("cplusplus", "cplusplus", 202002),
            ("build-identity", "build_identity_sha256", "f" * 64),
        )
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            implementation = manifest["implementations"][1]
            build = manifest["builds"][1]
            binary = root / "harness"
            stamp = root / "build-stamp.json"
            binary.write_bytes(b"campaign harness")
            build["binary_sha256"] = hashlib.sha256(binary.read_bytes()).hexdigest()
            expected = _expected_description(manifest, implementation, build)
            _write_bound_stamp(stamp, binary, manifest, implementation, build, expected)
            environment = {
                "PATH": "/bin",
                "OMP_DYNAMIC": "FALSE",
                "OMP_NUM_THREADS": "1",
            }

            for label, field, value in mismatch_fields:
                with self.subTest(label=label), self.assertRaisesRegex(
                    runner.CampaignRunError, "described build"
                ):
                    actual = {**expected, field: value}
                    runner.attest_build_contract(
                        manifest,
                        implementation,
                        build,
                        binary,
                        stamp,
                        environment,
                        description_runner=lambda executable, env, actual=actual: actual,
                    )

            changed_stamp = json.loads(stamp.read_text())
            changed_stamp["describe"]["cplusplus"] = 202002
            changed_encoded = (
                json.dumps(changed_stamp, sort_keys=True, separators=(",", ":"))
                + "\n"
            )
            stamp.write_text(changed_encoded)
            build["build_stamp_sha256"] = hashlib.sha256(
                changed_encoded.encode()
            ).hexdigest()
            with self.assertRaisesRegex(
                runner.CampaignRunError, "build stamp|described build"
            ):
                runner.attest_build_contract(
                    manifest,
                    implementation,
                    build,
                    binary,
                    stamp,
                    environment,
                    description_runner=lambda executable, env: expected,
                )

            _write_bound_stamp(stamp, binary, manifest, implementation, build, expected)

            for label, encoded in (
                ("opaque", "{}\n"),
                ("malformed", "{\n"),
                ("duplicate", '{"schema_version":"0.4.0","schema_version":"0.4.0"}\n'),
            ):
                with self.subTest(stamp=label), self.assertRaises(
                    runner.CampaignRunError
                ):
                    stamp.write_text(encoded)
                    build["build_stamp_sha256"] = hashlib.sha256(
                        encoded.encode()
                    ).hexdigest()
                    runner.attest_build_contract(
                        manifest,
                        implementation,
                        build,
                        binary,
                        stamp,
                        environment,
                        description_runner=lambda executable, env: expected,
                    )

    def test_dry_run_plan_is_declarative_and_build_reuse_is_visible(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path, _ = write_campaign(root, manifest, rows[:1])
            harnesses = {
                "serial-pocketfft": Path("/build/serial-harness"),
                "openmp-pocketfft": Path("/build/openmp-harness"),
            }
            plan = runner.dry_run_plan(manifest_path, harnesses)

        self.assertEqual(len(plan), 12)
        candidate_commands = [
            command for command in plan if "--build-id=openmp-pocketfft" in command
        ]
        self.assertEqual(len(candidate_commands), 8)
        self.assertEqual(
            {command[0] for command in candidate_commands}, {"/build/openmp-harness"}
        )
        self.assertTrue(
            any("--requested-workers=1" in command for command in candidate_commands)
        )
        self.assertTrue(
            any("--requested-workers=4" in command for command in candidate_commands)
        )

    def test_dry_run_filters_run_case_and_scope_without_reserved_names(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest["runs"][2]["id"] = "renamed-run"
            for comparison in manifest["comparisons"]:
                if comparison["reference_run_id"] == "candidate-4":
                    comparison["reference_run_id"] = "renamed-run"
                if comparison["target_run_id"] == "candidate-4":
                    comparison["target_run_id"] = "renamed-run"
            manifest_path, _ = write_campaign(root, manifest, rows[:1])
            plan = runner.dry_run_plan(
                manifest_path,
                {
                    "serial-pocketfft": Path("/serial"),
                    "openmp-pocketfft": Path("/candidate"),
                },
                run_id="renamed-run",
                case_id="case_000",
                scope="forward_only",
            )
        self.assertEqual(len(plan), 1)
        self.assertIn("--run-id=renamed-run", plan[0])

    def test_missing_or_unknown_harness_build_mapping_fails_closed(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path, _ = write_campaign(root, manifest, rows[:1])
            with self.assertRaisesRegex(runner.CampaignRunError, "missing harness"):
                runner.dry_run_plan(
                    manifest_path, {"serial-pocketfft": Path("/serial")}
                )
            with self.assertRaisesRegex(runner.CampaignRunError, "unknown build"):
                runner.dry_run_plan(
                    manifest_path,
                    {
                        "serial-pocketfft": Path("/serial"),
                        "openmp-pocketfft": Path("/candidate"),
                        "unknown": Path("/unknown"),
                    },
                )

    def test_cli_dry_run_prints_only_the_validated_plan(self) -> None:
        arguments = [
            "dry-run",
            "--manifest",
            "/evidence/manifest.json",
            "--harness",
            "build-a=/build/a",
        ]
        with mock.patch.object(
            runner, "dry_run_plan", return_value=[["/build/a", "--dry-run"]]
        ) as planner, mock.patch("builtins.print") as printer:
            self.assertEqual(runner.main(arguments), 0)
        planner.assert_called_once_with(
            Path("/evidence/manifest.json"),
            {"build-a": Path("/build/a")},
            run_id=None,
            case_id=None,
            scope=None,
        )
        printer.assert_called_once_with("/build/a --dry-run")

    def test_duplicate_cli_harness_mapping_is_rejected(self) -> None:
        arguments = [
            "dry-run",
            "--manifest",
            "/evidence/manifest.json",
            "--harness",
            "build-a=/build/a",
            "--harness",
            "build-a=/build/b",
        ]
        with mock.patch("sys.stderr"):
            self.assertEqual(runner.main(arguments), 2)

    def test_supplied_attested_harness_executes_and_atomically_publishes_rows(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            manifest["comparisons"] = [manifest["comparisons"][0]]
            harnesses = {
                "serial-pocketfft": root / "serial-harness",
                "openmp-pocketfft": root / "openmp-harness",
            }
            stamps = {
                "serial-pocketfft": root / "serial-stamp",
                "openmp-pocketfft": root / "openmp-stamp",
            }
            description_runner = _bind_fixture_builds(manifest, harnesses, stamps)
            manifest_path, _ = write_campaign(root, manifest, [])
            attested: list[str] = []
            observed_environments: list[dict[str, str]] = []

            def execute(command: list[str], *, env: dict[str, str]) -> object:
                options = dict(
                    argument[2:].split("=", maxsplit=1)
                    for argument in command[1:]
                    if argument.startswith("--") and "=" in argument
                )
                run = next(
                    item for item in manifest["runs"] if item["id"] == options["run-id"]
                )
                case = manifest["cases"][0]
                row = make_row(manifest, run, case, options["scope"])
                Path(options["output"]).write_text(json.dumps(row) + "\n")
                observed_environments.append(env)
                return SimpleNamespace(returncode=0)

            count = runner.run_campaign(
                manifest_path,
                harnesses,
                stamps,
                root / "timing.jsonl",
                run_id="candidate-1",
                case_id="case_000",
                scope="inverse_only",
                inherited_environment={"PATH": "/bin"},
                attestor=lambda build, binary, stamp: attested.append(build["id"]),
                description_runner=description_runner,
                subprocess_runner=execute,
                **_input_contract(root, manifest),
            )
            campaign = load_campaign(
                manifest_path, root / "timing.jsonl", allow_partial=True
            )

        self.assertEqual(count, 0)
        self.assertEqual(len(campaign.rows), 1)
        self.assertEqual(attested, ["openmp-pocketfft", "openmp-pocketfft"])
        self.assertEqual(observed_environments[0]["OMP_NUM_THREADS"], "1")

    def test_resume_skips_existing_identity_and_never_overwrites_it(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            manifest["comparisons"] = [manifest["comparisons"][0]]
            harnesses = {
                "serial-pocketfft": root / "serial",
                "openmp-pocketfft": root / "openmp",
            }
            stamps = {
                "serial-pocketfft": root / "serial-stamp",
                "openmp-pocketfft": root / "openmp-stamp",
            }
            description_runner = _bind_fixture_builds(manifest, harnesses, stamps)
            existing = make_row(
                manifest,
                manifest["runs"][1],
                manifest["cases"][0],
                "inverse_only",
            )
            manifest_path, output = write_campaign(root, manifest, [existing])
            original = output.read_bytes()
            calls = 0

            def execute(command: list[str], *, env: dict[str, str]) -> object:
                del command, env
                nonlocal calls
                calls += 1
                return SimpleNamespace(returncode=0)

            count = runner.run_campaign(
                manifest_path,
                harnesses,
                stamps,
                output,
                run_id="candidate-1",
                case_id="case_000",
                scope="inverse_only",
                inherited_environment={"PATH": "/bin"},
                attestor=lambda *_: None,
                description_runner=description_runner,
                subprocess_runner=execute,
                **_input_contract(root, manifest),
            )
            unchanged = output.read_bytes()

        self.assertEqual(count, 0)
        self.assertEqual(calls, 0)
        self.assertEqual(unchanged, original)

    def test_resume_rejects_a_harness_whose_description_changed(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            manifest["comparisons"] = [manifest["comparisons"][0]]
            implementation = manifest["implementations"][1]
            build = manifest["builds"][1]
            binary = root / "openmp"
            stamp = root / "openmp-stamp.json"
            binary.write_bytes(b"campaign harness")
            build["binary_sha256"] = hashlib.sha256(binary.read_bytes()).hexdigest()
            expected = _expected_description(manifest, implementation, build)
            _write_bound_stamp(stamp, binary, manifest, implementation, build, expected)
            existing = make_row(
                manifest,
                manifest["runs"][1],
                manifest["cases"][0],
                "inverse_only",
            )
            manifest_path, output = write_campaign(root, manifest, [existing])
            mismatched = {**expected, "cplusplus": 202002}

            with self.assertRaisesRegex(runner.CampaignRunError, "described build"):
                runner.run_campaign(
                    manifest_path,
                    {
                        "serial-pocketfft": root / "serial",
                        "openmp-pocketfft": binary,
                    },
                    {
                        "serial-pocketfft": root / "serial-stamp",
                        "openmp-pocketfft": stamp,
                    },
                    output,
                    run_id="candidate-1",
                    case_id="case_000",
                    scope="inverse_only",
                    inherited_environment={"PATH": "/bin"},
                    attestor=lambda *_: None,
                    description_runner=lambda executable, environment: mismatched,
                    subprocess_runner=lambda command, *, env: self.fail(
                        "resume must not measure an existing row"
                    ),
                    **_input_contract(root, manifest),
                )

    def test_subprocess_failure_or_mismatched_delta_cannot_mutate_output(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            manifest["comparisons"] = [manifest["comparisons"][0]]
            harnesses = {
                "serial-pocketfft": root / "serial",
                "openmp-pocketfft": root / "openmp",
            }
            build_stamps = {
                "serial-pocketfft": root / "serial-stamp",
                "openmp-pocketfft": root / "openmp-stamp",
            }
            description_runner = _bind_fixture_builds(
                manifest, harnesses, build_stamps
            )
            existing = make_row(
                manifest,
                manifest["runs"][0],
                manifest["cases"][0],
                "inverse_only",
            )
            manifest_path, output = write_campaign(root, manifest, [existing])
            original = output.read_bytes()
            common = dict(
                manifest_path=manifest_path,
                harnesses=harnesses,
                build_stamps=build_stamps,
                output=output,
                run_id="candidate-1",
                case_id="case_000",
                scope="inverse_only",
                inherited_environment={"PATH": "/bin"},
                attestor=lambda *_: None,
                description_runner=description_runner,
                **_input_contract(root, manifest),
            )
            self.assertEqual(
                runner.run_campaign(
                    **common,
                    subprocess_runner=lambda command, *, env: SimpleNamespace(
                        returncode=9
                    ),
                ),
                9,
            )
            self.assertEqual(output.read_bytes(), original)

            def mismatched(command: list[str], *, env: dict[str, str]) -> object:
                del env
                output_arg = next(
                    argument for argument in command if argument.startswith("--output=")
                )
                wrong = make_row(
                    manifest,
                    manifest["runs"][2],
                    manifest["cases"][0],
                    "inverse_only",
                )
                Path(output_arg.partition("=")[2]).write_text(json.dumps(wrong) + "\n")
                return SimpleNamespace(returncode=0)

            with self.assertRaisesRegex(runner.CampaignRunError, "expected measurement"):
                runner.run_campaign(**common, subprocess_runner=mismatched)
            self.assertEqual(output.read_bytes(), original)
            self.assertEqual(list(root.glob(".*.delta.*")), [])
            self.assertEqual(list(root.glob(".*.stage.*")), [])

    def test_existing_invalid_output_fails_before_execution(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            manifest_path, output = write_campaign(root, manifest, [])
            output.write_text("not-json\n")
            with self.assertRaisesRegex(runner.CampaignRunError, "existing output"):
                runner.run_campaign(
                    manifest_path,
                    {
                        "serial-pocketfft": root / "serial",
                        "openmp-pocketfft": root / "openmp",
                    },
                    {
                        "serial-pocketfft": root / "serial-stamp",
                        "openmp-pocketfft": root / "openmp-stamp",
                    },
                    output,
                    inherited_environment={"PATH": "/bin"},
                    attestor=lambda *_: None,
                    subprocess_runner=lambda command, *, env: SimpleNamespace(
                        returncode=0
                    ),
                    **_input_contract(root, manifest),
                )

    def test_live_attestation_checks_host_compiler_vcpkg_and_runtime(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            build = manifest["builds"][1]
            binary = root / "binary"
            stamp = root / "stamp"
            binary.write_bytes(b"binary")
            stamp.write_bytes(b"stamp")
            build["binary_sha256"] = hashlib.sha256(b"binary").hexdigest()
            build["build_stamp_sha256"] = hashlib.sha256(b"stamp").hexdigest()
            observed: list[str] = []

            runner.attest_live_build(
                build,
                binary,
                stamp,
                host_inspector=lambda: copy.deepcopy(build["provenance"]["host"]),
                compiler_inspector=lambda provenance: (
                    observed.append("compiler") or copy.deepcopy(provenance)
                ),
                vcpkg_inspector=lambda provenance: (
                    observed.append("vcpkg") or copy.deepcopy(provenance)
                ),
                runtime_inspector=lambda provenance: (
                    observed.append("runtime") or copy.deepcopy(provenance)
                ),
            )

        self.assertEqual(observed, ["compiler", "vcpkg", "runtime"])


if __name__ == "__main__":
    unittest.main()
