from __future__ import annotations

import base64
import copy
import hashlib
import io
import json
import tempfile
import unittest
from contextlib import redirect_stderr
from pathlib import Path
from unittest import mock

import analyze_nlft_rss as rss_analysis
import campaign_sidecars as sidecars
import campaign_validation as contract
from analyze_nlft_rss import analyze_rss_pairs
from campaign_test_fixtures import make_fixture, write_campaign


_SHA_A = "a" * 64
_SHA_B = "b" * 64
_SHA_C = "c" * 64
_SHA_D = "d" * 64


def _manifest() -> dict[str, object]:
    executor = {
        "kind": "sequenced",
        "hpx_version": None,
        "requested_workers": None,
        "effective_workers": 1,
        "scheduler": None,
        "pool": None,
    }
    environment = {
        "policy_id": "nlft-sanitized-environment-v1",
        "variables": {"LC_ALL": "C"},
    }
    environment["sha256"] = sidecars.canonical_sha256(environment)
    return {
        "schema_version": "0.4.0",
        "campaign_id": "sidecar-fixture",
        "mode": "canonical",
        "corpus": {
            "path": "corpus.json",
            "sha256": _SHA_A,
            "bytes": 17,
            "schema_version": "0.1.0",
            "profile": "smoke",
            "seed": 1337,
            "ordered_case_ids_sha256": _SHA_B,
        },
        "implementations": [{"id": "serial-0.3"}],
        "builds": [
            {
                "id": "serial-pocketfft",
                "implementation_id": "serial-0.3",
                "fft_backend": "pocketfft",
                "binary_sha256": _SHA_B,
                "build_stamp_sha256": _SHA_C,
                "instrumentation_kind": "none",
                "allocator_identity_sha256": _SHA_D,
                "provenance": {"fixture": "serial-release"},
            }
        ],
        "runs": [
            {
                "id": "serial",
                "build_id": "serial-pocketfft",
                "executor": executor,
                "affinity": "cpu-set:0",
                "record_kinds": ["rss"],
                "environment": environment,
            }
        ],
        "cases": [
            {
                "case_id": "chebyshev-d3",
                "family": "chebyshev",
                "source_basis": "Chebyshev",
                "degree": 3,
                "solver_route": "phases",
            }
        ],
        "measurement_tools": [
            {
                "id": "gnu-time",
                "adapter_kind": "gnu-time-v1",
                "invocation": ["-v", "-o", "{report}", "--"],
                "absolute_path": "/usr/bin/time",
                "resolved_path": "/usr/bin/time",
                "version": "GNU Time 1.9",
                "version_output_sha256": _SHA_A,
                "binary_sha256": _SHA_B,
                "native_unit": "KiB",
            }
        ],
        "rss_plans": [
            {
                "id": "rss-serial",
                "run_id": "serial",
                "case_id": "chebyshev-d3",
                "scope_contract_id": "inverse_only",
                "pair_count": 1,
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
        ],
        "profile_plans": [],
    }


def _gnu_time_report(kib: int, prefix: bytes = b"") -> bytes:
    return (
        prefix
        + b'\tCommand being timed: "fixture --one-shot"\n'
        + f"\tMaximum resident set size (kbytes): {kib}\n".encode()
        + b"\tExit status: 0\n"
    )


def _rss_record(
    manifest: dict[str, object],
    role: str,
    *,
    pair_index: int = 0,
    peak_kib: int = 12,
) -> dict[str, object]:
    build = manifest["builds"][0]
    run = manifest["runs"][0]
    case = manifest["cases"][0]
    tool = manifest["measurement_tools"][0]
    corpus = {
        key: value
        for key, value in manifest["corpus"].items()
        if key != "ordered_case_ids_sha256"
    }
    ordinal_within_pair = 0 if (pair_index % 2 == 0) == (role == "control") else 1
    logical_launch_index = pair_index * 2 + ordinal_within_pair
    observation_root = f"/tmp/rss-pair-{pair_index}-{role}"
    argv = [
        tool["resolved_path"],
        "-v",
        "-o",
        f"{observation_root}/gnu-time.txt",
        "--",
        "/opt/nlft-harness",
        "--corpus=/evidence/corpus.json",
        "--input-root=/evidence/inputs",
        f"--corpus-record-path={manifest['corpus']['path']}",
        f"--corpus-sha256={manifest['corpus']['sha256']}",
        f"--case-id={case['case_id']}",
        "--scope=inverse_only",
        f"--run-id={run['id']}",
        "--implementation-id=serial-0.3",
        f"--build-id={build['id']}",
        f"--implementation-commit={'1' * 40}",
        f"--binary-sha256={build['binary_sha256']}",
        f"--build-stamp-sha256={build['build_stamp_sha256']}",
        "--provenance-sha256="
        + sidecars.run_provenance_sha256(
            manifest["implementations"][0], build, run
        ),
        f"--executor-kind={run['executor']['kind']}",
        f"--effective-workers={run['executor']['effective_workers']}",
        "--measurement-kind=rss",
        f"--observation-role={role}",
        f"--child-evidence-output={observation_root}/child-evidence.json",
        f"--environment-sha256={run['environment']['sha256']}",
        "--mode=canonical",
        "--input-generator-implementation-id=native-input-generator",
        f"--input-generator-commit={'2' * 40}",
        f"--input-generator-tree={'3' * 40}",
        f"--input-generator-source-inventory-sha256={_SHA_A}",
        f"--input-generator-build-identity-sha256={_SHA_B}",
        f"--input-generator-dependency-identity-sha256={_SHA_C}",
        f"--input-generator-binary-sha256={_SHA_D}",
        f"--input-generator-build-stamp-sha256={_SHA_A}",
        f"--input-inventory-sha256={_SHA_D}",
    ]
    report = sidecars.parse_gnu_time_report(_gnu_time_report(peak_kib))
    execution_count = 0 if role == "control" else 1
    validation_count = 0 if role == "control" else 1
    correctness_evidence = {
        field: None for field in sidecars.CORRECTNESS_EVIDENCE_KEYS
    }
    if role == "case":
        correctness_evidence.update(
            completion_error_l2=1.0e-12,
            inlft_error_l2=2.0e-12,
            inlft_error_linf=3.0e-12,
            gamma_count=4,
        )
    record: dict[str, object] = {
        "schema_version": "0.4.0",
        "record_kind": "rss",
        "campaign_id": manifest["campaign_id"],
        "manifest_sha256": sidecars.canonical_sha256(manifest),
        "plan_id": "rss-serial",
        "plan_sha256": sidecars.canonical_sha256(manifest["rss_plans"][0]),
        "implementation_id": "serial-0.3",
        "build_id": build["id"],
        "run_id": run["id"],
        "binary_sha256": build["binary_sha256"],
        "build_stamp_sha256": build["build_stamp_sha256"],
        "provenance_sha256": sidecars.run_provenance_sha256(
            manifest["implementations"][0], build, run
        ),
        "corpus": corpus,
        "case_id": case["case_id"],
        "family": case["family"],
        "source_basis": case["source_basis"],
        "degree": case["degree"],
        "scope": "inverse_only",
        "scope_contract_id": "inverse_only",
        "timed_input_sha256": _SHA_C,
        "input_inventory_sha256": _SHA_D,
        "mode": "canonical",
        "pair_index": pair_index,
        "pair_id": "",
        "pair_contract_sha256": "",
        "observation_role": role,
        "logical_launch_index": logical_launch_index,
        "fft_backend": build["fft_backend"],
        "executor": copy.deepcopy(run["executor"]),
        "affinity": run["affinity"],
        "environment": copy.deepcopy(run["environment"]),
        "allocator_identity_sha256": build["allocator_identity_sha256"],
        "measurement_tool": copy.deepcopy(tool),
        "argv": argv,
        "command_sha256": sidecars.command_sha256(argv),
        "process_status": {
            "wrapper_returncode": 0,
            "wrapper_exit_code": 0,
            "wrapper_signal": None,
            "report_exit_status": report["exit_status"],
            "report_signal": report["command_signal"],
            "report_nonzero_status": report["command_nonzero_status"],
        },
        "raw_channels": {
            "time_report": sidecars.capture_channel(_gnu_time_report(peak_kib)),
            "stdout": sidecars.capture_channel(b""),
            "stderr": sidecars.capture_channel(b""),
        },
        "child_evidence": {
            "schema_version": "nlft-child-evidence-1",
            "measurement_kind": "rss",
            "observation_role": role,
            "implementation_id": "serial-0.3",
            "build_id": build["id"],
            "run_id": run["id"],
            "case_id": case["case_id"],
            "scope_id": "inverse_only",
            "timed_input_sha256": _SHA_C,
            "input_inventory_sha256": _SHA_D,
            "environment_sha256": run["environment"]["sha256"],
            "executor": {
                "kind": run["executor"]["kind"],
                "hpx_version": run["executor"]["hpx_version"],
                "requested_workers": run["executor"]["requested_workers"],
                "observed_workers": run["executor"]["effective_workers"],
                "scheduler": run["executor"]["scheduler"],
                "pool": run["executor"]["pool"],
            },
            "affinity": {"kind": "cpu-set", "cpus": [0]},
            "setup_status": "ok",
            "execution_count": execution_count,
            "validation_count": validation_count,
            "correctness": {
                "passed": None if role == "control" else True,
                "error_stage": None,
                "error_code": None,
                "evidence": correctness_evidence,
            },
            "unavailable_evidence": sorted(
                [
                    f"correctness.evidence.{field}"
                    for field, item in correctness_evidence.items()
                    if item is None
                ]
                + (["correctness.passed"] if role == "control" else [])
                + [
                    "correctness.error_stage",
                    "correctness.error_code",
                    "executor.hpx_version",
                    "executor.pool",
                    "executor.requested_workers",
                    "executor.scheduler",
                ]
            ),
        },
        "child_evidence_error": None,
        "capture_error": None,
        "postflight_error": None,
        "status": "ok",
        "error_stage": None,
        "error_code": None,
        "peak_rss_bytes": peak_kib * 1024,
        "correctness_passed": None if role == "control" else True,
        "allocation_telemetry": None,
        "unavailable_evidence": ["allocation_telemetry"],
        "timestamp_utc": "2026-08-24T12:00:00Z",
    }
    record["pair_contract_sha256"] = sidecars.rss_pair_contract_sha256(record)
    record["pair_id"] = sidecars.rss_pair_id(
        record["pair_contract_sha256"], pair_index
    )
    return record


class RawChannelAndGnuTimeTests(unittest.TestCase):
    def test_channel_capture_is_prefix_bounded_and_self_attesting(self) -> None:
        data = b"x" * (sidecars.RAW_CHANNEL_LIMIT_BYTES + 9)
        channel = sidecars.capture_channel(data)

        self.assertEqual(channel["observed_bytes"], len(data))
        self.assertEqual(channel["captured_bytes"], sidecars.RAW_CHANNEL_LIMIT_BYTES)
        self.assertTrue(channel["truncated"])
        captured = base64.b64decode(channel["captured_prefix_base64"], validate=True)
        self.assertEqual(captured, data[: sidecars.RAW_CHANNEL_LIMIT_BYTES])
        self.assertEqual(
            channel["captured_prefix_sha256"], hashlib.sha256(captured).hexdigest()
        )

        with self.assertRaisesRegex(sidecars.SidecarValidationError, "observed_bytes"):
            sidecars.capture_channel(b"abc", observed_bytes=2)

    def test_gnu_time_parser_requires_structure_unit_and_checked_positive_rss(self) -> None:
        parsed = sidecars.parse_gnu_time_report(_gnu_time_report(123))
        self.assertEqual(parsed["peak_rss_bytes"], 123 * 1024)
        self.assertEqual(parsed["native_unit"], "KiB")
        self.assertEqual(parsed["exit_status"], 0)

        malformed_reports = {
            "rss.time_report_missing_final_newline": _gnu_time_report(1)[:-1],
            "rss.time_report_nul": _gnu_time_report(1) + b"\0",
            "rss.time_report_duplicate_rss": (
                _gnu_time_report(1).replace(
                    b"\tExit status: 0\n",
                    b"\tMaximum resident set size (kbytes): 2\n"
                    b"\tExit status: 0\n",
                )
            ),
            "rss.time_report_unit_mismatch": _gnu_time_report(1).replace(
                b"(kbytes)", b"(bytes)"
            ),
            "rss.time_report_malformed_rss": _gnu_time_report(1).replace(
                b": 1\n", b": 1KiB\n"
            ),
            "rss.time_report_nonpositive": _gnu_time_report(0),
            "rss.time_report_overflow": _gnu_time_report(
                sidecars.UINT64_MAX // 1024 + 1
            ),
        }
        for code, raw in malformed_reports.items():
            with self.subTest(code=code), self.assertRaises(
                sidecars.GnuTimeParseError
            ) as caught:
                sidecars.parse_gnu_time_report(raw)
            self.assertEqual(caught.exception.code, code)

        truncated = sidecars.capture_channel(
            _gnu_time_report(1), observed_bytes=len(_gnu_time_report(1)) + 1
        )
        with self.assertRaises(sidecars.GnuTimeParseError) as caught:
            sidecars.parse_gnu_time_report(truncated)
        self.assertEqual(caught.exception.code, "rss.time_report_truncated")

    def test_signal_marker_precedes_nonzero_exit_even_with_exit_zero_trailer(self) -> None:
        parsed = sidecars.parse_gnu_time_report(
            _gnu_time_report(20, b"Command terminated by signal 15\n")
        )
        self.assertEqual(parsed["command_signal"], 15)
        self.assertEqual(parsed["exit_status"], 0)
        self.assertEqual(
            sidecars.select_rss_error(
                wrapper_exit_code=143,
                report_signal=parsed["command_signal"],
                report_exit_status=parsed["exit_status"],
                raw_channel_error="rss.time_report_truncated",
                child_evidence_error="rss.child_evidence_missing",
                identity_error="rss.identity.input_mismatch",
                correctness_passed=False,
            ),
            "rss.reported_signal",
        )
        self.assertEqual(
            sidecars.select_rss_error(
                wrapper_signal=9,
                report_signal=15,
                wrapper_exit_code=137,
            ),
            "rss.wrapper_signal",
        )

    def test_truncated_report_does_not_bind_an_exit_trailer(self) -> None:
        raw = _gnu_time_report(
            20, b"Command terminated by signal 15\n"
        ).replace(b"Exit status: 0", b"Exit status: 7")
        channel = sidecars.capture_channel(raw, observed_bytes=len(raw) + 10)

        markers = sidecars.gnu_time_process_markers(channel)

        self.assertIsNone(markers["exit_status"])
        self.assertEqual(markers["command_signal"], 15)

    def test_exit_trailer_is_rejected_outside_the_bounded_process_domain(self) -> None:
        raw = _gnu_time_report(20).replace(
            b"Exit status: 0", b"Exit status: 256"
        )

        with self.assertRaises(sidecars.GnuTimeParseError) as caught:
            sidecars.parse_gnu_time_report(raw)

        self.assertEqual(caught.exception.code, "rss.time_report_command_marker")

        precedence = (
            (
                {
                    "wrapper_exit_code": 2,
                    "raw_channel_error": "rss.time_report_nul",
                },
                "rss.nonzero_exit",
            ),
            (
                {
                    "raw_channel_error": "rss.time_report_nul",
                    "child_evidence_error": "rss.child_evidence_missing",
                },
                "rss.time_report_nul",
            ),
            (
                {
                    "child_evidence_error": "rss.child_evidence_missing",
                    "identity_error": "rss.identity.case_mismatch",
                },
                "rss.child_evidence_missing",
            ),
            (
                {
                    "identity_error": "rss.identity.case_mismatch",
                    "correctness_passed": False,
                },
                "rss.identity.case_mismatch",
            ),
            ({"correctness_passed": False}, "rss.correctness_failed"),
        )
        for arguments, expected in precedence:
            with self.subTest(expected=expected):
                self.assertEqual(sidecars.select_rss_error(**arguments), expected)
                self.assertIsInstance(sidecars.rss_error_stage(expected), str)

    def test_direct_report_bytes_cannot_bypass_the_channel_cap(self) -> None:
        oversized = _gnu_time_report(1) + b" " * sidecars.RAW_CHANNEL_LIMIT_BYTES
        with self.assertRaises(sidecars.GnuTimeParseError) as caught:
            sidecars.parse_gnu_time_report(oversized)
        self.assertEqual(caught.exception.code, "rss.time_report_oversize")


class RssRecordAndPublicationTests(unittest.TestCase):
    def test_sidecar_affinity_parser_bounds_cpu_indices_before_expansion(self) -> None:
        self.assertEqual(
            sidecars.expected_child_affinity("cpu-set:0-2,5"),
            {"kind": "cpu-set", "cpus": [0, 1, 2, 5]},
        )
        for value in ("cpu-set:1024", "cpu-set:1023-1024"):
            with self.subTest(value=value), self.assertRaisesRegex(
                sidecars.SidecarValidationError, "affinity.*range"
            ):
                sidecars.expected_child_affinity(value)

    def test_rss_analysis_cli_authoritatively_validates_the_manifest(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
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
                    "version": "GNU Time 1.9",
                    "version_output_sha256": _SHA_A,
                    "binary_sha256": _SHA_B,
                    "native_unit": "KiB",
                }
            ]
            manifest["rss_plans"] = [
                {
                    "id": "candidate-rss",
                    "run_id": run["id"],
                    "case_id": manifest["cases"][0]["case_id"],
                    "scope_contract_id": "inverse_only",
                    "pair_count": 1,
                    "measurement_tool_id": "gnu-time",
                    "launch_order": "alternating-control-case-v1",
                    "control_contract": {
                        "schema_version": "nlft-rss-control-1",
                        "input_admission": True,
                        "runtime_initialization": True,
                        "execution_count": 1,
                        "validation_count": 0,
                    },
                }
            ]
            manifest_path, _ = write_campaign(root, manifest, rows)
            sidecar_root = root / "rss"
            sidecar_root.mkdir()
            stderr = io.StringIO()

            with redirect_stderr(stderr):
                result = rss_analysis.main(
                    [str(manifest_path), str(sidecar_root), "--allow-partial"]
                )

        self.assertEqual(result, 2)
        self.assertIn("fixed no-work control", stderr.getvalue())

    def test_canonical_hash_identity_is_utf8_stable_across_contracts(self) -> None:
        environment = {
            "policy_id": "nlft-sanitized-environment-v1",
            "variables": {"FIXTURE_LABEL": "café"},
        }
        manifest_identity = {"campaign_id": "mesure-é", "environment": environment}
        provenance = {
            "implementation": {"label": "référence"},
            "build": {"provenance": {"path": "/tmp/étalon"}},
            "run": {"environment": environment},
        }
        for value in (environment, manifest_identity, provenance):
            self.assertEqual(
                contract.canonical_sha256(value),
                sidecars.canonical_sha256(value),
            )

    def test_rss_argv_is_closed_identity_bound_and_pair_invariant(self) -> None:
        manifest = _manifest()
        control = _rss_record(manifest, "control")
        case = _rss_record(manifest, "case")

        mutations = {
            "wrapper": lambda argv: argv.__setitem__(0, "/tmp/time"),
            "case-id": lambda argv: argv.__setitem__(
                next(i for i, item in enumerate(argv) if item.startswith("--case-id=")),
                "--case-id=forged",
            ),
            "timing": lambda argv: argv.append("--sample-count=1"),
        }
        for message, mutate in mutations.items():
            changed = copy.deepcopy(control)
            mutate(changed["argv"])
            changed["command_sha256"] = sidecars.command_sha256(changed["argv"])
            with self.subTest(message=message), self.assertRaisesRegex(
                sidecars.SidecarValidationError, message
            ):
                sidecars.validate_rss_record(changed, manifest=manifest)

        different_harness = copy.deepcopy(case)
        different_harness["argv"][5] = "/opt/other-harness"
        different_harness["command_sha256"] = sidecars.command_sha256(
            different_harness["argv"]
        )
        sidecars.validate_rss_record(different_harness, manifest=manifest)
        with self.assertRaisesRegex(sidecars.SidecarValidationError, "argv invariant"):
            sidecars.validate_rss_pair([control, different_harness])

    def test_report_signal_is_bound_even_when_the_report_is_malformed(self) -> None:
        manifest = _manifest()
        record = _rss_record(manifest, "control")
        malformed = b"Command terminated by signal 15\ntruncated"
        record["raw_channels"]["time_report"] = sidecars.capture_channel(malformed)
        record["process_status"].update(
            wrapper_returncode=143,
            wrapper_exit_code=143,
            wrapper_signal=None,
            report_exit_status=None,
            report_signal=15,
            report_nonzero_status=None,
        )
        record["peak_rss_bytes"] = None
        record["status"] = "error"
        record["error_stage"] = "process"
        record["error_code"] = "rss.reported_signal"
        sidecars.validate_rss_record(record, manifest=manifest)

        forged = _rss_record(manifest, "control")
        forged["process_status"]["report_signal"] = 15
        forged["status"] = "error"
        forged["error_stage"] = "process"
        forged["error_code"] = "rss.reported_signal"
        with self.assertRaisesRegex(
            sidecars.SidecarValidationError, "status_mismatch"
        ):
            sidecars.validate_rss_record(forged, manifest=manifest)

    def test_report_exit_status_precedes_a_malformed_rss_field(self) -> None:
        manifest = _manifest()
        record = _rss_record(manifest, "control")
        malformed = _gnu_time_report(12).replace(
            b"(kbytes): 12", b"(bytes): 12"
        ).replace(b"Exit status: 0", b"Exit status: 7")
        record["raw_channels"]["time_report"] = sidecars.capture_channel(malformed)
        record["process_status"]["report_exit_status"] = 7
        record["peak_rss_bytes"] = None
        record["status"] = "error"
        record["error_stage"] = "process"
        record["error_code"] = "rss.nonzero_exit"
        sidecars.validate_rss_record(record, manifest=manifest)

        hidden = copy.deepcopy(record)
        hidden["process_status"]["report_exit_status"] = None
        hidden["error_stage"] = "capture"
        hidden["error_code"] = "rss.time_report_unit_mismatch"
        with self.assertRaisesRegex(sidecars.SidecarValidationError, "nonzero_exit"):
            sidecars.validate_rss_record(hidden, manifest=manifest)

    def test_atomic_publication_requires_explicit_overwrite_for_conflicts(self) -> None:
        manifest = _manifest()
        record = _rss_record(manifest, "control")
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / sidecars.rss_sidecar_filename(record)
            self.assertTrue(sidecars.publish_json(path, record, overwrite=False))
            expected = sidecars.canonical_json_bytes(record)
            self.assertEqual(path.read_bytes(), expected)

            self.assertFalse(sidecars.publish_json(path, record, overwrite=False))

            conflicting = copy.deepcopy(record)
            conflicting["timestamp_utc"] = "2026-08-24T12:00:01Z"
            with self.assertRaisesRegex(sidecars.PublicationConflict, "conflict"):
                sidecars.publish_json(path, conflicting, overwrite=False)
            self.assertEqual(path.read_bytes(), expected)
            self.assertTrue(
                sidecars.publish_json(path, conflicting, overwrite=True)
            )
            self.assertEqual(
                path.read_bytes(), sidecars.canonical_json_bytes(conflicting)
            )

            with self.assertRaisesRegex(sidecars.SidecarValidationError, "filename"):
                sidecars.publish_json(
                    Path(tmp) / "alias.rss.json", record, overwrite=False
                )

            oversized = copy.deepcopy(record)
            oversized["family"] = "x" * sidecars.MAX_SIDECAR_BYTES
            oversized["pair_contract_sha256"] = sidecars.rss_pair_contract_sha256(
                oversized
            )
            oversized["pair_id"] = sidecars.rss_pair_id(
                oversized["pair_contract_sha256"], oversized["pair_index"]
            )
            oversized_path = Path(tmp) / sidecars.rss_sidecar_filename(oversized)
            with self.assertRaisesRegex(sidecars.SidecarValidationError, "byte limit"):
                sidecars.publish_json(oversized_path, oversized, overwrite=False)
            self.assertFalse(oversized_path.exists())

    def test_no_overwrite_never_replaces_a_concurrently_published_file(self) -> None:
        manifest = _manifest()
        record = _rss_record(manifest, "control")
        competing_payload = b"competing scientific record\n"
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / sidecars.rss_sidecar_filename(record)

            def publish_competing_file(_source: object, destination: object) -> None:
                Path(destination).write_bytes(competing_payload)
                raise FileExistsError

            with mock.patch.object(
                sidecars.os, "link", side_effect=publish_competing_file
            ), self.assertRaisesRegex(sidecars.PublicationConflict, "conflict"):
                sidecars.publish_json(path, record, overwrite=False)

            self.assertEqual(path.read_bytes(), competing_payload)

    def test_rss_loader_enforces_explicit_pair_plan_and_logical_prefix(self) -> None:
        manifest = _manifest()
        control = _rss_record(manifest, "control", peak_kib=15)
        case = _rss_record(manifest, "case", peak_kib=12)
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            sidecars.publish_json(
                root / sidecars.rss_sidecar_filename(control),
                control,
                overwrite=False,
            )
            partial = sidecars.load_rss_sidecars(manifest, root, allow_partial=True)
            self.assertEqual([record["observation_role"] for record in partial], ["control"])
            with self.assertRaisesRegex(sidecars.SidecarValidationError, "incomplete"):
                sidecars.load_rss_sidecars(manifest, root, allow_partial=False)

            sidecars.publish_json(
                root / sidecars.rss_sidecar_filename(case),
                case,
                overwrite=False,
            )
            complete = sidecars.load_rss_sidecars(manifest, root, allow_partial=False)
            self.assertEqual(len(complete), 2)

            analysis = analyze_rss_pairs(complete)
            self.assertEqual(analysis["pair_count"], 1)
            self.assertEqual(analysis["pairs"][0]["signed_delta_bytes"], -3 * 1024)

    def test_rss_loader_rejects_a_gap_and_an_identity_mismatch(self) -> None:
        manifest = _manifest()
        case = _rss_record(manifest, "case")
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            sidecars.publish_json(
                root / sidecars.rss_sidecar_filename(case),
                case,
                overwrite=False,
            )
            with self.assertRaisesRegex(sidecars.SidecarValidationError, "logical prefix"):
                sidecars.load_rss_sidecars(manifest, root, allow_partial=True)

        mismatched = _rss_record(manifest, "control")
        mismatched["child_evidence"]["executor"]["observed_workers"] = 2
        mismatched["status"] = "error"
        mismatched["error_stage"] = "identity"
        mismatched["error_code"] = "rss.identity.executor_mismatch"
        sidecars.validate_rss_record(mismatched, manifest=manifest)

        falsely_ok = copy.deepcopy(mismatched)
        falsely_ok["status"] = "ok"
        falsely_ok["error_code"] = None
        with self.assertRaisesRegex(sidecars.SidecarValidationError, "executor_mismatch"):
            sidecars.validate_rss_record(falsely_ok, manifest=manifest)

    def test_rss_loader_rejects_mixed_profile_sidecars(self) -> None:
        manifest = _manifest()
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "foreign.profile.json").write_bytes(b"{}\n")
            with self.assertRaisesRegex(sidecars.SidecarValidationError, "homogeneous"):
                sidecars.load_rss_sidecars(manifest, root, allow_partial=True)

    def test_rss_record_uses_the_measurement_tool_selected_by_its_plan(self) -> None:
        manifest = _manifest()
        alternate = copy.deepcopy(manifest["measurement_tools"][0])
        alternate.update(
            id="alternate-time",
            version_output_sha256="e" * 64,
            binary_sha256="f" * 64,
        )
        manifest["measurement_tools"].append(alternate)
        record = _rss_record(manifest, "control")
        record["measurement_tool"] = alternate
        record["pair_contract_sha256"] = sidecars.rss_pair_contract_sha256(record)
        record["pair_id"] = sidecars.rss_pair_id(
            record["pair_contract_sha256"], record["pair_index"]
        )

        with self.assertRaisesRegex(sidecars.SidecarValidationError, "measurement_tool"):
            sidecars.validate_rss_record(record, manifest=manifest)

    def test_odd_pairs_reverse_launch_roles_but_remain_logically_adjacent(self) -> None:
        manifest = _manifest()
        manifest["rss_plans"][0]["pair_count"] = 2
        records = [
            _rss_record(manifest, "control", pair_index=0),
            _rss_record(manifest, "case", pair_index=0),
            _rss_record(manifest, "case", pair_index=1),
            _rss_record(manifest, "control", pair_index=1),
        ]
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for record in reversed(records):
                sidecars.publish_json(
                    root / sidecars.rss_sidecar_filename(record),
                    record,
                    overwrite=False,
                )
            loaded = sidecars.load_rss_sidecars(manifest, root)

        self.assertEqual(
            [record["observation_role"] for record in loaded],
            ["control", "case", "case", "control"],
        )
        self.assertEqual(analyze_rss_pairs(loaded)["pair_count"], 2)

    def test_child_evidence_replays_every_bound_identity(self) -> None:
        manifest = _manifest()
        valid = _rss_record(manifest, "case")
        inspection = sidecars.inspect_child_evidence(
            valid["child_evidence"], valid
        )
        self.assertEqual(
            inspection,
            sidecars.ChildEvidenceInspection(None, None, True),
        )
        mutations = {
            "implementation_mismatch": ("implementation_id", "other"),
            "build_mismatch": ("build_id", "other"),
            "run_mismatch": ("run_id", "other"),
            "case_mismatch": ("case_id", "other"),
            "scope_mismatch": ("scope_id", "forward_only"),
            "timed_input_mismatch": ("timed_input_sha256", "0" * 64),
            "input_inventory_mismatch": (
                "input_inventory_sha256",
                "0" * 64,
            ),
            "environment_mismatch": ("environment_sha256", "0" * 64),
            "affinity_mismatch": (
                "affinity",
                {"kind": "cpu-set", "cpus": [1]},
            ),
            "role_mismatch": ("observation_role", "case"),
        }
        for suffix, (field, replacement) in mutations.items():
            changed = _rss_record(manifest, "control")
            changed["child_evidence"][field] = replacement
            changed["status"] = "error"
            changed["error_stage"] = "identity"
            changed["error_code"] = f"rss.identity.{suffix}"
            with self.subTest(field=field):
                sidecars.validate_rss_record(changed, manifest=manifest)

        changed_executor = _rss_record(manifest, "control")
        changed_executor["child_evidence"]["executor"]["observed_workers"] = 2
        changed_executor["status"] = "error"
        changed_executor["error_stage"] = "identity"
        changed_executor["error_code"] = "rss.identity.executor_mismatch"
        sidecars.validate_rss_record(changed_executor, manifest=manifest)

    def test_child_evidence_failure_claim_is_closed_and_an_error_must_be_derived(self) -> None:
        manifest = _manifest()
        for code in sidecars.CHILD_EVIDENCE_ERROR_CODES:
            record = _rss_record(manifest, "control")
            record["child_evidence"] = None
            record["child_evidence_error"] = code
            record["status"] = "error"
            record["error_stage"] = "child_evidence"
            record["error_code"] = code
            with self.subTest(code=code):
                sidecars.validate_rss_record(record, manifest=manifest)

        fabricated = _rss_record(manifest, "control")
        fabricated["status"] = "error"
        fabricated["error_stage"] = "process"
        fabricated["error_code"] = "rss.nonzero_exit"
        with self.assertRaisesRegex(sidecars.SidecarValidationError, "not derived"):
            sidecars.validate_rss_record(fabricated, manifest=manifest)

        contradictory = _rss_record(manifest, "control")
        contradictory["child_evidence_error"] = "rss.child_evidence_malformed"
        with self.assertRaisesRegex(sidecars.SidecarValidationError, "must be null"):
            sidecars.validate_rss_record(contradictory, manifest=manifest)

    def test_stdout_and_stderr_truncation_are_explicit_raw_failures(self) -> None:
        manifest = _manifest()
        for stream in ("stdout", "stderr"):
            record = _rss_record(manifest, "control")
            record["raw_channels"][stream] = sidecars.capture_channel(
                b"", observed_bytes=1
            )
            record["status"] = "error"
            record["error_stage"] = "capture"
            record["error_code"] = f"rss.{stream}_truncated"
            with self.subTest(stream=stream):
                sidecars.validate_rss_record(record, manifest=manifest)

    def test_structured_process_status_must_match_the_parsed_report(self) -> None:
        manifest = _manifest()
        record = _rss_record(manifest, "control")
        record["process_status"]["report_exit_status"] = None
        record["status"] = "error"
        record["error_stage"] = "capture"
        record["error_code"] = "rss.time_report_status_mismatch"
        sidecars.validate_rss_record(record, manifest=manifest)

        hidden = copy.deepcopy(record)
        hidden["status"] = "ok"
        hidden["error_stage"] = None
        hidden["error_code"] = None
        with self.assertRaisesRegex(sidecars.SidecarValidationError, "status_mismatch"):
            sidecars.validate_rss_record(hidden, manifest=manifest)

    def test_control_metrics_are_null_and_success_requires_gamma_count(self) -> None:
        manifest = _manifest()
        forged_control = _rss_record(manifest, "control")
        forged_control["child_evidence"]["correctness"]["evidence"][
            "gamma_count"
        ] = 1
        forged_control["child_evidence"]["unavailable_evidence"].remove(
            "correctness.evidence.gamma_count"
        )
        with self.assertRaisesRegex(sidecars.SidecarValidationError, "control.*null"):
            sidecars.inspect_child_evidence(
                forged_control["child_evidence"], forged_control
            )

        incomplete_case = _rss_record(manifest, "case")
        incomplete_case["child_evidence"]["correctness"]["evidence"][
            "gamma_count"
        ] = None
        incomplete_case["child_evidence"]["unavailable_evidence"].append(
            "correctness.evidence.gamma_count"
        )
        incomplete_case["child_evidence"]["unavailable_evidence"].sort()
        with self.assertRaisesRegex(sidecars.SidecarValidationError, "successful.*gamma_count"):
            sidecars.inspect_child_evidence(
                incomplete_case["child_evidence"], incomplete_case
            )

    def test_correctness_failure_retains_rss_but_is_excluded_from_analysis(self) -> None:
        manifest = _manifest()
        control = _rss_record(manifest, "control")
        case = _rss_record(manifest, "case")
        case["child_evidence"]["correctness"].update(
            passed=False,
            error_stage="post_validation",
            error_code="ResidualExceeded",
        )
        case["child_evidence"]["unavailable_evidence"].remove(
            "correctness.error_stage"
        )
        case["child_evidence"]["unavailable_evidence"].remove(
            "correctness.error_code"
        )
        case["correctness_passed"] = False
        case["status"] = "error"
        case["error_stage"] = "correctness"
        case["error_code"] = "rss.correctness_failed"
        sidecars.validate_rss_record(case, manifest=manifest)
        self.assertEqual(case["peak_rss_bytes"], 12 * 1024)

        analysis = analyze_rss_pairs([control, case])
        self.assertEqual(analysis["pair_count"], 0)
        self.assertEqual(analysis["excluded_pair_count"], 1)
        self.assertEqual(
            analysis["excluded_pairs"][0]["observation_state"], "complete"
        )
        self.assertEqual(
            analysis["excluded_pairs"][0]["observed_roles"], ["control", "case"]
        )

    def test_partial_error_observation_remains_visible_in_analysis(self) -> None:
        manifest = _manifest()
        manifest["rss_plans"][0]["pair_count"] = 2
        case = _rss_record(manifest, "case", pair_index=1)
        case["child_evidence"]["correctness"].update(
            passed=False,
            error_stage="post_validation",
            error_code="ResidualExceeded",
        )
        case["child_evidence"]["unavailable_evidence"].remove(
            "correctness.error_stage"
        )
        case["child_evidence"]["unavailable_evidence"].remove(
            "correctness.error_code"
        )
        case["correctness_passed"] = False
        case["status"] = "error"
        case["error_stage"] = "correctness"
        case["error_code"] = "rss.correctness_failed"

        analysis = analyze_rss_pairs([case], allow_partial=True)
        self.assertEqual(analysis["pair_count"], 0)
        self.assertEqual(analysis["excluded_pair_count"], 1)
        self.assertEqual(
            analysis["excluded_pairs"],
            [
                {
                    "plan_id": case["plan_id"],
                    "pair_index": 1,
                    "pair_id": case["pair_id"],
                    "observation_state": "incomplete",
                    "observed_roles": ["case"],
                    "control_error_code": None,
                    "case_error_code": "rss.correctness_failed",
                }
            ],
        )

        successful = _rss_record(manifest, "case", pair_index=1)
        self.assertEqual(
            analyze_rss_pairs([successful], allow_partial=True)[
                "excluded_pair_count"
            ],
            0,
        )

    def test_allocation_telemetry_nullability_is_named_exactly(self) -> None:
        manifest = _manifest()
        record = _rss_record(manifest, "control")
        record["allocation_telemetry"] = {
            "allocated_bytes": 4096,
            "allocation_count": 2,
            "peak_live_bytes": None,
        }
        record["unavailable_evidence"] = [
            "allocation_telemetry.peak_live_bytes"
        ]
        sidecars.validate_rss_record(record, manifest=manifest)

        unnamed = copy.deepcopy(record)
        unnamed["unavailable_evidence"] = []
        with self.assertRaisesRegex(sidecars.SidecarValidationError, "exactly"):
            sidecars.validate_rss_record(unnamed, manifest=manifest)


if __name__ == "__main__":
    unittest.main()
