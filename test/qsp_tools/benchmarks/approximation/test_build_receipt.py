"""A successful explicit build must bind the inputs used by later campaigns."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch
import approximation_campaign as campaign
import approximation_provenance as provenance


class ExplicitBuildReceipt(unittest.TestCase):
    def test_failed_build_and_stale_identity_cannot_publish_a_receipt(self):
        with tempfile.TemporaryDirectory(prefix="approximation-preflight-") as temporary:
            source, build, binary, library, snapshot, description, association = self.inputs(Path(temporary))
            output = build/"receipt.json"
            with patch.object(provenance.source_contract, "inspect_clean_source", return_value=snapshot), \
                 patch.object(provenance, "capture_build_association") as capture, \
                 patch.object(provenance.subprocess, "run", return_value=subprocess.CompletedProcess(
                     [], 7, stdout="failed compilation", stderr="compiler failure")) as run:
                with self.assertRaisesRegex(ValueError, "build failed"):
                    provenance.prepare_build_receipt(source, build, binary, output, jobs=1)
                self.assertFalse(output.exists())
                capture.assert_not_called()
                self.assertEqual(run.call_count, 1)
                self.assertIn("--build", list(map(str, run.call_args.args[0])))
            with patch.object(provenance.source_contract, "inspect_clean_source", return_value=snapshot), \
                 patch.object(provenance, "capture_build_association", side_effect=ValueError("stale compiled identity")), \
                 patch.object(provenance.subprocess, "run", side_effect=self.commands(description)):
                with self.assertRaisesRegex(ValueError, "stale compiled identity"):
                    provenance.prepare_build_receipt(source, build, binary, output, jobs=1)
                self.assertFalse(output.exists())
            with patch.object(provenance.source_contract, "inspect_clean_source",
                              side_effect=[snapshot, {**snapshot, "commit": "c"*40}]), \
                 patch.object(provenance, "capture_build_association", return_value=association), \
                 patch.object(provenance.subprocess, "run", side_effect=self.commands(description)):
                with self.assertRaisesRegex(ValueError, "source changed"):
                    provenance.prepare_build_receipt(source, build, binary, output, jobs=1)
                self.assertFalse(output.exists())

    def test_successful_build_receipt_rejects_failed_receipts_and_changed_link_inputs(self):
        with tempfile.TemporaryDirectory(prefix="approximation-preflight-") as temporary:
            source, build, binary, library, snapshot, description, association = self.inputs(Path(temporary))
            output = build/"receipt.json"
            with patch.object(provenance.source_contract, "inspect_clean_source", return_value=snapshot), \
                 patch.object(provenance, "capture_build_association", return_value=association), \
                 patch.object(provenance.subprocess, "run", side_effect=self.commands(description)) as run:
                value = provenance.prepare_build_receipt(source, build, binary, output, jobs=1)
                self.assertEqual(value["build_invocation"]["exit_code"], 0)
                self.assertEqual(value["build_invocation"]["argv"],
                    [str(Path(sys.executable).resolve()), "--build", str(build), "--target",
                     "approximation_bench_harness", "--parallel", "1"])
                self.assertEqual(run.call_count, 2)  # ordinary build, then build description only
                self.assertFalse(value["build_association"]["association"]["controlled_rebuild_attested"])
                self.assertEqual(provenance.load_build_receipt(output, source, build, binary), value)
                with self.assertRaisesRegex(ValueError, "already exists"):
                    provenance.prepare_build_receipt(source, build, binary, output, jobs=1)
                self.assertEqual(run.call_count, 2)
                library.write_bytes(b"changed library after successful build")
                with self.assertRaisesRegex(ValueError, "build input changed"):
                    provenance.load_build_receipt(output, source, build, binary)
                library.write_bytes(b"library linked during the build")
                failed = json.loads(output.read_text())
                failed["build_invocation"]["exit_code"] = 9
                failed["sha256"] = campaign.digest({k: v for k, v in failed.items() if k != "sha256"})
                output.write_text(json.dumps(failed))
                with self.assertRaisesRegex(ValueError, "successful build"):
                    provenance.load_build_receipt(output, source, build, binary)

    @staticmethod
    def commands(description):
        def run(argv, **kwargs):
            if "--build" in argv: return subprocess.CompletedProcess(argv, 0, stdout="built target", stderr="")
            if "--describe-build" in argv: return subprocess.CompletedProcess(argv, 0, stdout=json.dumps(description), stderr="")
            raise AssertionError("unexpected process launch in preflight")
        return run

    @staticmethod
    def inputs(root):
        source, build = root/"source", root/"build"
        source.mkdir()
        build.mkdir()
        binary = build/"test"/"qsp_tools"/"approximation_bench_harness"
        binary.parent.mkdir(parents=True)
        binary.write_bytes(b"compiled executable")
        library = build/"libproject.a"
        library.write_bytes(b"library linked during the build")
        (build/"CMakeCache.txt").write_text(
            f"CMAKE_COMMAND:INTERNAL={Path(sys.executable).resolve()}\n"
            f"CMAKE_CXX_COMPILER:FILEPATH={Path(sys.executable).resolve()}\nCMAKE_GENERATOR:INTERNAL=Ninja\n"
            f"CMAKE_HOME_DIRECTORY:INTERNAL={source}\nCMAKE_CACHEFILE_DIR:INTERNAL={build}\n")
        snapshot = {"repository_root": str(source), "commit": "a"*40, "tree": "b"*40, "clean": True}
        description = {"source_directory": str(source), "build_directory": str(build),
                       "source_commit": snapshot["commit"], "source_tree": snapshot["tree"],
                       "source_clean_at_configure": True, "compiler": "fixture compiler",
                       "hpx": "fixture HPX", "fft_backend": "fixture FFT",
                       "identity_scope": "configure_time_source_identity"}
        association = {"source_snapshot": snapshot,
                       "association": {"source_directory": str(source), "build_directory": str(build),
                                       "source_commit": snapshot["commit"], "source_tree": snapshot["tree"],
                                       "controlled_rebuild_attested": False},
                       "files": [{"path": str(path), "sha256": campaign.file_sha256(path)}
                                 for path in (binary, library, build/"CMakeCache.txt")]}
        return source, build, binary, library, snapshot, description, association


if __name__ == "__main__":
    unittest.main()
