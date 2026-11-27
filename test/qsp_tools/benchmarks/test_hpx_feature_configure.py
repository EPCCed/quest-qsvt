"""Exercise experiment command emission without running compilers or campaigns."""
from contextlib import ExitStack, chdir
import json
import os
from pathlib import Path
import runpy
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

import campaign_validation as contract
import input_generator_contract as generator
import materialize_input_generator_stamp as materialize_generator
import run_nlft_openmp_campaign as campaign


SOURCE = Path(__file__).resolve().parents[3]
RUNNERS = Path(__file__).resolve().parent / "hpx_features"
COMMIT = "1" * 40


class ConfigureCaptured(Exception):
    pass


class HpxFeatureConfigureTests(unittest.TestCase):
    def configure_request(self, runner, *, jobs=None, stop_at="configure"):
        """Run real orchestration up to its first CMake configure child."""
        commands = []
        materialization_jobs = []
        with tempfile.TemporaryDirectory(prefix="hpx-feature-configure-") as temporary:
            root = Path(temporary)
            prefix = root / "dependency"
            for relative, data in {
                "lib/cmake/HPX/HPXConfig.cmake": "",
                "lib/libhpx.so": "fixture HPX library",
                "lib/libjemalloc.so": "fixture allocator library",
                "include/jemalloc/jemalloc.h": '#define JEMALLOC_VERSION "5.3.0"',
            }.items():
                path = prefix / relative
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(data)
            stamp = {"build_inputs": {"dependencies": {
                "dependency_prefixes": [], "dependency_provenance": {},
                "dependency_set_sha256": "0" * 64,
            }, "toolchain": {"toolchain_provenance": {}}}}

            def materialize(**kwargs):
                materialization_jobs.append(kwargs["jobs"])
                kwargs["stamp_path"].write_text(json.dumps(stamp))
                return stamp, None

            def output(argv, **kwargs):
                if argv[0] == "git":
                    return COMMIT + "\n"
                if argv[-1] == "-dumpmachine":
                    return "x86_64-linux-gnu\n"
                if argv[-1] == "--version":
                    value = "g++ (GCC) 16.2.0\n"
                    return value if kwargs.get("text") else value.encode()
                raise AssertionError(f"unexpected child: {argv}")

            def run(argv, **kwargs):
                commands.append(list(argv))
                if "--preset" in argv:
                    if stop_at == "configure":
                        raise ConfigureCaptured
                    build = Path(argv[argv.index("-B") + 1])
                    build.mkdir(parents=True, exist_ok=True)
                    (build / "compile_commands.json").write_text("[]")
                elif "--build" in argv:
                    if stop_at == "build":
                        raise ConfigureCaptured
                else:
                    raise AssertionError(f"unexpected child: {argv}")
                return subprocess.CompletedProcess(argv, 0)

            def native(**kwargs):
                materialization_jobs.append(kwargs["jobs"])
                raise ConfigureCaptured

            read_text = Path.read_text

            def read(path, *args, **kwargs):
                if str(path).startswith("/sys/devices/system/cpu/"):
                    return "0" if path.name == "physical_package_id" else path.parent.parent.name[3:]
                return read_text(path, *args, **kwargs)

            with ExitStack() as patches:
                patches.enter_context(chdir(root))
                patches.enter_context(mock.patch.dict(os.environ, {
                    "PATH": os.environ["PATH"], "TMPDIR": str(root),
                    "CMAKE_PREFIX_PATH": str(prefix), "CXX": sys.executable,
                    "CC": sys.executable,
                }, clear=True))
                patches.enter_context(mock.patch.object(sys, "argv", [runner, *([] if jobs is None else ["--jobs", str(jobs)])]))
                patches.enter_context(mock.patch.object(sys, "path", list(sys.path)))
                patches.enter_context(mock.patch("subprocess.check_output", side_effect=output))
                patches.enter_context(mock.patch("subprocess.run", side_effect=run))
                patches.enter_context(mock.patch("shutil.which", return_value=sys.executable))
                patches.enter_context(mock.patch("os.sched_getaffinity", return_value={0, 1, 2, 3}))
                patches.enter_context(mock.patch.object(Path, "read_text", read))
                patches.enter_context(mock.patch.object(materialize_generator, "materialize", side_effect=materialize))
                patches.enter_context(mock.patch("materialize_native_build_stamp.materialize", side_effect=native))
                patches.enter_context(mock.patch.object(generator, "generator_identity", return_value={}))
                patches.enter_context(mock.patch.object(generator, "generator_environment", return_value={"PATH": os.environ["PATH"]}))
                patches.enter_context(mock.patch.object(contract, "_validate_manifest"))
                patches.enter_context(mock.patch.object(campaign, "inspect_live_host", return_value={}))
                patches.enter_context(mock.patch.object(campaign, "build_identity_sha256", return_value="0" * 64))
                with self.assertRaises(ConfigureCaptured):
                    try:
                        runpy.run_path(str(RUNNERS / runner), run_name="__main__")
                    except SystemExit as error:
                        self.fail(f"runner rejected valid job configuration: {error}")
            manifest = root / "out/ewh17-campaign" / COMMIT[:12] / "manifest.json"
            receipt_path = root / ("out/ewh17-campaign" if "baseline" in runner else "out/ewh17-trials") / COMMIT[:12] / "execution-receipt.json"
            receipt = json.loads(receipt_path.read_text())
            declared = json.loads(manifest.read_text())["builds"][0]["provenance"]["build"] if manifest.exists() else None
        if stop_at == "configure":
            self.assertEqual(len(commands), 1)
            return commands[0], declared
        return commands, receipt, materialization_jobs

    def test_explicit_jobs_control_the_supplementary_build_and_receipt(self):
        commands, receipt, _ = self.configure_request("run_trials.py", jobs=3, stop_at="build")
        build = commands[-1]
        self.assertIn("-Dquest_qsvt_TEMPLATE_TEST_COMPILE_JOBS=3", commands[0])
        self.assertEqual(build[build.index("--parallel") + 1], "3")
        self.assertEqual(receipt["compile_jobs"], 3)

    def test_explicit_jobs_control_generator_native_build_and_attestation_rebuild(self):
        commands, receipt, materialization_jobs = self.configure_request(
            "run_baseline_campaign.py", jobs=3, stop_at="native")
        build = next(command for command in commands if "--build" in command)
        self.assertIn("-Dquest_qsvt_TEMPLATE_TEST_COMPILE_JOBS=3", commands[0])
        self.assertEqual(build[build.index("--parallel") + 1], "3")
        self.assertEqual(materialization_jobs, [3, 3])
        self.assertEqual(receipt["compile_jobs"], 3)

    def test_default_jobs_preserve_single_job_builds(self):
        for runner in ("run_trials.py", "run_baseline_campaign.py"):
            with self.subTest(runner=runner):
                commands, receipt, _ = self.configure_request(runner, stop_at="build")
                build = commands[-1]
                self.assertEqual(build[build.index("--parallel") + 1], "1")
                self.assertEqual(receipt["compile_jobs"], 1)

    def effective_cache(self, command):
        presets = {item["name"]: item for item in json.loads((SOURCE / "CMakePresets.json").read_text())["configurePresets"]}

        def resolve(name):
            preset = presets[name]
            parents = preset.get("inherits", [])
            if isinstance(parents, str):
                parents = [parents]
            cache = {}
            for parent in reversed(parents):
                cache.update(resolve(parent))
            return cache | preset.get("cacheVariables", {})

        self.assertEqual(command[command.index("--preset") + 1], "system-release")
        cache = resolve("system-release")
        for argument in command:
            if argument.startswith("-D"):
                key, value = argument[2:].split("=", 1)
                cache[key.split(":", 1)[0]] = value
        return cache

    def test_native_configure_matches_declared_release_attestation(self):
        command, declared = self.configure_request("run_baseline_campaign.py")
        cache = self.effective_cache(command)
        self.assertEqual(cache["CMAKE_BUILD_TYPE"], declared["build_type"])
        self.assertEqual(cache["CMAKE_CXX_FLAGS_RELEASE"].split(), declared["configure_release_flags"])

    def test_supplementary_configure_uses_same_release_optimization(self):
        command, _ = self.configure_request("run_trials.py")
        cache = self.effective_cache(command)
        self.assertEqual(cache["CMAKE_BUILD_TYPE"], "Release")
        self.assertEqual(cache["CMAKE_CXX_FLAGS_RELEASE"], "-O3 -DNDEBUG")


if __name__ == "__main__":
    unittest.main()
