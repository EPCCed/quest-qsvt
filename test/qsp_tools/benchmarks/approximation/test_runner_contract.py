"""Frozen scheduling and exact child-input association, with no process launch."""
from pathlib import Path
import unittest
import approximation_campaign as campaign


class RunnerInputContract(unittest.TestCase):
    def test_smoke_plan_keeps_unrun_cells_and_executor_independent_numerical_input(self):
        manifest = campaign.load_manifest(Path(__file__).with_name("baseline-v1.json"))
        jobs = campaign.plan_campaign(manifest, "smoke", ["sequenced", "hpx"], 2)
        self.assertEqual(jobs, campaign.plan_campaign(manifest, "smoke", ["sequenced", "hpx"], 2))
        self.assertTrue(any(job["status"] == "not_run_budget" for job in jobs))
        self.assertEqual({job["case_id"] for job in jobs},
                         {case["case_id"] for case in manifest["cases"] + manifest["diagnostic_controls"]})
        supported_remez = [job for job in jobs if job["method"] == "certified_remez" and
                           job["declared_capability"] == "supported"]
        self.assertEqual(len(supported_remez), 4)
        for job in jobs:
            if job["status"] != "planned": continue
            twin = next(other for other in jobs if other["case_id"] == job["case_id"] and
                        other["candidate_id"] == job["candidate_id"] and other["executor"] != job["executor"])
            self.assertEqual(job["numerical_input_sha256"], twin["numerical_input_sha256"])
            for request in job["components"]:
                self.assertEqual(request["request_sha256"], campaign.digest(
                    {k: v for k, v in request.items() if k != "request_sha256"}))
                self.assertEqual(request["max_workspace_bytes"], manifest["numerical_profile"]["max_workspace_bytes"])
                self.assertNotIn("reference", request)
                self.assertNotIn("analysis", request)


if __name__ == "__main__":
    unittest.main()
