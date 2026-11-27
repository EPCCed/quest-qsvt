"""Real wrapper process exits with mocked build/test children in isolated trees."""
import hashlib
import json
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import unittest

WRAPPER = Path(__file__).with_name("hpx_features") / "run_protocol.py"
CANDIDATE = "a" * 40
BASE = "b" * 40

# Executed in a separate Python process. Only subprocesses requested by the
# wrapper are replaced; the outer process exit and signal delivery are real.
BOOTSTRAP = r'''
import json, os, runpy, signal, subprocess, sys, types
from pathlib import Path
root, script, phase, scenario, output = map(str, sys.argv[1:])
root, script, output = Path(root), Path(script), Path(output)
source = root / '.worktrees/release-validation'
candidate = 'a' * 40
shared = source / 'out/build/system-debug-core'
sys.modules['require_policy'] = types.SimpleNamespace(ROOT=root, require=lambda *args: {'fixture': True})
subprocess.check_output = lambda argv, **kwargs: candidate if argv[1:]==['rev-parse','HEAD'] else ''
os.sched_getaffinity = lambda _pid: {0, 1, 2, 3}
original_read = Path.read_text
def read(path, *args, **kwargs):
    if str(path).startswith('/sys/devices/system/cpu/'):
        return '0' if path.name == 'physical_package_id' else path.parent.parent.name[3:]
    return original_read(path, *args, **kwargs)
Path.read_text = read
calls = []
def child(argv, **kwargs):
    argv = list(map(str, argv))
    calls.append(argv)
    (root/'child-commands.json').write_text(json.dumps(calls))
    if argv[:2] == ['git','merge-base']:
        return subprocess.CompletedProcess(argv, 0)
    if scenario.startswith('child-'):
        return subprocess.CompletedProcess(argv, int(scenario[len('child-'):]))
    if scenario.startswith('wrapper-signal-'):
        os.kill(os.getpid(), int(scenario[len('wrapper-signal-'):]))
        raise AssertionError('signal handler must terminate recipe')
    if argv[0] == 'cmake' and '--preset' in argv:
        build = Path(argv[argv.index('-B')+1])
        build.mkdir(parents=True, exist_ok=True)
        (build/'CMakeCache.txt').write_text('fixture cache')
        (build/'compile_commands.json').write_text('[]')
    if '--out' in argv:
        Path(argv[argv.index('--out')+1]).write_text('<Catch2TestRun/>')
    if argv[0] == 'ctest':
        build = Path(argv[argv.index('--test-dir')+1])
        temporary = build/'Testing/Temporary'
        temporary.mkdir(parents=True, exist_ok=True)
        xml = build/'test/qsp_tools/unittests.qsp_pipeline.current.xml'
        xml.parent.mkdir(parents=True, exist_ok=True)
        xml.write_text('<Catch2TestRun current="true"/>')
        (temporary/'LastTest.log').write_text('Command: "fixture" "--out '+str(xml)+'"\n')
        Path(argv[argv.index('--output-junit')+1]).write_text('<testsuites/>')
    if argv[0] == sys.executable and len(argv)>1 and argv[1].endswith('run_trials.py'):
        (output/'trials/completed.json').write_text(json.dumps({'commit':candidate}))
    if argv[0] == sys.executable and len(argv)>1 and argv[1].endswith('run_baseline_campaign.py'):
        (output/'campaign/completed.json').write_text(json.dumps({'commit':candidate}))
    return subprocess.CompletedProcess(argv, 0)
subprocess.run = child
os.environ['QUEST_RELEASE_ITERATIVE_CACHE'] = '1' if scenario=='cache-enabled' else '0'
os.environ['CMAKE_BUILD_PARALLEL_LEVEL'] = '4'
os.environ['CTEST_PARALLEL_LEVEL'] = '1'
os.environ['IN_NIX_SHELL'] = 'impure'
os.environ['TMPDIR'] = str(root)
os.environ['CC'] = sys.executable
os.environ['CXX'] = sys.executable
if scenario == 'missing-active-cc':
    del os.environ['CC']
if scenario == 'missing-active-cxx':
    del os.environ['CXX']
os.chdir(source)
sys.argv = [str(script), phase, candidate, 'b'*40, str(output), '--jobs', '4',
            '--guard-tool', str(root/'guard.py'), '--guard-receipt', str(root/'guard-result')]
runpy.run_path(str(script), run_name='__main__')
'''


