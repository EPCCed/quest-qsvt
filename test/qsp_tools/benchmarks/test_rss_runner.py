from __future__ import annotations

import hashlib
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import run_nlft_openmp_campaign as runner
import campaign_sidecars as sidecars
import frozen_adapter_contract as frozen
from campaign_test_fixtures import make_fixture, write_campaign
from test_campaign_runner import _bind_fixture_builds, _input_contract, _mutate_campaign_identity


def _rss_manifest(root: Path, *, pair_count: int = 2) -> tuple[dict, Path]:
    manifest, rows = make_fixture(root, case_count=1)
    run = manifest["runs"][1]
    run["record_kinds"] = ["timing", "rss"]
    manifest["measurement_tools"] = [
        {
            "id": "gnu-time",
            "adapter_kind": "gnu-time-v1",
            "invocation": ["-v", "-o", "{report}", "--"],
            "absolute_path": "/usr/bin/time",
            "resolved_path": "/usr/bin/time",
            "version": "time (GNU Time) 1.9",
            "version_output_sha256": "1" * 64,
            "binary_sha256": "2" * 64,
            "native_unit": "KiB",
        }
    ]
    manifest["rss_plans"] = [
        {
            "id": "candidate-rss",
            "run_id": run["id"],
            "case_id": manifest["cases"][0]["case_id"],
            "scope_contract_id": "inverse_only",
            "pair_count": pair_count,
            "measurement_tool_id": "gnu-time",
            "launch_order": "alternating-control-case-v1",
            "control_contract": {
                "schema_version": "nlft-rss-control-1",
                "input_admission": True,
                "runtime_initialization": True,
                "execution_count": 0,
                "validation_count": 0,
            },
        }
    ]
    manifest_path, _ = write_campaign(root, manifest, rows[:1])
    return manifest, manifest_path


def _rss_execution_fixture(
    root: Path, *, pair_count: int = 2
) -> tuple[dict, Path, dict[str, Path], dict[str, Path], object, dict[str, object]]:
    manifest, _ = _rss_manifest(root, pair_count=pair_count)
    harnesses = {
        build["id"]: root / f"{build['id']}.harness" for build in manifest["builds"]
    }
    stamps = {
        build["id"]: root / f"{build['id']}.stamp.json"
        for build in manifest["builds"]
    }
    description_runner = _bind_fixture_builds(manifest, harnesses, stamps)
    manifest_path, _ = write_campaign(root, manifest, [])
    selected_build = manifest["rss_plans"][0]["run_id"]
    run = next(item for item in manifest["runs"] if item["id"] == selected_build)
    build_id = run["build_id"]
    return (
        manifest,
        manifest_path,
        {build_id: harnesses[build_id]},
        {build_id: stamps[build_id]},
        description_runner,
        _input_contract(root, manifest),
    )


