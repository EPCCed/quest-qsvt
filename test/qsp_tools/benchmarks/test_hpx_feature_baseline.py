"""Exercise the baseline producer with synthetic host/build inputs, without builds."""
from contextlib import chdir
import copy
import json
import os
from pathlib import Path
import runpy
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

import campaign_validation as contract
from campaign_test_fixtures import make_fixture
import input_generator_contract as generator
import materialize_input_generator_stamp as materialize_generator
import materialize_native_build_stamp as materialize_native
import run_nlft_openmp_campaign as runner


SCRIPT = Path(__file__).with_name("hpx_features") / "run_baseline_campaign.py"
COMMIT = "a" * 40


class NativeConfigureReached(Exception):
    """Stop after real manifest validation, before any compiler can be launched."""


class RssBuildAttestationReached(Exception):
    """Stop after the real RSS runner admits the producer's fresh directory."""


class BaselineManifestTests(unittest.TestCase):
    def produce_manifest(self, root, cpu_cores, *, through_rss=False):
        fixture, _ = make_fixture(root, case_count=1)
        provenance = fixture["builds"][1]["provenance"]
        build_inputs = provenance["build"]
        prefix = root / "dependencies"
        files = {
            "lib/cmake/HPX/HPXConfig.cmake": "fixture HPX config",
            "lib/libhpx.so": "fixture HPX library",
            "lib/libjemalloc.so": "fixture allocator library",
            "include/jemalloc/jemalloc.h": '#define JEMALLOC_VERSION "5.3.0"\n',
            "bin/time": "fixture GNU time",
        }
        for relative, contents in files.items():
            path = prefix / relative
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(contents)
        stamp = {
            "implementation_id": "native-input-generator",
            "source": {"commit": COMMIT, "tree": "b" * 40,
                       "inventory_sha256": "c" * 64},
            "executable": {"sha256": "d" * 64, "absolute_path": str(root / "generator")},
            "build": {"identity_sha256": "e" * 64},
            "build_inputs": {
                "dependency_identity_sha256": "f" * 64,
                "dependencies": {key: copy.deepcopy(build_inputs[key]) for key in (
                    "dependency_prefixes", "dependency_provenance", "dependency_set_sha256")},
                "toolchain": {"toolchain_provenance": copy.deepcopy(
                    build_inputs["toolchain_provenance"])},
            },
        }

        def materialize(**kwargs):
            kwargs["stamp_path"].write_text(json.dumps(stamp))
            return stamp, {}

        def native_stamp(**kwargs):
            kwargs["output"].write_text("{}\n")
            return {"binary_sha256": "1" * 64, "build_stamp_sha256": "2" * 64}

        original_read = Path.read_text
        original_resolve = Path.resolve

        def read(path, *args, **kwargs):
            if str(path).startswith("/sys/devices/system/cpu/"):
                cpu = int(path.parent.parent.name.removeprefix("cpu"))
                package, core = cpu_cores[cpu]
                return str(package if path.name == "physical_package_id" else core)
            return original_read(path, *args, **kwargs)

        def resolve(path, *args, **kwargs):
            if str(path) == "/usr/bin/time":
                return prefix / "bin/time"
            return original_resolve(path, *args, **kwargs)

        def check_output(argv, **kwargs):
            if argv == ["git", "rev-parse", "HEAD"]:
                return COMMIT + "\n"
            if argv[-1] == "-dumpmachine":
                return "x86_64-linux-gnu\n"
            if argv == [str(prefix / "bin/time"), "--version"]:
                return b"time (GNU Time) 1.9\n"
            if argv[-1] == "--version":
                return "g++ (GCC) 16.2.0\n"
            raise AssertionError(f"Unexpected tool query: {argv}")

        operations = []

        def stop_before_rss_build(*args):
            raise RssBuildAttestationReached

        def execute(argv, **kwargs):
            if "--preset" in argv:
                self.assertEqual(argv[argv.index("--preset") + 1], "system-release")
                if not through_rss:
                    raise NativeConfigureReached
                build = Path(argv[argv.index("-B") + 1])
                build.mkdir(parents=True)
                (build / "compile_commands.json").write_text("[]\n")
            elif "--build" in argv:
                self.assertEqual(argv[-1], "nlft_bench_harness")
            elif argv[:1] == [sys.executable] and argv[1].endswith("run_nlft_hpx_campaign.py"):
                arguments = runner._parser().parse_args(argv[2:])
                operations.append(arguments.operation)
                if arguments.operation == "validate":
                    contract.load_manifest(arguments.manifest)
                elif arguments.operation == "dry-run":
                    runner.dry_run_plan(arguments.manifest, runner._harness_mappings(arguments.harness))
                elif arguments.operation == "rss-dry-run":
                    runner.rss_dry_run_plan(arguments.manifest, runner._harness_mappings(arguments.harness))
                elif arguments.operation == "rss-run":
                    runner.run_rss_campaign(
                        arguments.manifest, runner._harness_mappings(arguments.harness),
                        runner._harness_mappings(arguments.build_stamp), arguments.output,
                        input_generator=arguments.input_generator,
                        input_generator_stamp=arguments.input_generator_stamp,
                        inherited_environment={}, affinity_reader=lambda: set(cpu_cores),
                        attestor=stop_before_rss_build,
                    )
                else:
                    self.assertEqual(arguments.operation, "run")
            else:
                self.fail(f"Unexpected child command: {argv}")
            return subprocess.CompletedProcess(argv, 0)

        # Stub the host and build adapters only. The script's CPU selection,
        # corpus, complete manifest and strict validation all execute unchanged.
        with (
            chdir(root),
            patch.dict(os.environ, {"TMPDIR": str(root), "CMAKE_PREFIX_PATH": str(prefix),
                                    "CC": "cc", "CXX": "c++"}, clear=True),
            patch.object(sys, "argv", [str(SCRIPT), "--jobs", "1"]),
            patch.object(sys, "path", sys.path.copy()),
            patch("shutil.which", side_effect=lambda name: str(prefix / "bin" / name)),
            patch("subprocess.check_output", side_effect=check_output),
            patch("subprocess.run", side_effect=execute),
            patch.object(os, "sched_getaffinity", return_value=set(cpu_cores)),
            patch.object(Path, "read_text", read),
            patch.object(Path, "resolve", resolve),
            patch.object(materialize_generator, "materialize", side_effect=materialize),
            patch.object(materialize_native, "materialize", side_effect=native_stamp),
            patch.object(generator, "generator_environment", return_value={"PATH": str(prefix / "bin")}),
            patch.object(runner, "inspect_live_host", return_value=provenance["host"]),
            self.assertRaises(RssBuildAttestationReached if through_rss else NativeConfigureReached),
        ):
            runpy.run_path(str(SCRIPT), run_name="__main__")
        if through_rss:
            self.assertEqual(operations, ["validate", "dry-run", "rss-dry-run", "run", "rss-run"])
        manifest_path = root / "out/ewh17-campaign" / COMMIT[:12] / "manifest.json"
        return manifest_path, json.loads(manifest_path.read_text())

    def test_fresh_baseline_prepares_rss_directory_before_runner_admission(self):
        with tempfile.TemporaryDirectory() as temporary:
            self.produce_manifest(Path(temporary), {0: (0, 0), 1: (0, 1), 2: (0, 2), 3: (0, 3)},
                                  through_rss=True)

    def test_selected_physical_cpu_sets_are_canonical_and_keep_exact_members(self):
        selections = (
            ({0: (0, 0), 1: (0, 1), 2: (0, 2), 3: (0, 3)},
             [0, 1, 2, 3], ["cpu-set:0", "cpu-set:0-1", "cpu-set:0-3"]),
            ({8: (0, 0), 10: (0, 1), 12: (0, 2), 14: (0, 3)},
             [8, 10, 12, 14], ["cpu-set:8", "cpu-set:8,10", "cpu-set:8,10,12,14"]),
            ({2: (0, 0), 3: (0, 1), 8: (0, 2), 9: (0, 3)},
             [2, 3, 8, 9], ["cpu-set:2", "cpu-set:2-3", "cpu-set:2-3,8-9"]),
            ({0: (0, 0), 1: (0, 0), 2: (0, 1), 3: (0, 1),
              4: (1, 0), 5: (1, 0), 6: (1, 1), 7: (1, 1)},
             [0, 2, 4, 6], ["cpu-set:0", "cpu-set:0,2", "cpu-set:0,2,4,6"]),
        )
        for topology, chosen, expected in selections:
            with self.subTest(cpus=list(topology)), tempfile.TemporaryDirectory() as temporary:
                path, manifest = self.produce_manifest(Path(temporary), topology)
                self.assertEqual([run["affinity"] for run in manifest["runs"]], expected)
                for run, count in zip(manifest["runs"], (1, 2, 4), strict=True):
                    ranges = contract.parse_cpu_affinity_ranges(run["affinity"])
                    self.assertEqual([cpu for low, high in ranges for cpu in range(low, high + 1)],
                                     chosen[:count])
                harnesses = {manifest["builds"][0]["id"]: Path(temporary) / "harness"}
                self.assertEqual(len(runner.dry_run_plan(path, harnesses)), 9)
                self.assertEqual(len(runner.rss_dry_run_plan(path, harnesses)), 36)


if __name__ == "__main__":
    unittest.main()
