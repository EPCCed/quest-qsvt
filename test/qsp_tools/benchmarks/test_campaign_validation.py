from __future__ import annotations

import copy
import tempfile
import unittest
from pathlib import Path

from campaign_test_fixtures import make_fixture, write_campaign
from campaign_validation import ValidationError, load_campaign


class CampaignValidationTests(unittest.TestCase):
    def test_complete_62_case_campaign_has_expected_cardinality(self) -> None:
        """Catches validators that silently accept a truncated full campaign."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=62)
            manifest_path, results_path = write_campaign(root, manifest, rows)

            campaign = load_campaign(manifest_path, results_path)

            self.assertEqual(len(campaign.rows), 62 * 4 * 7)

    def test_unknown_row_key_is_rejected(self) -> None:
        """Catches schema drift that an open-ended object validator would miss."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            rows[0]["unreviewed_measurement"] = 17
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            with self.assertRaisesRegex(ValidationError, "unknown keys"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_duplicate_measurement_key_is_rejected(self) -> None:
        """Catches duplicate rows that would otherwise bias paired aggregates."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path, results_path = write_campaign(root, manifest, [rows[0], rows[0]])

            with self.assertRaisesRegex(ValidationError, "duplicate row"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_missing_measurement_is_rejected_by_default(self) -> None:
        """Catches accidental analysis of an incomplete campaign."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path, results_path = write_campaign(root, manifest, rows[:-1])

            with self.assertRaisesRegex(ValidationError, "missing 1 expected rows"):
                load_campaign(manifest_path, results_path)

    def test_allow_partial_must_be_explicit(self) -> None:
        """Catches an allow-partial path that still demands full cardinality."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            campaign = load_campaign(manifest_path, results_path, allow_partial=True)

            self.assertEqual(len(campaign.rows), 1)

    def test_corpus_hash_mismatch_is_rejected(self) -> None:
        """Catches provenance checks that validate only hash syntax."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest["corpus"]["sha256"] = "0" * 64
            for row in rows:
                row["corpus"] = copy.deepcopy(manifest["corpus"])
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            with self.assertRaisesRegex(ValidationError, "corpus sha256"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_provenance_hash_must_match_the_manifest_configuration(self) -> None:
        """Catches rows detached from the recorded build provenance."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            rows[0]["provenance_sha256"] = "f" * 64
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            with self.assertRaisesRegex(ValidationError, "provenance_sha256"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_success_row_requires_timing_metrics_and_null_error(self) -> None:
        """Catches success rows whose status disagrees with their payload."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            rows[0]["error_stage"] = "inverse"
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            with self.assertRaisesRegex(ValidationError, "error_stage must be null"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_error_row_requires_null_timing_and_metrics(self) -> None:
        """Catches failed runs leaking partial timings into aggregates."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            rows[0]["status"] = "error"
            rows[0]["error_stage"] = "inverse"
            rows[0]["duration_samples_ns"] = []
            rows[0]["metrics"] = None
            rows[0]["median_ns"] = None
            rows[0]["mad_ns"] = None
            # Deliberately retain the legacy duration alias.
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            with self.assertRaisesRegex(ValidationError, "duration_ns must be null"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_recorded_median_and_mad_must_match_raw_samples(self) -> None:
        """Catches stale summaries after raw timing samples are replaced."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            rows[0]["mad_ns"] = 19
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            with self.assertRaisesRegex(ValidationError, "mad_ns"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_unavailable_thread_count_can_be_recorded_as_unsupported(self) -> None:
        """Catches validators that reinterpret a host cap as a successful run."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            row = rows[6 * 4]
            row["status"] = "unsupported"
            row["error_stage"] = "environment"
            row["duration_ns"] = None
            row["median_ns"] = None
            row["mad_ns"] = None
            row["duration_samples_ns"] = []
            row["metrics"] = None
            row["execution_route"]["effective_max_threads"] = 8
            manifest_path, results_path = write_campaign(root, manifest, [row])

            campaign = load_campaign(manifest_path, results_path, allow_partial=True)

            self.assertEqual(campaign.rows[0]["status"], "unsupported")


if __name__ == "__main__":
    unittest.main()