def _successful_child(
    manifest: dict,
    inventory_sha256: str,
    observed_roles: list[str],
):
    run = next(
        item for item in manifest["runs"] if item["id"] == manifest["rss_plans"][0]["run_id"]
    )
    case = manifest["cases"][0]

    def execute(
        command: list[str], *, environment: dict[str, str], affinity: set[int]
    ) -> runner.ChildCapture:
        role = runner._command_option(command, "observation-role")
        observed_roles.append(role)
        report = Path(command[command.index("-o") + 1])
        report.write_bytes(
            b'\tCommand being timed: "fixture --one-shot"\n'
            b"\tMaximum resident set size (kbytes): 64\n"
            b"\tExit status: 0\n"
        )
        evidence_path = Path(runner._command_option(command, "child-evidence-output"))
        correctness_evidence = {
            field: None for field in sidecars.CORRECTNESS_EVIDENCE_KEYS
        }
        if role == "case":
            correctness_evidence["gamma_count"] = case["degree"] + 1
        correctness = {
            "passed": None if role == "control" else True,
            "error_stage": None,
            "error_code": None,
            "evidence": correctness_evidence,
        }
        unavailable = [
            f"correctness.evidence.{field}"
            for field, value in correctness_evidence.items()
            if value is None
        ]
        unavailable.extend(["correctness.error_stage", "correctness.error_code"])
        if role == "control":
            unavailable.append("correctness.passed")
        if run["executor"]["requested_workers"] is None:
            unavailable.append("executor.requested_workers")
        for field in ("hpx_version", "scheduler", "pool"):
            if run["executor"][field] is None:
                unavailable.append(f"executor.{field}")
        child = {
            "schema_version": "nlft-child-evidence-1",
            "measurement_kind": "rss",
            "observation_role": role,
            "implementation_id": runner._command_option(command, "implementation-id"),
            "build_id": runner._command_option(command, "build-id"),
            "run_id": runner._command_option(command, "run-id"),
            "case_id": runner._command_option(command, "case-id"),
            "scope_id": runner._command_option(command, "scope"),
            "timed_input_sha256": "c" * 64,
            "input_inventory_sha256": inventory_sha256,
            "environment_sha256": run["environment"]["sha256"],
            "executor": {
                "kind": run["executor"]["kind"],
                "hpx_version": run["executor"]["hpx_version"],
                "requested_workers": run["executor"]["requested_workers"],
                "observed_workers": run["executor"]["effective_workers"],
                "scheduler": run["executor"]["scheduler"],
                "pool": run["executor"]["pool"],
            },
            "affinity": {"kind": "cpu-set", "cpus": sorted(affinity)},
            "setup_status": "ok",
            "execution_count": 0 if role == "control" else 1,
            "validation_count": 0 if role == "control" else 1,
            "correctness": correctness,
            "unavailable_evidence": sorted(unavailable),
        }
        evidence_path.write_bytes(sidecars.canonical_json_bytes(child))
        self_capture = runner.BoundedCapture(b"", 0)
        return runner.ChildCapture(0, self_capture, self_capture)

    return execute


