from __future__ import annotations

import csv
import tempfile
import unittest
from pathlib import Path

from analyze_nlft_openmp_campaign import analyze_campaign
from campaign_test_fixtures import make_fixture, make_row, write_campaign
from campaign_validation import load_campaign


def _read_csv(path: Path) -> list[dict[str, str]]:
    with path.open(newline="") as source:
        return list(csv.DictReader(source))


class CampaignAnalysisTests(unittest.TestCase):
    def test_per_case_statistics_and_geometric_baseline_ratio(self) -> None:
        """Catches arithmetic-mean aggregation or scaled-MAD reporting."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=3)
            baseline, candidate = manifest["configurations"][:2]
            case_a, case_b, invalid = manifest["cases"]
            rows = [
                make_row(
                    manifest,
                    baseline,
                    case_a,
                    "inverse_only",
                    samples=[80, 90, 100, 130, 140],
                ),
                make_row(
                    manifest,
                    candidate,
                    case_a,
                    "inverse_only",
                    samples=[40, 45, 50, 65, 70],
                ),
                make_row(
                    manifest,
                    baseline,
                    case_b,
                    "inverse_only",
                    samples=[100] * 5,
                ),
                make_row(
                    manifest,
                    candidate,
                    case_b,
                    "inverse_only",
                    samples=[80] * 5,
                ),
                make_row(
                    manifest,
                    baseline,
                    invalid,
                    "inverse_only",
                    status="error",
                ),
                make_row(
                    manifest,
                    candidate,
                    invalid,
                    "inverse_only",
                    status="error",
                ),
            ]
            manifest_path, results_path = write_campaign(root, manifest, rows)
            campaign = load_campaign(manifest_path, results_path, allow_partial=True)
            output = root / "analysis"

            summary = analyze_campaign(campaign, output)

            per_case = _read_csv(output / "per_case.csv")
            baseline_row = next(
                row
                for row in per_case
                if row["configuration"] == "baseline"
                and row["case_id"] == case_a["case_id"]
            )
            self.assertEqual(baseline_row["median_ns"], "100")
            self.assertEqual(baseline_row["mad_ns"], "20")
            self.assertEqual(baseline_row["normalized_mad"], "0.2")

            aggregates = _read_csv(output / "aggregate.csv")
            rollup = next(
                row
                for row in aggregates
                if row["comparison_kind"] == "baseline"
                and row["configuration"] == "candidate_openmp_off"
                and row["group_level"] == "scope"
                and row["scope"] == "inverse_only"
            )
            self.assertAlmostEqual(
                float(rollup["geometric_mean_ratio"]), 0.4**0.5
            )
            self.assertAlmostEqual(
                float(rollup["geometric_mean_speedup"]), 1 / (0.4**0.5)
            )
            self.assertEqual(rollup["case_count"], "2")
            self.assertEqual(rollup["expected_invalid_count"], "1")
            self.assertEqual(summary["expected_invalid"]["cases"], 1)
            self.assertEqual(summary["expected_invalid"]["rows"], 2)

    def test_paired_bootstrap_outputs_are_deterministic(self) -> None:
        """Catches an unseeded bootstrap or order-dependent seed."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=3)
            baseline, candidate = manifest["configurations"][:2]
            rows = []
            for index, case in enumerate(manifest["cases"][:2]):
                rows.append(
                    make_row(
                        manifest,
                        baseline,
                        case,
                        "inverse_only",
                        samples=[100 + 20 * index] * 5,
                    )
                )
                rows.append(
                    make_row(
                        manifest,
                        candidate,
                        case,
                        "inverse_only",
                        samples=[70 + 10 * index] * 5,
                    )
                )
            manifest_path, results_path = write_campaign(root, manifest, rows)
            campaign = load_campaign(manifest_path, results_path, allow_partial=True)

            analyze_campaign(campaign, root / "first")
            analyze_campaign(campaign, root / "second")

            self.assertEqual(
                (root / "first" / "aggregate.csv").read_bytes(),
                (root / "second" / "aggregate.csv").read_bytes(),
            )
            self.assertEqual(
                (root / "first" / "summary.json").read_bytes(),
                (root / "second" / "summary.json").read_bytes(),
            )

    def test_scaling_efficiency_and_stable_crossover(self) -> None:
        """Catches thread-count scaling against baseline or a transient crossover."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=4)
            one_thread = manifest["configurations"][2]
            two_threads = manifest["configurations"][3]
            rows = []
            two_thread_medians = [100, 60, 40]
            for case, threaded_median in zip(
                manifest["cases"][:3], two_thread_medians
            ):
                rows.append(
                    make_row(
                        manifest,
                        one_thread,
                        case,
                        "inverse_only",
                        samples=[80] * 5,
                    )
                )
                rows.append(
                    make_row(
                        manifest,
                        two_threads,
                        case,
                        "inverse_only",
                        samples=[threaded_median] * 5,
                    )
                )
            manifest_path, results_path = write_campaign(root, manifest, rows)
            campaign = load_campaign(manifest_path, results_path, allow_partial=True)
            output = root / "analysis"

            summary = analyze_campaign(campaign, output)

            per_case = _read_csv(output / "per_case.csv")
            fastest = next(
                row
                for row in per_case
                if row["configuration"] == "candidate_openmp_2"
                and row["case_id"] == manifest["cases"][2]["case_id"]
            )
            self.assertEqual(fastest["scaling_speedup"], "2")
            self.assertEqual(fastest["efficiency"], "1")
            crossover = next(
                item
                for item in summary["crossovers"]
                if item["configuration"] == "candidate_openmp_2"
                and item["scope"] == "inverse_only"
            )
            self.assertEqual(crossover["degree"], manifest["cases"][1]["degree"])
            self.assertEqual(
                crossover["rule"],
                "first degree faster at every tested larger degree",
            )

    def test_route_status_and_metric_changes_are_reported(self) -> None:
        """Catches reports that expose timings but hide correctness or route drift."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=2)
            baseline = manifest["configurations"][0]
            threaded = manifest["configurations"][3]
            case_a, case_b = manifest["cases"]
            changed_metrics = {
                "completion_error_l2": 9.0e-12,
                "inlft_error_l2": 2.0e-12,
                "inlft_error_linf": 3.0e-12,
                "gamma_count": case_a["degree"] + 1,
            }
            unsupported = make_row(
                manifest,
                threaded,
                case_b,
                "solver",
                status="unsupported",
                error_stage="environment",
            )
            unsupported["execution_route"]["effective_max_threads"] = 1
            rows = [
                make_row(manifest, baseline, case_a, "solver", samples=[100] * 5),
                make_row(
                    manifest,
                    threaded,
                    case_a,
                    "solver",
                    samples=[60] * 5,
                    metrics=changed_metrics,
                ),
                make_row(manifest, baseline, case_b, "solver", status="error"),
                unsupported,
            ]
            manifest_path, results_path = write_campaign(root, manifest, rows)
            campaign = load_campaign(manifest_path, results_path, allow_partial=True)
            output = root / "analysis"

            summary = analyze_campaign(campaign, output)

            changes = _read_csv(output / "route_changes.csv")
            metric_change = next(
                row for row in changes if row["case_id"] == case_a["case_id"]
            )
            status_change = next(
                row for row in changes if row["case_id"] == case_b["case_id"]
            )
            self.assertEqual(metric_change["route_changed"], "true")
            self.assertEqual(metric_change["metrics_changed"], "true")
            self.assertEqual(status_change["status_changed"], "true")
            self.assertEqual(summary["changes"]["metric_rows"], 1)
            self.assertEqual(summary["changes"]["status_rows"], 1)

    def test_analysis_writes_all_required_artifacts(self) -> None:
        """Catches a CLI refactor that silently drops a committed artifact."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path, results_path = write_campaign(root, manifest, rows)
            campaign = load_campaign(manifest_path, results_path)
            output = root / "analysis"

            analyze_campaign(campaign, output)

            self.assertEqual(
                {path.name for path in output.iterdir()},
                {
                    "per_case.csv",
                    "aggregate.csv",
                    "route_changes.csv",
                    "summary.json",
                },
            )


if __name__ == "__main__":
    unittest.main()
