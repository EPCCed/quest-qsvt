from __future__ import annotations
import copy
import hashlib
from pathlib import Path
import tempfile
import unittest
from unittest import mock

import dependency_provenance as dependencies
import native_build_contract as native


class NativeOrderedContractTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.source = self.root / "source"
        self.tu = self.source / "test/qsp_tools/nlft_bench_harness.cpp"
        self.tu.parent.mkdir(parents=True)
        self.tu.write_text("int main() {}\n")
        self.prefix = self.root / "dependencies"
        for name in ("include/autodiff", "alternate/autodiff"):
            path = self.prefix / name / "forward/dual.hpp"
            path.parent.mkdir(parents=True)
            path.write_text("// external autodiff\n")
        self.build = {
            "implementation_id": "native", "fft_backend": "pocketfft",
            "instrumentation_kind": "none", "instrumentation_identity_sha256": "1" * 64,
            "allocator_identity_sha256": "2" * 64, "task_runtime": "none",
            "provenance": {
                "runtime": None,
                "compiler": {"cxx_executable": "/compiler"},
                "build": {"dependency_prefixes": [str(self.prefix)], "configure_release_flags": ["-O3", "-DNDEBUG"], "interprocedural_optimization": False},
            },
        }

    def fixture(self, name: str, *, flags="", definitions="-DFIXTURE=1"):
        directory = self.source / "out/build" / name
        directory.mkdir(parents=True)
        (directory / "generated").mkdir()
        (directory / "harness").write_bytes(b"fixture binary")
        header = directory / "generated/header.hpp"
        header.write_text("// generated\n")
        (directory / "build.ninja").write_text(
            f"build obj.o: CXX_COMPILER {self.tu}\n"
            f"  FLAGS = -O3 -DNDEBUG {flags}\n"
            f"  DEFINES = {definitions}\n"
            f"  INCLUDES = -I{self.source}/src/include -I{directory}/generated -isystem {self.prefix}/include\n"
            "build harness: CXX_EXECUTABLE_LINKER obj.o\n"
            "  FLAGS = -O3 -DNDEBUG\n"
            f"  LINK_LIBRARIES = {directory}/libproject.a {self.prefix}/libdependency.a\n"
        )
        return {
            "build_dir": str(directory),
            "rules": {
                "compile_inputs": [{"object_output": "obj.o", "resolved_path": str(self.tu)}],
                "artifact_edges": [{"rule": "CXX_EXECUTABLE_LINKER", "outputs": ["harness"]}],
            },
            "dependency_usage": [
                {"path": str(header), "sha256": hashlib.sha256(header.read_bytes()).hexdigest()},
                {"path": str(self.tu), "sha256": hashlib.sha256(self.tu.read_bytes()).hexdigest()},
            ],
        }

    def normalize(self, evidence, **kwargs):
        return native.ordered_harness_contract(
            evidence, translation_unit=self.tu,
            project_roots=(self.source, Path(evidence["build_dir"])),
            build=self.build, **kwargs,
        )

    def test_sibling_build_directories_preserve_generated_header_identity(self):
        first = self.normalize(self.fixture("first"))
        second = self.normalize(self.fixture("second"))
        self.assertEqual(first, second)
        self.assertIn(["-I", "<PROJECT_1>/generated"], first["project_include_order"])
        self.assertIn({"path": "<PROJECT_1>/generated/header.hpp", "sha256": hashlib.sha256(b"// generated\n").hexdigest()}, first["project_input_identities"])

    def test_flags_proxy_preserves_exact_target_and_rejects_extra_entries(self):
        evidence = self.fixture("proxy", definitions="-DFIXTURE=1 -DQUEST_QSVT_BENCH_EXTERNAL_AUTODIFF_OVERRIDE=1")
        directory = Path(evidence["build_dir"])
        proxy = directory / "nlft_bench_external_autodiff_include"
        proxy.mkdir()
        link = proxy / "autodiff"
        link.symlink_to(self.prefix / "include/autodiff")
        ninja = directory / "build.ninja"
        ninja.write_text(ninja.read_text().replace("FLAGS = -O3 -DNDEBUG", f"FLAGS = -O3 -DNDEBUG -I{proxy}", 1))
        first = self.normalize(evidence)
        self.assertIn("-I<AUTODIFF_PROXY>/<DEPENDENCY_0>/include/autodiff", first["compile_flags"])
        link.unlink()
        link.symlink_to(self.prefix / "alternate/autodiff")
        self.assertNotEqual(first, self.normalize(evidence))
        (proxy / "injected.hpp").write_text("// injection")
        with self.assertRaisesRegex(dependencies.CampaignRunError, "inventory"):
            self.normalize(evidence)

    def test_identity_macros_are_exact_and_unknown_definitions_are_preserved(self):
        evidence = self.fixture("macros", definitions='-DQUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256="' + "a" * 64 + '" -DQUEST_QSVT_QSP_RUNTIME_INJECTED=1')
        observed = self.normalize(evidence, expected_build_identity="a" * 64)
        self.assertEqual(observed["definitions"], ["-DQUEST_QSVT_QSP_RUNTIME_INJECTED=1"])
        with self.assertRaisesRegex(dependencies.CampaignRunError, "identity definition"):
            self.normalize(evidence, expected_build_identity="b" * 64)

    def test_native_non_openmp_stamp_rejects_implicit_openmp_linkage(self):
        evidence = self.fixture("implicit")
        evidence["rules"]["linked_files"] = []
        evidence["rules"]["artifact_edges"][0]["variables"] = {"FLAGS": "-O3 -fopenmp=libomp"}
        snapshot = {"repository_root": str(self.source.resolve()), "commit": "a" * 40}
        with mock.patch.object(native.generator, "inspect_clean_source", return_value=snapshot), mock.patch.object(native.frozen, "_build_tree_evidence", return_value=evidence), self.assertRaisesRegex(dependencies.CampaignRunError, "CMAKE_DISABLE_FIND_PACKAGE_OpenMP=ON"):
            native.capture_native_contract(source=self.source, build_directory=Path(evidence["build_dir"]), binary=Path(evidence["build_dir"]) / "harness", build=self.build, configure_command=["cmake"], cmake=Path("/cmake"), ninja=Path("/ninja"))


if __name__ == "__main__":
    unittest.main()
