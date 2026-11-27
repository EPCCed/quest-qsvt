"""Timing children obey declared affinity without changing the coordinator."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

import campaign_validation as contract
from campaign_test_fixtures import make_fixture, make_row, write_campaign
import run_nlft_openmp_campaign as runner
from test_campaign_runner import _bind_fixture_builds, _input_contract


@unittest.skipUnless(hasattr(os, "sched_getaffinity"), "Linux CPU affinity required")
class TimingAffinityTests(unittest.TestCase):
    def fixture(self, root, *, existing=False):
        allowed = os.sched_getaffinity(0)
        cpus = sorted(cpu for cpu in allowed if cpu < contract.CPU_SET_SIZE)
        if not cpus:
            self.skipTest("allocation has no CPUs representable by the campaign contract")
        manifest, _ = make_fixture(root, case_count=1)
        manifest["comparisons"] = [manifest["comparisons"][0]]
        for run in manifest["runs"]:
            run["affinity"] = f"cpu-set:{cpus[0]}"
        harnesses = {build["id"]: root / (build["id"] + ".harness")
                     for build in manifest["builds"]}
        stamps = {build["id"]: root / (build["id"] + ".stamp")
                  for build in manifest["builds"]}
        describe = _bind_fixture_builds(manifest, harnesses, stamps)
        prior = ([make_row(manifest, manifest["runs"][0], manifest["cases"][0], "inverse_only")]
                 if existing else [])
        path, output = write_campaign(root, manifest, prior)
        if not existing:
            output.unlink()
        common = dict(
            manifest_path=path, harnesses=harnesses, build_stamps=stamps, output=output,
            run_id="candidate-1", case_id="case_000", scope="inverse_only",
            inherited_environment={}, attestor=lambda *_: None,
            description_runner=describe, **_input_contract(root, manifest),
        )
        return manifest, common, allowed, cpus

    def child_runner(self, root, manifest, parent_affinity, *, exit_code=0):
        observation = root / "child-affinity.json"
        row_path = root / "child-row.jsonl"
        row_path.write_text(json.dumps(make_row(
            manifest, manifest["runs"][1], manifest["cases"][0], "inverse_only")) + "\n")
        script = (
            "import json, os, sys\n"
            "from pathlib import Path\n"
            "options = dict(arg[2:].split('=', 1) for arg in sys.argv[1:] "
            "if arg.startswith('--') and '=' in arg)\n"
            f"Path({str(observation)!r}).write_text(json.dumps({{"
            "'cpus': sorted(os.sched_getaffinity(0)), 'pid': os.getpid()}))\n"
            f"Path(options['output']).write_bytes(Path({str(row_path)!r}).read_bytes())\n"
            f"sys.exit({exit_code})\n"
        )

        def execute(command, **kwargs):
            self.assertEqual(os.sched_getaffinity(0), parent_affinity)
            result = subprocess.run([sys.executable, "-c", script, *command[1:]], **kwargs)
            self.assertEqual(os.sched_getaffinity(0), parent_affinity)
            return result

        return execute, observation

    def test_real_timing_child_is_pinned_and_completed_resume_does_not_launch(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            manifest, common, allowed, cpus = self.fixture(root)
            execute, observation = self.child_runner(root, manifest, allowed)
            self.assertEqual(runner.run_campaign(**common, subprocess_runner=execute), 0)
            child = json.loads(observation.read_text())
            self.assertNotEqual(child["pid"], os.getpid())
            self.assertEqual(child["cpus"], [cpus[0]])
            self.assertEqual(os.sched_getaffinity(0), allowed)
            saved = common["output"].read_bytes()
            campaign = contract.load_campaign(common["manifest_path"], common["output"], allow_partial=True)
            self.assertEqual(len(campaign.rows), 1)
            self.assertEqual(campaign.rows[0]["run_id"], "candidate-1")
            common["input_preparer"] = lambda *_: self.fail("completed resume must not regenerate inputs")
            self.assertEqual(runner.run_campaign(
                **common, subprocess_runner=lambda *args, **kwargs: self.fail("completed resume launched a child")), 0)
            self.assertEqual(common["output"].read_bytes(), saved)
            self.assertEqual(os.sched_getaffinity(0), allowed)

    def test_failed_real_timing_child_is_pinned_and_preserves_prior_rows(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            manifest, common, allowed, cpus = self.fixture(root, existing=True)
            saved = common["output"].read_bytes()
            execute, observation = self.child_runner(root, manifest, allowed, exit_code=9)
            self.assertEqual(runner.run_campaign(**common, subprocess_runner=execute), 9)
            self.assertEqual(json.loads(observation.read_text())["cpus"], [cpus[0]])
            self.assertEqual(os.sched_getaffinity(0), allowed)
            self.assertEqual(common["output"].read_bytes(), saved)
            self.assertEqual(list(root.glob(".*.delta.*")), [])

    def test_pending_allocation_mismatch_is_rejected_before_any_timing_child(self):
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            manifest, common, allowed, cpus = self.fixture(root, existing=True)
            unavailable = next(cpu for cpu in range(contract.CPU_SET_SIZE) if cpu != cpus[0])
            manifest["runs"][2]["affinity"] = f"cpu-set:{unavailable}"
            path, output = common["manifest_path"], common["output"]
            path.write_text(json.dumps(manifest) + "\n")
            saved = output.read_bytes()
            calls = []

            def execute(command, **kwargs):
                calls.append(command)
                return subprocess.CompletedProcess(command, 9)

            common["run_id"] = None
            with patch.object(os, "sched_getaffinity", return_value={cpus[0]}):
                with self.assertRaisesRegex(runner.CampaignRunError, "outside.*allocation"):
                    runner.run_campaign(**common, subprocess_runner=execute)
            self.assertEqual(calls, [])
            self.assertEqual(output.read_bytes(), saved)
            self.assertEqual(os.sched_getaffinity(0), allowed)


if __name__ == "__main__":
    unittest.main()