class RssRunnerTests(unittest.TestCase):
    def test_active_hpx_fixture_does_not_reuse_a_frozen_openmp_commit(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            manifest, _ = make_fixture(Path(tmp), case_count=1)
        candidate = next(
            implementation
            for implementation in manifest["implementations"]
            if implementation["id"] == "hpx-0.4"
        )
        frozen_commits = {
            capability["commit"]
            for capability in frozen.implementation_capabilities().values()
        }
        self.assertNotIn(candidate["git_commit"], frozen_commits)

    def test_child_evidence_parser_distinguishes_missing_malformed_and_multiple(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            missing = root / "missing.json"
            self.assertEqual(
                runner.read_child_evidence(missing),
                (None, "rss.child_evidence_missing"),
            )

            evidence = root / "evidence.json"
            evidence.write_text(json.dumps({"identity": "one"}) + "\n")
            self.assertEqual(
                runner.read_child_evidence(evidence),
                ({"identity": "one"}, None),
            )

            evidence.write_text("{}\n{}\n")
            self.assertEqual(
                runner.read_child_evidence(evidence),
                (None, "rss.child_evidence_multiple"),
            )
            evidence.write_text("{}\n{}\n{}\n")
            self.assertEqual(
                runner.read_child_evidence(evidence),
                (None, "rss.child_evidence_multiple"),
            )
            evidence.write_bytes(b"{not-json}\n")
            self.assertEqual(
                runner.read_child_evidence(evidence),
                (None, "rss.child_evidence_malformed"),
            )

    def test_file_capture_retains_only_the_bounded_prefix_and_observed_size(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "report.txt"
            path.write_bytes(b"x" * ((1 << 20) + 3))
            capture = runner.read_bounded_file(path)
            with self.assertRaisesRegex(runner.CampaignRunError, "limit"):
                runner.read_bounded_file(path, limit=0)
            with self.assertRaisesRegex(runner.CampaignRunError, "limit"):
                runner.read_bounded_file(path, limit=(1 << 20) + 1)
        self.assertEqual(len(capture.prefix), 1 << 20)
        self.assertEqual(capture.observed_bytes, (1 << 20) + 3)
        self.assertTrue(capture.truncated)

    def test_measurement_tool_version_probe_uses_the_closed_c_locale(self) -> None:
        completed = mock.Mock(returncode=0, stdout=b"time (GNU Time) 1.9\n", stderr=b"")
        with mock.patch.object(runner.subprocess, "run", return_value=completed) as run:
            self.assertEqual(
                runner._measurement_tool_version(Path("/usr/bin/time")),
                completed.stdout,
            )
        run.assert_called_once_with(
            ["/usr/bin/time", "--version"],
            check=False,
            capture_output=True,
            env={"LC_ALL": "C"},
        )

    def test_measurement_tool_is_rehashed_resolved_and_version_attested(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            tool_path = root / "time"
            tool_path.write_bytes(b"fake GNU Time")
            tool_path.chmod(0o755)
            version_output = b"time (GNU Time) 1.9\nfixture\n"
            tool = {
                "id": "gnu-time",
                "adapter_kind": "gnu-time-v1",
                "invocation": ["-v", "-o", "{report}", "--"],
                "absolute_path": str(tool_path),
                "resolved_path": str(tool_path.resolve()),
                "version": "time (GNU Time) 1.9",
                "version_output_sha256": hashlib.sha256(version_output).hexdigest(),
                "binary_sha256": hashlib.sha256(tool_path.read_bytes()).hexdigest(),
                "native_unit": "KiB",
            }
            self.assertEqual(
                runner.attest_measurement_tool(
                    tool, version_runner=lambda _: version_output
                ),
                tool,
            )
            tool_path.write_bytes(b"changed")
            with self.assertRaisesRegex(runner.CampaignRunError, "binary"):
                runner.attest_measurement_tool(
                    tool, version_runner=lambda _: version_output
                )

    def test_linux_affinity_contract_is_closed_and_canonical(self) -> None:
        self.assertEqual(runner.parse_cpu_affinity("cpu-set:0-2,5"), {0, 1, 2, 5})
        for value in (
            "0-2",
            "cpu-set:",
            "cpu-set:2-1",
            "cpu-set:1,1",
            "cpu-set:1024",
            "cpu-set:1023-1024",
        ):
            with self.subTest(value=value), self.assertRaisesRegex(
                runner.CampaignRunError, "affinity"
            ):
                runner.parse_cpu_affinity(value)

        self.assertEqual(
            runner.attest_cpu_affinity(
                "cpu-set:2,4", affinity_reader=lambda: {1, 2, 3, 4}
            ),
            {2, 4},
        )
        with self.assertRaisesRegex(runner.CampaignRunError, "allocation"):
            runner.attest_cpu_affinity(
                "cpu-set:2,5", affinity_reader=lambda: {1, 2, 3, 4}
            )

    @unittest.skipUnless(hasattr(os, "sched_getaffinity"), "Linux affinity required")
    def test_child_output_is_drained_but_only_one_mib_prefix_is_retained(self) -> None:
        cpu = min(os.sched_getaffinity(0))
        capture = runner.execute_bounded_child(
            [
                sys.executable,
                "-c",
                "import sys; sys.stdout.buffer.write(b'x' * ((1 << 20) + 17))",
            ],
            environment={"LC_ALL": "C"},
            affinity={cpu},
        )
        self.assertEqual(capture.returncode, 0)
        self.assertEqual(capture.stdout.observed_bytes, (1 << 20) + 17)
        self.assertEqual(len(capture.stdout.prefix), 1 << 20)
        self.assertTrue(capture.stdout.truncated)
        self.assertEqual(capture.stderr.observed_bytes, 0)

    def test_rss_dry_run_is_one_fresh_child_per_alternating_role(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _, manifest_path = _rss_manifest(root)
            plan = runner.rss_dry_run_plan(
                manifest_path,
                {"hpx-pocketfft": Path("/build/hpx-harness")},
            )

        self.assertEqual(len(plan), 4)
        roles = [
            runner._command_option(command, "observation-role") for command in plan
        ]
        self.assertEqual(roles, ["control", "case", "case", "control"])
        for command in plan:
            self.assertEqual(command[:5], ["/usr/bin/time", "-v", "-o", "{time-report}", "--"])
            self.assertIn("--measurement-kind=rss", command)
            self.assertIn("--child-evidence-output={child-evidence}", command)
            self.assertFalse(any(item.startswith("--affinity=") for item in command))
            self.assertNotIn("--dry-run", command)
            self.assertFalse(any(item.startswith("--warmup-count=") for item in command))
            self.assertFalse(any(item.startswith("--sample-count=") for item in command))
            self.assertFalse(any(item.startswith("--output=") for item in command))
            self.assertEqual(
                sum(item.startswith("--case-id=") for item in command), 1
            )
            self.assertEqual(sum(item.startswith("--scope=") for item in command), 1)

    def test_rss_plan_requires_only_its_explicit_harness_and_filter(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            _, manifest_path = _rss_manifest(root, pair_count=1)
            plan = runner.rss_dry_run_plan(
                manifest_path,
                {"hpx-pocketfft": Path("/candidate")},
                plan_id="candidate-rss",
            )
            self.assertEqual(len(plan), 2)
            with self.assertRaisesRegex(runner.CampaignRunError, "unknown RSS plan"):
                runner.rss_dry_run_plan(
                    manifest_path,
                    {"hpx-pocketfft": Path("/candidate")},
                    plan_id="missing",
                )
            with self.assertRaisesRegex(runner.CampaignRunError, "unknown build"):
                runner.rss_dry_run_plan(
                    manifest_path,
                    {
                        "hpx-pocketfft": Path("/candidate"),
                        "serial-pocketfft": Path("/unused"),
                    },
                )

    def test_cli_exposes_rss_dry_run_without_reusing_timing_planner(self) -> None:
        arguments = [
            "rss-dry-run",
            "--manifest",
            "/evidence/manifest.json",
            "--harness",
            "build-a=/build/a",
            "--plan-id",
            "rss-a",
        ]
        with mock.patch.object(
            runner,
            "rss_dry_run_plan",
            return_value=[["/usr/bin/time", "--", "/build/a"]],
        ) as planner, mock.patch.object(
            runner, "dry_run_plan", side_effect=AssertionError("timing planner used")
        ), mock.patch("builtins.print") as printer:
            self.assertEqual(runner.main(arguments), 0)
        planner.assert_called_once_with(
            Path("/evidence/manifest.json"),
            {"build-a": Path("/build/a")},
            plan_id="rss-a",
        )
        printer.assert_called_once_with("/usr/bin/time -- /build/a")

    def test_cli_exposes_attested_rss_execution_separately_from_timing(self) -> None:
        arguments = [
            "rss-run",
            "--manifest",
            "/evidence/manifest.json",
            "--harness",
            "build-a=/build/a",
            "--build-stamp",
            "build-a=/build/a.stamp.json",
            "--input-generator",
            "/tools/input-generator",
            "--input-generator-stamp",
            "/tools/input-generator.stamp.json",
            "--output",
            "/evidence/rss",
            "--plan-id",
            "rss-a",
        ]
        with mock.patch.object(runner, "run_rss_campaign", return_value=0) as execute:
            self.assertEqual(runner.main(arguments), 0)
        execute.assert_called_once_with(
            Path("/evidence/manifest.json"),
            {"build-a": Path("/build/a")},
            {"build-a": Path("/build/a.stamp.json")},
            Path("/evidence/rss"),
            input_generator=Path("/tools/input-generator"),
            input_generator_stamp=Path("/tools/input-generator.stamp.json"),
            plan_id="rss-a",
        )

    def test_rss_run_publishes_one_canonical_sidecar_per_fresh_child(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (
                manifest,
                manifest_path,
                harnesses,
                stamps,
                description_runner,
                inputs,
            ) = _rss_execution_fixture(root)
            output = root / "rss"
            output.mkdir()
            inventory = (
                root / "inputs" / manifest["corpus"]["sha256"] / "bundle.json"
            )
            inventory_sha256 = hashlib.sha256(inventory.read_bytes()).hexdigest()
            roles: list[str] = []

            result = runner.run_rss_campaign(
                manifest_path,
                harnesses,
                stamps,
                output,
                inherited_environment={"PATH": "/bin"},
                attestor=lambda build, binary, stamp: None,
                description_runner=description_runner,
                measurement_tool_attestor=lambda tool: tool,
                affinity_reader=lambda: {0},
                child_runner=_successful_child(manifest, inventory_sha256, roles),
                input_leaf_loader=lambda manifest, root, case, scope: "c" * 64,
                timestamp=lambda: "2026-08-24T12:00:00Z",
                **inputs,
            )

            self.assertEqual(result, 0)
            self.assertEqual(roles, ["control", "case", "case", "control"])
            records = sidecars.load_rss_sidecars(manifest, output)
            self.assertEqual(len(records), 4)
            self.assertEqual(
                [record["logical_launch_index"] for record in records],
                [0, 1, 2, 3],
            )
            self.assertTrue(all(record["status"] == "ok" for record in records))

    def test_relative_cli_harness_is_absolute_before_any_rss_child_runs(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (
                manifest,
                manifest_path,
                harnesses,
                stamps,
                description_runner,
                inputs,
            ) = _rss_execution_fixture(root, pair_count=1)
            output = root / "rss"
            output.mkdir()
            inventory = (
                root / "inputs" / manifest["corpus"]["sha256"] / "bundle.json"
            )
            inventory_sha256 = hashlib.sha256(inventory.read_bytes()).hexdigest()
            build_id = next(iter(harnesses))
            relative_harness = Path(os.path.relpath(harnesses[build_id], Path.cwd()))
            relative_stamp = Path(os.path.relpath(stamps[build_id], Path.cwd()))
            mapped = runner._harness_mappings(
                [f"{build_id}={relative_harness}"]
            )
            commands: list[list[str]] = []
            successful = _successful_child(manifest, inventory_sha256, [])

            def capture_command(command: list[str], **kwargs: object) -> runner.ChildCapture:
                commands.append(command)
                return successful(command, **kwargs)

            result = runner.run_rss_campaign(
                manifest_path,
                mapped,
                {build_id: relative_stamp},
                output,
                inherited_environment={"PATH": "/bin"},
                attestor=lambda build, binary, stamp: None,
                description_runner=description_runner,
                measurement_tool_attestor=lambda tool: tool,
                affinity_reader=lambda: {0},
                child_runner=capture_command,
                input_leaf_loader=lambda manifest, root, case, scope: "c" * 64,
                timestamp=lambda: "2026-08-24T12:00:00Z",
                **inputs,
            )

            self.assertEqual(result, 0)
            self.assertTrue(mapped[build_id].is_absolute())
            self.assertTrue(all(Path(command[5]).is_absolute() for command in commands))
            self.assertEqual(len(sidecars.load_rss_sidecars(manifest, output)), 2)

    def test_rss_resume_continues_only_the_logical_prefix_without_replacement(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (
                manifest,
                manifest_path,
                harnesses,
                stamps,
                description_runner,
                inputs,
            ) = _rss_execution_fixture(root)
            output = root / "rss"
            output.mkdir()
            inventory = (
                root / "inputs" / manifest["corpus"]["sha256"] / "bundle.json"
            )
            inventory_sha256 = hashlib.sha256(inventory.read_bytes()).hexdigest()
            first_roles: list[str] = []
            successful = _successful_child(manifest, inventory_sha256, first_roles)

            def interrupted(command: list[str], **kwargs: object) -> runner.ChildCapture:
                if first_roles:
                    raise runner.CampaignRunError("injected interruption")
                return successful(command, **kwargs)

            common = {
                "manifest_path": manifest_path,
                "harnesses": harnesses,
                "build_stamps": stamps,
                "output_directory": output,
                "inherited_environment": {"PATH": "/bin"},
                "attestor": lambda build, binary, stamp: None,
                "description_runner": description_runner,
                "measurement_tool_attestor": lambda tool: tool,
                "affinity_reader": lambda: {0},
                "input_leaf_loader": lambda manifest, root, case, scope: "c" * 64,
                "timestamp": lambda: "2026-08-24T12:00:00Z",
                **inputs,
            }
            with self.assertRaisesRegex(runner.CampaignRunError, "interruption"):
                runner.run_rss_campaign(child_runner=interrupted, **common)
            first_files = {path.name: path.read_bytes() for path in output.iterdir()}
            self.assertEqual(len(first_files), 1)

            resumed_roles: list[str] = []
            self.assertEqual(
                runner.run_rss_campaign(
                    child_runner=_successful_child(
                        manifest, inventory_sha256, resumed_roles
                    ),
                    **common,
                ),
                0,
            )
            self.assertEqual(resumed_roles, ["case", "case", "control"])
            for name, payload in first_files.items():
                self.assertEqual((output / name).read_bytes(), payload)

    def test_rss_preflight_failure_runs_and_publishes_nothing(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (
                manifest,
                manifest_path,
                harnesses,
                stamps,
                description_runner,
                inputs,
            ) = _rss_execution_fixture(root, pair_count=1)
            output = root / "rss"
            output.mkdir()
            calls: list[list[str]] = []

            with self.assertRaisesRegex(runner.CampaignRunError, "tool mismatch"):
                runner.run_rss_campaign(
                    manifest_path,
                    harnesses,
                    stamps,
                    output,
                    inherited_environment={"PATH": "/bin"},
                    attestor=lambda build, binary, stamp: None,
                    description_runner=description_runner,
                    measurement_tool_attestor=lambda tool: (_ for _ in ()).throw(
                        runner.CampaignRunError("tool mismatch")
                    ),
                    affinity_reader=lambda: {0},
                    child_runner=lambda command, **kwargs: calls.append(command),
                    input_leaf_loader=lambda manifest, root, case, scope: "c" * 64,
                    timestamp=lambda: "2026-08-24T12:00:00Z",
                    **inputs,
                )
            self.assertEqual(calls, [])
            self.assertEqual(list(output.iterdir()), [])

    def test_rss_resume_rejects_identity_drift_without_touching_prior_sidecars(self) -> None:
        for pending in (False, True):
            for source in ("build", "dependency", "generator", "input"):
                with self.subTest(pending=pending, source=source), tempfile.TemporaryDirectory() as temporary:
                    root = Path(temporary)
                    manifest, path, harnesses, stamps, describe, inputs = _rss_execution_fixture(root, pair_count=1)
                    output = root / "rss"
                    output.mkdir()
                    inventory = root / "inputs" / manifest["corpus"]["sha256"] / "bundle.json"
                    roles = []
                    successful = _successful_child(manifest, hashlib.sha256(inventory.read_bytes()).hexdigest(), roles)

                    def execute(*args, **kwargs):
                        if pending and roles:
                            raise runner.CampaignRunError("interrupted")
                        return successful(*args, **kwargs)

                    common = {
                        "inherited_environment": {}, "attestor": lambda *_: None,
                        "description_runner": describe, "measurement_tool_attestor": lambda tool: tool,
                        "affinity_reader": lambda: {0}, "input_leaf_loader": lambda *_: "c" * 64,
                        "timestamp": lambda: "2026-08-24T12:00:00Z", **inputs,
                    }
                    if pending:
                        with self.assertRaisesRegex(runner.CampaignRunError, "interrupted"):
                            runner.run_rss_campaign(path, harnesses, stamps, output, child_runner=execute, **common)
                    else:
                        self.assertEqual(runner.run_rss_campaign(path, harnesses, stamps, output, child_runner=execute, **common), 0)
                    original = {item.name: item.read_bytes() for item in output.iterdir()}
                    self.assertEqual(len(original), 1 if pending else 2)
                    _mutate_campaign_identity(source, root, manifest, harnesses, inputs)
                    with self.assertRaises(runner.CampaignRunError):
                        runner.run_rss_campaign(
                            path, harnesses, stamps, output,
                            child_runner=lambda *args, **kwargs: self.fail("drift must stop before measurement"),
                            **common,
                        )
                    self.assertEqual({item.name: item.read_bytes() for item in output.iterdir()}, original)

    def test_report_capture_failure_after_child_publishes_typed_sidecar(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (
                manifest,
                manifest_path,
                harnesses,
                stamps,
                description_runner,
                inputs,
            ) = _rss_execution_fixture(root, pair_count=1)
            output = root / "rss"
            output.mkdir()
            inventory = (
                root / "inputs" / manifest["corpus"]["sha256"] / "bundle.json"
            )
            inventory_sha256 = hashlib.sha256(inventory.read_bytes()).hexdigest()
            roles: list[str] = []

            with mock.patch.object(
                runner,
                "_optional_capture",
                side_effect=runner.CampaignRunError("injected report read failure"),
            ):
                result = runner.run_rss_campaign(
                    manifest_path,
                    harnesses,
                    stamps,
                    output,
                    inherited_environment={"PATH": "/bin"},
                    attestor=lambda build, binary, stamp: None,
                    description_runner=description_runner,
                    measurement_tool_attestor=lambda tool: tool,
                    affinity_reader=lambda: {0},
                    child_runner=_successful_child(
                        manifest, inventory_sha256, roles
                    ),
                    input_leaf_loader=lambda manifest, root, case, scope: "c" * 64,
                    timestamp=lambda: "2026-08-24T12:00:00Z",
                    **inputs,
                )

            self.assertEqual(result, 1)
            self.assertEqual(roles, ["control"])
            records = sidecars.load_rss_sidecars(
                manifest, output, allow_partial=True
            )
            self.assertEqual(len(records), 1)
            self.assertEqual(records[0]["status"], "error")
            self.assertEqual(
                records[0]["error_code"], "rss.time_report_capture_failed"
            )

    def test_report_signal_precedes_exit_for_a_malformed_report(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (
                manifest,
                manifest_path,
                harnesses,
                stamps,
                description_runner,
                inputs,
            ) = _rss_execution_fixture(root, pair_count=1)
            output = root / "rss"
            output.mkdir()
            inventory = (
                root / "inputs" / manifest["corpus"]["sha256"] / "bundle.json"
            )
            inventory_sha256 = hashlib.sha256(inventory.read_bytes()).hexdigest()
            successful = _successful_child(manifest, inventory_sha256, [])

            def signalled(command: list[str], **kwargs: object) -> runner.ChildCapture:
                capture = successful(command, **kwargs)
                report = Path(command[command.index("-o") + 1])
                report.write_bytes(b"Command terminated by signal 15\ntruncated")
                return runner.ChildCapture(143, capture.stdout, capture.stderr)

            result = runner.run_rss_campaign(
                manifest_path,
                harnesses,
                stamps,
                output,
                inherited_environment={"PATH": "/bin"},
                attestor=lambda build, binary, stamp: None,
                description_runner=description_runner,
                measurement_tool_attestor=lambda tool: tool,
                affinity_reader=lambda: {0},
                child_runner=signalled,
                input_leaf_loader=lambda manifest, root, case, scope: "c" * 64,
                timestamp=lambda: "2026-08-24T12:00:00Z",
                **inputs,
            )

            self.assertEqual(result, 1)
            records = sidecars.load_rss_sidecars(
                manifest, output, allow_partial=True
            )
            self.assertEqual(records[0]["error_code"], "rss.reported_signal")
            self.assertEqual(records[0]["process_status"]["report_signal"], 15)
            self.assertIsNone(records[0]["peak_rss_bytes"])

    def test_report_exit_is_retained_when_the_rss_field_is_malformed(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (
                manifest,
                manifest_path,
                harnesses,
                stamps,
                description_runner,
                inputs,
            ) = _rss_execution_fixture(root, pair_count=1)
            output = root / "rss"
            output.mkdir()
            inventory = (
                root / "inputs" / manifest["corpus"]["sha256"] / "bundle.json"
            )
            inventory_sha256 = hashlib.sha256(inventory.read_bytes()).hexdigest()
            successful = _successful_child(manifest, inventory_sha256, [])

            def failed(command: list[str], **kwargs: object) -> runner.ChildCapture:
                capture = successful(command, **kwargs)
                report = Path(command[command.index("-o") + 1])
                report.write_bytes(
                    b'\tCommand being timed: "fixture --one-shot"\n'
                    b"\tMaximum resident set size (bytes): 64\n"
                    b"\tExit status: 7\n"
                )
                return runner.ChildCapture(7, capture.stdout, capture.stderr)

            result = runner.run_rss_campaign(
                manifest_path,
                harnesses,
                stamps,
                output,
                inherited_environment={"PATH": "/bin"},
                attestor=lambda build, binary, stamp: None,
                description_runner=description_runner,
                measurement_tool_attestor=lambda tool: tool,
                affinity_reader=lambda: {0},
                child_runner=failed,
                input_leaf_loader=lambda manifest, root, case, scope: "c" * 64,
                timestamp=lambda: "2026-08-24T12:00:00Z",
                **inputs,
            )

            self.assertEqual(result, 1)
            records = sidecars.load_rss_sidecars(
                manifest, output, allow_partial=True
            )
            self.assertEqual(records[0]["error_code"], "rss.nonzero_exit")
            self.assertEqual(records[0]["process_status"]["report_exit_status"], 7)
            self.assertIsNone(records[0]["peak_rss_bytes"])

    def test_postflight_drift_after_child_publishes_one_typed_sidecar(self) -> None:
        scenarios = (
            ("build", "rss.identity.postflight_build_mismatch"),
            ("tool", "rss.identity.postflight_measurement_tool_mismatch"),
            ("input", "rss.identity.postflight_input_mismatch"),
        )
        for source, expected_code in scenarios:
            with self.subTest(source=source), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                (
                    manifest,
                    manifest_path,
                    harnesses,
                    stamps,
                    description_runner,
                    inputs,
                ) = _rss_execution_fixture(root, pair_count=1)
                output = root / "rss"
                output.mkdir()
                inventory = (
                    root
                    / "inputs"
                    / manifest["corpus"]["sha256"]
                    / "bundle.json"
                )
                inventory_sha256 = hashlib.sha256(inventory.read_bytes()).hexdigest()
                roles: list[str] = []
                build_calls = 0
                tool_calls = 0
                input_calls = 0

                def build_attestor(build: object, binary: object, stamp: object) -> None:
                    nonlocal build_calls
                    del build, binary, stamp
                    build_calls += 1
                    if source == "build" and build_calls == 3:
                        raise runner.CampaignRunError("injected postflight build drift")

                def tool_attestor(tool: dict[str, object]) -> dict[str, object]:
                    nonlocal tool_calls
                    tool_calls += 1
                    if source == "tool" and tool_calls == 3:
                        raise runner.CampaignRunError("injected postflight tool drift")
                    return tool

                original_input_attestor = inputs["input_generator_attestor"]

                def input_attestor(*args: object) -> dict[str, str]:
                    nonlocal input_calls
                    input_calls += 1
                    if source == "input" and input_calls == 2:
                        raise runner.CampaignRunError("injected postflight input drift")
                    return original_input_attestor(*args)

                inputs["input_generator_attestor"] = input_attestor
                result = runner.run_rss_campaign(
                    manifest_path,
                    harnesses,
                    stamps,
                    output,
                    inherited_environment={"PATH": "/bin"},
                    attestor=build_attestor,
                    description_runner=description_runner,
                    measurement_tool_attestor=tool_attestor,
                    affinity_reader=lambda: {0},
                    child_runner=_successful_child(
                        manifest, inventory_sha256, roles
                    ),
                    input_leaf_loader=lambda manifest, root, case, scope: "c" * 64,
                    timestamp=lambda: "2026-08-24T12:00:00Z",
                    **inputs,
                )

                self.assertEqual(result, 1)
                self.assertEqual(roles, ["control"])
                records = sidecars.load_rss_sidecars(
                    manifest, output, allow_partial=True
                )
                self.assertEqual(len(records), 1)
                self.assertEqual(records[0]["error_code"], expected_code)
                self.assertEqual(records[0]["peak_rss_bytes"], 64 * 1024)


if __name__ == "__main__":
    unittest.main()
