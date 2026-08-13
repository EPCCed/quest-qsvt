from __future__ import annotations

import hashlib
import json
from pathlib import Path
import tempfile
import unittest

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


class ReferenceNormalizationTests(unittest.TestCase):
    def test_historical_rows_preserve_case_pipeline_data_without_claiming_parity(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            cpp = root / "cpp_results.jsonl"
            python = root / "python_results.jsonl"
            xml = root / "result.gcc.xml"
            output = root / "normalized.jsonl"
            _write_jsonl(cpp, "cpp")
            _write_jsonl(python, "python")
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
                qsvt_paper_commit="c" * 40,
                qsvt_paper_repository_dirty=True,
                qsvt_paper_input_files_dirty=False,
            )
            rows = [json.loads(line) for line in output.read_text().splitlines()]

            self.assertEqual(len(rows), 249)
            cpp_solver = rows[0]
            self.assertEqual(cpp_solver["reference_kind"], "case_pipeline")
            self.assertEqual(cpp_solver["comparison_class"], "historical_non_comparable")
            self.assertEqual(cpp_solver["campaign_scope"], "solver")
            self.assertEqual(cpp_solver["source"]["sha256"], hashlib.sha256(cpp.read_bytes()).hexdigest())
            self.assertEqual(cpp_solver["provenance"]["source_commit"], "c" * 40)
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
            cpp = root / "cpp.jsonl"
            python = root / "python.jsonl"
            xml = root / "result.xml"
            _write_jsonl(cpp, "cpp")
            _write_jsonl(python, "python")
            xml.write_text(
                '<Catch2TestRun><BenchmarkResults name="Order: 10" samples="2">'
                '<mean value="10" lowerBound="9" upperBound="11" ci="0.95"/>'
                "</BenchmarkResults></Catch2TestRun>\n"
            )
            first = root / "first.jsonl"
            second = root / "second.jsonl"

            normalize_references(cpp, python, xml, first)
            normalize_references(cpp, python, xml, second)

            self.assertEqual(first.read_bytes(), second.read_bytes())

    def test_incomplete_duplicate_or_mismatched_reference_matrix_is_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            cpp = root / "cpp.jsonl"
            python = root / "python.jsonl"
            xml = root / "result.xml"
            output = root / "normalized.jsonl"
            _write_jsonl(cpp, "cpp")
            _write_jsonl(python, "python")
            xml.write_text(
                '<Catch2TestRun><BenchmarkResults name="Order: 10" samples="2">'
                '<mean value="10" lowerBound="9" upperBound="11" ci="0.95"/>'
                "</BenchmarkResults></Catch2TestRun>\n"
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
                    with self.assertRaises(NormalizationError):
                        normalize_references(cpp, python, xml, output)
                    _write_jsonl(cpp, "cpp")
                    _write_jsonl(python, "python")

    def test_invalid_core_field_and_failed_write_preserve_existing_output(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            cpp = root / "cpp.jsonl"
            python = root / "python.jsonl"
            xml = root / "result.xml"
            output = root / "normalized.jsonl"
            _write_jsonl(cpp, "cpp")
            _write_jsonl(python, "python")
            rows = [json.loads(line) for line in cpp.read_text().splitlines()]
            rows[0]["duration_ns"] = None
            cpp.write_text("".join(json.dumps(row) + "\n" for row in rows))
            xml.write_text(
                '<Catch2TestRun><BenchmarkResults name="Order: 10" samples="2">'
                '<mean value="10" lowerBound="9" upperBound="11" ci="0.95"/>'
                "</BenchmarkResults></Catch2TestRun>\n"
            )
            output.write_text("existing\n")

            with self.assertRaises(NormalizationError):
                normalize_references(cpp, python, xml, output)

            self.assertEqual(output.read_text(), "existing\n")


if __name__ == "__main__":
    unittest.main()
