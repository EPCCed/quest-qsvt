from __future__ import annotations

import copy
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest import mock

import dependency_provenance as runner
import dependency_provenance as contract
from dependency_provenance import CampaignRunError


class DependencyProvenanceTests(unittest.TestCase):
    def test_openmp_runtime_version_is_derived_from_the_linked_library(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            library = root / "Cellar" / "libomp" / "22.1.0" / "lib" / "libomp.dylib"
            library.parent.mkdir(parents=True)
            library.write_bytes(b"runtime")

            observed = runner.inspect_openmp_runtime_identity(
                library, platform_name="darwin"
            )

            self.assertEqual(observed["name"], "libomp")
            self.assertEqual(observed["version"], "22.1.0")
            self.assertEqual(observed["absolute_path"], str(library.resolve()))
            self.assertEqual(
                observed["sha256"], hashlib.sha256(b"runtime").hexdigest()
            )
            unknown = root / "libomp.dylib"
            unknown.write_bytes(b"runtime")
            with self.assertRaisesRegex(CampaignRunError, "version"):
                runner.inspect_openmp_runtime_identity(
                    unknown, platform_name="darwin"
                )


    def test_linux_openmp_runtime_identity_supports_libgomp_and_libomp(self) -> None:
        """Catches retaining Homebrew path semantics for Linux runtimes."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            for filename, name, version in (
                ("libgomp.so.1.0.0", "libgomp", "1.0.0"),
                ("libomp.so.5", "libomp", "5"),
            ):
                with self.subTest(filename=filename):
                    library = root / filename
                    library.write_bytes(filename.encode())
                    observed = runner.inspect_openmp_runtime_identity(
                        library, platform_name="linux"
                    )
                    self.assertEqual(observed["name"], name)
                    self.assertEqual(observed["version"], version)
                    self.assertEqual(
                        observed["absolute_path"], str(library.resolve())
                    )
                    self.assertEqual(
                        observed["sha256"],
                        hashlib.sha256(filename.encode()).hexdigest(),
                    )

            unknown = root / "libiomp5.so"
            unknown.write_bytes(b"runtime")
            with self.assertRaisesRegex(CampaignRunError, "runtime"):
                runner.inspect_openmp_runtime_identity(
                    unknown, platform_name="linux"
                )


    def test_dependency_provenance_rehashes_every_declared_file(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            first = root / "eigen" / "include" / "Eigen" / "Core"
            second = root / "fmt" / "lib" / "libfmt.a"
            first.parent.mkdir(parents=True)
            second.parent.mkdir(parents=True)
            first.write_text("header\n")
            second.write_text("library\n")
            roots = [
                {"id": "dependency_0", "absolute_path": str((root / "eigen").resolve())},
                {"id": "dependency_1", "absolute_path": str((root / "fmt").resolve())},
            ]
            files = [
                {"root_id": "dependency_0", "path": "include/Eigen/Core", "kind": "header", "sha256": hashlib.sha256(first.read_bytes()).hexdigest()},
                {"root_id": "dependency_1", "path": "lib/libfmt.a", "kind": "library", "sha256": hashlib.sha256(second.read_bytes()).hexdigest()},
            ]
            payload = {"roots": roots, "identity_files": files}
            build = {
                "dependency_provenance": {**payload, "canonical_sha256": runner._canonical_sha256(payload)},
                "dependency_set_sha256": runner._canonical_sha256(payload),
            }
            self.assertEqual(runner.verify_dependency_provenance(build), build["dependency_provenance"])
            second.write_text("mutated\n")
            with self.assertRaisesRegex(CampaignRunError, "dependency provenance"):
                runner.verify_dependency_provenance(build)


    def test_nix_wrapper_records_underlying_compiler_and_support_tree(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            wrapper = root / "wrapper" / "bin" / "clang++"
            support = root / "wrapper" / "nix-support"
            underlying = root / "clang" / "bin" / "clang++"
            wrapper.parent.mkdir(parents=True)
            support.mkdir(parents=True)
            underlying.parent.mkdir(parents=True)
            wrapper.write_text("wrapper\n")
            alias = root / "profile" / "bin" / "c++"
            alias.parent.mkdir(parents=True)
            alias.symlink_to(wrapper)
            underlying.write_text("compiler\n")
            (support / "orig-cc").write_text(str(root / "clang") + "\n")
            (support / "cc-cflags").write_text("-isystem /nix/store/libcxx/include\n")
            resolved, files = runner._compiler_wrapper_inputs(alias)
            self.assertEqual(resolved, underlying.resolve())
            self.assertEqual({path.name for path in files}, {"orig-cc", "cc-cflags"})


    def test_consumed_dependency_inputs_must_all_be_attested(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            header = root / "include" / "known.hpp"
            hidden = root / "include" / "hidden.hpp"
            header.parent.mkdir(parents=True)
            header.write_text("known\n")
            hidden.write_text("hidden\n")
            payload = {
                "roots": [{"id": "dependency_0", "absolute_path": str(root)}],
                "identity_files": [{"root_id": "dependency_0", "path": "include/known.hpp", "kind": "header", "sha256": hashlib.sha256(header.read_bytes()).hexdigest()}],
            }
            build = {
                "dependency_provenance": {**payload, "canonical_sha256": runner._canonical_sha256(payload)},
                "toolchain_provenance": {"environment": {}, "compilers": {}},
            }
            with self.assertRaisesRegex(CampaignRunError, "unattested"):
                runner.verify_dependency_usage_attested(
                    build=build, compilation_inputs=[header, hidden], link_argv=[]
                )

            outside = root.parent / f"{root.name}-outside.hpp"
            outside.write_text("outside\n")
            try:
                with self.assertRaisesRegex(CampaignRunError, "unattested"):
                    runner.verify_dependency_usage_attested(
                        build=build, compilation_inputs=[outside], link_argv=[]
                    )
            finally:
                outside.unlink(missing_ok=True)

    def test_pinned_nix_compiler_headers_include_libc_symlink_closure(self) -> None:
        """Real -MD inputs include compiler, libc, and libc's kernel headers."""
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
            gcc = root / "gcc"
            wrapper_root = root / "gcc-wrapper"
            underlying = gcc / "bin/cxx"
            wrapper = wrapper_root / "bin/cxx"
            support = wrapper_root / "nix-support"
            intrinsic = gcc / "lib/gcc/x86_64-linux-gnu/16.2.0/include"
            fixed = intrinsic.with_name("include-fixed")
            libc = root / "libc-dev"
            kernel = root / "linux-headers/include/linux"
            for directory_path in (underlying.parent, wrapper.parent, support, intrinsic, fixed, libc / "include", kernel):
                directory_path.mkdir(parents=True, exist_ok=True)
            underlying.write_text(
                "#!/bin/sh\ncase \"$1\" in\n"
                "--version) printf 'g++ (fixture) 16.2.0\\n' ;;\n"
                "-dumpmachine) printf 'x86_64-linux-gnu\\n' ;;\n"
                f"-print-file-name=include) printf '{intrinsic}\\n' ;;\n"
                f"-print-file-name=include-fixed) printf '{fixed}\\n' ;;\n"
                "esac\n"
            )
            wrapper.write_text(f'#!/bin/sh\nexec "{underlying}" "$@"\n')
            underlying.chmod(0o755)
            wrapper.chmod(0o755)
            (support / "orig-cc").write_text(str(gcc) + "\n")
            (support / "orig-libc-dev").write_text(str(libc) + "\n")
            (support / "libc-cflags").write_text(f"-idirafter {libc / 'include'} -idirafter {fixed}\n")
            headers = [gcc / "include/c++/16.2.0/vector", intrinsic / "stddef.h", libc / "include/stdio.h", kernel / "types.h"]
            for header in headers:
                header.parent.mkdir(parents=True, exist_ok=True)
                header.write_text("fixture system header\n")
            link = libc / "include/linux"
            link.symlink_to(kernel, target_is_directory=True)
            dependencies = root / "dependencies"
            dependencies.mkdir()
            (dependencies / "package.cmake").write_text("# declared unrelated dependency\n")
            build = {**runner.capture_dependencies([dependencies]), "toolchain_provenance": runner.capture_toolchain(wrapper, wrapper, {})}
            captured = {item["absolute_path"] for item in build["toolchain_provenance"]["compilers"]["cxx"]["support_files"]}
            self.assertTrue({str(path) for path in headers}.issubset(captured))
            runner.verify_toolchain_provenance(build)
            self.assertEqual(
                runner.verify_dependency_usage_attested(build=build, compilation_inputs=[*headers[:-1], link / "types.h"], link_argv=[]),
                sorted(str(path) for path in headers),
            )
            for header in headers:
                with self.subTest(drift=header):
                    original = header.read_bytes()
                    header.write_bytes(original + b"changed\n")
                    with self.assertRaises(CampaignRunError):
                        runner.verify_toolchain_provenance(build)
                    header.write_bytes(original)
            injected = root / "unattested.hpp"
            injected.write_text("injected input\n")
            with self.assertRaises(CampaignRunError):
                runner.verify_dependency_usage_attested(build=build, compilation_inputs=[injected], link_argv=[])
            other_kernel = root / "other-kernel/include/linux"
            other_kernel.mkdir(parents=True)
            (other_kernel / "types.h").write_bytes(headers[-1].read_bytes())
            link.unlink()
            link.symlink_to(other_kernel, target_is_directory=True)
            with self.assertRaises(CampaignRunError):
                runner.verify_toolchain_provenance(build)
            link.unlink()
            link.symlink_to(kernel, target_is_directory=True)
            (kernel / "new.h").write_text("new compiler input\n")
            with self.assertRaises(CampaignRunError):
                runner.verify_toolchain_provenance(build)


    def test_compiler_header_retarget_rejects_an_already_inventoried_terminal(self) -> None:
        """Include-path meaning must survive even when terminal sets do not change."""
        for kind in ("file", "directory"):
            with self.subTest(kind=kind), tempfile.TemporaryDirectory() as directory:
                root = Path(directory).resolve()
                gcc = root / "gcc"
                underlying = gcc / "bin/cxx"
                wrapper = root / "gcc-wrapper/bin/cxx"
                support = wrapper.parent.parent / "nix-support"
                libc = root / "libc-dev"
                include = libc / "include"
                for path in (underlying.parent, gcc / "lib/gcc", wrapper.parent, support, include):
                    path.mkdir(parents=True)
                underlying.write_text(
                    '#!/bin/sh\ncase "$1" in\n'
                    "--version) printf 'g++ (fixture) 16.2.0\\n' ;;\n"
                    "-dumpmachine) printf 'x86_64-linux-gnu\\n' ;;\n"
                    '-print-file-name=*) printf "%s\\n" "${1#-print-file-name=}" ;;\n'
                    "esac\n"
                )
                wrapper.write_text(f'#!/bin/sh\nexec "{underlying}" "$@"\n')
                underlying.chmod(0o755)
                wrapper.chmod(0o755)
                (support / "orig-cc").write_text(str(gcc) + "\n")
                (support / "orig-libc-dev").write_text(str(libc) + "\n")
                if kind == "file":
                    first, second = include / "a.h", include / "b.h"
                    selected = include / "selected.h"
                    targets = (first, second)
                else:
                    first, second = include / "a/types.h", include / "b/types.h"
                    first.parent.mkdir()
                    second.parent.mkdir()
                    selected = include / "selected"
                    targets = (first.parent, second.parent)
                first.write_text("first header\n")
                second.write_text("second header\n")
                selected.symlink_to(targets[0].name, target_is_directory=kind == "directory")
                build = {"toolchain_provenance": runner.capture_toolchain(wrapper, wrapper, {})}
                self.assertIn(
                    {
                        "absolute_path": str(selected),
                        "target": targets[0].name,
                        "resolved_path": str(targets[0]),
                    },
                    build["toolchain_provenance"]["compilers"]["cxx"]["support_symlinks"],
                )
                runner.verify_toolchain_provenance(build)
                selected.unlink()
                selected.symlink_to(targets[1].name, target_is_directory=kind == "directory")
                with self.assertRaises(CampaignRunError):
                    runner.verify_toolchain_provenance(build)


    def test_consumed_symlinked_header_matches_its_attested_resolved_file(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            output = root / "out"
            development = root / "dev"
            header = output / "include" / "known.hpp"
            header.parent.mkdir(parents=True)
            header.write_text("known\n")
            development.mkdir()
            (development / "include").symlink_to(header.parent)
            payload = {
                "roots": [{"id": "dependency_0", "absolute_path": str(development)}],
                "identity_files": [{
                    "root_id": "dependency_0", "path": "include/known.hpp", "kind": "header",
                    "sha256": hashlib.sha256(header.read_bytes()).hexdigest(),
                }],
            }
            build = {
                "dependency_provenance": {**payload, "canonical_sha256": runner._canonical_sha256(payload)},
                "toolchain_provenance": {"environment": {}, "compilers": {}},
            }
            self.assertEqual(
                runner.verify_dependency_usage_attested(
                    build=build,
                    compilation_inputs=[development / "include" / "known.hpp"],
                    link_argv=[],
                ),
                [str(header.resolve())],
            )


    def test_linked_library_must_resolve_to_an_attested_file(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            library = root / "lib" / "libexample.so"
            library.parent.mkdir()
            library.write_text("library\n")
            payload = {
                "roots": [{"id": "dependency_0", "absolute_path": str(root)}],
                "identity_files": [{
                    "root_id": "dependency_0", "path": "lib/libexample.so", "kind": "library",
                    "sha256": hashlib.sha256(library.read_bytes()).hexdigest(),
                }],
            }
            build = {
                "dependency_provenance": {**payload, "canonical_sha256": runner._canonical_sha256(payload)},
                "toolchain_provenance": {"environment": {}, "compilers": {}},
            }
            self.assertEqual(
                runner.verify_dependency_usage_attested(
                    build=build,
                    compilation_inputs=[],
                    link_argv=["c++", f"-L{library.parent}", "-lexample"],
                    linked_libraries=[library],
                ),
                [str(library.resolve())],
            )
            hidden = root.parent / f"{root.name}-hidden.so"
            hidden.write_text("hidden\n")
            try:
                with self.assertRaisesRegex(CampaignRunError, "unattested"):
                    runner.verify_dependency_usage_attested(
                        build=build,
                        compilation_inputs=[],
                        link_argv=["c++"],
                        linked_libraries=[hidden],
                    )
            finally:
                hidden.unlink(missing_ok=True)


    def test_compile_contracts_match_across_all_routes_after_narrow_normalization(self) -> None:
        configuration_ids = [item[0] for item in contract.CONFIGURATIONS]
        common = {
            "contract_version": "0.2.0",
            "semantic_flags": ["-O3", "-DNDEBUG", "-std=c++23"],
            "effective_release_flags": ["-O3", "-DNDEBUG", "-std=c++23"],
            "definitions": ["COMMON=1", "NDEBUG"],
            "include_search": [
                ["-I", "<HARNESS>"],
                ["-I", "<QUEST_QSVT_HEADERS>"],
                ["-isystem", "<DEPENDENCIES>/include"],
            ],
            "forced_inputs": [["-include", "<HARNESS>/forced.hpp"]],
            "diagnostics": ["-Wall", "-Wextra"],
            "dependency_options": [],
            "operation": {
                "input": "<HARNESS>/nlft_bench_harness.cpp",
                "output": "<OBJECT>",
            },
        }
        stamps = {
            config_id: {
                "configuration_id": config_id,
                "compile": {"normalized_contract": json.loads(json.dumps(common))},
                "link": {
                    "openmp_runtime": (
                        None
                        if config_id in {"baseline", "candidate_openmp_off"}
                        else {
                            "name": "libomp",
                            "version": "22.1.0",
                            "absolute_path": "/opt/openmp/lib/libomp.so.5",
                            "sha256": "a" * 64,
                        }
                    ),
                    "normalized_contract": {
                        "driver": "c++",
                        "semantic_flags": [],
                        "libraries": ["<QUEST_QSVT_LIBRARIES>", "<DEPENDENCIES>"],
                        "output": "<EXECUTABLE>",
                    }
                },
            }
            for config_id in configuration_ids
        }

        digest = runner.compare_compile_contracts(
            stamps, expected_configuration_ids=configuration_ids
        )
        self.assertRegex(digest, r"[0-9a-f]{64}\Z")

        mutations = {
            "definition": ("definitions", ["COMMON=2", "NDEBUG"]),
            "definition order": ("definitions", ["NDEBUG", "COMMON=1"]),
            "include order": (
                "include_search",
                [
                    ["-I", "<QUEST_QSVT_HEADERS>"],
                    ["-I", "<HARNESS>"],
                    ["-isystem", "<DEPENDENCIES>/include"],
                ],
            ),
            "forced include": (
                "forced_inputs",
                [["-include", "<HARNESS>/different.hpp"]],
            ),
        }
        for label, (field, value) in mutations.items():
            with self.subTest(label=label):
                changed = json.loads(json.dumps(stamps))
                changed["candidate_openmp_4"]["compile"]["normalized_contract"][
                    field
                ] = value
                with self.assertRaisesRegex(CampaignRunError, "compile contract"):
                    runner.compare_compile_contracts(
                        changed, expected_configuration_ids=configuration_ids
                    )

        changed = json.loads(json.dumps(stamps))
        changed["candidate_openmp_8"]["link"]["normalized_contract"]["libraries"] = [
            "<QUEST_QSVT_LIBRARIES>",
            "-lunexpected",
        ]
        with self.assertRaisesRegex(CampaignRunError, "link contract"):
            runner.compare_compile_contracts(
                changed, expected_configuration_ids=configuration_ids
            )

        changed = json.loads(json.dumps(stamps))
        changed["candidate_openmp_8"]["link"]["openmp_runtime"][
            "absolute_path"
        ] = "/different/lib/libomp.so.5"
        changed["candidate_openmp_8"]["link"]["openmp_runtime"]["sha256"] = "b" * 64
        with self.assertRaisesRegex(CampaignRunError, "OpenMP runtime"):
            runner.compare_compile_contracts(
                changed, expected_configuration_ids=configuration_ids
            )

        missing = json.loads(json.dumps(stamps))
        del missing["candidate_openmp_11"]
        with self.assertRaisesRegex(CampaignRunError, "configuration set"):
            runner.compare_compile_contracts(
                missing, expected_configuration_ids=configuration_ids
            )


    def test_autodiff_proxy_must_be_real_build_owned_and_exact(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            dependency = root / "dependency"
            autodiff = dependency / "include/autodiff"
            header = autodiff / "forward/dual.hpp"
            header.parent.mkdir(parents=True)
            header.write_text("external autodiff\n")
            build = root / "build"
            build.mkdir()
            outside = root / "outside" / "nlft_bench_external_autodiff_include"
            outside.mkdir(parents=True)
            (outside / "autodiff").symlink_to(
                autodiff, target_is_directory=True
            )
            roots = {
                "harness": root / "harness",
                "source": root / "source",
                "build": build,
                "install": root / "install",
                "dependency_0": dependency,
            }

            with self.assertRaisesRegex(CampaignRunError, "outside the build"):
                runner._external_autodiff_proxy_identity(outside, roots)

            proxy = build / "nlft_bench_external_autodiff_include"
            proxy.symlink_to(outside, target_is_directory=True)
            with self.assertRaisesRegex(CampaignRunError, "proxy is missing"):
                runner._external_autodiff_proxy_identity(proxy, roots)
            proxy.unlink()
            proxy.mkdir()
            (proxy / "autodiff").symlink_to(autodiff, target_is_directory=True)
            (proxy / "extra").write_text("forbidden\n")
            with self.assertRaisesRegex(CampaignRunError, "inventory"):
                runner._external_autodiff_proxy_identity(proxy, roots)
            (proxy / "extra").unlink()

            different = dependency / "include/different_autodiff"
            different_header = different / "forward/dual.hpp"
            different_header.parent.mkdir(parents=True)
            different_header.write_text("different implementation\n")
            (proxy / "autodiff").unlink()
            (proxy / "autodiff").symlink_to(different, target_is_directory=True)
            self.assertEqual(
                runner._external_autodiff_proxy_identity(proxy, roots),
                "<DEPENDENCY_0>/include/different_autodiff",
            )


    def test_link_contract_is_complete_and_rejects_unknown_driver_arguments(self) -> None:
        roots = {
            "harness": Path("/candidate/test/qsp_tools"),
            "source": Path("/candidate"),
            "build": Path("/candidate/build"),
            "install": Path("/candidate/install"),
            "dependencies": Path("/deps"),
        }
        argv = [
            "/exact/clang++",
            "-O3",
            "-DNDEBUG",
            "-arch",
            "arm64",
            "-Wl,-search_paths_first",
            "/candidate/build/CMakeFiles/harness.o",
            "-o",
            "/candidate/build/nlft_bench_harness",
            "/candidate/build/lib/libqsp_solver.a",
            "/candidate/build/lib/libqsp_utils.a",
            "/deps/arm64-osx/lib/libfmt.a",
            "-framework",
            "Accelerate",
        ]

        observed = runner.normalize_link_contract(
            argv,
            expected_compiler=Path("/exact/clang++"),
            roots=roots,
            expected_object=Path("/candidate/build/CMakeFiles/harness.o"),
        )

        self.assertEqual(observed["output"], "<EXECUTABLE>")
        self.assertEqual(observed["objects"], ["<HARNESS_OBJECT>"])
        self.assertEqual(
            observed["libraries"],
            [
                "<QUEST_QSVT_LIBRARY>/libqsp_solver.a",
                "<QUEST_QSVT_LIBRARY>/libqsp_utils.a",
                "<DEPENDENCY_LIBRARY>/arm64-osx/lib/libfmt.a",
                "-framework",
                "Accelerate",
            ],
        )
        self.assertEqual(
            observed["semantic_flags"],
            ["-O3", "-DNDEBUG", "-arch", "arm64", "-Wl,-search_paths_first"],
        )

        for definition in (["-UNDEBUG"], ["-D", "NDEBUG"], ["-U", "NDEBUG"]):
            with self.subTest(link_definition=definition):
                changed = [*argv[:2], *definition, *argv[3:]]
                accepted = runner.normalize_link_contract(
                    changed,
                    expected_compiler=Path("/exact/clang++"),
                    roots=roots,
                    expected_object=Path("/candidate/build/CMakeFiles/harness.o"),
                )
                self.assertEqual(
                    accepted["semantic_flags"][: 1 + len(definition)],
                    ["-O3", *definition],
                )

        for definition in (["-DOTHER"], ["-UOTHER"], ["-D", "OTHER"]):
            with self.subTest(rejected_link_definition=definition):
                changed = [*argv[:2], *definition, *argv[3:]]
                with self.assertRaisesRegex(CampaignRunError, "unclassified link"):
                    runner.normalize_link_contract(
                        changed,
                        expected_compiler=Path("/exact/clang++"),
                        roots=roots,
                        expected_object=Path("/candidate/build/CMakeFiles/harness.o"),
                    )

        with self.assertRaisesRegex(CampaignRunError, "aggregate qsp_tools"):
            runner.normalize_link_contract(
                [*argv[:-2], "/candidate/build/lib/libqsp_tools.a", *argv[-2:]],
                expected_compiler=Path("/exact/clang++"),
                roots=roots,
                expected_object=Path("/candidate/build/CMakeFiles/harness.o"),
            )

        with self.assertRaisesRegex(CampaignRunError, "unclassified link option"):
            runner.normalize_link_contract(
                [*argv[:-2], "--mystery-link-mode", *argv[-2:]],
                expected_compiler=Path("/exact/clang++"),
                roots=roots,
                expected_object=Path("/candidate/build/CMakeFiles/harness.o"),
            )

        for label, changed in {
            "replacement": [
                *argv[:6],
                "/candidate/build/CMakeFiles/different.o",
                *argv[7:],
            ],
            "additional": [
                *argv[:6],
                "/candidate/build/CMakeFiles/additional.o",
                *argv[6:],
            ],
        }.items():
            with self.subTest(link_object_mutation=label):
                with self.assertRaisesRegex(CampaignRunError, "harness object"):
                    runner.normalize_link_contract(
                        changed,
                        expected_compiler=Path("/exact/clang++"),
                        roots=roots,
                        expected_object=Path(
                            "/candidate/build/CMakeFiles/harness.o"
                        ),
                    )


    def test_linux_openmp_link_contributions_normalize_without_hiding_drift(self) -> None:
        """Catches treating libgomp/libomp route-only flags as algorithmic drift."""
        roots = {
            "harness": Path("/campaign/method"),
            "source": Path("/campaign/source"),
            "build": Path("/campaign/build"),
            "install": Path("/campaign/install"),
            "dependencies": Path("/campaign/dependencies"),
        }
        compiler = Path("/exact/clang++")
        object_file = Path("/campaign/build/CMakeFiles/harness.o")
        common = [
            str(compiler),
            "-O3",
            str(object_file),
            "/campaign/build/lib/libqsp_solver.a",
            "-o",
            "/campaign/build/nlft_bench_harness",
        ]

        baseline = runner.normalize_link_contract(
            common,
            expected_compiler=compiler,
            roots=roots,
            expected_object=object_file,
        )
        libomp = runner.normalize_link_contract(
            [*common[:2], "-fopenmp=libomp", "-lomp", *common[2:]],
            expected_compiler=compiler,
            roots=roots,
            expected_object=object_file,
            openmp_runtime=Path("/campaign/dependencies/lib/libomp.so.5"),
        )
        libgomp = runner.normalize_link_contract(
            [*common[:2], "-fopenmp", "-pthread", "-lgomp", *common[2:]],
            expected_compiler=compiler,
            roots=roots,
            expected_object=object_file,
            openmp_runtime=Path("/campaign/dependencies/lib/libgomp.so.1"),
        )
        explicit_libgomp = runner.normalize_link_contract(
            [*common[:2], "-fopenmp=libgomp", "-lgomp", *common[2:]],
            expected_compiler=compiler,
            roots=roots,
            expected_object=object_file,
            openmp_runtime=Path("/campaign/dependencies/lib/libgomp.so.1"),
        )
        versioned_runtime = Path(
            "/campaign/dependencies/lib/libgomp.so.1.0.0"
        )
        exact_versioned = runner.normalize_link_contract(
            [*common[:2], str(versioned_runtime), *common[2:]],
            expected_compiler=compiler,
            roots=roots,
            expected_object=object_file,
            openmp_runtime=versioned_runtime,
        )
        runtime = Path("/campaign/dependencies/lib/libomp.so.5")
        runtime_directory = runtime.parent
        runtime_search_forms = (
            [f"-L{runtime_directory}"],
            ["-L", str(runtime_directory)],
            [f"-Wl,-rpath,{runtime_directory}"],
            ["-Xlinker", "-rpath", "-Xlinker", str(runtime_directory)],
        )

        self.assertEqual(libomp, baseline)
        self.assertEqual(libgomp, baseline)
        self.assertEqual(explicit_libgomp, baseline)
        self.assertEqual(exact_versioned, baseline)
        for search_form in runtime_search_forms:
            with self.subTest(openmp_runtime_search=search_form):
                observed = runner.normalize_link_contract(
                    [
                        *common[:2],
                        "-fopenmp=libomp",
                        "-lomp",
                        *search_form,
                        *common[2:],
                    ],
                    expected_compiler=compiler,
                    roots=roots,
                    expected_object=object_file,
                    openmp_runtime=runtime,
                )
                self.assertEqual(observed, baseline)
        wrong_directory = Path("/campaign/dependencies/unrelated")
        for search_form in (
            [f"-L{wrong_directory}"],
            ["-L", str(wrong_directory)],
            [f"-Wl,-rpath,{wrong_directory}"],
            ["-Xlinker", "-rpath", "-Xlinker", str(wrong_directory)],
            [f"-Wl,-rpath,{runtime_directory}:"],
            ["-Xlinker", "-rpath", "-Xlinker", f"{runtime_directory}:"],
        ):
            with self.subTest(unrelated_runtime_search=search_form):
                observed = runner.normalize_link_contract(
                    [
                        *common[:2],
                        "-fopenmp=libomp",
                        "-lomp",
                        *search_form,
                        *common[2:],
                    ],
                    expected_compiler=compiler,
                    roots=roots,
                    expected_object=object_file,
                    openmp_runtime=runtime,
                )
                self.assertNotEqual(observed, baseline)
        with self.assertRaisesRegex(CampaignRunError, "OpenMP link"):
            runner.normalize_link_contract(
                [*common[:2], "-pthread", *common[2:]],
                expected_compiler=compiler,
                roots=roots,
                expected_object=object_file,
                openmp_runtime=Path(
                    "/campaign/dependencies/lib/libgomp.so.1"
                ),
            )
        with self.assertRaisesRegex(CampaignRunError, "OpenMP link"):
            runner.normalize_link_contract(
                [*common[:2], "-lgomp", *common[2:]],
                expected_compiler=compiler,
                roots=roots,
                expected_object=object_file,
                openmp_runtime=Path(
                    "/campaign/dependencies/lib/libomp.so.5"
                ),
            )
        changed = runner.normalize_link_contract(
            [*common[:2], "-lunrelated", *common[2:]],
            expected_compiler=compiler,
            roots=roots,
            expected_object=object_file,
        )
        self.assertNotEqual(changed, baseline)

        common_compile = {"contract_version": "test"}
        stamps = {
            configuration_id: {
                "configuration_id": configuration_id,
                "compile": {"normalized_contract": common_compile},
                "link": {
                    "openmp_runtime": (
                        None
                        if configuration_id in {"baseline", "candidate_openmp_off"}
                        else {
                            "name": "libgomp",
                            "version": "1.0.0",
                            "absolute_path": "/opt/openmp/lib/libgomp.so.1.0.0",
                            "sha256": "a" * 64,
                        }
                    ),
                    "normalized_contract": (
                        baseline
                        if configuration_id in {"baseline", "candidate_openmp_off"}
                        else libgomp
                    )
                },
            }
            for configuration_id, _, _ in contract.CONFIGURATIONS
        }
        configuration_ids = [item[0] for item in contract.CONFIGURATIONS]
        self.assertRegex(
            runner.compare_compile_contracts(
                stamps, expected_configuration_ids=configuration_ids
            ),
            r"[0-9a-f]{64}\Z",
        )
        stamps["candidate_openmp_11"]["link"]["normalized_contract"] = changed
        with self.assertRaisesRegex(CampaignRunError, "link contract differs"):
            runner.compare_compile_contracts(
                stamps, expected_configuration_ids=configuration_ids
            )


    def test_multiple_dependency_prefixes_bind_order_headers_libraries_and_configs(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            prefixes = [root / 'eigen', root / 'hpx']
            files = [prefixes[0] / 'include/Eigen/Core', prefixes[1] / 'lib/libhpx.so', prefixes[1] / 'lib/cmake/HPX/HPXConfig.cmake']
            for path in files:
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(path.name)
            build = runner.capture_dependencies(prefixes)
            self.assertEqual(build['dependency_prefixes'], [str(prefix.resolve()) for prefix in prefixes])
            self.assertEqual({f['kind'] for f in build['dependency_provenance']['identity_files']}, {'header', 'library', 'metadata'})
            self.assertNotEqual(build['dependency_set_sha256'], runner.capture_dependencies(list(reversed(prefixes)))['dependency_set_sha256'])
            runner.verify_dependency_provenance(build)
            for path in files:
                original = path.read_bytes()
                path.write_bytes(original + b'changed')
                with self.subTest(path=path), self.assertRaisesRegex(CampaignRunError, 'provenance mismatch'):
                    runner.verify_dependency_provenance(build)
                path.write_bytes(original)

    def test_recorded_compiler_and_configuration_bytes_are_revalidated(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            compiler = root / 'clang'
            config = root / 'clang.cfg'
            compiler.write_text('#!/bin/sh\nexit 0\n')
            compiler.chmod(0o755)
            config.write_text('-stdlib=libc++\n')
            with mock.patch.object(runner, '_compiler_configuration_files', return_value=[config]):
                build = {'toolchain_provenance': runner.capture_toolchain(compiler, compiler, {})}
                runner.verify_toolchain_provenance(build)
                for path in (compiler, config):
                    original = path.read_bytes()
                    path.write_bytes(original + b'\n# changed\n')
                    with self.subTest(path=path), self.assertRaisesRegex(CampaignRunError, 'provenance mismatch'):
                        runner.verify_toolchain_provenance(build)
                    path.write_bytes(original)

    def test_new_compiler_default_configuration_is_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            compiler = root / 'clang'
            compiler.write_text('#!/bin/sh\nexit 0\n')
            compiler.chmod(0o755)
            injected = root / 'clang.cfg'
            injected.write_text('-ffast-math\n')
            with mock.patch.object(runner, '_compiler_configuration_files', return_value=[]):
                build = {'toolchain_provenance': runner.capture_toolchain(compiler, compiler, {})}
            with mock.patch.object(runner, '_compiler_configuration_files', return_value=[injected]):
                with self.assertRaises(CampaignRunError):
                    runner.verify_toolchain_provenance(build)

    def test_frozen_cpm_overlay_preserves_pristine_sources_and_rejects_tampering(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            pristine = root / 'pristine'
            pristine.mkdir()
            (pristine / 'cmake').mkdir()
            (pristine / 'cmake/CPM.cmake').write_text('original downloading bootstrap\n')
            (pristine / 'source.cpp').write_text('int production() { return 42; }\n')
            def git(*args: str) -> str:
                return subprocess.check_output(['git', '-C', str(pristine), *args], text=True).strip()
            git('init', '-q')
            git('add', '.')
            git('-c', 'user.name=Fixture', '-c', 'user.email=fixture@example.invalid', '-c', 'commit.gpgsign=false', 'commit', '-qm', 'fixture')
            original_commit = git('rev-parse', 'HEAD')
            method = root / 'method'
            patch = method / runner.BASELINE_OVERLAY
            patch.parent.mkdir(parents=True)
            patch.write_bytes((Path(__file__).parent / 'baseline_overlay/CPM.cmake').read_bytes())
            overlay = {'base_commit': original_commit, 'patch_path': str(runner.BASELINE_OVERLAY), 'patch_sha256': hashlib.sha256(patch.read_bytes()).hexdigest(), 'allowed_modified_paths': ['cmake/CPM.cmake']}
            copied = runner.materialize_baseline_source_overlay(pristine_source=pristine, method_source=method, destination=root / 'materialized', overlay=overlay)
            self.assertEqual(git('status', '--porcelain'), '')
            self.assertEqual((pristine / 'cmake/CPM.cmake').read_text(), 'original downloading bootstrap\n')
            self.assertEqual((copied / 'source.cpp').read_bytes(), (pristine / 'source.cpp').read_bytes())
            for relative in ('source.cpp', 'cmake/CPM.cmake'):
                path = copied / relative
                original = path.read_bytes()
                path.write_bytes(original + b'tampered\n')
                with self.subTest(path=relative), self.assertRaises(CampaignRunError):
                    runner.verify_baseline_source_overlay(pristine_source=pristine, materialized_source=copied, overlay=overlay)
                path.write_bytes(original)
            (copied / 'injected.cpp').write_text('extra source\n')
            with self.assertRaisesRegex(CampaignRunError, 'inventory'):
                runner.verify_baseline_source_overlay(pristine_source=pristine, materialized_source=copied, overlay=overlay)

    def test_dependency_directory_symlinks_are_recorded_and_cycles_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            prefix = root / 'dev'
            output = root / 'out'
            prefix.mkdir()
            (output / 'include').mkdir(parents=True)
            (output / 'include/library.hpp').write_text('header bytes')
            (prefix / 'include').symlink_to(output / 'include', target_is_directory=True)
            build = runner.capture_dependencies([prefix])
            self.assertEqual([record['path'] for record in build['dependency_provenance']['identity_files']], ['include/library.hpp'])
            runner.verify_dependency_provenance(build)
            (output / 'include/cycle').symlink_to(prefix, target_is_directory=True)
            with self.assertRaises(CampaignRunError):
                runner.capture_dependencies([prefix])

    def test_overlay_cannot_expand_its_own_allowed_changes(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            overlay = {'base_commit': 'a' * 40, 'patch_path': str(runner.BASELINE_OVERLAY), 'patch_sha256': 'b' * 64, 'allowed_modified_paths': ['cmake/CPM.cmake', 'source.cpp']}
            with self.assertRaises(CampaignRunError):
                runner.verify_baseline_source_overlay(pristine_source=root, materialized_source=root, overlay=overlay)


if __name__ == '__main__':
    unittest.main()
