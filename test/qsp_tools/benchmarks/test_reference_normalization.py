from __future__ import annotations

import hashlib
import json
import math
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest import mock

import normalize_nlft_references as normalizer
from normalize_nlft_references import NormalizationError, normalize_references


def _write_jsonl(path: Path, language: str, case_count: int = 62) -> None:
    rows = [
        {
            "schema_version": "0.1.0",
            "language": language,
            "pipeline": pipeline,
            "case_id": f"case_{case_index:03d}",
            "status": "ok",
            "duration_ns": 100 if pipeline == "solver" else 200,
            "completion_error_l2": 1.0e-12,
            "inlft_error_l2": 2.0e-12,
            "inlft_error_linf": 3.0e-12,
            "gamma_count": 11,
            "message": "",
            "tool_versions": {"runtime": "fixture"},
            "timestamp_utc": "2026-03-02T17:20:08Z",
            "repeat": 3,
            "duration_samples_ns": [90, 100, 110],
        }
        for case_index in range(case_count)
        for pipeline in ("solver", "kernel")
    ]
    path.write_text("".join(json.dumps(row) + "\n" for row in rows))


def _git(repository: Path, *arguments: str) -> str:
    completed = subprocess.run(
        ["git", "-C", str(repository), *arguments],
        check=True,
        capture_output=True,
        text=True,
    )
    return completed.stdout.strip()


def _make_qsvt_snapshot(root: Path) -> tuple[Path, Path, Path, str]:
    repository = root / "qsvt-paper"
    repository.mkdir()
    cpp = repository / "cpp_results.jsonl"
    python = repository / "python_results.jsonl"
    _write_jsonl(cpp, "cpp")
    _write_jsonl(python, "python")
    _git(repository, "init", "--quiet")
    _git(repository, "config", "user.name", "Normalizer Test")
    _git(repository, "config", "user.email", "normalizer@example.invalid")
    _git(repository, "add", cpp.name, python.name)
    _git(
        repository,
        "commit",
        "--quiet",
        "--no-gpg-sign",
        "-m",
        "reference snapshot",
    )
    return repository, cpp, python, _git(repository, "rev-parse", "HEAD")


def _commit_inputs(repository: Path, message: str) -> str:
    _git(repository, "add", "--all")
    _git(
        repository,
        "commit",
        "--quiet",
        "--no-gpg-sign",
        "-m",
        message,
    )
    return _git(repository, "rev-parse", "HEAD")


def _write_trend(
    path: Path,
    rows: list[tuple[int, int, str, str, str, str]],
) -> None:
    benchmarks = "".join(
        (
            f'<BenchmarkResults name="Order: {order}" samples="{samples}">'
            f'<mean value="{mean}" lowerBound="{lower}" upperBound="{upper}" '
            f'ci="{confidence}"/>'
            "</BenchmarkResults>"
        )
        for order, samples, mean, lower, upper, confidence in rows
    )
    path.write_text(
        '<Catch2TestRun><TestCase name="Benchmark: Inverse Transformation">'
        f"{benchmarks}</TestCase></Catch2TestRun>\n"
    )


def _write_trend_xml(path: Path, benchmarks: list[tuple[str, int, str]]) -> None:
    path.write_text(
        '<Catch2TestRun><TestCase name="Benchmark: Inverse Transformation">'
        + "".join(
            f'<BenchmarkResults name="{name}" samples="{samples}">{mean}'
            "</BenchmarkResults>"
            for name, samples, mean in benchmarks
        )
        + "</TestCase></Catch2TestRun>\n"
    )


VALID_MEAN = '<mean value="10" lowerBound="9" upperBound="11" ci="0.95"/>'

_REPOSITORY_ROOT = Path(__file__).resolve().parents[3]
_HISTORICAL_XML = _REPOSITORY_ROOT / "plan" / "result.gcc.xml"
_NORMALIZED_REFERENCES = (
    Path(__file__).with_name("references") / "nlft_historical_references.jsonl"
)
_HISTORICAL_XML_BYTES = 7_517
_HISTORICAL_XML_SHA256 = (
    "51714dfc947b1c15839a5e0ac2122c89a51f06b03935a48fb74726d3bbfc440c"
)
_NORMALIZED_BYTES = 234_145
_NORMALIZED_SHA256 = (
    "e020f203bd7417f5ea04a280a598bd53f52b768c0ae285f76767ecea945cd3f4"
)


