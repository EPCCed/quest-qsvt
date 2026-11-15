from __future__ import annotations

import csv
import copy
import math
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import analyze_nlft_openmp_campaign as analysis
from campaign_test_fixtures import make_fixture, make_row, write_campaign
from campaign_validation import Campaign, ValidationError, load_campaign


def _read_csv(path: Path) -> list[dict[str, str]]:
    with path.open(newline="") as source:
        return list(csv.DictReader(source))


class CampaignAnalysisTests(unittest.TestCase):
    def _campaign(
        self,
        root: Path,
        manifest: dict[str, object],
        rows: list[dict[str, object]],
    ) -> Campaign:
        manifest_path, results_path = write_campaign(root, manifest, rows)
        return load_campaign(manifest_path, results_path, allow_partial=True)

    def test_cli_uses_manifest_and_results_without_a_compile_contract_index(self) -> None:
        arguments = [
            "--manifest",
            "/evidence/manifest.json",
            "--input",
            "/evidence/timing.jsonl",
            "--output-dir",
            "/evidence/analysis",
        ]
        parsed = analysis._parser().parse_args(arguments)
        self.assertEqual(parsed.manifest, Path("/evidence/manifest.json"))
        self.assertFalse(hasattr(parsed, "compile_contract_index"))

        with mock.patch.object(
            analysis, "load_campaign", return_value=mock.sentinel.campaign
        ) as loader, mock.patch.object(
            analysis,
            "analyze_campaign",
            return_value={"campaign_id": "fixture", "rows": 0, "complete": False},
        ) as analyzer, mock.patch("builtins.print"):
            self.assertEqual(analysis.main(arguments), 0)
        loader.assert_called_once_with(
            Path("/evidence/manifest.json"),
            Path("/evidence/timing.jsonl"),
            allow_partial=False,
        )
        analyzer.assert_called_once_with(
            mock.sentinel.campaign, Path("/evidence/analysis")
        )

    def test_manifest_comparisons_drive_arbitrarily_named_run_pairing(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            manifest["runs"][0]["id"] = "reference-without-reserved-name"
            manifest["runs"][1]["id"] = "target-without-reserved-name"
            manifest["comparisons"] = [
                {
                    "id": "declared-pair",
                    "reference_run_id": "reference-without-reserved-name",
                    "target_run_id": "target-without-reserved-name",
                    "scope_contract_ids": ["inverse_only"],
                    "comparison_class": "raw_exact_input",
                    "semantic_equivalence_class": "same-kernel",
                    "require_timed_input_identity": True,
                    "require_common_resource_admission": False,
                }
            ]
            case = manifest["cases"][0]
            reference = make_row(
                manifest, manifest["runs"][0], case, "inverse_only", samples=[100] * 5
            )
            target = make_row(
                manifest, manifest["runs"][1], case, "inverse_only", samples=[200] * 5
            )
            campaign = self._campaign(root, manifest, [reference, target])

            summary = analysis.analyze_campaign(campaign, root / "analysis")

        self.assertEqual(summary["comparisons"][0]["id"], "declared-pair")
        self.assertEqual(summary["comparisons"][0]["eligible_pairs"], 1)
        self.assertEqual(summary["aggregate_groups"], 1)

    def test_candidate_only_and_mathematical_comparisons_never_aggregate(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(
                root, case_count=1, include_generation_matrix=True
            )
            manifest["comparisons"] = [
                comparison
                for comparison in manifest["comparisons"]
                if comparison["id"] in {"full-pipeline-candidate", "mathematical-only"}
            ]
            case = manifest["cases"][0]
            rows = [
                make_row(manifest, manifest["runs"][0], case, "completion_inverse"),
                make_row(manifest, manifest["runs"][2], case, "completion_inverse"),
                make_row(manifest, manifest["runs"][4], case, "full_pipeline_numerical"),
            ]
            campaign = self._campaign(root, manifest, rows)

            summary = analysis.analyze_campaign(campaign, root / "analysis")
            comparisons = _read_csv(root / "analysis" / "comparisons.csv")
            aggregates = _read_csv(root / "analysis" / "aggregate.csv")

        self.assertEqual(aggregates, [])
        self.assertEqual(summary["aggregate_groups"], 0)
        self.assertEqual(
            {row["exclusion_reason"] for row in comparisons}, {"non_gating_class"}
        )

    def test_raw_pairing_defends_equal_non_null_input_identity(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            manifest["comparisons"] = [manifest["comparisons"][0]]
            case = manifest["cases"][0]
            reference = make_row(manifest, manifest["runs"][0], case, "inverse_only")
            target = make_row(manifest, manifest["runs"][1], case, "inverse_only")
            target["timed_input_sha256"] = "e" * 64
            target["unavailable_evidence"] = analysis.missing_evidence_paths(target)
            campaign = Campaign(manifest=manifest, rows=(reference, target))

            with self.assertRaisesRegex(ValidationError, "timed-input identity"):
                analysis.analyze_campaign(campaign, root / "analysis")

    def test_certified_pairing_excludes_status_and_resource_policy_drift(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=2)
            manifest["comparisons"] = [manifest["comparisons"][1]]
            manifest["comparisons"][0]["scope_contract_ids"] = [
                "completion_inverse"
            ]
            reference_run, target_run = manifest["runs"][:2]
            rows: list[dict[str, object]] = []
            for index, case in enumerate(manifest["cases"]):
                reference = make_row(
                    manifest, reference_run, case, "completion_inverse"
                )
                target = make_row(manifest, target_run, case, "completion_inverse")
                if index == 0:
                    target = make_row(
                        manifest,
                        target_run,
                        case,
                        "completion_inverse",
                        status="error",
                        error_stage="execution",
                    )
                else:
                    target["resource_policy"]["work_limit"] += 1
                    target["unavailable_evidence"] = analysis.missing_evidence_paths(target)
                rows.extend([reference, target])
            campaign = self._campaign(root, manifest, rows)

            summary = analysis.analyze_campaign(campaign, root / "analysis")
            comparisons = _read_csv(root / "analysis" / "comparisons.csv")

        self.assertEqual(summary["aggregate_groups"], 0)
        self.assertEqual(
            {row["exclusion_reason"] for row in comparisons},
            {"status_drift", "resource_policy_drift"},
        )

    def test_certified_pairing_requires_common_positive_admission(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            manifest["comparisons"] = [manifest["comparisons"][1]]
            case = manifest["cases"][0]
            reference = make_row(
                manifest, manifest["runs"][0], case, "completion_inverse"
            )
            target = make_row(
                manifest, manifest["runs"][1], case, "completion_inverse"
            )
            for row in (reference, target):
                row["resource_policy"]["admitted"] = False
                row["unavailable_evidence"] = analysis.missing_evidence_paths(row)
            campaign = self._campaign(root, manifest, [reference, target])

            summary = analysis.analyze_campaign(campaign, root / "analysis")
            comparisons = _read_csv(root / "analysis" / "comparisons.csv")

        self.assertEqual(summary["aggregate_groups"], 0)
        self.assertEqual(comparisons[0]["exclusion_reason"], "not_common_admission")

    def test_certified_common_policy_is_eligible_but_old_default_is_not(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            manifest["comparisons"] = [manifest["comparisons"][1]]
            case = manifest["cases"][0]
            reference = make_row(
                manifest, manifest["runs"][0], case, "completion_inverse"
            )
            target = make_row(
                manifest, manifest["runs"][1], case, "completion_inverse"
            )
            eligible = Campaign(manifest=manifest, rows=(reference, target))
            summary = analysis.analyze_campaign(eligible, root / "eligible")
            comparisons = _read_csv(root / "eligible" / "comparisons.csv")

            old_default = copy.deepcopy(reference)
            old_default["resource_policy"]["policy_id"] = "weiss-default-2^30"
            old_default["resource_policy"]["work_limit"] = 1 << 30
            drift = Campaign(manifest=manifest, rows=(old_default, target))
            drift_summary = analysis.analyze_campaign(drift, root / "drift")
            drift_comparisons = _read_csv(root / "drift" / "comparisons.csv")

        self.assertEqual(summary["aggregate_groups"], 1)
        self.assertEqual(comparisons[0]["eligible"], "true")
        self.assertEqual(drift_summary["aggregate_groups"], 0)
        self.assertEqual(
            drift_comparisons[0]["exclusion_reason"], "resource_policy_drift"
        )

    def test_raw_samples_median_and_unscaled_mad_are_preserved_per_case(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            manifest["comparisons"] = [manifest["comparisons"][0]]
            case = manifest["cases"][0]
            row = make_row(
                manifest,
                manifest["runs"][0],
                case,
                "inverse_only",
                samples=[80, 90, 100, 130, 140],
            )
            campaign = self._campaign(root, manifest, [row])

            analysis.analyze_campaign(campaign, root / "analysis")
            per_case = _read_csv(root / "analysis" / "per_case.csv")

        self.assertEqual(per_case[0]["duration_samples_ns"], "[80,90,100,130,140]")
        self.assertEqual(per_case[0]["median_ns"], "100")
        self.assertEqual(per_case[0]["mad_ns"], "20")
        self.assertEqual(per_case[0]["normalized_mad"], "0.2")

    def test_forward_reference_roles_are_preserved_per_case(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            case = manifest["cases"][0]
            rows = [
                make_row(
                    manifest,
                    manifest["runs"][0],
                    case,
                    "forward_only",
                    forward_reference_role="mathematical_oracle",
                ),
                make_row(
                    manifest,
                    manifest["runs"][1],
                    case,
                    "forward_only",
                    forward_reference_role="regression_reference",
                ),
            ]
            campaign = self._campaign(root, manifest, rows)

            analysis.analyze_campaign(campaign, root / "analysis")
            per_case = _read_csv(root / "analysis" / "per_case.csv")

        roles = {row["run_id"]: row["forward_reference_role"] for row in per_case}
        self.assertEqual(roles[manifest["runs"][0]["id"]], "mathematical_oracle")
        self.assertEqual(roles[manifest["runs"][1]["id"]], "regression_reference")

    def test_geometric_ratio_and_bootstrap_are_deterministic(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=2)
            manifest["comparisons"] = [manifest["comparisons"][0]]
            reference_run, target_run = manifest["runs"][:2]
            rows = []
            for index, case in enumerate(manifest["cases"]):
                rows.extend(
                    [
                        make_row(
                            manifest,
                            reference_run,
                            case,
                            "inverse_only",
                            samples=[100] * 5,
                        ),
                        make_row(
                            manifest,
                            target_run,
                            case,
                            "inverse_only",
                            samples=[100 * (index + 1)] * 5,
                        ),
                    ]
                )
            campaign = self._campaign(root, manifest, rows)

            first = analysis.analyze_campaign(campaign, root / "first")
            second = analysis.analyze_campaign(campaign, root / "second")
            first_aggregate = _read_csv(root / "first" / "aggregate.csv")[0]
            second_aggregate = _read_csv(root / "second" / "aggregate.csv")[0]

        self.assertAlmostEqual(float(first_aggregate["geometric_mean_ratio"]), 2**0.5)
        self.assertEqual(first_aggregate, second_aggregate)
        self.assertEqual(first["bootstrap"], second["bootstrap"])

    def test_partial_campaign_records_missing_pairs_as_explicit_exclusions(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            manifest["comparisons"] = [manifest["comparisons"][0]]
            case = manifest["cases"][0]
            row = make_row(manifest, manifest["runs"][0], case, "inverse_only")
            campaign = self._campaign(root, manifest, [row])

            summary = analysis.analyze_campaign(campaign, root / "analysis")
            comparisons = _read_csv(root / "analysis" / "comparisons.csv")

        self.assertFalse(summary["complete"])
        self.assertEqual(comparisons[0]["exclusion_reason"], "missing_row")

    def test_output_publication_is_atomic_and_never_clobbers_existing_evidence(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            row = make_row(
                manifest,
                manifest["runs"][0],
                manifest["cases"][0],
                "inverse_only",
            )
            campaign = self._campaign(root, manifest, [row])
            output = root / "analysis"
            output.mkdir()
            marker = output / "preserve.txt"
            marker.write_text("evidence\n")

            with self.assertRaises(FileExistsError):
                analysis.analyze_campaign(campaign, output)

            self.assertEqual(marker.read_text(), "evidence\n")

    def test_historical_records_never_reach_pairing_bootstrap_or_ratios(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            case = manifest["cases"][0]
            row = make_row(manifest, manifest["runs"][0], case, "inverse_only")
            campaign = self._campaign(root, manifest, [row])
            historical = {
                "record_kind": "historical_reference",
                "comparison_class": "trend_only_non_comparable",
                "case_id": case["case_id"],
                "order": case["degree"],
            }
            crossed = Campaign(campaign.manifest, (*campaign.rows, historical))

            with self.assertRaisesRegex(ValidationError, "historical"):
                analysis._comparison_rows(crossed)
            public_output = root / "historical-analysis"
            with self.assertRaisesRegex(ValidationError, "historical"):
                analysis.analyze_campaign(crossed, public_output)
            self.assertFalse(public_output.exists())

            for comparison_class in (
                "historical_non_comparable",
                "trend_only_non_comparable",
            ):
                with self.subTest(
                    comparison_class=comparison_class
                ), self.assertRaisesRegex(ValidationError, "historical"):
                    analysis._comparison_exclusion(
                        {"comparison_class": comparison_class}, row, row
                    )

            with mock.patch.object(analysis, "_bootstrap_interval") as bootstrap:
                with self.assertRaisesRegex(ValidationError, "historical"):
                    analysis._aggregate_rows(
                        [
                            {
                                "comparison_id": "forged-historical",
                                "comparison_class": "trend_only_non_comparable",
                                "scope_contract_id": "inverse_only",
                                "eligible": True,
                                "ratio": 1.0,
                            }
                        ]
                    )
                bootstrap.assert_not_called()

    def test_aggregation_rejects_forged_eligibility_and_invalid_ratios(self) -> None:
        forged = {
            "comparison_id": "forged",
            "semantic_equivalence_class": "none",
            "reference_run_id": "reference",
            "target_run_id": "target",
            "case_id": "case",
            "family": "random",
            "source_basis": "chebyshev",
            "scope_contract_id": "inverse_only",
            "eligible": True,
        }
        invalid_rows = (
            {**forged, "comparison_class": "candidate_only", "ratio": 1.0},
            {
                **forged,
                "comparison_class": "raw_exact_input",
                "ratio": 0.0,
            },
            {
                **forged,
                "comparison_class": "raw_exact_input",
                "ratio": math.inf,
            },
        )
        with mock.patch.object(analysis, "_bootstrap_interval") as bootstrap:
            for row in invalid_rows:
                with self.subTest(row=row), self.assertRaises(ValidationError):
                    analysis._aggregate_rows([row])
            bootstrap.assert_not_called()


if __name__ == "__main__":
    unittest.main()
