"""Instrumented task-stage cost accounting; these are not headline timings."""
import unittest
import approximation_campaign as campaign


class ProfileStageContract(unittest.TestCase):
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