def _identity(path: Path) -> tuple[int, str]:
    content = path.read_bytes()
    return len(content), hashlib.sha256(content).hexdigest()


class ReferenceNormalizationTests(unittest.TestCase):
    def setUp(self) -> None:
        self.assertEqual(
            _identity(_HISTORICAL_XML),
            (_HISTORICAL_XML_BYTES, _HISTORICAL_XML_SHA256),
        )
        self.assertEqual(
            _identity(_NORMALIZED_REFERENCES),
            (_NORMALIZED_BYTES, _NORMALIZED_SHA256),
        )

    def tearDown(self) -> None:
        self.assertEqual(
            _identity(_HISTORICAL_XML),
            (_HISTORICAL_XML_BYTES, _HISTORICAL_XML_SHA256),
        )
        self.assertEqual(
            _identity(_NORMALIZED_REFERENCES),
            (_NORMALIZED_BYTES, _NORMALIZED_SHA256),
        )

    def test_repository_snapshot_is_verified_and_dirty_state_is_derived(self) -> None:
        """Catches provenance copied from caller assertions instead of Git."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            repository, cpp, python, commit = _make_qsvt_snapshot(root)
            (repository / "untracked-corpus.bin").write_bytes(b"read only input\n")
            xml = root / "result.xml"
            _write_trend(xml, [(10, 2, "10", "9", "11", "0.95")])
            output = root / "normalized.jsonl"

            normalize_references(
                cpp,
                python,
                xml,
                output,
                qsvt_paper_repository=repository / ".git" / "..",
                qsvt_paper_commit=commit,
            )

            first = json.loads(output.read_text().splitlines()[0])
            self.assertEqual(first["provenance"]["source_commit"], commit)
            self.assertTrue(first["provenance"]["repository_dirty"])
            self.assertFalse(first["provenance"]["input_files_dirty"])

    def test_commit_must_be_full_lowercase_and_equal_repository_head(self) -> None:
        """Catches abbreviated, malformed, or stale snapshot identities."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            repository, cpp, python, commit = _make_qsvt_snapshot(root)
            xml = root / "result.xml"
            _write_trend(xml, [(10, 2, "10", "9", "11", "0.95")])
            output = root / "normalized.jsonl"
            invalid_commits = (
                commit[:12],
                commit.upper(),
                "g" * 40,
                ("0" if commit[0] != "0" else "1") + commit[1:],
            )

            for supplied in invalid_commits:
                with self.subTest(commit=supplied):
                    with self.assertRaisesRegex(
                        NormalizationError, "commit|HEAD"
                    ):
                        normalize_references(
                            cpp,
                            python,
                            xml,
                            output,
                            qsvt_paper_repository=repository,
                            qsvt_paper_commit=supplied,
                        )

    def test_reference_inputs_must_be_tracked_and_match_the_snapshot(self) -> None:
        """Catches normalized rows from edited or repository-external inputs."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            repository, cpp, python, commit = _make_qsvt_snapshot(root)
            xml = root / "result.xml"
            _write_trend(xml, [(10, 2, "10", "9", "11", "0.95")])
            output = root / "normalized.jsonl"
            cpp.write_text(cpp.read_text() + "\n")

            with self.assertRaisesRegex(NormalizationError, "input files.*dirty"):
                normalize_references(
                    cpp,
                    python,
                    xml,
                    output,
                    qsvt_paper_repository=repository,
                    qsvt_paper_commit=commit,
                )

            _git(repository, "restore", cpp.name)
            external = root / "external.jsonl"
            external.write_bytes(cpp.read_bytes())
            with self.assertRaisesRegex(NormalizationError, "inside.*repository"):
                normalize_references(
                    external,
                    python,
                    xml,
                    output,
                    qsvt_paper_repository=repository,
                    qsvt_paper_commit=commit,
                )

    def test_trend_rows_reject_duplicate_orders_and_invalid_measurements(self) -> None:
        """Catches unusable or internally contradictory degree-trend context."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            repository, cpp, python, commit = _make_qsvt_snapshot(root)
            xml = root / "result.xml"
            output = root / "normalized.jsonl"
            invalid_trends = {
                "duplicate order": [
                    (10, 2, "10", "9", "11", "0.95"),
                    (10, 2, "12", "11", "13", "0.95"),
                ],
                "nonpositive order": [(0, 2, "10", "9", "11", "0.95")],
                "nonpositive samples": [(10, 0, "10", "9", "11", "0.95")],
                "zero timing": [(10, 2, "0", "0", "1", "0.95")],
                "nonfinite timing": [(10, 2, "nan", "9", "11", "0.95")],
                "inconsistent bounds": [(10, 2, "10", "11", "12", "0.95")],
                "invalid confidence": [(10, 2, "10", "9", "11", "1.5")],
            }

            for label, trend in invalid_trends.items():
                with self.subTest(label=label):
                    _write_trend(xml, trend)
                    with self.assertRaises(NormalizationError):
                        normalize_references(
                            cpp,
                            python,
                            xml,
                            output,
                            qsvt_paper_repository=repository,
                            qsvt_paper_commit=commit,
                        )

    def test_publication_failure_preserves_output_and_removes_staging_file(self) -> None:
        """Catches failed atomic replacement leaking partial reference data."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            repository, cpp, python, commit = _make_qsvt_snapshot(root)
            xml = root / "result.xml"
            _write_trend(xml, [(10, 2, "10", "9", "11", "0.95")])
            output = root / "normalized.jsonl"
            output.write_bytes(b"existing exact bytes\n")

            with mock.patch.object(
                normalizer.os, "replace", side_effect=OSError("full disk")
            ):
                with self.assertRaisesRegex(NormalizationError, "cannot publish"):
                    normalize_references(
                        cpp,
                        python,
                        xml,
                        output,
                        qsvt_paper_repository=repository,
                        qsvt_paper_commit=commit,
                    )

            self.assertEqual(output.read_bytes(), b"existing exact bytes\n")
            self.assertEqual(list(root.glob(".normalized.jsonl.*.tmp")), [])

    def test_historical_rows_preserve_case_pipeline_data_without_claiming_parity(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            repository, cpp, python, commit = _make_qsvt_snapshot(root)
            xml = root / "result.gcc.xml"
            output = root / "normalized.jsonl"
            (repository / "unrelated.txt").write_text("dirty repository\n")
            xml.write_text(
                """<?xml version="1.0"?>
