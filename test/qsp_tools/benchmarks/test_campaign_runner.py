from __future__ import annotations

import copy
import hashlib
import json
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

import run_nlft_openmp_campaign as runner
from campaign_test_fixtures import make_fixture, make_row, write_campaign
from campaign_validation import load_campaign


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

        self.assertEqual(len(plan), 14)
        candidate_commands = [
            command for command in plan if "--build-id=openmp-pocketfft" in command
        ]
        self.assertEqual(len(candidate_commands), 10)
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
            manifest_path, _ = write_campaign(root, manifest, [])
            harnesses = {
                "serial-pocketfft": root / "serial-harness",
                "openmp-pocketfft": root / "openmp-harness",
            }
            stamps = {
                "serial-pocketfft": root / "serial-stamp",
                "openmp-pocketfft": root / "openmp-stamp",
            }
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
                subprocess_runner=execute,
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
                {
                    "serial-pocketfft": root / "serial",
                    "openmp-pocketfft": root / "openmp",
                },
                {
                    "serial-pocketfft": root / "serial-stamp",
                    "openmp-pocketfft": root / "openmp-stamp",
                },
                output,
                run_id="candidate-1",
                case_id="case_000",
                scope="inverse_only",
                inherited_environment={"PATH": "/bin"},
                attestor=lambda *_: None,
                subprocess_runner=execute,
            )
            unchanged = output.read_bytes()

        self.assertEqual(count, 0)
        self.assertEqual(calls, 0)
        self.assertEqual(unchanged, original)

    def test_subprocess_failure_or_mismatched_delta_cannot_mutate_output(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            manifest["comparisons"] = [manifest["comparisons"][0]]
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
                harnesses={
                    "serial-pocketfft": root / "serial",
                    "openmp-pocketfft": root / "openmp",
                },
                build_stamps={
                    "serial-pocketfft": root / "serial-stamp",
                    "openmp-pocketfft": root / "openmp-stamp",
                },
                output=output,
                run_id="candidate-1",
                case_id="case_000",
                scope="inverse_only",
                inherited_environment={"PATH": "/bin"},
                attestor=lambda *_: None,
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
