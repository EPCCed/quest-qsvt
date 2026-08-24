from __future__ import annotations

import tempfile
import unittest
from pathlib import Path

import campaign_validation as contract
from campaign_test_fixtures import make_fixture


class CampaignContract04Tests(unittest.TestCase):
    def test_schema_and_closed_protocol_enums_are_exact(self) -> None:
        self.assertEqual(contract.SCHEMA_VERSION, "0.4.0")
        self.assertEqual(
            tuple(getattr(contract, "SCOPES", ())),
            (
                "inverse_only",
                "forward_only",
                "completion_inverse",
                "validated_roundtrip",
                "full_pipeline",
            ),
        )
        self.assertEqual(
            tuple(getattr(contract, "COMPARISON_CLASSES", ())),
            (
                "raw_exact_input",
                "certified_common_admission",
                "candidate_only",
                "mathematical_non_gating",
                "historical_non_comparable",
                "trend_only_non_comparable",
            ),
        )
        self.assertEqual(
            tuple(getattr(contract, "EXECUTOR_KINDS", ())),
            ("sequenced", "openmp", "hpx"),
        )

    def test_fixture_separates_build_identity_from_worker_runs(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            manifest, _ = make_fixture(Path(tmp), case_count=1)

        self.assertEqual(
            set(manifest),
            {
                "schema_version",
                "campaign_id",
                "corpus",
                "mode",
                "warmup_count",
                "sample_count",
                "implementations",
                "builds",
                "runs",
                "scope_contracts",
                "comparisons",
                "artifacts",
                "cases",
                "expected_invalid",
            },
        )
        run_one = next(run for run in manifest["runs"] if run["id"] == "candidate-1")
        run_four = next(run for run in manifest["runs"] if run["id"] == "candidate-4")
        self.assertEqual(run_one["build_id"], run_four["build_id"])
        self.assertNotEqual(
            run_one["executor"]["requested_workers"],
            run_four["executor"]["requested_workers"],
        )


if __name__ == "__main__":
    unittest.main()
