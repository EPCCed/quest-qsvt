"""Numerical child publication and missing-value semantics; no measurements."""
import copy
import unittest
import approximation_campaign as campaign


class NumericalPublicationContract(unittest.TestCase):
    def test_retained_numerical_owner_does_not_make_execution_failure_comparable(self):
        row = {
            "schema_version": "1.0.0", "mode": "timing", "status": "completed",
            "numerical_completed": True, "execution_failure": None,
            "analysis_requested": False, "analysis_outcomes_present": False,
            "duration_samples_ns": [125], "construction_duration_samples_ns": None,
            "admission_duration_samples_ns": [25], "synthesis_duration_samples_ns": [80],
            "completion_duration_samples_ns": None, "inverse_duration_samples_ns": None,
            "backend_scratch_bytes": None, "process_peak_rss_bytes": None,
            "sample_statuses": ["completed"], "target_evaluations": None,
            "completion_peak_workspace_bytes": 0,
        }
        campaign.validate_child_record(row)
        self.assertTrue(campaign.comparable_numerical(row))
        failed = copy.deepcopy(row)
        failed["status"] = "execution_failure"
        failed["execution_failure"] = {"stage": "report", "code": "executor_failure"}
        failed["sample_statuses"] = ["execution_failure"]
        campaign.validate_child_record(failed)
        self.assertFalse(campaign.comparable_numerical(failed))
        self.assertTrue(failed["numerical_completed"])
        self.assertIsNone(failed["backend_scratch_bytes"])
        self.assertEqual(failed["completion_peak_workspace_bytes"], 0)
        dishonest = copy.deepcopy(failed)
        dishonest["status"] = "completed"
        with self.assertRaisesRegex(ValueError, "execution"):
            campaign.validate_child_record(dishonest)
        analyzed = copy.deepcopy(row)
        analyzed["analysis_outcomes_present"] = True
        with self.assertRaisesRegex(ValueError, "analysis"):
            campaign.validate_child_record(analyzed)
        invalid_unit = copy.deepcopy(row)
        invalid_unit["duration_samples_ns"] = [0.125]
        with self.assertRaisesRegex(ValueError, "integer nanoseconds"):
            campaign.validate_child_record(invalid_unit)


if __name__ == "__main__":
    unittest.main()
