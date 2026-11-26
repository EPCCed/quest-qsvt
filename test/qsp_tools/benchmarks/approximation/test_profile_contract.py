"""Instrumented task-stage cost accounting; these are not headline timings."""
import unittest
from copy import deepcopy
import json
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
from types import SimpleNamespace
from unittest.mock import patch
import approximation_campaign as campaign


class ProfileStageContract(unittest.TestCase):
    def test_profile_summary_preserves_matching_constructor_observations_only(self):
        manifest = deepcopy(campaign.load_manifest(Path(__file__).with_name("baseline-v1.json")))
        case = deepcopy(manifest["diagnostic_controls"][0])
        candidate = {"candidate_id": "profile-constructor", "method": "certified_remez",
                     "components": [{"name": "real", "route": "controls", "degree": 0}]}
        candidate["sha256"] = campaign.digest(candidate)
        case["candidates"] = [candidate]
        manifest["cases"], manifest["diagnostic_controls"] = [case], []
        manifest["sha256"] = campaign.digest({k: v for k, v in manifest.items() if k != "sha256"})
        observation = {"target_evaluation_ns": 12, "transform_ns": 7,
                       "sample_count": 9, "coefficient_resolution": False}
        for matching in (True, False):
            with self.subTest(matching=matching), TemporaryDirectory() as temporary:
                root = Path(temporary)
                harness, receipt, source = root / "harness", root / "receipt.json", root / "manifest.json"
                harness.write_bytes(b"mock external numerical producer")
                receipt.write_text("{}")
                source.write_text(json.dumps(manifest))
                provenance = {"source_status": {"exit_code": 0, "stdout": ""},
                              "manifest_file_sha256": campaign.file_sha256(source),
                              "harness_sha256": campaign.file_sha256(harness), "build_files": {},
                              "build_association": {}, "build_receipt": {
                                  "path": str(receipt), "file_sha256": campaign.file_sha256(receipt)}}

                def native_child(argv, **_):
                    request = json.loads(Path(argv[2]).read_text())
                    profiled = request["mode"] == "profile"
                    row = {"schema_version": "1.0.0", "mode": request["mode"],
                           "request_sha256": request["request_sha256"], "status": "completed",
                           "numerical_completed": True, "execution_failure": None,
                           "analysis_requested": False, "analysis_outcomes_present": False,
                           "sample_statuses": ["completed"], "duration_samples_ns": [25],
                           "synthesis_duration_samples_ns": [5], "profile_status": "completed",
                           "stored_coefficients": ["0x1p-3" if profiled and not matching else "0x1p-2"],
                           "construction_interpolation": observation if profiled else None,
                           "profile_events": [{"stage": "completion", "task": "0", "kind": "start", "ns": 1},
                                              {"stage": "completion", "task": "0", "kind": "finish", "ns": 4}]}
                    Path(argv[4]).write_text(json.dumps(row))
                    return subprocess.CompletedProcess(argv, 0, "", "")

                args = SimpleNamespace(manifest=source, harness=harness, build_directory=root,
                                       build_receipt=receipt, output_directory=root / "out",
                                       profile="smoke", executors="sequenced", hpx_workers=2,
                                       rss=False, stage_profile=True)
                with patch.object(campaign, "capture_provenance", return_value=provenance), \
                     patch.object(campaign, "verify_build_association"), \
                     patch("subprocess.run", side_effect=native_child):
                    result = campaign.run_campaign(args)
                component = result["records"][0]["components"][0]
                self.assertIsNone(component["construction_interpolation"])
                summary = component["stage_profile"]
                self.assertEqual(summary["artifact_matches_timing"], matching)
                self.assertEqual(summary["construction_interpolation"], observation if matching else None)

    def test_overlapping_tasks_keep_service_union_and_span_distinct(self):
        events = [
            {"stage": "completion", "task": "1:10", "kind": "start", "ns": 10},
            {"stage": "completion", "task": "1:11", "kind": "start", "ns": 20},
            {"stage": "completion", "task": "1:10", "kind": "finish", "ns": 30},
            {"stage": "completion", "task": "1:11", "kind": "finish", "ns": 40},
            {"stage": "completion", "task": "1:12", "kind": "start", "ns": 60},
            {"stage": "completion", "task": "1:12", "kind": "finish", "ns": 65},
            {"stage": "lowering", "task": "1:20", "kind": "start", "ns": 70},
            {"stage": "lowering", "task": "1:20", "kind": "finish", "ns": 80},
        ]
        profile = campaign.profile_stage_costs(events)
        self.assertEqual(profile["completion"]["summed_task_service_ns"], 45)
        self.assertEqual(profile["completion"]["task_interval_union_ns"], 35)
        self.assertEqual(profile["completion"]["first_start_to_last_finish_ns"], 55)
        self.assertEqual(profile["lowering"]["task_interval_union_ns"], 10)
        self.assertNotIn("inverse_nlft", profile)
        self.assertFalse(profile["completion"]["includes_all_submission_and_drainage"])
        with self.assertRaisesRegex(ValueError, "unmatched"):
            campaign.profile_stage_costs(events[:-1])


if __name__ == "__main__":
    unittest.main()
