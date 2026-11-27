"""Check protocol admission using real locks and fixture kernel/guard evidence."""
from contextlib import ExitStack
import fcntl
import json
import os
from pathlib import Path
import tempfile
from types import SimpleNamespace
import unittest
from unittest import mock

from hpx_features import require_policy as policy


class PolicyTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="ewh17-policy-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.lock_path = self.root / "release.lock"
        self.lock = self.lock_path.open("w")
        self.addCleanup(self.lock.close)
        fcntl.flock(self.lock, fcntl.LOCK_EX)
        self.scope = Path("/sys/fs/cgroup/user.slice/quest-qsvt-measure-" + "a" * 32 + ".scope")
        self.limits = {"memory.high": 64 * 1024**3, "memory.max": 80 * 1024**3,
                       "memory.swap.max": 2 * 1024**3}
        self.kernel = {"/proc/self/cgroup": "0::" + str(self.scope)[len("/sys/fs/cgroup"):] + "\n",
                       "/proc/meminfo": "MemAvailable: 8388608 kB\n",
                       **{str(self.scope / key): str(value) for key, value in self.limits.items()}}
        self.args = SimpleNamespace(jobs=4, memory_high_gib=64, memory_max_gib=80,
                                    memory_swap_max_gib=2, guard_tool=self.root / "guard.py",
                                    guard_receipt=self.root / "guard-receipt")
        self.args.guard_tool.write_text("# external immutable guard fixture\n")
        self.monitor_tool = self.args.guard_tool
        self.args.guard_receipt.mkdir()
        self.invocation = {"scope": str(self.scope), "cwd": str(Path.cwd()),
                           "before": self.limits, "monitor_pid": 12345}
        self.temporary = {"path": str(self.root), "mount": {"fstype": "ext4"}}
        self.environment = {"IN_NIX_SHELL": "impure", "TMPDIR": str(self.root),
                            "CMAKE_BUILD_PARALLEL_LEVEL": "4", "CTEST_PARALLEL_LEVEL": "1",
                            "QUEST_RELEASE_ITERATIVE_CACHE": "0", "CCACHE_DISABLE": "1"}

    def require(self):
        for name, value in (("invocation.json", self.invocation),
                            ("temporary-directory.json", self.temporary)):
            (self.args.guard_receipt / name).write_text(json.dumps(value))
        original_read = Path.read_text
        original_bytes = Path.read_bytes

        def read(path, *args, **kwargs):
            return self.kernel[str(path)] if str(path) in self.kernel else original_read(path, *args, **kwargs)

        def read_bytes(path):
            if str(path) == "/proc/12345/cmdline":
                return b"python3\0" + os.fsencode(self.monitor_tool) + b"\0--worker-unit\0"
            return original_bytes(path)

        with ExitStack() as patches:
            patches.enter_context(mock.patch.object(policy, "LOCK", self.lock_path))
            patches.enter_context(mock.patch.dict(os.environ, self.environment, clear=True))
            patches.enter_context(mock.patch.object(Path, "read_text", read))
            patches.enter_context(mock.patch.object(Path, "read_bytes", read_bytes))
            return policy.require(self.args)

    def test_vm_profile_uses_external_guard_receipts_and_portable_disk_directory(self):
        result = self.require()
        self.assertEqual(result["limits"], self.limits)
        self.assertEqual(result["TMPDIR"], str(self.root))
        self.assertEqual(result["compile_jobs"], 4)
        self.assertEqual(result["lock"], str(self.lock_path))

    def test_explicit_local_limits_and_devenv_are_supported(self):
        self.args.jobs = 1
        self.args.memory_high_gib, self.args.memory_max_gib, self.args.memory_swap_max_gib = 14, 16, 1
        self.limits.update({"memory.high": 14 * 1024**3, "memory.max": 16 * 1024**3,
                            "memory.swap.max": 1024**3})
        self.kernel.update({str(self.scope / key): str(value) for key, value in self.limits.items()})
        self.environment.pop("IN_NIX_SHELL")
        self.environment.update(DEVENV_ROOT=str(Path.cwd()), CMAKE_BUILD_PARALLEL_LEVEL="1")
        self.assertEqual(self.require()["compile_jobs"], 1)

    def test_unbounded_or_different_scope_limits_are_rejected(self):
        for value in ("max", str(16 * 1024**3)):
            with self.subTest(value=value):
                self.kernel[str(self.scope / "memory.max")] = value
                with self.assertRaisesRegex(RuntimeError, "scope.*limit"):
                    self.require()

    def test_guard_receipt_must_match_this_scope_and_checkout(self):
        for field, value in (("scope", "/sys/fs/cgroup/another.scope"), ("cwd", "/another/checkout")):
            with self.subTest(field=field):
                original = self.invocation[field]
                self.invocation[field] = value
                with self.assertRaisesRegex(RuntimeError, "guard.*scope|guard.*checkout"):
                    self.require()
                self.invocation[field] = original

    def test_normal_environment_and_guarded_job_controls_are_required(self):
        for key, value, reason in (("IN_NIX_SHELL", "", "nix develop|devenv"),
                                   ("CMAKE_BUILD_PARALLEL_LEVEL", "8", "CMAKE_BUILD_PARALLEL_LEVEL"),
                                   ("CTEST_PARALLEL_LEVEL", "2", "CTEST_PARALLEL_LEVEL"),
                                   ("QUEST_RELEASE_ITERATIVE_CACHE", "1", "cache"),
                                   ("CCACHE_DISABLE", "0", "cache"),
                                   ("CMAKE_CXX_COMPILER_LAUNCHER", "ccache", "launcher")):
            with self.subTest(key=key):
                original = dict(self.environment)
                self.environment[key] = value
                with self.assertRaisesRegex(RuntimeError, reason):
                    self.require()
                self.environment = original

    def test_unheld_release_lock_is_rejected(self):
        fcntl.flock(self.lock, fcntl.LOCK_UN)
        with self.assertRaisesRegex(RuntimeError, "lock.*held"):
            self.require()

    def test_guard_validated_temporary_directory_must_match(self):
        self.temporary["path"] = "/another/tmp"
        with self.assertRaisesRegex(RuntimeError, "TMPDIR"):
            self.require()

    def test_low_host_headroom_is_rejected(self):
        self.kernel["/proc/meminfo"] = "MemAvailable: 1048576 kB\n"
        with self.assertRaisesRegex(RuntimeError, "headroom"):
            self.require()

    def test_receipt_cannot_name_another_guard_program(self):
        self.args.guard_tool = self.root / "different-guard.py"
        self.args.guard_tool.write_text("# different program\n")
        with self.assertRaisesRegex(RuntimeError, "guard.*program"):
            self.require()

    def test_guard_receipt_must_record_selected_memory_limits(self):
        self.invocation["before"] = {**self.limits, "memory.max": 16 * 1024**3}
        with self.assertRaisesRegex(RuntimeError, "guard.*limit"):
            self.require()

    def test_invalid_resource_request_is_rejected(self):
        self.args.memory_high_gib = 81
        self.limits["memory.high"] = 81 * 1024**3
        self.kernel[str(self.scope / "memory.high")] = str(self.limits["memory.high"])
        with self.assertRaisesRegex(RuntimeError, "resource policy"):
            self.require()


if __name__ == "__main__":
    unittest.main()