<Catch2TestRun>
  <TestCase name="Benchmark: Inverse Transformation">
    <BenchmarkResults name="Order: 5" samples="100">
      <mean value="35521.8" lowerBound="34968.7" upperBound="36782.8" ci="0.95"/>
    </BenchmarkResults>
  </TestCase>
</Catch2TestRun>
"""
            )

            normalize_references(
                cpp,
                python,
                xml,
                output,
                qsvt_paper_repository=repository,
                qsvt_paper_commit=commit,
            )
            rows = [json.loads(line) for line in output.read_text().splitlines()]

            self.assertEqual(len(rows), 249)
            cpp_solver = rows[0]
            self.assertEqual(cpp_solver["reference_kind"], "case_pipeline")
            self.assertEqual(cpp_solver["comparison_class"], "historical_non_comparable")
            self.assertEqual(cpp_solver["campaign_scope"], "solver")
            self.assertEqual(cpp_solver["source"]["sha256"], hashlib.sha256(cpp.read_bytes()).hexdigest())
            self.assertEqual(cpp_solver["provenance"]["source_commit"], commit)
            self.assertTrue(cpp_solver["provenance"]["repository_dirty"])
            self.assertFalse(cpp_solver["provenance"]["input_files_dirty"])
            self.assertIsNone(cpp_solver["provenance"]["host"])
            cpp_kernel = rows[1]
            self.assertIsNone(cpp_kernel["campaign_scope"])
            self.assertEqual(rows[124]["language"], "python")

            trend = rows[-1]
            self.assertEqual(trend["reference_kind"], "inverse_only_degree_trend")
            self.assertEqual(trend["comparison_class"], "trend_only_non_comparable")
            self.assertEqual(trend["campaign_scope"], "inverse_only")
            self.assertEqual(trend["order"], 5)
            self.assertEqual(trend["mean_ns"], 35521.8)
            self.assertEqual(trend["samples"], 100)
            self.assertIsNone(trend["provenance"]["compiler_flags"])

    def test_normalization_is_exact_byte_deterministic(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            repository, cpp, python, commit = _make_qsvt_snapshot(root)
            xml = root / "result.xml"
            xml.write_text(
                '<Catch2TestRun><TestCase name="Benchmark: Inverse Transformation">'
                '<BenchmarkResults name="Order: 10" samples="2">'
                '<mean value="10" lowerBound="9" upperBound="11" ci="0.95"/>'
                "</BenchmarkResults></TestCase></Catch2TestRun>\n"
            )
            first = root / "first.jsonl"
            second = root / "second.jsonl"

            normalize_references(
                cpp,
                python,
                xml,
                first,
                qsvt_paper_repository=repository,
                qsvt_paper_commit=commit,
            )
            normalize_references(
                cpp,
                python,
                xml,
                second,
                qsvt_paper_repository=repository,
                qsvt_paper_commit=commit,
            )

            self.assertEqual(first.read_bytes(), second.read_bytes())

    def test_incomplete_duplicate_or_mismatched_reference_matrix_is_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            repository, cpp, python, commit = _make_qsvt_snapshot(root)
            xml = root / "result.xml"
            output = root / "normalized.jsonl"
            xml.write_text(
                '<Catch2TestRun><TestCase name="Benchmark: Inverse Transformation">'
                '<BenchmarkResults name="Order: 10" samples="2">'
                '<mean value="10" lowerBound="9" upperBound="11" ci="0.95"/>'
                "</BenchmarkResults></TestCase></Catch2TestRun>\n"
            )
            original_cpp = cpp.read_text().splitlines()
            original_python = python.read_text().splitlines()
            mutations = {
                "incomplete": original_cpp[:-1],
                "duplicate": [*original_cpp[:-1], original_cpp[0]],
                "mismatched cases": [
                    json.dumps(
                        {
                            **json.loads(original_python[0]),
                            "case_id": "different_case",
                        }
                    ),
                    *original_python[1:],
                ],
            }
            for label, lines in mutations.items():
                with self.subTest(label=label):
                    target = cpp if label != "mismatched cases" else python
                    target.write_text("\n".join(lines) + "\n")
                    commit = _commit_inputs(repository, f"{label} mutation")
                    with self.assertRaises(NormalizationError):
                        normalize_references(
                            cpp,
                            python,
                            xml,
                            output,
                            qsvt_paper_repository=repository,
                            qsvt_paper_commit=commit,
                        )
                    _write_jsonl(cpp, "cpp")
                    _write_jsonl(python, "python")
                    commit = _commit_inputs(repository, f"restore after {label}")

    def test_invalid_core_field_and_failed_write_preserve_existing_output(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            repository, cpp, python, _ = _make_qsvt_snapshot(root)
            xml = root / "result.xml"
            output = root / "normalized.jsonl"
            rows = [json.loads(line) for line in cpp.read_text().splitlines()]
            rows[0]["duration_ns"] = None
            cpp.write_text("".join(json.dumps(row) + "\n" for row in rows))
            commit = _commit_inputs(repository, "invalid duration")
            xml.write_text(
                '<Catch2TestRun><TestCase name="Benchmark: Inverse Transformation">'
                '<BenchmarkResults name="Order: 10" samples="2">'
                '<mean value="10" lowerBound="9" upperBound="11" ci="0.95"/>'
                "</BenchmarkResults></TestCase></Catch2TestRun>\n"
            )
            output.write_text("existing\n")

            with self.assertRaises(NormalizationError):
                normalize_references(
                    cpp,
                    python,
                    xml,
                    output,
                    qsvt_paper_repository=repository,
                    qsvt_paper_commit=commit,
                )

            self.assertEqual(output.read_text(), "existing\n")

    def test_normalization_rejects_noncanonical_source_commit(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            repository, cpp, python, _ = _make_qsvt_snapshot(root)
            xml = root / "result.xml"
            output = root / "normalized.jsonl"
            _write_trend_xml(xml, [("Order: 10", 2, VALID_MEAN)])

            for commit in ("not-a-commit", "A" * 40, "a" * 39, "a" * 65):
                with self.subTest(commit=commit):
                    with self.assertRaises(NormalizationError):
                        normalize_references(
                            cpp,
                            python,
                            xml,
                            output,
                            qsvt_paper_repository=repository,
                            qsvt_paper_commit=commit,
                        )

    def test_normalization_rejects_nonpositive_json_timing_samples(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            repository, cpp, python, _ = _make_qsvt_snapshot(root)
            xml = root / "result.xml"
            output = root / "normalized.jsonl"
            _write_trend_xml(xml, [("Order: 10", 2, VALID_MEAN)])
            original = [json.loads(line) for line in cpp.read_text().splitlines()]

            for sample in (0, -1):
                with self.subTest(sample=sample):
                    rows = [dict(row) for row in original]
                    rows[0]["duration_samples_ns"] = [sample, 100, 110]
                    cpp.write_text("".join(json.dumps(row) + "\n" for row in rows))
                    commit = _commit_inputs(repository, f"sample {sample}")
                    with self.assertRaises(NormalizationError):
                        normalize_references(
                            cpp,
                            python,
                            xml,
                            output,
                            qsvt_paper_repository=repository,
                            qsvt_paper_commit=commit,
                        )

    def test_normalization_rejects_nonfinite_json_metrics(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            repository, cpp, python, _ = _make_qsvt_snapshot(root)
            xml = root / "result.xml"
            output = root / "normalized.jsonl"
            _write_trend_xml(xml, [("Order: 10", 2, VALID_MEAN)])
            original = [json.loads(line) for line in cpp.read_text().splitlines()]

            for metric in (float("nan"), float("inf"), float("-inf")):
                with self.subTest(metric=metric):
                    rows = [dict(row) for row in original]
                    rows[0]["completion_error_l2"] = metric
                    cpp.write_text("".join(json.dumps(row) + "\n" for row in rows))
                    commit = _commit_inputs(repository, f"metric {metric}")
                    with self.assertRaises(NormalizationError):
                        normalize_references(
                            cpp,
                            python,
                            xml,
                            output,
                            qsvt_paper_repository=repository,
                            qsvt_paper_commit=commit,
                        )

    def test_normalization_rejects_invalid_or_duplicate_xml_trends(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            repository, cpp, python, commit = _make_qsvt_snapshot(root)
            xml = root / "result.xml"
            output = root / "normalized.jsonl"

            invalid_inputs = {
                "empty": [],
                "duplicate order": [
                    ("Order: 10", 2, VALID_MEAN),
                    ("Order: 10", 2, VALID_MEAN),
                ],
                "zero order": [("Order: 0", 2, VALID_MEAN)],
                "negative order": [("Order: -1", 2, VALID_MEAN)],
                "zero samples": [("Order: 10", 0, VALID_MEAN)],
                "negative samples": [("Order: 10", -1, VALID_MEAN)],
                "nan mean": [
                    ("Order: 10", 2, '<mean value="nan" lowerBound="9" upperBound="11" ci="0.95"/>')
                ],
                "infinite lower bound": [
                    ("Order: 10", 2, '<mean value="10" lowerBound="inf" upperBound="11" ci="0.95"/>')
                ],
                "reversed bounds": [
                    ("Order: 10", 2, '<mean value="10" lowerBound="11" upperBound="9" ci="0.95"/>')
                ],
                "mean outside bounds": [
                    ("Order: 10", 2, '<mean value="12" lowerBound="9" upperBound="11" ci="0.95"/>')
                ],
                "zero confidence": [
                    ("Order: 10", 2, '<mean value="10" lowerBound="9" upperBound="11" ci="0"/>')
                ],
                "unit confidence": [
                    ("Order: 10", 2, '<mean value="10" lowerBound="9" upperBound="11" ci="1"/>')
                ],
                "infinite confidence": [
                    ("Order: 10", 2, '<mean value="10" lowerBound="9" upperBound="11" ci="inf"/>')
                ],
            }
            for label, benchmarks in invalid_inputs.items():
                with self.subTest(label=label):
                    _write_trend_xml(xml, benchmarks)
                    with self.assertRaises(NormalizationError):
                        normalize_references(
                            cpp,
                            python,
                            xml,
                            output,
                            qsvt_paper_repository=repository,
                            qsvt_paper_commit=commit,
                        )

    def test_committed_historical_view_is_closed_descriptive_and_non_comparable(
        self,
    ) -> None:
        trends = normalizer.parse_historical_trends(
            _HISTORICAL_XML,
            expected_bytes=_HISTORICAL_XML_BYTES,
            expected_sha256=_HISTORICAL_XML_SHA256,
        )
        self.assertEqual(len(trends), 14)
        self.assertEqual(trends[0]["test_name"], "Benchmark: Inverse Transformation")
        self.assertEqual(trends[0]["benchmark_name"], "Order: 5")
        self.assertEqual(trends[0]["parser_version"], normalizer.PARSER_VERSION)
        self.assertEqual(trends[0]["benchmark"]["resamples"], 100_000)
        self.assertIn("standard_deviation", trends[0])
        self.assertIn("outliers", trends[0])

        references = normalizer.load_historical_references(
            _NORMALIZED_REFERENCES,
            expected_bytes=_NORMALIZED_BYTES,
            expected_sha256=_NORMALIZED_SHA256,
            trend_xml=_HISTORICAL_XML,
            trend_expected_bytes=_HISTORICAL_XML_BYTES,
            trend_expected_sha256=_HISTORICAL_XML_SHA256,
        )
        records = references["records"]
        self.assertEqual(references["record_kind"], "historical_reference_set")
        self.assertEqual(references["artifact"]["source_kind"], "normalized_jsonl")
        self.assertEqual(len(records), 262)
        self.assertEqual(
            sum(row["reference_kind"] == "case_pipeline" for row in records), 248
        )
        self.assertEqual(
            sum(
                row["reference_kind"] == "inverse_only_degree_trend"
                for row in records
            ),
            14,
        )
        self.assertEqual(
            {row["comparison_class"] for row in records},
            {"historical_non_comparable", "trend_only_non_comparable"},
        )
        expected_case_unavailable = [
            "build_id",
            "build_stamp_sha256",
            "corpus",
            "correctness.completion_error_l2",
            "correctness.forward_error_linf",
            "correctness.gamma_count",
            "correctness.inlft_error_l2",
            "correctness.inlft_error_linf",
            "correctness.solver_response_linf",
            "degree",
            "error_code",
            "error_stage",
            "executor",
            "family",
            "implementation_id",
            "mad_ns",
            "median_ns",
            "mode",
            "provenance_sha256",
            "resource_policy",
            "run_id",
            "sample_count",
            "scope",
            "scope_contract_id",
            "source_basis",
            "task_policy",
            "timed_input_sha256",
            "warmup_count",
        ]
        expected_trend_unavailable = [
            "build_id",
            "build_stamp_sha256",
            "case_id",
            "corpus",
            "correctness.completion_error_l2",
            "correctness.forward_error_linf",
            "correctness.gamma_count",
            "correctness.inlft_error_l2",
            "correctness.inlft_error_linf",
            "correctness.solver_response_linf",
            "degree",
            "duration_ns",
            "duration_samples_ns",
            "error_code",
            "error_stage",
            "executor",
            "family",
            "implementation_id",
            "mad_ns",
            "median_ns",
            "mode",
            "provenance_sha256",
            "resource_policy",
            "run_id",
            "sample_count",
            "scope",
            "scope_contract_id",
            "source_basis",
            "status",
            "task_policy",
            "timed_input_sha256",
            "timestamp_utc",
            "warmup_count",
        ]
        case_records = [
            row for row in records if row["reference_kind"] == "case_pipeline"
        ]
        trend_records = [
            row
            for row in records
            if row["reference_kind"] == "inverse_only_degree_trend"
        ]
        self.assertTrue(
            all(
                row["unavailable_evidence"] == expected_case_unavailable
                for row in case_records
            )
        )
        self.assertTrue(
            all(
                row["unavailable_evidence"] == expected_trend_unavailable
                for row in trend_records
            )
        )

        report = normalizer.render_historical_trend_report(references)
        self.assertEqual(
            report["comparison_class"], "trend_only_non_comparable"
        )
        self.assertIn("not comparable", report["label"])
        self.assertEqual(
            json.dumps(report, sort_keys=True, separators=(",", ":")),
            json.dumps(
                normalizer.render_historical_trend_report(references),
                sort_keys=True,
                separators=(",", ":"),
            ),
        )

        def keys(value: object) -> set[str]:
            if isinstance(value, dict):
                nested = (keys(item) for item in value.values())
                return set(value) | set().union(*nested)
            if isinstance(value, list):
                return set().union(*(keys(item) for item in value))
            return set()

        forbidden = {
            "ratio",
            "speedup",
            "bootstrap",
            "ci",
            "gate",
            "verdict",
            "pass",
            "fail",
            "regression",
        }
        self.assertTrue(keys(report).isdisjoint(forbidden))

    def test_xml_boundary_rejects_structure_names_and_source_drift(self) -> None:
        valid = (
            '<Catch2TestRun><TestCase name="Benchmark: Inverse Transformation">'
            '<BenchmarkResults name="Order: 10" samples="2">'
            f"{VALID_MEAN}</BenchmarkResults></TestCase></Catch2TestRun>\n"
        )
        invalid = {
            "root": valid.replace("Catch2TestRun", "testsuite"),
            "root sibling": valid.replace(
                "</Catch2TestRun>", "<Unknown/></Catch2TestRun>"
            ),
            "test sibling": valid.replace(
                "</TestCase>", "<Unknown/></TestCase>"
            ),
            "benchmark name": valid.replace("Order: 10", "Order: 7"),
            "duplicate test": valid.replace(
                "</Catch2TestRun>",
                '<TestCase name="Benchmark: Inverse Transformation"/>'
                "</Catch2TestRun>",
            ),
            "missing samples": valid.replace(' samples="2"', ""),
            "duplicate mean": valid.replace(VALID_MEAN, VALID_MEAN + VALID_MEAN),
        }
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "trend.xml"
            for label, content in invalid.items():
                with self.subTest(label=label):
                    path.write_text(content)
                    observed = _identity(path)
                    with self.assertRaises(NormalizationError):
                        normalizer.parse_historical_trends(
                            path,
                            expected_bytes=observed[0],
                            expected_sha256=observed[1],
                        )

            path.write_text(valid)
            observed = _identity(path)
            with self.assertRaisesRegex(NormalizationError, "hash"):
                normalizer.parse_historical_trends(
                    path,
                    expected_bytes=observed[0],
                    expected_sha256="0" * 64,
                )

            with self.assertRaises(NormalizationError):
                normalizer.parse_historical_trends(
                    path,
                    expected_bytes=observed[0],
                    expected_sha256=observed[1],
                )

    def test_attested_xml_authority_has_exact_closed_topology(self) -> None:
        original = _HISTORICAL_XML.read_text()
        mean = (
            '<mean value="35521.8" lowerBound="34968.7" '
            'upperBound="36782.8" ci="0.95"/>'
        )
        root_summary = (
            '<OverallResults successes="0" failures="0" '
            'expectedFailures="0" skips="0"/>'
        )
        case_summary = '<OverallResult success="true" skips="0"/>'
        final_benchmark_start = original.index(
            '    <BenchmarkResults name="Order: 100000"'
        )
        final_benchmark_end = original.index(
            "    </BenchmarkResults>", final_benchmark_start
        ) + len("    </BenchmarkResults>\n")
        test_case_start = original.index("  <TestCase ")
        test_case_end = original.index("  </TestCase>", test_case_start) + len(
            "  </TestCase>"
        )
        test_case = original[test_case_start:test_case_end]
        mutations = {
            "wrong root": original.replace("Catch2TestRun", "testsuite"),
            "unknown root sibling": original.replace(
                "</Catch2TestRun>", "  <Unknown/>\n</Catch2TestRun>", 1
            ),
            "unknown test sibling": original.replace(
                "  </TestCase>", "    <Unknown/>\n  </TestCase>", 1
            ),
            "unknown benchmark name": original.replace(
                "Order: 5", "Order: 7", 1
            ),
            "missing samples": original.replace(' samples="100"', "", 1),
            "duplicate mean": original.replace(mean, mean + "\n      " + mean, 1),
            "duplicate test case": original.replace(
                test_case, test_case + "\n" + test_case, 1
            ),
            "nested mean": original.replace(
                mean,
                mean.removesuffix("/>") + "><Unknown/></mean>",
                1,
            ),
            "nested root summary": original.replace(
                root_summary,
                root_summary.removesuffix("/>")
                + "><Unknown/></OverallResults>",
                1,
            ),
            "duplicate root summary": original.replace(
                root_summary,
                root_summary + "\n  " + root_summary,
                1,
            ),
            "duplicate case summary": original.replace(
                case_summary,
                case_summary + "\n    " + case_summary,
                1,
            ),
            "missing root summary": original.replace(
                "  " + root_summary + "\n",
                "",
                1,
            ),
            "incomplete order set": (
                original[:final_benchmark_start]
                + original[final_benchmark_end:]
            ),
        }
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "result.gcc.xml"
            for label, content in mutations.items():
                with self.subTest(label=label):
                    path.write_text(content)
                    observed = _identity(path)
                    with self.assertRaises(NormalizationError):
                        normalizer.parse_historical_trends(
                            path,
                            expected_bytes=observed[0],
                            expected_sha256=observed[1],
                        )

    def test_attested_payload_is_parsed_without_reopening_its_path(self) -> None:
        with mock.patch.object(
            normalizer.ET,
            "parse",
            side_effect=AssertionError("unattested XML reopen"),
        ):
            trends = normalizer.parse_historical_trends(
                _HISTORICAL_XML,
                expected_bytes=_HISTORICAL_XML_BYTES,
                expected_sha256=_HISTORICAL_XML_SHA256,
            )
        self.assertEqual(len(trends), 14)

        with mock.patch.object(
            Path,
            "read_text",
            side_effect=AssertionError("unattested JSONL reopen"),
        ):
            references = normalizer.load_historical_references(
                _NORMALIZED_REFERENCES,
                expected_bytes=_NORMALIZED_BYTES,
                expected_sha256=_NORMALIZED_SHA256,
                trend_xml=_HISTORICAL_XML,
                trend_expected_bytes=_HISTORICAL_XML_BYTES,
                trend_expected_sha256=_HISTORICAL_XML_SHA256,
            )
        self.assertEqual(len(references["records"]), 262)

    def test_normalized_loader_rejects_unknown_duplicate_and_crossed_rows(self) -> None:
        original_lines = _NORMALIZED_REFERENCES.read_text().splitlines()
        mutations = {
            "unknown keys": [
                json.dumps({**json.loads(original_lines[0]), "unknown": True}),
                *original_lines[1:],
            ],
            "duplicate keys": [
                original_lines[0].replace(
                    '"campaign_scope":',
                    '"campaign_scope":"solver","campaign_scope":',
                    1,
                ),
                *original_lines[1:],
            ],
            "classification": [
                json.dumps(
                    {
                        **json.loads(original_lines[0]),
                        "comparison_class": "trend_only_non_comparable",
                    }
                ),
                *original_lines[1:],
            ],
            "matrix": [
                json.dumps(
                    {
                        **json.loads(original_lines[0]),
                        "case_id": "cpp-only-case",
                    }
                ),
                *original_lines[1:],
            ],
            "non-JSON numeric": [
                json.dumps(
                    {
                        **json.loads(original_lines[0]),
                        "provenance": {
                            **json.loads(original_lines[0])["provenance"],
                            "tool_versions": {"poison": math.nan},
                        },
                    }
                ),
                *original_lines[1:],
            ],
        }
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "historical.jsonl"
            for label, lines in mutations.items():
                with self.subTest(label=label):
                    path.write_text("\n".join(lines) + "\n")
                    observed = _identity(path)
                    with self.assertRaisesRegex(NormalizationError, label):
                        normalizer.load_historical_references(
                            path,
                            expected_bytes=observed[0],
                            expected_sha256=observed[1],
                            trend_xml=_HISTORICAL_XML,
                            trend_expected_bytes=_HISTORICAL_XML_BYTES,
                            trend_expected_sha256=_HISTORICAL_XML_SHA256,
                        )

    def test_source_jsonl_rejects_unknown_and_duplicate_keys(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            repository, cpp, python, _ = _make_qsvt_snapshot(root)
            xml = root / "result.xml"
            output = root / "normalized.jsonl"
            _write_trend(xml, [(10, 2, "10", "9", "11", "0.95")])
            original = cpp.read_text().splitlines()
            mutations = {
                "unknown keys": json.dumps(
                    {**json.loads(original[0]), "unknown": True}
                ),
                "duplicate keys": original[0].replace(
                    '"schema_version":',
                    '"schema_version":"0.1.0","schema_version":',
                    1,
                ),
                "non-JSON numeric": json.dumps(
                    {
                        **json.loads(original[0]),
                        "tool_versions": {"poison": math.inf},
                    }
                ),
            }
            for label, first in mutations.items():
                with self.subTest(label=label):
                    cpp.write_text("\n".join([first, *original[1:]]) + "\n")
                    commit = _commit_inputs(repository, label)
                    with self.assertRaisesRegex(NormalizationError, label):
                        normalize_references(
                            cpp,
                            python,
                            xml,
                            output,
                            qsvt_paper_repository=repository,
                            qsvt_paper_commit=commit,
                        )
                    cpp.write_text("\n".join(original) + "\n")
                    _commit_inputs(repository, f"restore {label}")


if __name__ == "__main__":
    unittest.main()