class WrapperTests(unittest.TestCase):
    def run_wrapper(self, scenario, phase="acceptance"):
        temporary = tempfile.TemporaryDirectory(prefix="ewh17-wrapper-test-")
        self.addCleanup(temporary.cleanup)
        root = Path(temporary.name)
        source = root / ".worktrees/release-validation"
        source.mkdir(parents=True)
        scripts = root / "recovery/ewh17/scripts"
        scripts.mkdir(parents=True)
        script = scripts / WRAPPER.name
        script.write_bytes(WRAPPER.read_bytes())
        if scenario != "packaged-protocol":
            (scripts / "protocol.json").write_text("{}")
        elif WRAPPER.with_name("protocol.json").exists():
            (scripts / "protocol.json").write_bytes(WRAPPER.with_name("protocol.json").read_bytes())
        (root / "guard.py").write_text("# immutable fixture guard")
        for name in ("CMakePresets.json", "flake.lock", "devenv.lock"):
            (source / name).write_text("{}")
        shared = source / "out/build/system-debug-core"
        (shared / "test/qsp_tools").mkdir(parents=True)
        cache = {"CMAKE_HOME_DIRECTORY": str(source), "quest_qsvt_ENABLE_QUEST": "OFF",
                 "CMAKE_C_COMPILER": sys.executable, "CMAKE_CXX_COMPILER": sys.executable}
        if scenario == "wrong-cache-source":
            cache["CMAKE_HOME_DIRECTORY"] = str(root / "another-source")
        if scenario == "wrong-cache-quest":
            cache["quest_qsvt_ENABLE_QUEST"] = "ON"
        if scenario == "wrong-cache-cc":
            cache["CMAKE_C_COMPILER"] = str(root / "another-cc")
        if scenario == "wrong-cache-cxx":
            cache["CMAKE_CXX_COMPILER"] = str(root / "another-cxx")
        if scenario == "missing-cache-compiler":
            del cache["CMAKE_CXX_COMPILER"]
        if scenario != "fresh-acceptance-build":
            (shared / "CMakeCache.txt").write_text("".join(
                f"{key}:STRING={value}\n" for key, value in cache.items()))
        (shared / "test/qsp_tools/unittests.qsp_pipeline.stale.xml").write_text("stale")
        (shared / "Testing/Temporary").mkdir(parents=True)
        (shared / "Testing/Temporary/LastTestsFailed.log").write_text("stale failure")
        output = scripts.parent / "runs/result"
        if scenario == "output-in-source":
            output = source / "out/measurement"
        if scenario == "existing-output":
            output.mkdir(parents=True)
            (output / "sentinel").write_text("preserve")
        if scenario == "existing-measure-build":
            (source / "out/build" / ("system-release-ewh17-trials-" + CANDIDATE[:12])).mkdir()
        bootstrap = root / "bootstrap.py"
        bootstrap.write_text(BOOTSTRAP)
        completed = subprocess.run([sys.executable, str(bootstrap), str(root), str(script), phase,
                                    scenario, str(output)], capture_output=True, text=True)
        return completed, output, root, shared

    def test_child_failure_status_is_the_real_process_exit_and_receipt(self):
        for child_status, expected in ((42, 42), (-signal.SIGTERM, 143), (-signal.SIGINT, 130)):
            with self.subTest(child_status=child_status):
                completed, output, _, _ = self.run_wrapper(f"child-{child_status}")
                receipt = json.loads((output / "receipt.json").read_text())
                self.assertEqual(completed.returncode, expected, completed.stderr)
                self.assertEqual(receipt["exit"], expected)
                self.assertEqual(receipt["commands"][0]["exit"], child_status)
                self.assertTrue((output / "artifacts.json").is_file())

    def test_wrapper_signals_preserve_actual_exit_and_receipt(self):
        for signum, expected in ((signal.SIGTERM, 143), (signal.SIGINT, 130)):
            with self.subTest(signum=signum):
                completed, output, _, _ = self.run_wrapper(f"wrapper-signal-{signum}")
                self.assertEqual(completed.returncode, expected, completed.stderr)
                self.assertEqual(json.loads((output / "receipt.json").read_text())["exit"], expected)

    def test_acceptance_reuses_shared_build_and_only_preserves_current_test_artifacts(self):
        completed, output, root, shared = self.run_wrapper("success")
        self.assertEqual(completed.returncode, 0, completed.stderr)
        commands = json.loads((root / "child-commands.json").read_text())
        configure = next(command for command in commands if "--preset" in command)
        self.assertEqual(Path(configure[configure.index("-B") + 1]), shared)
        self.assertIn("-U", configure)
        unset = [configure[index + 1] for index, value in enumerate(configure) if value == "-U"]
        self.assertIn("CMAKE_PROJECT*INCLUDE*", unset)
        self.assertIn("MPI*", unset)
        self.assertIn("CMAKE_INTERPROCEDURAL_OPTIMIZATION*", unset)
        self.assertIn("-Dquest_qsvt_TEMPLATE_TEST_COMPILE_JOBS=4", configure)
        self.assertIn("-Dquest_qsvt_ENABLE_CACHE=OFF", configure)
        self.assertIn("-DCMAKE_C_COMPILER_LAUNCHER=", configure)
        self.assertIn("-DCMAKE_CXX_COMPILER_LAUNCHER=", configure)
        for option in ("quest_qsvt_ENABLE_PCH", "quest_qsvt_ENABLE_UNITY_BUILD",
                       "quest_qsvt_ENABLE_IPO", "CMAKE_UNITY_BUILD",
                       "CMAKE_INTERPROCEDURAL_OPTIMIZATION", "quest_qsvt_ENABLE_MPI_TESTS",
                       "quest_qsvt_ENABLE_DOCS", "quest_qsvt_ENABLE_CALIPER_PROFILING"):
            self.assertIn(f"-D{option}=OFF", configure)
        build = next(command for command in commands if "--build" in command)
        self.assertEqual(build[build.index("--parallel") + 1], "4")
        receipt = json.loads((output / "receipt.json").read_text())
        self.assertEqual(receipt["compile_jobs"], 4)
        self.assertEqual(receipt["guard_tool"]["sha256"], hashlib.sha256((root / "guard.py").read_bytes()).hexdigest())
        names = {path.name for path in (output / "ctest-raw").rglob("*") if path.is_file()}
        self.assertIn("LastTest.log", names)
        self.assertIn("unittests.qsp_pipeline.current.xml", names)
        self.assertNotIn("unittests.qsp_pipeline.stale.xml", names)
        self.assertNotIn("LastTestsFailed.log", names)
        self.assertTrue((shared / "test/qsp_tools/unittests.qsp_pipeline.stale.xml").exists())
        cache = json.loads((output / "acceptance-cache.json").read_text())
        self.assertTrue(cache["reused"])
        self.assertEqual(cache["source"], str(shared.parents[2]))
        self.assertEqual(cache["compilers"]["CMAKE_CXX_COMPILER"], str(Path(sys.executable).resolve()))

    def test_acceptance_rejects_incompatible_cache_before_configure(self):
        scenarios = (("wrong-cache-source", "CMAKE_HOME_DIRECTORY"),
                     ("wrong-cache-quest", "quest_qsvt_ENABLE_QUEST"),
                     ("wrong-cache-cc", "CMAKE_C_COMPILER"),
                     ("wrong-cache-cxx", "CMAKE_CXX_COMPILER"),
                     ("missing-cache-compiler", "CMAKE_CXX_COMPILER"),
                     ("missing-active-cc", "CC"), ("missing-active-cxx", "CXX"))
        for scenario, reason in scenarios:
            with self.subTest(scenario=scenario):
                completed, output, root, shared = self.run_wrapper(scenario)
                self.assertNotEqual(completed.returncode, 0)
                self.assertIn(reason, completed.stderr)
                self.assertEqual(json.loads((output / "receipt.json").read_text())["exit"],
                                 completed.returncode)
                commands = json.loads((root / "child-commands.json").read_text())
                self.assertEqual(len(commands), 1)
                self.assertEqual(commands[0][:2], ["git", "merge-base"])
                self.assertNotEqual((shared / "CMakeCache.txt").read_text(), "fixture cache")

    def test_acceptance_without_existing_cache_uses_standard_core_path(self):
        completed, output, root, shared = self.run_wrapper("fresh-acceptance-build")
        self.assertEqual(completed.returncode, 0, completed.stderr)
        commands = json.loads((root / "child-commands.json").read_text())
        configure = next(command for command in commands if "--preset" in command)
        self.assertEqual(Path(configure[configure.index("-B") + 1]), shared)
        self.assertFalse(json.loads((output / "acceptance-cache.json").read_text())["reused"])

    def test_measurement_rejects_existing_build_without_running_campaign(self):
        completed, output, root, _ = self.run_wrapper("existing-measure-build", "measure")
        self.assertNotEqual(completed.returncode, 0)
        self.assertEqual(json.loads((output / "receipt.json").read_text())["exit"], completed.returncode)
        self.assertEqual(len(json.loads((root / "child-commands.json").read_text())), 1)

    def test_measurement_rejects_enabled_cache_before_creating_output(self):
        completed, output, _, _ = self.run_wrapper("cache-enabled", "measure")
        self.assertNotEqual(completed.returncode, 0)
        self.assertFalse(output.exists())

    def test_packaged_protocol_freezes_the_actual_request(self):
        completed, output, _, _ = self.run_wrapper("packaged-protocol", "measure")
        self.assertEqual(completed.returncode, 0, completed.stderr)
        protocol = json.loads((output / "protocol.json").read_text())
        self.assertEqual(protocol["request"]["candidate"], CANDIDATE)
        self.assertEqual(protocol["request"]["integration_base"], BASE)
        self.assertEqual(protocol["request"]["compile_jobs"], 4)
        self.assertEqual(protocol["request"]["phase"], "measure")
        self.assertEqual(json.loads((output / "frozen-request.json").read_text())["protocol_sha256"],
                         hashlib.sha256((output / "protocol.json").read_bytes()).hexdigest())

    def test_measurement_evidence_must_be_outside_attested_source(self):
        completed, output, root, _ = self.run_wrapper("output-in-source", "measure")
        self.assertNotEqual(completed.returncode, 0)
        self.assertFalse(output.exists())
        self.assertEqual(len(json.loads((root / "child-commands.json").read_text())), 1)

    def test_existing_evidence_is_never_overwritten(self):
        completed, output, _, _ = self.run_wrapper("existing-output")
        self.assertNotEqual(completed.returncode, 0)
        self.assertEqual((output / "sentinel").read_text(), "preserve")
        self.assertEqual([path.name for path in output.iterdir()], ["sentinel"])

    def test_full_measurement_calls_each_runner_once_with_frozen_evidence(self):
        completed, output, _, _ = self.run_wrapper("success", "measure")
        self.assertEqual(completed.returncode, 0, completed.stderr)
        receipt = json.loads((output / "receipt.json").read_text())
        self.assertEqual([item["label"] for item in receipt["commands"]],
                         ["python-contracts", "trials", "campaign", "whitespace"])
        for item in receipt["commands"]:
            self.assertNotIn("--setup-only", item["argv"])
            if item["label"] in {"trials", "campaign"}:
                self.assertEqual(item["argv"][-2:], ["--jobs", "4"])
        for name in ("trials", "campaign"):
            self.assertEqual((output / name / "frozen-request.json").read_bytes(),
                             (output / "frozen-request.json").read_bytes())
            self.assertEqual((output / name / "protocol.json").read_bytes(),
                             (output / "protocol.json").read_bytes())


if __name__ == "__main__":
    unittest.main()
