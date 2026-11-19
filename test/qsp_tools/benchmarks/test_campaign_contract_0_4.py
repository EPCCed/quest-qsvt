from __future__ import annotations

import tempfile
import unittest
from pathlib import Path

import campaign_validation as contract
import normalize_nlft_references as normalizer
from campaign_test_fixtures import generation_capability_fixtures, make_fixture, write_campaign


class CampaignContract04Tests(unittest.TestCase):
    def test_full_pipeline_is_native_only_and_main_0_2_is_raw_only(self) -> None:
        capabilities = generation_capability_fixtures()

        self.assertEqual(
            capabilities["main-0.2"]["scope_contract_ids"],
            ["inverse_only", "forward_only"],
        )
        self.assertEqual(capabilities["main-0.2"]["resource_policy"], [])
        self.assertEqual(capabilities["main-0.2"]["task_policy"], [])
        self.assertEqual(
            capabilities["native-current"]["scope_contract_ids"],
            list(contract.SCOPES),
        )
        self.assertEqual(
            capabilities["native-current"]["executor_kinds"],
            ["sequenced", "hpx"],
        )
        self.assertNotIn(
            "full_pipeline_numerical",
            {
                scope
                for implementation in capabilities.values()
                if implementation is not capabilities["native-current"]
                for scope in implementation["scope_contract_ids"]
            },
        )

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(
                root, case_count=3, include_generation_matrix=True
            )
            manifest_path, results_path = write_campaign(root, manifest, rows)
            campaign = contract.load_campaign(
                manifest_path, results_path, allow_partial=False
            )

        native = next(
            item
            for item in campaign.manifest["implementations"]
            if item["id"] == "native-current"
        )
        main = next(
            item
            for item in campaign.manifest["implementations"]
            if item["id"] == "main-0.2"
        )
        self.assertEqual(native["capabilities"]["scope_contract_ids"], list(contract.SCOPES))
        self.assertEqual(
            native["capabilities"]["executor_kinds"], ["sequenced", "hpx"]
        )
        self.assertEqual(
            main["capabilities"]["scope_contract_ids"],
            ["inverse_only", "forward_only"],
        )
        main_invalid = next(
            row
            for row in campaign.rows
            if row["implementation_id"] == "main-0.2"
            and row["case_id"] in campaign.manifest["expected_invalid"]
            and row["scope"] == "inverse_only"
        )
        self.assertEqual(main_invalid["status"], "unsupported")
        self.assertIsNotNone(main_invalid["timed_input_sha256"])
        self.assertTrue(
            all(value is None for value in main_invalid["resource_policy"].values())
        )

        for implementation in campaign.manifest["implementations"]:
            eligible = [
                row
                for row in campaign.rows
                if row["implementation_id"] == implementation["id"]
                and row["status"] == "ok"
            ]
            for category in ("correctness", "resource_policy", "task_policy"):
                for field in implementation["capabilities"]["evidence"][category]:
                    self.assertTrue(
                        any(row[category][field] is not None for row in eligible),
                        f"{implementation['id']} declares unobservable {category}.{field}",
                    )

    def test_schema_and_closed_protocol_enums_are_exact(self) -> None:
        self.assertEqual(contract.SCHEMA_VERSION, "0.4.0")
        self.assertEqual(
            tuple(getattr(contract, "SCOPES", ())),
            (
                "inverse_only",
                "forward_only",
                "completion_inverse",
                "validated_roundtrip",
                "full_pipeline_numerical",
            ),
        )
        self.assertEqual(
            tuple(getattr(contract, "COMPARISON_CLASSES", ())),
            (
                "raw_exact_input",
                "certified_common_admission",
                "candidate_only",
                "mathematical_non_gating",
            ),
        )
        self.assertEqual(
            tuple(getattr(contract, "HISTORICAL_COMPARISON_CLASSES", ())),
            (
                "historical_non_comparable",
                "trend_only_non_comparable",
            ),
        )
        self.assertEqual(
            tuple(getattr(contract, "HISTORICAL_SOURCE_KINDS", ())),
            ("catch2_xml", "historical_jsonl", "normalized_jsonl"),
        )
        self.assertEqual(
            contract.HISTORICAL_PARSER_VERSION,
            normalizer.PARSER_VERSION,
        )
        self.assertEqual(
            tuple(getattr(contract, "EXECUTOR_KINDS", ())),
            ("sequenced", "openmp", "hpx"),
        )
        self.assertEqual(
            tuple(getattr(contract, "INSTRUMENTATION_KINDS", ())),
            ("none", "profiling"),
        )
        self.assertEqual(
            tuple(getattr(contract, "RECORD_KINDS", ())),
            ("timing", "rss", "profile"),
        )

    def test_fixture_separates_build_identity_from_worker_runs(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            manifest, _ = make_fixture(Path(tmp), case_count=1)

        self.assertEqual(
            set(manifest),
            {
                "schema_version",
                "campaign_id",
                "input_generator",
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
                "measurement_tools",
                "rss_plans",
                "profile_plans",
                "cases",
                "expected_invalid",
            },
        )
        self.assertEqual(manifest["measurement_tools"], [])
        self.assertEqual(manifest["rss_plans"], [])
        self.assertEqual(manifest["profile_plans"], [])
        self.assertTrue(
            all(build["instrumentation_kind"] == "none" for build in manifest["builds"])
        )
        self.assertTrue(
            all(len(build["allocator_identity_sha256"]) == 64 for build in manifest["builds"])
        )
        for run in manifest["runs"]:
            self.assertEqual(run["record_kinds"], ["timing"])
            self.assertEqual(run["environment"]["variables"]["LC_ALL"], "C")
            self.assertEqual(
                run["environment"]["sha256"],
                contract.canonical_sha256(
                    {
                        "policy_id": run["environment"]["policy_id"],
                        "variables": run["environment"]["variables"],
                    }
                ),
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
