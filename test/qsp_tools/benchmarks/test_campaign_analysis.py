from __future__ import annotations

import csv
import json
import math
import subprocess
import sys
import tempfile
import unittest
from unittest import mock
from pathlib import Path

import analyze_nlft_openmp_campaign as analysis
from analyze_nlft_openmp_campaign import analyze_campaign
from campaign_test_fixtures import (
    load_fixture_campaign,
    make_fixture,
    make_row,
    write_campaign,
    write_compile_contract_index,
)


load_campaign = load_fixture_campaign


def _read_csv(path: Path) -> list[dict[str, str]]:
    with path.open(newline="") as source:
        return list(csv.DictReader(source))


class CampaignAnalysisTests(unittest.TestCase):
    def test_analyzer_cli_requires_the_preflight_compile_contract_index(self) -> None:
        arguments = [
            "--manifest",
            "/evidence/manifest.json",
            "--input",
            "/evidence/raw_samples.jsonl",
            "--output-dir",
            "/evidence/analysis",
        ]
        with self.assertRaises(SystemExit):
            analysis._parser().parse_args(arguments)
        parsed = analysis._parser().parse_args(
            [
                *arguments,
                "--compile-contract-index",
                "/evidence/compile-contract-index.json",
            ]
        )
        self.assertEqual(
            parsed.compile_contract_index,
            Path("/evidence/compile-contract-index.json"),
        )
        with mock.patch.object(
            analysis, "load_campaign", return_value=mock.sentinel.campaign
        ) as loader, mock.patch.object(
            analysis,
            "analyze_campaign",
            return_value={"campaign_id": "fixture", "rows": 0, "complete": False},
        ) as analyzer, mock.patch("builtins.print"):
            self.assertEqual(
                analysis.main(
                    [
                        *arguments,
                        "--compile-contract-index",
                        "/evidence/compile-contract-index.json",
                    ]
                ),
                0,
            )
        loader.assert_called_once_with(
            Path("/evidence/manifest.json"),
            Path("/evidence/raw_samples.jsonl"),
            allow_partial=False,
            compile_contract_index_path=Path(
                "/evidence/compile-contract-index.json"
            ),
        )
        analyzer.assert_called_once_with(
            mock.sentinel.campaign, Path("/evidence/analysis")
        )

    def test_route_changes_retains_solver_response_endpoints_and_delta(self) -> None:
        """Catches response drift hidden behind a metrics-changed boolean."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            baseline, candidate = manifest["configurations"][:2]
            case = manifest["cases"][0]
            baseline_row = make_row(manifest, baseline, case, "solver")
            candidate_row = make_row(manifest, candidate, case, "solver")
            baseline_row["metrics"]["solver_response_linf"] = 4.0e-12
            candidate_row["metrics"]["solver_response_linf"] = 7.0e-12
            manifest_path, results_path = write_campaign(
                root, manifest, [baseline_row, candidate_row]
            )
            campaign = load_campaign(
                manifest_path, results_path, allow_partial=True
            )

            analyze_campaign(campaign, root / "analysis")

            changes = _read_csv(root / "analysis" / "route_changes.csv")
            self.assertEqual(len(changes), 1)
            self.assertEqual(changes[0]["baseline_solver_response_linf"], "4e-12")
            self.assertEqual(changes[0]["candidate_solver_response_linf"], "7e-12")
            self.assertEqual(changes[0]["solver_response_linf_delta"], "3e-12")

    def test_non_solver_null_response_is_not_checked_against_a_tolerance(self) -> None:
        """Catches treating an inapplicable response metric as failed evidence."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            baseline = manifest["configurations"][0]
            case = manifest["cases"][0]
            row = make_row(manifest, baseline, case, "inverse_only")
            manifest_path, results_path = write_campaign(root, manifest, [row])
            campaign = load_campaign(
                manifest_path, results_path, allow_partial=True
            )

            summary = analyze_campaign(campaign, root / "analysis")

            per_case = _read_csv(root / "analysis" / "per_case.csv")
            self.assertEqual(per_case[0]["solver_response_linf"], "")
            self.assertEqual(per_case[0]["correctness_pass"], "true")
            self.assertTrue(summary["correctness"]["pass"])

    def test_solver_response_above_tolerance_fails_correctness(self) -> None:
        """Catches retained solver outputs that are never validated numerically."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            baseline, candidate = manifest["configurations"][:2]
            case = manifest["cases"][0]
            baseline_row = make_row(manifest, baseline, case, "solver")
            candidate_row = make_row(manifest, candidate, case, "solver")
            candidate_row["metrics"]["solver_response_linf"] = 1.0e-7
            manifest_path, results_path = write_campaign(
                root, manifest, [baseline_row, candidate_row]
            )
            campaign = load_campaign(
                manifest_path, results_path, allow_partial=True
            )

            summary = analyze_campaign(campaign, root / "analysis")

            candidate_evidence = next(
                row
                for row in _read_csv(root / "analysis" / "per_case.csv")
                if row["configuration"] == "candidate_openmp_off"
            )
            self.assertEqual(candidate_evidence["solver_response_linf"], "1e-07")
            self.assertEqual(candidate_evidence["correctness_pass"], "false")
            self.assertIn(
                "solver_response_linf",
                candidate_evidence["correctness_violations"],
            )
            self.assertFalse(summary["correctness"]["pass"])
            self.assertEqual(
                summary["correctness"]["tolerances"]["solver_response_linf"],
                5.0e-8,
            )

    def test_phase_solver_is_timed_when_only_analytic_target_is_invalid(self) -> None:
        """Catches excluding a valid classic endpoint using unit-circle evidence."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=3)
            invalid = manifest["cases"][-1]
            self.assertEqual(invalid["solver_route"], "phases")
            rows = []
            for configuration in manifest["configurations"]:
                for scope in manifest["scopes"]:
                    rows.append(
                        make_row(
                            manifest,
                            configuration,
                            invalid,
                            scope,
                            status=("ok" if scope == "solver" else "error"),
                            error_stage=(
                                None if scope == "solver" else "admission"
                            ),
                        )
                    )
            manifest_path, results_path = write_campaign(root, manifest, rows)
            campaign = load_campaign(
                manifest_path, results_path, allow_partial=True
            )

            summary = analyze_campaign(campaign, root / "analysis")

            solver_rows = [
                row
                for row in _read_csv(root / "analysis" / "per_case.csv")
                if row["case_id"] == invalid["case_id"]
                and row["scope"] == "solver"
            ]
            self.assertEqual(len(solver_rows), 7)
            self.assertTrue(
                all(row["expected_invalid"] == "false" for row in solver_rows)
            )
            self.assertTrue(
                all(row["correctness_pass"] == "true" for row in solver_rows)
            )
            solver_rollup = next(
                row
                for row in _read_csv(root / "analysis" / "aggregate.csv")
                if row["comparison_kind"] == "baseline"
                and row["configuration"] == "candidate_openmp_off"
                and row["group_level"] == "scope"
                and row["scope"] == "solver"
            )
            self.assertEqual(solver_rollup["case_count"], "1")
            self.assertEqual(solver_rollup["expected_invalid_count"], "0")
            self.assertEqual(summary["expected_invalid"]["analytic_cases"], 1)
            self.assertEqual(
                summary["expected_invalid"]["excluded_endpoint_rows"], 21
            )

    def test_summary_maps_each_observed_configuration_to_its_build_stamp(self) -> None:
        """Catches reports that cannot identify the executable behind each row."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            baseline_row = rows[0]
            candidate_row = rows[len(manifest["scopes"])]
            candidate_row["build_stamp_sha256"] = "c" * 64
            manifest_path, results_path = write_campaign(
                root, manifest, [candidate_row, baseline_row]
            )
            campaign = load_campaign(
                manifest_path, results_path, allow_partial=True
            )

            summary = analyze_campaign(campaign, root / "analysis")

            self.assertEqual(
                summary["build_stamps"],
                {
                    "baseline": "b" * 64,
                    "candidate_openmp_off": "c" * 64,
                },
            )
            persisted = json.loads(
                (root / "analysis" / "summary.json").read_text()
            )
            self.assertEqual(persisted["build_stamps"], summary["build_stamps"])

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
            self.assertEqual(summary["expected_invalid"]["analytic_cases"], 1)
            self.assertEqual(
                summary["expected_invalid"]["excluded_endpoint_rows"], 2
            )
            self.assertTrue(summary["comparability"]["same_host_build_method"])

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
            summary = json.loads((root / "first" / "summary.json").read_text())
            self.assertEqual(summary["bootstrap"]["iterations"], 20_000)
            self.assertEqual(summary["bootstrap"]["confidence"], 0.95)

    def test_bootstrap_interval_is_nondegenerate_and_stratified(self) -> None:
        """Catches one-replicate bootstrap or pooling across declared strata."""
        pooled_low, pooled_high = analysis._bootstrap_interval(
            {("inverse_only", "random", "Monomial"): [math.log(0.5), math.log(0.8)]},
            "unit-pooled",
        )
        self.assertAlmostEqual(pooled_low, 0.5)
        self.assertAlmostEqual(pooled_high, 0.8)
        self.assertLess(pooled_low, pooled_high)

        stratified_low, stratified_high = analysis._bootstrap_interval(
            {
                ("inverse_only", "random", "Monomial"): [math.log(0.5)],
                ("inverse_only", "filter", "Chebyshev"): [math.log(0.8)],
            },
            "unit-stratified",
        )
        expected = math.sqrt(0.4)
        self.assertAlmostEqual(stratified_low, expected)
        self.assertAlmostEqual(stratified_high, expected)

    def test_campaign_case_count_is_unique_across_scopes(self) -> None:
        """Catches campaign rollups labeling case-scope pairs as cases."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=3)
            baseline, candidate = manifest["configurations"][:2]
            rows = []
            for case in manifest["cases"][:2]:
                for scope in manifest["scopes"][:2]:
                    rows.extend(
                        (
                            make_row(
                                manifest, baseline, case, scope, samples=[100] * 5
                            ),
                            make_row(
                                manifest, candidate, case, scope, samples=[80] * 5
                            ),
                        )
                    )
            manifest_path, results_path = write_campaign(root, manifest, rows)
            campaign = load_campaign(manifest_path, results_path, allow_partial=True)
            output = root / "analysis"

            analyze_campaign(campaign, output)

            rollup = next(
                row
                for row in _read_csv(output / "aggregate.csv")
                if row["comparison_kind"] == "baseline"
                and row["configuration"] == "candidate_openmp_off"
                and row["group_level"] == "campaign"
            )
            self.assertEqual(rollup["case_count"], "2")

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

    def test_crossover_requires_every_higher_expected_valid_pair(self) -> None:
        """Catches a crossover inferred after dropping missing or failed evidence."""
        for missing in (False, True):
            with self.subTest(missing=missing), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                manifest, _ = make_fixture(root, case_count=4)
                one_thread = manifest["configurations"][2]
                two_threads = manifest["configurations"][3]
                rows = []
                ratios = (1.25, 0.75)
                for case, ratio in zip(manifest["cases"][:2], ratios):
                    rows.extend(
                        (
                            make_row(
                                manifest,
                                one_thread,
                                case,
                                "inverse_only",
                                samples=[100] * 5,
                            ),
                            make_row(
                                manifest,
                                two_threads,
                                case,
                                "inverse_only",
                                samples=[round(100 * ratio)] * 5,
                            ),
                        )
                    )
                highest = manifest["cases"][2]
                rows.append(
                    make_row(
                        manifest,
                        one_thread,
                        highest,
                        "inverse_only",
                        samples=[100] * 5,
                    )
                )
                if not missing:
                    rows.append(
                        make_row(
                            manifest,
                            two_threads,
                            highest,
                            "inverse_only",
                            status="error",
                            error_stage="inverse",
                        )
                    )
                manifest_path, results_path = write_campaign(root, manifest, rows)
                campaign = load_campaign(
                    manifest_path, results_path, allow_partial=True
                )

                summary = analyze_campaign(campaign, root / "analysis")

                crossover = next(
                    item
                    for item in summary["crossovers"]
                    if item["configuration"] == "candidate_openmp_2"
                    and item["scope"] == "inverse_only"
                )
                self.assertIsNone(crossover["degree"])
                self.assertFalse(crossover["complete_evidence"])
                self.assertIn("missing_or_non_ok", crossover["reason"])

    def test_status_and_metric_changes_are_reported(self) -> None:
        """Catches reports that expose timings but hide correctness changes."""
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
                "solver_response_linf": 4.0e-12,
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
            changed_metrics_row = make_row(
                manifest,
                threaded,
                case_a,
                "solver",
                samples=[60] * 5,
                metrics=changed_metrics,
            )
            rows = [
                make_row(manifest, baseline, case_a, "solver", samples=[100] * 5),
                changed_metrics_row,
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
            self.assertEqual(metric_change["route_changed"], "false")
            self.assertEqual(metric_change["metrics_changed"], "true")
            self.assertEqual(status_change["status_changed"], "true")
            self.assertEqual(summary["changes"]["metric_rows"], 1)
            self.assertEqual(summary["changes"]["status_rows"], 1)

    def test_correctness_evidence_applies_tolerances_and_status_drift(self) -> None:
        """Catches analysis that treats every schema-valid timing row as correct."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=2)
            baseline, candidate = manifest["configurations"][:2]
            case_a, case_b = manifest["cases"]
            over_tolerance = {
                "completion_error_l2": 2.0e-8,
                "inlft_error_l2": 2.0e-12,
                "inlft_error_linf": 3.0e-12,
                "gamma_count": case_a["degree"] + 1,
                "solver_response_linf": 4.0e-12,
            }
            over_tolerance_row = make_row(
                manifest,
                candidate,
                case_a,
                "solver",
                metrics=over_tolerance,
            )
            rows = [
                make_row(manifest, baseline, case_a, "solver"),
                over_tolerance_row,
                make_row(manifest, baseline, case_b, "solver"),
                make_row(
                    manifest,
                    candidate,
                    case_b,
                    "solver",
                    status="error",
                    error_stage="inverse",
                ),
            ]
            manifest_path, results_path = write_campaign(root, manifest, rows)
            campaign = load_campaign(manifest_path, results_path, allow_partial=True)
            output = root / "analysis"

            summary = analyze_campaign(campaign, output)

            per_case = _read_csv(output / "per_case.csv")
            first = next(
                row
                for row in per_case
                if row["configuration"] == "candidate_openmp_off"
                and row["case_id"] == case_a["case_id"]
            )
            second = next(
                row
                for row in per_case
                if row["configuration"] == "candidate_openmp_off"
                and row["case_id"] == case_b["case_id"]
            )
            self.assertEqual(first["correctness_pass"], "false")
            self.assertIn("completion_error_l2", first["correctness_violations"])
            self.assertNotIn("route_changed", first["correctness_violations"])
            self.assertEqual(second["correctness_pass"], "false")
            self.assertIn("status:error", second["correctness_violations"])
            self.assertIn("status_changed", second["correctness_violations"])
            self.assertFalse(summary["correctness"]["pass"])
            self.assertEqual(summary["correctness"]["failed_rows"], 2)
            self.assertEqual(
                summary["correctness"]["tolerances"],
                manifest["configurations"][0]["provenance"]["method"][
                    "tolerances"
                ],
            )
            self.assertTrue(summary["correctness"]["violations"])

    def test_expected_openmp_runtime_fields_do_not_count_as_route_drift(self) -> None:
        """Catches correctness comparisons that reject every threaded row."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            baseline = manifest["configurations"][0]
            threaded = manifest["configurations"][3]
            case = manifest["cases"][0]
            baseline_row = make_row(manifest, baseline, case, "solver")
            threaded_row = make_row(manifest, threaded, case, "solver")
            self.assertNotEqual(
                baseline_row["execution_route"]["openmp_available"],
                threaded_row["execution_route"]["openmp_available"],
            )
            self.assertNotEqual(
                baseline_row["execution_route"]["requested_threads"],
                threaded_row["execution_route"]["requested_threads"],
            )
            manifest_path, results_path = write_campaign(
                root, manifest, [baseline_row, threaded_row]
            )
            campaign = load_campaign(manifest_path, results_path, allow_partial=True)

            summary = analyze_campaign(campaign, root / "analysis")

            rows = _read_csv(root / "analysis" / "per_case.csv")
            candidate = next(
                row
                for row in rows
                if row["configuration"] == "candidate_openmp_2"
            )
            self.assertEqual(candidate["correctness_pass"], "true")
            self.assertEqual(candidate["correctness_violations"], "")
            self.assertTrue(summary["correctness"]["pass"])

    def test_analysis_writes_all_required_artifacts(self) -> None:
        """Catches a CLI refactor that silently drops a committed artifact."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path, results_path = write_campaign(root, manifest, rows)
            campaign = load_campaign(manifest_path, results_path, allow_partial=True)
            output = root / "analysis"

            summary = analyze_campaign(campaign, output)

            self.assertEqual(
                {path.name for path in output.iterdir()},
                {
                    "per_case.csv",
                    "aggregate.csv",
                    "route_changes.csv",
                    "summary.json",
                },
            )
            self.assertEqual(
                summary["source_commits"], manifest["source_commits"]
            )
            self.assertEqual(
                summary["openmp_runtime"], manifest["openmp_runtime"]
            )
            self.assertEqual(
                summary["dependency_provenance"],
                manifest["configurations"][0]["provenance"]["build"][
                    "dependency_provenance"
                ],
            )
            self.assertIn(
                "source commits", summary["comparability"]["invariants"]
            )
            self.assertIn(
                "OpenMP runtime", summary["comparability"]["invariants"]
            )
            self.assertIn(
                "dependency roots/files and compiler wrapper inputs",
                summary["comparability"]["invariants"],
            )

    def test_nonempty_output_directory_is_never_reused(self) -> None:
        """Catches reruns that mix new results with stale artifacts."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path, results_path = write_campaign(root, manifest, rows)
            campaign = load_campaign(manifest_path, results_path, allow_partial=True)
            output = root / "analysis"
            output.mkdir()
            sentinel = output / "sentinel.txt"
            sentinel.write_text("preserve me\n")

            with self.assertRaisesRegex(FileExistsError, "nonempty"):
                analyze_campaign(campaign, output)

            self.assertEqual(sentinel.read_text(), "preserve me\n")
            self.assertEqual(list(output.iterdir()), [sentinel])

    def test_failed_write_publishes_no_partial_directory(self) -> None:
        """Catches sequential output writes leaking a partial artifact set."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path, results_path = write_campaign(root, manifest, rows)
            campaign = load_campaign(manifest_path, results_path, allow_partial=True)
            output = root / "analysis"
            real_write_csv = analysis._write_csv
            calls = 0

            def fail_second_write(path, fields, records):
                nonlocal calls
                calls += 1
                if calls == 2:
                    raise OSError("simulated full disk")
                return real_write_csv(path, fields, records)

            with mock.patch.object(analysis, "_write_csv", fail_second_write):
                with self.assertRaisesRegex(OSError, "simulated full disk"):
                    analyze_campaign(campaign, output)

            self.assertFalse(output.exists())
            self.assertEqual(list(root.glob(".analysis.stage-*")), [])

    def test_cli_failure_leaves_no_output_and_success_is_atomic(self) -> None:
        """Catches CLI errors that retain stale or partial analysis outputs."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path, results_path = write_campaign(root, manifest, rows)
            index_path = write_compile_contract_index(root, manifest_path)
            script = Path(__file__).with_name("analyze_nlft_openmp_campaign.py")
            invalid_rows = [dict(rows[0], unknown_measurement=1)]
            invalid_path = root / "invalid.jsonl"
            invalid_path.write_text(
                "".join(json.dumps(row) + "\n" for row in invalid_rows)
            )
            failed_output = root / "failed-analysis"

            failed = subprocess.run(
                [
                    sys.executable,
                    str(script),
                    "--manifest",
                    str(manifest_path),
                    "--input",
                    str(invalid_path),
                    "--compile-contract-index",
                    str(index_path),
                    "--output-dir",
                    str(failed_output),
                    "--allow-partial",
                ],
                check=False,
                capture_output=True,
                text=True,
            )

            self.assertEqual(failed.returncode, 2)
            self.assertFalse(failed_output.exists())

            published = root / "published-analysis"
            campaign = load_campaign(
                manifest_path, results_path, allow_partial=True
            )
            analyze_campaign(campaign, published)
            self.assertEqual(
                {path.name for path in published.iterdir()},
                {
                    "per_case.csv",
                    "aggregate.csv",
                    "route_changes.csv",
                    "summary.json",
                },
            )
            self.assertEqual(list(root.glob(".published-analysis.stage-*")), [])


if __name__ == "__main__":
    unittest.main()
