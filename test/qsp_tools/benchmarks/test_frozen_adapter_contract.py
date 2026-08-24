from __future__ import annotations

import hashlib
import json
import os
import shutil
import subprocess
import tempfile
import unittest
from unittest import mock
from pathlib import Path

import frozen_adapter_contract as frozen


_RELEASE_FLAGS = ["-O3", "-DNDEBUG", "-march=native"]
_REPOSITORY = Path(__file__).resolve().parents[3]


def _fake_frozen_source(root: Path, commit: str) -> Path:
    source = root / "frozen-source"
    git = [
        str(frozen._TRUSTED_GIT),
        "-c",
        "core.fsmonitor=false",
        "-c",
        "core.untrackedCache=false",
        "-c",
        f"core.hooksPath={os.devnull}",
    ]
    subprocess.run(
        [*git, "clone", "-q", "--shared", "--no-checkout", str(_REPOSITORY), str(source)],
        check=True,
        env=frozen._git_environment(),
    )
    subprocess.run(
        [*git, "-C", str(source), "checkout", "-q", "--detach", commit],
        check=True,
        env=frozen._git_environment(),
    )
    return source


def _fake_install(root: Path, version: str) -> tuple[Path, list[Path]]:
    prefix = root / "install"
    contents = {
        "lib/cmake/quest_qsvt/quest_qsvtConfig.cmake": "include(quest_qsvtTargets.cmake)\n",
        "lib/cmake/quest_qsvt/quest_qsvtConfigVersion.cmake": (
            f'set(PACKAGE_VERSION "{version}")\n'
        ),
        "lib/cmake/quest_qsvt/quest_qsvtTargets.cmake": (
            "add_library(quest_qsvt::qsp_utils STATIC IMPORTED)\n"
        ),
        "include/nlft.hpp": "header",
        "include/config/eigen.hpp": "#define EIGEN_POCKETFFT_DEFAULT",
        "lib/libqsp_utils.a": "library",
    }
    files = []
    for relative, content in contents.items():
        path = prefix / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content)
        files.append(path)
    return prefix, files


def _fake_adapter_sources(root: Path) -> tuple[Path, list[Path]]:
    neutral = root / "test/qsp_tools"
    source_dir = neutral / "benchmarks/frozen_adapter"
    source_dir.mkdir(parents=True)
    files = []
    for name in sorted(frozen._ADAPTER_SOURCE_NAMES):
        path = source_dir / name
        path.write_text(f"fixture {name}\n")
        files.append(path)
    for name in sorted(frozen._NEUTRAL_SOURCE_NAMES):
        path = neutral / name
        path.write_text(f"fixture {name}\n")
        files.append(path)
    return source_dir, files


def _fake_toolchain(root: Path) -> dict[str, object]:
    tools = root / "tools"
    tools.mkdir(parents=True)
    runtime = root / "lib/libgcc_s_asneeded.so"
    atomic_runtime = root / "lib/libatomic.so"
    gcc_runtime = root / "lib/libgcc.a"
    gcc_s_runtime = root / "lib/libgcc_s.so.1"
    gcc_s_terminal = root / "lib/libgcc_s-16-20260824.so.1"
    math_runtime = root / "lib/libm.so"
    math_terminal = root / "lib/libm.so.6"
    math_vector = root / "lib/libmvec.so.1"
    runtime.parent.mkdir()
    runtime.write_text("GROUP ( libgcc_s.so.1 -lgcc )\n")
    math_runtime.write_text("GROUP ( libm.so.6 AS_NEEDED ( libmvec.so.1 ) )\n")
    for terminal in (
        atomic_runtime,
        gcc_runtime,
        gcc_s_terminal,
        math_terminal,
        math_vector,
    ):
        terminal.write_bytes(b"!<arch>\nfixture runtime\n")
    gcc_s_runtime.symlink_to(gcc_s_terminal.name)
    files = {
        "cxx": tools / "cxx",
        "cmake": tools / "cmake",
        "ninja": tools / "ninja",
    }
    files["cxx"].write_text(
        "#!/bin/sh\n"
        "case \"$1\" in\n"
        "  -dumpfullversion) printf '16.1.1\\n' ;;\n"
        "  -dumpmachine) printf 'x86_64-linux-gnu\\n' ;;\n"
        f"  -print-file-name=libatomic.so) printf '{atomic_runtime}\\n' ;;\n"
        f"  -print-file-name=libgcc.a) printf '{gcc_runtime}\\n' ;;\n"
        f"  -print-file-name=libgcc_s_asneeded.so) printf '{runtime}\\n' ;;\n"
        f"  -print-file-name=libm.so) printf '{math_runtime}\\n' ;;\n"
        "  -print-file-name=*) printf '%s\\n' \"${1#-print-file-name=}\" ;;\n"
        "  --version) printf 'g++ (fixture) 16.1.1\\n' ;;\n"
        "esac\n"
    )
    files["cmake"].write_text("#!/bin/sh\nprintf 'cmake version 4.1.0\\n'\n")
    files["ninja"].write_text("#!/bin/sh\nprintf '1.13.1\\n'\n")
    for path in files.values():
        path.chmod(0o755)
    vcpkg = root / "vcpkg"
    toolchain_file = vcpkg / "scripts/buildsystems/vcpkg.cmake"
    toolchain_file.parent.mkdir(parents=True)
    toolchain_file.write_text("fixture vcpkg toolchain\n")
    subprocess.run(["git", "init", "-q", str(vcpkg)], check=True)
    subprocess.run(["git", "-C", str(vcpkg), "add", "."], check=True)
    subprocess.run(
        [
            "git",
            "-C",
            str(vcpkg),
            "-c",
            "user.name=Fixture",
            "-c",
            "user.email=fixture@example.invalid",
            "-c",
            "commit.gpgsign=false",
            "commit",
            "-qm",
            "fixture",
        ],
        check=True,
    )
    dependency_manifest = root / "dependency" / "vcpkg.json"
    dependency_manifest.parent.mkdir()
    dependency_manifest.write_text('{}\n')
    installed = root / "vcpkg-installed"
    dependency = installed / "x64-linux/include/dependency.hpp"
    dependency.parent.mkdir(parents=True)
    dependency.write_text("fixture dependency\n")
    dependency_records = frozen.dependency_tree_records(installed)
    git = frozen._TRUSTED_GIT
    return {
        "compiler_id": "GNU",
        "compiler_version": "16.1.1",
        "compiler_target": "x86_64-linux-gnu",
        "cxx_executable": str(files["cxx"].resolve()),
        "cxx_sha256": hashlib.sha256(files["cxx"].read_bytes()).hexdigest(),
        "cmake_executable": str(files["cmake"].resolve()),
        "cmake_version": "cmake version 4.1.0",
        "cmake_sha256": hashlib.sha256(files["cmake"].read_bytes()).hexdigest(),
        "ninja_executable": str(files["ninja"].resolve()),
        "ninja_version": "1.13.1",
        "ninja_sha256": hashlib.sha256(files["ninja"].read_bytes()).hexdigest(),
        "git_executable": str(git),
        "git_version": subprocess.run(
            [str(git), "--version"],
            check=True,
            capture_output=True,
            text=True,
        ).stdout.strip(),
        "git_sha256": hashlib.sha256(git.read_bytes()).hexdigest(),
        "generator": "Ninja",
        "vcpkg_commit": subprocess.run(
            ["git", "-C", str(vcpkg), "rev-parse", "HEAD"],
            check=True,
            capture_output=True,
            text=True,
        ).stdout.strip(),
        "vcpkg_clean": True,
        "vcpkg_root": str(vcpkg.resolve()),
        "vcpkg_toolchain_file": str(toolchain_file.resolve()),
        "vcpkg_toolchain_sha256": hashlib.sha256(toolchain_file.read_bytes()).hexdigest(),
        "vcpkg_installed_dir": str(installed.resolve()),
        "vcpkg_triplet": "x64-linux",
        "dependency_manifest_path": str(dependency_manifest.resolve()),
        "dependency_manifest_sha256": hashlib.sha256(
            dependency_manifest.read_bytes()
        ).hexdigest(),
        "vcpkg_installed_files": dependency_records,
        "dependency_set_sha256": frozen._canonical_sha256(dependency_records),
    }


def _fake_build_tree(
    root: Path,
    name: str,
    *,
    release_flags: list[str] | None = None,
    ipo: bool = False,
    cxx: Path = Path("/usr/bin/g++"),
    cmake: Path | None = None,
    ar: Path = Path("/usr/bin/ar"),
    ranlib: Path = Path("/usr/bin/ranlib"),
    extra_flags: list[str] | None = None,
    link_flags: list[str] | None = None,
    link_libraries: list[str] | None = None,
    link_paths: list[str] | None = None,
    compiler_prefix: str = "",
    command_extra: str = "",
    definitions: list[str] | None = None,
    includes: list[str] | None = None,
    scan_cxx: Path | None = None,
    link_cxx: Path | None = None,
    scan_command_extra: str = "",
    link_command_extra: str = "",
    dyndep_response: str = "@$out.rsp",
    install_files: list[Path] | None = None,
    translation_unit: Path | None = None,
) -> Path:
    flags = release_flags or _RELEASE_FLAGS
    compiled_flags = flags + (extra_flags or [])
    build = root / name
    rules = build / "CMakeFiles/rules.ninja"
    rules.parent.mkdir(parents=True)
    source_include = build / "source"
    dependency = build / "dependency"
    source_include.mkdir()
    dependency.mkdir()
    fixture_library = dependency / "libfixture.a"
    fixture_library.write_bytes(b"fixture archive")
    cache = {
        "CMAKE_AR": "/usr/bin/ar",
        "BUILD_SHARED_LIBS": "OFF",
        "CMAKE_BUILD_TYPE": "Release",
        "CMAKE_CXX_COMPILER": str(cxx.resolve()),
        "CMAKE_CXX_COMPILER_LAUNCHER": "",
        "CMAKE_CXX_COMPILER_AR": "/usr/bin/gcc-ar",
        "CMAKE_CXX_COMPILER_RANLIB": "/usr/bin/gcc-ranlib",
        "CMAKE_CXX_FLAGS": "",
        "CMAKE_CXX_FLAGS_RELEASE": " ".join(flags),
        "CMAKE_DISABLE_FIND_PACKAGE_MPI": "ON",
        "CMAKE_EXE_LINKER_FLAGS": "",
        "CMAKE_EXE_LINKER_FLAGS_RELEASE": "",
        "CMAKE_INTERPROCEDURAL_OPTIMIZATION": "ON" if ipo else "OFF",
        "CMAKE_MAKE_PROGRAM": str(cxx.with_name("ninja").resolve()),
        "CMAKE_MODULE_LINKER_FLAGS": "",
        "CMAKE_MODULE_LINKER_FLAGS_RELEASE": "",
        "CMAKE_RANLIB": "/usr/bin/ranlib",
        "CMAKE_SHARED_LINKER_FLAGS": "",
        "CMAKE_SHARED_LINKER_FLAGS_RELEASE": "",
    }
    (build / "CMakeCache.txt").write_text(
        "".join(f"{key}:STRING={value}\n" for key, value in cache.items())
    )
    object_file = f"CMakeFiles/{name}.dir/fixture.cpp.o"
    source = translation_unit or (build / "fixture.cpp")
    if translation_unit is None:
        source.write_text("int fixture() { return 0; }\n")
    source_operand = str(source.resolve()) if translation_unit is not None else "fixture.cpp"
    object_path = build / object_file
    object_path.parent.mkdir(parents=True)
    object_path.write_bytes(b"fixture object\n")
    (build / f"lib{name}.a").write_bytes(b"fixture produced archive\n")
    (build / name).write_bytes(b"fixture executable\n")
    link_flags_value = " ".join(link_flags or [])
    include_value = " ".join(
        includes
        or [f"-I{source_include}", "-isystem", str(dependency)]
    )
    (build / "build.ninja").write_text(
        "include CMakeFiles/rules.ninja\n"
        f"build {object_file}: CXX_COMPILER {source_operand}\n"
        f"  DEFINES = {' '.join(definitions or ['-DFIXTURE=1'])}\n"
        f"  FLAGS = {' '.join(compiled_flags)}\n"
        f"  INCLUDES = {include_value}\n"
        f"build lib{name}.a: CXX_STATIC_LIBRARY_LINKER {object_file}\n"
        f"  LINK_FLAGS = {link_flags_value}\n"
        f"  TARGET_FILE = lib{name}.a\n"
        "  PRE_LINK = :\n"
        "  POST_BUILD = :\n"
        f"build {name}: CXX_EXECUTABLE_LINKER {object_file}\n"
        f"  FLAGS = {' '.join(compiled_flags)}\n"
        f"  LINK_FLAGS = {link_flags_value}\n"
        f"  LINK_LIBRARIES = {' '.join(link_libraries or [str(fixture_library)])}\n"
        f"  LINK_PATH = {' '.join(link_paths or [])}\n"
        f"  TARGET_FILE = {name}\n"
        "  PRE_LINK = :\n"
        "  POST_BUILD = :\n"
    )
    (build / "cmake_install.cmake").write_text("# fixture install graph\n")
    if install_files is not None:
        (build / "install_manifest.txt").write_text(
            "\n".join(str(path.resolve()) for path in install_files) + "\n"
        )
    scan_compiler = (scan_cxx or cxx).resolve()
    link_compiler = (link_cxx or cxx).resolve()
    cmake_executable = (cmake or cxx.with_name("cmake")).resolve()
    rules.write_text(
        "rule CXX_SCAN\n"
        f"  command = {scan_compiler} $DEFINES $INCLUDES $FLAGS -E -x c++ $in "
        "-MT $DYNDEP_INTERMEDIATE_FILE -MD -MF $DEP_FILE -fmodules-ts "
        "-fdeps-file=$DYNDEP_INTERMEDIATE_FILE -fdeps-target=$OBJ_FILE "
        f"-fdeps-format=p1689r5 -o $PREPROCESSED_OUTPUT_FILE{scan_command_extra}\n"
        "rule CXX_DYNDEP\n"
        f"  command = {cmake_executable} -E cmake_ninja_dyndep "
        "--tdi=CMakeFiles/fixture.dir/CXXDependInfo.json --lang=CXX "
        f"--modmapfmt=gcc --dd=$out {dyndep_response}\n"
        "rule CXX_COMPILER\n"
        f"  command = {compiler_prefix}{cxx.resolve()} $DEFINES $INCLUDES $FLAGS "
        f"-MD -MT $out -MF $DEP_FILE -o $out -c $in{command_extra}\n"
        "rule CXX_EXECUTABLE_LINKER\n"
        f"  command = $PRE_LINK && {link_compiler} $FLAGS $LINK_FLAGS $in "
        f"-o $TARGET_FILE $LINK_PATH $LINK_LIBRARIES{link_command_extra} && $POST_BUILD\n"
        "rule CXX_STATIC_LIBRARY_LINKER\n"
        f"  command = $PRE_LINK && {cmake_executable} -E rm -f $TARGET_FILE && "
        f"{ar.resolve()} qc $TARGET_FILE $LINK_FLAGS $in && {ranlib.resolve()} "
        "$TARGET_FILE && $POST_BUILD\n"
    )
    return build


def _description(generation: str, identity: str = "a" * 64) -> dict[str, object]:
    openmp = generation == "0.4"
    return {
        "schema_version": "0.4.0",
        "build_identity_sha256": identity,
        "api_generation": generation,
        "project_version": f"{generation}.0",
        "fft_backend": "pocketfft",
        "instrumentation_kind": "none",
        "allocator_identity_sha256": frozen._canonical_sha256(
            frozen.system_allocator_descriptor()
        ),
        "openmp_compiled": openmp,
        "uses_openmp": openmp,
        "cutoffs": (
            {
                "nlft_coefficients": 2048,
                "weiss_pointwise": 16384,
                "weiss_residual_pairs": 65536,
            }
            if openmp
            else None
        ),
        "cplusplus": 202302,
    }


class FrozenAdapterContractTests(unittest.TestCase):
    def test_cmake_sha256_validator_is_exact(self) -> None:
        validator = (
            Path(__file__).resolve().parent
            / "frozen_adapter/ValidateSha256.cmake"
        )
        cmake = shutil.which("cmake")
        self.assertIsNotNone(cmake)
        with tempfile.TemporaryDirectory() as temporary:
            script = Path(temporary) / "validate.cmake"

            def validate(value: str) -> subprocess.CompletedProcess[str]:
                script.write_text(
                    f'include("{validator.as_posix()}")\n'
                    f'quest_qsvt_benchmark_require_sha256("{value}" "build identity")\n'
                )
                return subprocess.run(
                    [str(cmake), "-P", str(script)],
                    text=True,
                    capture_output=True,
                )

            self.assertEqual(validate("a" * 64).returncode, 0)
            for invalid in ("a" * 63, "a" * 65, "A" + "a" * 63, "g" + "a" * 63):
                with self.subTest(invalid=invalid):
                    result = validate(invalid)
                    self.assertNotEqual(result.returncode, 0)
                    self.assertIn("invalid build identity SHA-256", result.stderr)

    def test_definition_tokens_accept_only_quoted_header_literals(self) -> None:
        """Catches rejecting CMake's safe header-probe definition or shell injection."""

        self.assertEqual(
            frozen._definition_tokens(
                '-DPRIVATE_HEADER="<semantic_view.hpp>"', "fixture DEFINES"
            ),
            ["-DPRIVATE_HEADER=<semantic_view.hpp>"],
        )
        for encoded in (
            "-DPRIVATE_HEADER=<semantic_view.hpp>",
            '-DPRIVATE_HEADER="<semantic_view.hpp>;touch"',
            '-DPRIVATE_HEADER="<../semantic_view.hpp>"',
            '"-DPRIVATE_HEADER="<semantic_view.hpp>""',
            '" -DPRIVATE_HEADER=\\"<semantic_view.hpp>\\" "',
        ):
            with self.subTest(encoded=encoded), self.assertRaises(
                frozen.FrozenAdapterError
            ):
                frozen._definition_tokens(encoded, "fixture DEFINES")

    def test_ninja_edges_accepts_cmake_workdir_custom_output_alias(self) -> None:
        """Catches rejecting CMake's canonical custom-target alias output."""

        edges = frozen._ninja_edges(
            "build CMakeFiles/quest-qsvt-docs | "
            "${cmake_ninja_workdir}CMakeFiles/quest-qsvt-docs: "
            "CUSTOM_COMMAND docs\n"
        )
        self.assertEqual(
            edges[0].outputs,
            (
                "CMakeFiles/quest-qsvt-docs",
                "${cmake_ninja_workdir}CMakeFiles/quest-qsvt-docs",
            ),
        )

    def test_executable_target_file_disambiguates_catch_discovery_outputs(self) -> None:
        """Catches treating Catch2's generated test list as another executable."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            build = _fake_build_tree(root, "catch-target", cxx=cxx)
            graph = build / "build.ninja"
            graph.write_text(
                graph.read_text().replace(
                    "build catch-target: CXX_EXECUTABLE_LINKER ",
                    "build catch-target catch-target-tests.cmake | "
                    "${cmake_ninja_workdir}catch-target-tests.cmake: "
                    "CXX_EXECUTABLE_LINKER ",
                )
            )
            evidence = frozen._build_tree_evidence(
                build,
                ["cmake", "-S", "/source"],
                release_flags=_RELEASE_FLAGS,
                interprocedural_optimization=False,
                openmp=False,
                expected_cxx=cxx,
                expected_cmake=Path(toolchain["cmake_executable"]),
                expected_ninja=Path(toolchain["ninja_executable"]),
                attested_include_roots=(build,),
                attested_library_roots=(build,),
                expected_executable_output="catch-target",
            )
            selected = next(
                item
                for item in evidence["rules"]["artifact_edges"]
                if item["variables"].get("TARGET_FILE") == "catch-target"
            )
            self.assertEqual(
                selected["outputs"],
                [
                    "catch-target",
                    "catch-target-tests.cmake",
                    "${cmake_ninja_workdir}catch-target-tests.cmake",
                ],
            )
            graph.write_text(
                graph.read_text().replace(
                    "catch-target-tests.cmake", "catch-target-helper.bin"
                )
            )
            with self.assertRaisesRegex(
                frozen.FrozenAdapterError, "byproduct outputs"
            ):
                frozen._build_tree_evidence(
                    build,
                    ["cmake", "-S", "/source"],
                    release_flags=_RELEASE_FLAGS,
                    interprocedural_optimization=False,
                    openmp=False,
                    expected_cxx=cxx,
                    expected_cmake=Path(toolchain["cmake_executable"]),
                    expected_ninja=Path(toolchain["ninja_executable"]),
                    attested_include_roots=(build,),
                    attested_library_roots=(build,),
                )

    def test_object_and_archive_edges_reject_all_extra_outputs(self) -> None:
        """Catches smuggling unbound byproducts through fixed compile/archive rules."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            for role in ("object", "archive"):
                for kind, extra in (
                    ("concrete", "unexpected.bin"),
                    ("auxiliary", "${cmake_ninja_workdir}unexpected.cmake"),
                ):
                    with self.subTest(role=role, kind=kind):
                        name = f"extra-{role}-{kind}"
                        build = _fake_build_tree(root, name, cxx=cxx)
                        graph = build / "build.ninja"
                        output = (
                            f"CMakeFiles/{name}.dir/fixture.cpp.o"
                            if role == "object"
                            else f"lib{name}.a"
                        )
                        graph.write_text(
                            graph.read_text().replace(
                                f"build {output}:", f"build {output} {extra}:", 1
                            )
                        )
                        with self.assertRaisesRegex(
                            frozen.FrozenAdapterError, "outputs are not exact"
                        ):
                            frozen._build_tree_evidence(
                                build,
                                ["cmake", "-S", "/source"],
                                release_flags=_RELEASE_FLAGS,
                                interprocedural_optimization=False,
                                openmp=False,
                                expected_cxx=cxx,
                                expected_cmake=Path(toolchain["cmake_executable"]),
                                expected_ninja=Path(toolchain["ninja_executable"]),
                                attested_include_roots=(build,),
                                attested_library_roots=(build,),
                            )

    def test_build_tree_accepts_only_exact_phony_archive_alias(self) -> None:
        """Catches confusing a CMake phony archive alias with a producer."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            build = _fake_build_tree(root, "archive-alias", cxx=cxx)
            (build / "alias").mkdir()
            graph = build / "build.ninja"
            with graph.open("a") as stream:
                stream.write(
                    "build libalias.a: CXX_STATIC_LIBRARY_LINKER "
                    "CMakeFiles/archive-alias.dir/fixture.cpp.o\n"
                    "  TARGET_FILE = libalias.a\n"
                    "  PRE_LINK = :\n"
                    "  POST_BUILD = :\n"
                    "build alias/libalias.a: phony libalias.a\n"
                )
            evidence = frozen._build_tree_evidence(
                build,
                ["cmake", "-S", "/source"],
                release_flags=_RELEASE_FLAGS,
                interprocedural_optimization=False,
                openmp=False,
                expected_cxx=cxx,
                expected_cmake=Path(toolchain["cmake_executable"]),
                expected_ninja=Path(toolchain["ninja_executable"]),
                attested_include_roots=(build,),
                attested_library_roots=(build,),
            )
            self.assertEqual(
                evidence["rules"]["archive_aliases"],
                [{"output": "alias/libalias.a", "producer": "libalias.a"}],
            )

            valid_graph = graph.read_text()
            (build / "other").mkdir()
            with graph.open("a") as stream:
                stream.write(
                    "build other/libalias.a: CXX_STATIC_LIBRARY_LINKER "
                    "CMakeFiles/archive-alias.dir/fixture.cpp.o\n"
                    "  TARGET_FILE = other/libalias.a\n"
                    "  PRE_LINK = :\n"
                    "  POST_BUILD = :\n"
                    "build libalias.a: phony other/libalias.a\n"
                )
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "two producers"):
                frozen._build_tree_evidence(
                    build,
                    ["cmake", "-S", "/source"],
                    release_flags=_RELEASE_FLAGS,
                    interprocedural_optimization=False,
                    openmp=False,
                    expected_cxx=cxx,
                    expected_cmake=Path(toolchain["cmake_executable"]),
                    expected_ninja=Path(toolchain["ninja_executable"]),
                    attested_include_roots=(build,),
                    attested_library_roots=(build,),
                )
            graph.write_text(valid_graph)

            graph.write_text(
                graph.read_text().replace(
                    "build alias/libalias.a: phony libalias.a",
                    "build alias/libalias.a: phony missing/libalias.a",
                )
            )
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "phony alias"):
                frozen._build_tree_evidence(
                    build,
                    ["cmake", "-S", "/source"],
                    release_flags=_RELEASE_FLAGS,
                    interprocedural_optimization=False,
                    openmp=False,
                    expected_cxx=cxx,
                    expected_cmake=Path(toolchain["cmake_executable"]),
                    expected_ninja=Path(toolchain["ninja_executable"]),
                    attested_include_roots=(build,),
                    attested_library_roots=(build,),
                )

    def test_build_tree_records_declared_but_unbuilt_unrelated_archive(self) -> None:
        """Catches requiring artifacts from targets outside the built target closure."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            build = _fake_build_tree(root, "selected-target", cxx=cxx)
            unbuilt_object = "CMakeFiles/unbuilt.dir/unbuilt.cpp.o"
            (build / "CMakeFiles/unbuilt.dir").mkdir()
            (build / "unbuilt.cpp").write_text("int unbuilt() { return 0; }\n")
            graph = build / "build.ninja"
            with graph.open("a") as stream:
                stream.write(
                    f"build {unbuilt_object}: CXX_COMPILER unbuilt.cpp\n"
                    "  DEFINES = -DFIXTURE=1\n"
                    f"  FLAGS = {' '.join(_RELEASE_FLAGS)}\n"
                    f"  INCLUDES = -I{build / 'source'} -isystem "
                    f"{build / 'dependency'}\n"
                    f"build libunbuilt.a: CXX_STATIC_LIBRARY_LINKER {unbuilt_object}\n"
                    "  LINK_FLAGS = \n"
                    "  TARGET_FILE = libunbuilt.a\n"
                    "  PRE_LINK = :\n"
                    "  POST_BUILD = :\n"
                    f"build unbuilt-executable: CXX_EXECUTABLE_LINKER {unbuilt_object}\n"
                    f"  FLAGS = {' '.join(_RELEASE_FLAGS)}\n"
                    "  LINK_FLAGS = \n"
                    "  LINK_LIBRARIES = libunbuilt.a\n"
                    "  LINK_PATH = \n"
                    "  TARGET_FILE = unbuilt-executable\n"
                    "  PRE_LINK = :\n"
                    "  POST_BUILD = :\n"
                )

            evidence = frozen._build_tree_evidence(
                build,
                ["cmake", "-S", "/source"],
                release_flags=_RELEASE_FLAGS,
                interprocedural_optimization=False,
                openmp=False,
                expected_cxx=cxx,
                expected_cmake=Path(toolchain["cmake_executable"]),
                expected_ninja=Path(toolchain["ninja_executable"]),
                attested_include_roots=(build,),
                attested_library_roots=(build,),
            )
            self.assertEqual(
                evidence["rules"]["unmaterialized_link_artifacts"],
                [
                    {
                        "path": "libunbuilt.a",
                        "producer_rule": "CXX_STATIC_LIBRARY_LINKER",
                    }
                ],
            )

            original_graph = graph.read_text()
            duplicate_object = "CMakeFiles/unbuilt-duplicate.dir/unbuilt-duplicate.cpp.o"
            (build / "CMakeFiles/unbuilt-duplicate.dir").mkdir()
            (build / "unbuilt-duplicate.cpp").write_text(
                "int unbuilt_duplicate() { return 0; }\n"
            )
            with graph.open("a") as stream:
                stream.write(
                    f"build {duplicate_object}: CXX_COMPILER unbuilt-duplicate.cpp\n"
                    "  DEFINES = -DFIXTURE=1\n"
                    f"  FLAGS = {' '.join(_RELEASE_FLAGS)}\n"
                    f"  INCLUDES = -I{build / 'source'} -isystem "
                    f"{build / 'dependency'}\n"
                    f"build libunbuilt.a: CXX_STATIC_LIBRARY_LINKER {duplicate_object}\n"
                    "  LINK_FLAGS = \n"
                    "  TARGET_FILE = libunbuilt.a\n"
                    "  PRE_LINK = :\n"
                    "  POST_BUILD = :\n"
                )
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "two producers"):
                frozen._build_tree_evidence(
                    build,
                    ["cmake", "-S", "/source"],
                    release_flags=_RELEASE_FLAGS,
                    interprocedural_optimization=False,
                    openmp=False,
                    expected_cxx=cxx,
                    expected_cmake=Path(toolchain["cmake_executable"]),
                    expected_ninja=Path(toolchain["ninja_executable"]),
                    attested_include_roots=(build,),
                    attested_library_roots=(build,),
                )
            graph.write_text(original_graph)

            with self.assertRaisesRegex(frozen.FrozenAdapterError, "missing library"):
                frozen._build_tree_evidence(
                    build,
                    ["cmake", "-S", "/source"],
                    release_flags=_RELEASE_FLAGS,
                    interprocedural_optimization=False,
                    openmp=False,
                    expected_cxx=cxx,
                    expected_cmake=Path(toolchain["cmake_executable"]),
                    expected_ninja=Path(toolchain["ninja_executable"]),
                    attested_include_roots=(build,),
                    attested_library_roots=(build,),
                    expected_executable_output="unbuilt-executable",
                )

            (build / "alias").mkdir()
            with graph.open("a") as stream:
                stream.write("build alias/libunbuilt.a: phony libunbuilt.a\n")
            concrete_graph = graph.read_text()
            graph.write_text(
                concrete_graph.replace(
                    "LINK_LIBRARIES = libunbuilt.a",
                    "LINK_LIBRARIES = alias/libunbuilt.a",
                )
            )
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "missing library"):
                frozen._build_tree_evidence(
                    build,
                    ["cmake", "-S", "/source"],
                    release_flags=_RELEASE_FLAGS,
                    interprocedural_optimization=False,
                    openmp=False,
                    expected_cxx=cxx,
                    expected_cmake=Path(toolchain["cmake_executable"]),
                    expected_ninja=Path(toolchain["ninja_executable"]),
                    attested_include_roots=(build,),
                    attested_library_roots=(build,),
                )
            graph.write_text(concrete_graph)

            graph.write_text(
                graph.read_text().replace(
                    "LINK_LIBRARIES = libunbuilt.a",
                    "LINK_LIBRARIES = missing.a",
                )
            )
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "missing library"):
                frozen._build_tree_evidence(
                    build,
                    ["cmake", "-S", "/source"],
                    release_flags=_RELEASE_FLAGS,
                    interprocedural_optimization=False,
                    openmp=False,
                    expected_cxx=cxx,
                    expected_cmake=Path(toolchain["cmake_executable"]),
                    expected_ninja=Path(toolchain["ninja_executable"]),
                    attested_include_roots=(build,),
                    attested_library_roots=(build,),
                )

    def test_project_install_manifest_exactly_binds_package_files(self) -> None:
        """Catches installed package bytes without a recorded producer install."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            prefix, packages = _fake_install(root, "0.2.0")
            build = root / "build"
            build.mkdir()
            manifest = build / "install_manifest.txt"
            manifest.write_text("\n".join(str(path) for path in packages[:-1]) + "\n")
            records = frozen._file_records(packages, prefix, install_roles=True)
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "manifest"):
                frozen._validate_install_manifest(
                    build, prefix, {record["path"] for record in records}
                )
            manifest.write_text("\n".join(str(path) for path in packages) + "\n")
            frozen._validate_install_manifest(
                build, prefix, {record["path"] for record in records}
            )

    def test_build_tree_binds_effective_compiler_and_ninja(self) -> None:
        """Catches a cache selecting tools other than the attested executables."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            build = _fake_build_tree(root, "build", cxx=cxx)
            cache = build / "CMakeCache.txt"
            for key in ("CMAKE_CXX_COMPILER", "CMAKE_MAKE_PROGRAM"):
                with self.subTest(key=key):
                    original = cache.read_text()
                    expected = (
                        cxx
                        if key == "CMAKE_CXX_COMPILER"
                        else cxx.with_name("ninja")
                    )
                    cache.write_text(
                        original.replace(
                            f"{key}:STRING={expected}",
                            f"{key}:STRING=/wrong/tool",
                        )
                    )
                    with self.assertRaisesRegex(
                        frozen.FrozenAdapterError, "compiler|Ninja"
                    ):
                        frozen._build_tree_evidence(
                            build,
                            ["cmake", "-S", "/source"],
                            release_flags=_RELEASE_FLAGS,
                            interprocedural_optimization=False,
                            openmp=False,
                            expected_cxx=cxx,
                            expected_cmake=Path(toolchain["cmake_executable"]),
                            expected_ninja=Path(toolchain["ninja_executable"]),
                            attested_include_roots=(build,),
                            attested_library_roots=(build,),
                        )
                    cache.write_text(original)

    def test_build_tree_rejects_evil_object_edge_despite_benign_decoys(self) -> None:
        """Catches unused safe rules masking an unsafe compiler edge."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            build = _fake_build_tree(root, "evil", cxx=cxx)
            with (build / "build.ninja").open("a") as graph:
                graph.write(
                    "build CMakeFiles/evil.cpp.o: EVIL_COMPILER evil.cpp\n"
                    "  DEFINES = -DFIXTURE=1\n"
                    "  FLAGS = -O3 -DNDEBUG -march=native\n"
                    f"  INCLUDES = -I{build / 'source'}\n"
                )
            with (build / "CMakeFiles/rules.ninja").open("a") as rules:
                rules.write(
                    "rule EVIL_COMPILER\n"
                    f"  command = {cxx} -ffast-math -c $in -o $out\n"
                )
            with self.assertRaisesRegex(
                frozen.FrozenAdapterError, "object edge"
            ):
                frozen._build_tree_evidence(
                    build,
                    ["cmake", "-S", "/source"],
                    release_flags=_RELEASE_FLAGS,
                    interprocedural_optimization=False,
                    openmp=False,
                    expected_cxx=cxx,
                    expected_cmake=Path(toolchain["cmake_executable"]),
                    expected_ninja=Path(toolchain["ninja_executable"]),
                    attested_include_roots=(build,),
                    attested_library_roots=(build,),
                )

    def test_build_tree_binds_the_expected_executable_to_a_validated_rule(self) -> None:
        """Catches a frozen adapter binary produced by an unvalidated rule."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            build = _fake_build_tree(root, "bypass", cxx=cxx)
            frozen._build_tree_evidence(
                build,
                ["cmake", "-S", "/source"],
                release_flags=_RELEASE_FLAGS,
                interprocedural_optimization=False,
                openmp=False,
                expected_cxx=cxx,
                expected_cmake=Path(toolchain["cmake_executable"]),
                expected_ninja=Path(toolchain["ninja_executable"]),
                attested_include_roots=(build,),
                attested_library_roots=(build,),
                expected_executable_output="bypass",
            )
            graph = build / "build.ninja"
            graph.write_text(
                graph.read_text().replace(
                    "build bypass: CXX_EXECUTABLE_LINKER ",
                    "build bypass: EVIL_LINKER ",
                )
            )
            with (build / "CMakeFiles/rules.ninja").open("a") as rules:
                rules.write("rule EVIL_LINKER\n  command = /evil $in -o $out\n")

            with self.assertRaisesRegex(
                frozen.FrozenAdapterError, "expected executable"
            ):
                frozen._build_tree_evidence(
                    build,
                    ["cmake", "-S", "/source"],
                    release_flags=_RELEASE_FLAGS,
                    interprocedural_optimization=False,
                    openmp=False,
                    expected_cxx=cxx,
                    expected_cmake=Path(toolchain["cmake_executable"]),
                    expected_ninja=Path(toolchain["ninja_executable"]),
                    attested_include_roots=(build,),
                    attested_library_roots=(build,),
                    expected_executable_output="bypass",
                )

    def test_build_tree_rejects_inline_prefixed_evil_rule(self) -> None:
        """Catches a target edge selecting an inline prefix-shaped decoy rule."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            build = _fake_build_tree(root, "inline-evil", cxx=cxx)
            with (build / "build.ninja").open("a") as graph:
                graph.write(
                    "rule CXX_COMPILER_EVIL\n"
                    f"  command = {cxx} -ffast-math -c $in -o $out\n"
                    "build CMakeFiles/evil.cpp.o: CXX_COMPILER_EVIL evil.cpp\n"
                    "  FLAGS = -O3 -DNDEBUG -march=native\n"
                )
            with self.assertRaisesRegex(
                frozen.FrozenAdapterError, "inline unapproved rule"
            ):
                frozen._build_tree_evidence(
                    build,
                    ["cmake", "-S", "/source"],
                    release_flags=_RELEASE_FLAGS,
                    interprocedural_optimization=False,
                    openmp=False,
                    expected_cxx=cxx,
                    expected_cmake=Path(toolchain["cmake_executable"]),
                    expected_ninja=Path(toolchain["ninja_executable"]),
                    attested_include_roots=(build,),
                    attested_library_roots=(build,),
                )

    def test_build_tree_rejects_rules_file_includes_and_edges(self) -> None:
        """Catches artifact edges hidden in a secondary Ninja rule source."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            for directive in ("include evil.ninja", "build evil.o: phony input"):
                with self.subTest(directive=directive):
                    build = _fake_build_tree(
                        root, directive.split()[0], cxx=cxx
                    )
                    with (build / "CMakeFiles/rules.ninja").open("a") as rules:
                        rules.write(directive + "\n")
                    with self.assertRaisesRegex(
                        frozen.FrozenAdapterError, "rule or build source"
                    ):
                        frozen._build_tree_evidence(
                            build,
                            ["cmake", "-S", "/source"],
                            release_flags=_RELEASE_FLAGS,
                            interprocedural_optimization=False,
                            openmp=False,
                            expected_cxx=cxx,
                            expected_cmake=Path(toolchain["cmake_executable"]),
                            expected_ninja=Path(toolchain["ninja_executable"]),
                            attested_include_roots=(build,),
                            attested_library_roots=(build,),
                        )

    def test_generator_guard_policy_requires_exact_pre_and_post_commands(self) -> None:
        """Catches source guards with substituted tools, identities, or phases."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            build = _fake_build_tree(root, "guarded", cxx=cxx)
            command = (
                str(Path(toolchain["cmake_executable"])),
                "-DGIT_EXECUTABLE=/usr/bin/git",
                "-DSOURCE_DIR=/source",
                f"-DEXPECTED_COMMIT={'1' * 40}",
                f"-DEXPECTED_TREE={'2' * 40}",
                f"-DEXPECTED_INVENTORY_SHA256={'3' * 64}",
                "-DATTESTED_BUILD=ON",
                "-P",
                "/source/test/qsp_tools/VerifyNlftBenchGeneratorSource.cmake",
            )
            policy = frozen.NinjaTargetGuardPolicy(
                target_output="fixture",
                working_directory=build,
                command=command,
            )
            edge = (
                "build fixture: CXX_EXECUTABLE_LINKER "
                "CMakeFiles/guarded.dir/fixture.cpp.o\n"
                "  FLAGS = -O3 -DNDEBUG -march=native\n"
                "  LINK_FLAGS = \n"
                f"  LINK_LIBRARIES = {build / 'dependency/libfixture.a'}\n"
                "  LINK_PATH = \n"
                "  TARGET_FILE = fixture\n"
                f"  PRE_LINK = cd {build} && {' '.join(command)} && cd {build}\n"
                f"  POST_BUILD = cd {build} && {' '.join(command)}\n"
                "build catch-tests "
                "${cmake_ninja_workdir}catch_fixture_tests.cmake: CUSTOM_COMMAND\n"
                "  POST_BUILD = cd /tmp && /usr/bin/ctest --show-only=json-v1\n"
            )
            with (build / "build.ninja").open("a") as graph:
                graph.write(edge)
            frozen._build_tree_evidence(
                build,
                ["cmake", "-S", "/source"],
                release_flags=_RELEASE_FLAGS,
                interprocedural_optimization=False,
                openmp=False,
                expected_cxx=cxx,
                expected_cmake=Path(toolchain["cmake_executable"]),
                expected_ninja=Path(toolchain["ninja_executable"]),
                attested_include_roots=(build,),
                attested_library_roots=(build,),
                target_guard_policy=policy,
            )

            (build / "build.ninja").write_text(
                (build / "build.ninja").read_text().replace(
                    "-DGIT_EXECUTABLE=/usr/bin/git",
                    "-DGIT_EXECUTABLE=/tmp/git-wrapper",
                    1,
                )
            )
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "guard"):
                frozen._build_tree_evidence(
                    build,
                    ["cmake", "-S", "/source"],
                    release_flags=_RELEASE_FLAGS,
                    interprocedural_optimization=False,
                    openmp=False,
                    expected_cxx=cxx,
                    expected_cmake=Path(toolchain["cmake_executable"]),
                    expected_ninja=Path(toolchain["ninja_executable"]),
                    attested_include_roots=(build,),
                    attested_library_roots=(build,),
                    target_guard_policy=policy,
                )

    def test_build_tree_admits_only_attested_hpx_rpath(self) -> None:
        """Catches rejecting the real HPX RPATH or accepting an external one."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            library_root = root / "hpx/lib64"
            library_root.mkdir(parents=True)
            tokens = [
                "-Wl,-rpath",
                f"-Wl,{library_root}",
                "-Wl,--enable-new-dtags",
            ]
            safe = _fake_build_tree(
                root, "safe-rpath", cxx=cxx, link_flags=tokens
            )
            evidence = frozen._build_tree_evidence(
                safe,
                ["cmake", "-S", "/source"],
                release_flags=_RELEASE_FLAGS,
                interprocedural_optimization=False,
                openmp=False,
                expected_cxx=cxx,
                expected_cmake=Path(toolchain["cmake_executable"]),
                expected_ninja=Path(toolchain["ninja_executable"]),
                attested_include_roots=(safe,),
                attested_library_roots=(safe, library_root),
            )
            self.assertIn(tokens, evidence["rules"]["link_flag_sets"])

            external = root / "external/lib64"
            external.mkdir(parents=True)
            unsafe = _fake_build_tree(
                root,
                "unsafe-rpath",
                cxx=cxx,
                link_flags=[tokens[0], f"-Wl,{external}", tokens[2]],
            )
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "RPATH"):
                frozen._build_tree_evidence(
                    unsafe,
                    ["cmake", "-S", "/source"],
                    release_flags=_RELEASE_FLAGS,
                    interprocedural_optimization=False,
                    openmp=False,
                    expected_cxx=cxx,
                    expected_cmake=Path(toolchain["cmake_executable"]),
                    expected_ninja=Path(toolchain["ninja_executable"]),
                    attested_include_roots=(unsafe,),
                    attested_library_roots=(unsafe, library_root),
                )

            library_rpath = _fake_build_tree(
                root,
                "library-rpath",
                cxx=cxx,
                link_libraries=[f"-Wl,-rpath,{library_root}"],
            )
            evidence = frozen._build_tree_evidence(
                library_rpath,
                ["cmake", "-S", "/source"],
                release_flags=_RELEASE_FLAGS,
                interprocedural_optimization=False,
                openmp=False,
                expected_cxx=cxx,
                expected_cmake=Path(toolchain["cmake_executable"]),
                expected_ninja=Path(toolchain["ninja_executable"]),
                attested_include_roots=(library_rpath,),
                attested_library_roots=(library_rpath, library_root),
            )
            self.assertEqual(
                evidence["rules"]["rpath_directories"][0]["path"],
                str(library_root.resolve()),
            )

    def test_runtime_link_evidence_rejects_implicit_runtime_flags(self) -> None:
        """Catches compiler-selected runtime libraries without byte evidence."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            for name, build_openmp, arguments in (
                (
                    "pthread-library",
                    False,
                    {"link_libraries": ["-pthread"], "link_paths": [""]},
                ),
                (
                    "openmp-library",
                    True,
                    {"link_libraries": ["-fopenmp"], "link_paths": [""]},
                ),
                (
                    "openmp-link-flags",
                    True,
                    {"link_flags": ["-fopenmp"], "link_paths": [""]},
                ),
            ):
                with self.subTest(runtime=name):
                    build = _fake_build_tree(root, name, cxx=cxx, **arguments)
                    with self.assertRaisesRegex(
                        frozen.FrozenAdapterError, "implicit runtime"
                    ):
                        frozen._build_tree_evidence(
                            build,
                            ["cmake", "-S", "/source"],
                            release_flags=_RELEASE_FLAGS,
                            interprocedural_optimization=False,
                            openmp=build_openmp,
                            expected_cxx=cxx,
                            expected_cmake=Path(toolchain["cmake_executable"]),
                            expected_ninja=Path(toolchain["ninja_executable"]),
                            attested_include_roots=(build,),
                            attested_library_roots=(build,),
                        )

    def test_runtime_link_evidence_rejects_implicit_library_selection(self) -> None:
        """Catches runtime bytes selected without an exact linked-file identity."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])

            searched = _fake_build_tree(
                root,
                "searched-runtime",
                cxx=cxx,
                link_libraries=["-latomic"],
                link_paths=[f"-L{root / 'searched-runtime/dependency'}"],
            )
            (searched / "dependency/libatomic.so").write_bytes(b"decoy runtime")
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "search path"):
                frozen._build_tree_evidence(
                    searched,
                    ["cmake", "-S", "/source"],
                    release_flags=_RELEASE_FLAGS,
                    interprocedural_optimization=False,
                    openmp=False,
                    expected_cxx=cxx,
                    expected_cmake=Path(toolchain["cmake_executable"]),
                    expected_ninja=Path(toolchain["ninja_executable"]),
                    attested_include_roots=(searched,),
                    attested_library_roots=(searched,),
                )

    def test_runtime_link_evidence_closes_gnu_linker_scripts(self) -> None:
        """Catches hashing a linker script without its terminal runtime bytes."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            build = _fake_build_tree(
                root,
                "linker-script-runtime",
                cxx=cxx,
                link_libraries=["-latomic", "-lm", "-lgcc_s_asneeded"],
            )
            evidence = frozen._build_tree_evidence(
                build,
                ["cmake", "-S", "/source"],
                release_flags=_RELEASE_FLAGS,
                interprocedural_optimization=False,
                openmp=False,
                expected_cxx=cxx,
                expected_cmake=Path(toolchain["cmake_executable"]),
                expected_ninja=Path(toolchain["ninja_executable"]),
                attested_include_roots=(build,),
                attested_library_roots=(build,),
            )
            linked = {
                item["path"]: item for item in evidence["rules"]["linked_files"]
            }
            self.assertEqual(
                [item["kind"] for item in linked["-latomic"]["closure"]],
                ["terminal"],
            )
            self.assertEqual(
                {
                    Path(item["resolved_path"]).name
                    for item in linked["-lm"]["closure"]
                },
                {"libm.so", "libm.so.6", "libmvec.so.1"},
            )
            self.assertEqual(
                {
                    Path(item["resolved_path"]).name
                    for item in linked["-lgcc_s_asneeded"]["closure"]
                },
                {
                    "libgcc.a",
                    "libgcc_s.so.1",
                    "libgcc_s-16-20260824.so.1",
                    "libgcc_s_asneeded.so",
                },
            )
            self.assertEqual(
                [
                    item["kind"]
                    for item in linked["-lgcc_s_asneeded"]["closure"]
                    if Path(item["resolved_path"]).name == "libgcc_s.so.1"
                ],
                ["symlink"],
            )
            soname = next(
                item
                for item in linked["-lgcc_s_asneeded"]["closure"]
                if Path(item["resolved_path"]).name == "libgcc_s.so.1"
            )
            self.assertEqual(soname["target"], "libgcc_s-16-20260824.so.1")
            self.assertEqual(
                soname["sha256"],
                hashlib.sha256(os.fsencode(soname["target"])).hexdigest(),
            )
            self.assertTrue(
                all(
                    len(item["sha256"]) == 64
                    for record in linked.values()
                    for item in record["closure"]
                )
            )
            terminal = root / "lib/libm.so.6"
            original = terminal.read_bytes()
            terminal.write_bytes(original + b"mutated\n")
            changed = frozen._build_tree_evidence(
                build,
                ["cmake", "-S", "/source"],
                release_flags=_RELEASE_FLAGS,
                interprocedural_optimization=False,
                openmp=False,
                expected_cxx=cxx,
                expected_cmake=Path(toolchain["cmake_executable"]),
                expected_ninja=Path(toolchain["ninja_executable"]),
                attested_include_roots=(build,),
                attested_library_roots=(build,),
            )
            self.assertNotEqual(
                evidence["rules"]["linked_files"],
                changed["rules"]["linked_files"],
            )
            terminal.write_bytes(original)
            gcc_terminal = root / "lib/libgcc_s-16-20260824.so.1"
            original_gcc = gcc_terminal.read_bytes()
            gcc_terminal.write_bytes(original_gcc + b"mutated\n")
            changed = frozen._build_tree_evidence(
                build,
                ["cmake", "-S", "/source"],
                release_flags=_RELEASE_FLAGS,
                interprocedural_optimization=False,
                openmp=False,
                expected_cxx=cxx,
                expected_cmake=Path(toolchain["cmake_executable"]),
                expected_ninja=Path(toolchain["ninja_executable"]),
                attested_include_roots=(build,),
                attested_library_roots=(build,),
            )
            self.assertNotEqual(
                linked["-lgcc_s_asneeded"],
                {
                    item["path"]: item
                    for item in changed["rules"]["linked_files"]
                }["-lgcc_s_asneeded"],
            )

    def test_runtime_linker_script_closure_rejects_escape_cycle_and_name(self) -> None:
        """Catches GNU linker scripts escaping or widening the runtime policy."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            runtime = root / "lib/libm.so"
            terminal = root / "lib/libmvec.so.1"
            original_runtime = runtime.read_text()
            original_terminal = terminal.read_bytes()
            cases = {
                "escape": f"GROUP ( {root / 'outside/libm.so.6'} )\n",
                "cycle": "GROUP ( libmvec.so.1 )\n",
                "unapproved": "GROUP ( -levil )\n",
            }
            (root / "outside").mkdir()
            (root / "outside/libm.so.6").write_bytes(b"!<arch>\n")
            for name, script in cases.items():
                with self.subTest(name=name):
                    runtime.write_text(script)
                    if name == "cycle":
                        terminal.write_text("GROUP ( libm.so )\n")
                    build = _fake_build_tree(
                        root, f"linker-script-{name}", cxx=cxx, link_libraries=["-lm"]
                    )
                    with self.assertRaises(frozen.FrozenAdapterError):
                        frozen._build_tree_evidence(
                            build,
                            ["cmake", "-S", "/source"],
                            release_flags=_RELEASE_FLAGS,
                            interprocedural_optimization=False,
                            openmp=False,
                            expected_cxx=cxx,
                            expected_cmake=Path(toolchain["cmake_executable"]),
                            expected_ninja=Path(toolchain["ninja_executable"]),
                            attested_include_roots=(build,),
                            attested_library_roots=(build,),
                        )
                    runtime.write_text(original_runtime)
                    terminal.write_bytes(original_terminal)

    def test_runtime_linker_script_closure_counts_active_descendants(self) -> None:
        """Catches bounding only completed siblings instead of the whole closure."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            build = _fake_build_tree(
                root, "linker-script-bound", cxx=cxx, link_libraries=["-lm"]
            )
            with mock.patch.object(frozen, "_LINKER_SCRIPT_MAX_FILES", 2):
                with self.assertRaisesRegex(
                    frozen.FrozenAdapterError, "closure is too large"
                ):
                    frozen._build_tree_evidence(
                        build,
                        ["cmake", "-S", "/source"],
                        release_flags=_RELEASE_FLAGS,
                        interprocedural_optimization=False,
                        openmp=False,
                        expected_cxx=cxx,
                        expected_cmake=Path(toolchain["cmake_executable"]),
                        expected_ninja=Path(toolchain["ninja_executable"]),
                        attested_include_roots=(build,),
                        attested_library_roots=(build,),
                    )

    def test_runtime_soname_symlink_rejects_unrelated_terminal_name(self) -> None:
        """Catches using an approved soname as an alias for arbitrary runtime bytes."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            soname = root / "lib/libgcc_s.so.1"
            soname.unlink()
            unrelated = root / "lib/libunrelated-runtime.bin"
            unrelated.write_bytes(b"!<arch>\nunrelated runtime\n")
            soname.symlink_to(unrelated.name)
            build = _fake_build_tree(
                root,
                "unrelated-soname-terminal",
                cxx=cxx,
                link_libraries=["-lgcc_s_asneeded"],
            )
            with self.assertRaisesRegex(
                frozen.FrozenAdapterError, "unapproved.*name"
            ):
                frozen._build_tree_evidence(
                    build,
                    ["cmake", "-S", "/source"],
                    release_flags=_RELEASE_FLAGS,
                    interprocedural_optimization=False,
                    openmp=False,
                    expected_cxx=cxx,
                    expected_cmake=Path(toolchain["cmake_executable"]),
                    expected_ninja=Path(toolchain["ninja_executable"]),
                    attested_include_roots=(build,),
                    attested_library_roots=(build,),
                )

    def test_build_tree_binds_compile_inputs_and_selected_adapter_tu(self) -> None:
        """Catches an unrecorded TU or a different API shim producing the adapter."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            build = _fake_build_tree(root, "adapter", cxx=cxx)
            source = build / "fixture.cpp"
            policy = frozen.NinjaExecutableProducerPolicy(
                target_output="adapter", translation_unit=source
            )
            evidence = frozen._build_tree_evidence(
                build,
                ["cmake", "-S", "/source"],
                release_flags=_RELEASE_FLAGS,
                interprocedural_optimization=False,
                openmp=False,
                expected_cxx=cxx,
                expected_cmake=Path(toolchain["cmake_executable"]),
                expected_ninja=Path(toolchain["ninja_executable"]),
                attested_include_roots=(build,),
                attested_library_roots=(build,),
                attested_compile_roots=(build,),
                expected_executable_producer=policy,
            )
            producer = evidence["rules"]["expected_executable_producer"]
            self.assertEqual(producer["target_output"], "adapter")
            self.assertEqual(producer["translation_unit"], str(source.resolve()))
            self.assertEqual(len(producer["sha256"]), 64)
            self.assertEqual(
                evidence["rules"]["compile_inputs"],
                [
                    {
                        "object_output": "CMakeFiles/adapter.dir/fixture.cpp.o",
                        "path": "fixture.cpp",
                        "resolved_path": str(source.resolve()),
                        "sha256": hashlib.sha256(source.read_bytes()).hexdigest(),
                    }
                ],
            )

            wrong_source = build / "api_0_3.cpp"
            wrong_source.write_text("wrong shim\n")
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "translation unit"):
                frozen._build_tree_evidence(
                    build,
                    ["cmake", "-S", "/source"],
                    release_flags=_RELEASE_FLAGS,
                    interprocedural_optimization=False,
                    openmp=False,
                    expected_cxx=cxx,
                    expected_cmake=Path(toolchain["cmake_executable"]),
                    expected_ninja=Path(toolchain["ninja_executable"]),
                    attested_include_roots=(build,),
                    attested_library_roots=(build,),
                    attested_compile_roots=(build,),
                    expected_executable_producer=frozen.NinjaExecutableProducerPolicy(
                        target_output="adapter", translation_unit=wrong_source
                    ),
                )

            extra_source = build / "extra.cpp"
            extra_source.write_text("int extra() { return 1; }\n")
            extra_object = "CMakeFiles/adapter.dir/extra.cpp.o"
            (build / extra_object).write_bytes(b"extra object\n")
            graph = build / "build.ninja"
            graph.write_text(
                graph.read_text().replace(
                    "build adapter: CXX_EXECUTABLE_LINKER "
                    "CMakeFiles/adapter.dir/fixture.cpp.o",
                    "build adapter: CXX_EXECUTABLE_LINKER "
                    "CMakeFiles/adapter.dir/fixture.cpp.o " + extra_object,
                )
                + f"build {extra_object}: CXX_COMPILER extra.cpp\n"
                + "  FLAGS = -O3 -DNDEBUG -march=native\n"
            )
            with self.assertRaisesRegex(
                frozen.FrozenAdapterError, "direct object producer"
            ):
                frozen._build_tree_evidence(
                    build,
                    ["cmake", "-S", "/source"],
                    release_flags=_RELEASE_FLAGS,
                    interprocedural_optimization=False,
                    openmp=False,
                    expected_cxx=cxx,
                    expected_cmake=Path(toolchain["cmake_executable"]),
                    expected_ninja=Path(toolchain["ninja_executable"]),
                    attested_include_roots=(build,),
                    attested_library_roots=(build,),
                    attested_compile_roots=(build,),
                    expected_executable_producer=policy,
                )

    def test_build_tree_rejects_unattested_inputs_and_unproduced_artifacts(self) -> None:
        """Catches compile/link operands that do not have validated producers."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            external = root / "external.cpp"
            external.write_text("external\n")
            mutations = {
                "external-tu": ("fixture.cpp", str(external)),
                "unproduced-archive-input": (
                    "CXX_STATIC_LIBRARY_LINKER "
                    "CMakeFiles/unproduced-archive-input.dir/fixture.cpp.o",
                    "CXX_STATIC_LIBRARY_LINKER missing.o",
                ),
                "unproduced-executable-input": (
                    "CXX_EXECUTABLE_LINKER "
                    "CMakeFiles/unproduced-executable-input.dir/fixture.cpp.o",
                    "CXX_EXECUTABLE_LINKER missing.o",
                ),
                "escaping-output": (
                    "CMakeFiles/escaping-output.dir/fixture.cpp.o",
                    "../fixture.cpp.o",
                ),
                "wrong-target-file": ("TARGET_FILE = wrong-target-file", "TARGET_FILE = other"),
            }
            for name, (old, new) in mutations.items():
                with self.subTest(name=name):
                    build = _fake_build_tree(root, name, cxx=cxx)
                    graph = build / "build.ninja"
                    graph.write_text(graph.read_text().replace(old, new))
                    with self.assertRaises(frozen.FrozenAdapterError):
                        frozen._build_tree_evidence(
                            build,
                            ["cmake", "-S", "/source"],
                            release_flags=_RELEASE_FLAGS,
                            interprocedural_optimization=False,
                            openmp=False,
                            expected_cxx=cxx,
                            expected_cmake=Path(toolchain["cmake_executable"]),
                            expected_ninja=Path(toolchain["ninja_executable"]),
                            attested_include_roots=(build,),
                            attested_library_roots=(build,),
                            attested_compile_roots=(build,),
                            expected_executable_producer=(
                                frozen.NinjaExecutableProducerPolicy(
                                    target_output=name,
                                    translation_unit=build / "fixture.cpp",
                                )
                            ),
                        )

    def test_build_tree_accepts_absent_optional_cmake_edge_variables(self) -> None:
        """Catches requiring optional variables that real CMake omits."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            build = _fake_build_tree(root, "optional-fields", cxx=cxx)
            graph = build / "build.ninja"
            graph.write_text(
                "\n".join(
                    line
                    for line in graph.read_text().splitlines()
                    if not line.startswith(
                        ("  DEFINES =", "  INCLUDES =", "  LINK_FLAGS =", "  LINK_PATH =")
                    )
                )
                + "\n"
            )
            frozen._build_tree_evidence(
                build,
                ["cmake", "-S", "/source"],
                release_flags=_RELEASE_FLAGS,
                interprocedural_optimization=False,
                openmp=False,
                expected_cxx=cxx,
                expected_cmake=Path(toolchain["cmake_executable"]),
                expected_ninja=Path(toolchain["ninja_executable"]),
                attested_include_roots=(build,),
                attested_library_roots=(build,),
            )

    def test_exact_generations_expose_only_observable_capabilities(self) -> None:
        self.assertEqual(
            frozen.implementation_capabilities(),
            {
                "main-0.2": {
                    "commit": "a932e7e081ac3766cad19ad6f8f4b920c8fa7fcf",
                    "tree": "197677b853cb071da43dcfc2f2f4a48890f7cfd2",
                    "scopes": ["inverse_only", "forward_only"],
                    "executors": ["sequenced"],
                    "correctness": [
                        "completion_error_l2",
                        "inlft_error_l2",
                        "inlft_error_linf",
                        "forward_error_linf",
                        "gamma_count",
                    ],
                    "resource_policy": [],
                    "task_policy": [],
                },
                "serial-0.3": {
                    "commit": "37b5f974a77dceefb53f5c5f60cbc1fef13e21a3",
                    "tree": "c061a9cf7831b11745c6b362f87ec447550b408d",
                    "scopes": [
                        "inverse_only",
                        "forward_only",
                        "completion_inverse",
                        "validated_roundtrip",
                    ],
                    "executors": ["sequenced"],
                    "correctness": [
                        "completion_error_l2",
                        "inlft_error_l2",
                        "inlft_error_linf",
                        "forward_error_linf",
                        "gamma_count",
                    ],
                    "resource_policy": [
                        "policy_id",
                        "admitted",
                        "logical_work",
                        "work_limit",
                        "workspace_limit_bytes",
                    ],
                    "task_policy": [],
                },
                "openmp-0.4": {
                    "commit": "a073b3352f7d5f8ef4582f460485ca6e8cbf2f8e",
                    "tree": "589774186885fbb52253ae6c457d38e1f7859224",
                    "scopes": [
                        "inverse_only",
                        "forward_only",
                        "completion_inverse",
                        "validated_roundtrip",
                    ],
                    "executors": ["openmp"],
                    "correctness": [
                        "completion_error_l2",
                        "inlft_error_l2",
                        "inlft_error_linf",
                        "forward_error_linf",
                        "gamma_count",
                    ],
                    "resource_policy": [
                        "policy_id",
                        "admitted",
                        "logical_work",
                        "work_limit",
                        "workspace_limit_bytes",
                    ],
                    "task_policy": [
                        "coefficient_cutoff",
                        "weiss_pointwise_cutoff",
                        "weiss_residual_pair_cutoff",
                    ],
                },
            },
        )

    def test_strict_stamp_binds_frozen_install_and_adapter_sources(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            source_dir, adapter_sources = _fake_adapter_sources(root)
            source = source_dir / "api_0_2.cpp"
            prefix, packages = _fake_install(root, "0.2.0")
            toolchain = _fake_toolchain(root)
            project_build_dir = _fake_build_tree(
                root,
                "project-build",
                cxx=Path(toolchain["cxx_executable"]),
                install_files=packages,
            )
            build_dir = _fake_build_tree(
                root,
                "adapter-build",
                cxx=Path(toolchain["cxx_executable"]),
                translation_unit=source,
            )
            binary = build_dir / "adapter-build"
            binary.write_bytes(b"adapter")
            frozen_source_dir = _fake_frozen_source(
                root, "a932e7e081ac3766cad19ad6f8f4b920c8fa7fcf"
            )
            description = _description("0.2")
            command = frozen.adapter_configure_command(
                generation="0.2",
                source=source_dir,
                build=build_dir,
                prefix=prefix,
                cmake=Path(toolchain["cmake_executable"]),
                ninja=Path(toolchain["ninja_executable"]),
                toolchain=Path(toolchain["vcpkg_toolchain_file"]),
                installed=Path(toolchain["vcpkg_installed_dir"]),
                cxx=Path(toolchain["cxx_executable"]),
                triplet="x64-linux",
                identity_sha256=description["build_identity_sha256"],
                release_flags=_RELEASE_FLAGS,
                interprocedural_optimization=False,
            )
            project_command = frozen.project_configure_command(
                source=frozen_source_dir,
                build=project_build_dir,
                install=prefix,
                cxx=Path(toolchain["cxx_executable"]),
                cmake=Path(toolchain["cmake_executable"]),
                ninja=Path(toolchain["ninja_executable"]),
                toolchain=Path(toolchain["vcpkg_toolchain_file"]),
                installed=Path(toolchain["vcpkg_installed_dir"]),
                triplet="x64-linux",
                openmp=False,
                release_flags=_RELEASE_FLAGS,
                interprocedural_optimization=False,
            )

            stamp = frozen.make_build_stamp(
                build_id="main-0.2-pocketfft",
                implementation_id="main-0.2",
                implementation_commit="a932e7e081ac3766cad19ad6f8f4b920c8fa7fcf",
                implementation_tree="197677b853cb071da43dcfc2f2f4a48890f7cfd2",
                frozen_source_dir=frozen_source_dir,
                source_clean_before=True,
                source_clean_after=True,
                install_prefix=prefix,
                package_version="0.2.0",
                package_files=packages,
                adapter_sources=adapter_sources,
                adapter_source_dir=source_dir,
                adapter_build_dir=build_dir,
                configure_command=command,
                project_build_dir=project_build_dir,
                project_configure_command=project_command,
                configure_release_flags=_RELEASE_FLAGS,
                interprocedural_optimization=False,
                toolchain=toolchain,
                executable=binary,
                description=_description("0.2"),
            )

            frozen.validate_build_stamp(stamp)
            self.assertEqual(
                stamp["measurement_contract"],
                {
                    "instrumentation_kind": "none",
                    "allocator": frozen.system_allocator_descriptor(),
                    "allocator_identity_sha256": frozen._canonical_sha256(
                        frozen.system_allocator_descriptor()
                    ),
                },
            )
            changed = json.loads(json.dumps(stamp))
            changed["measurement_contract"]["allocator"]["provider"] = "other"
            with self.assertRaisesRegex(
                frozen.FrozenAdapterError, "measurement contract"
            ):
                frozen.validate_build_stamp(changed)

            changed = json.loads(json.dumps(stamp))
            changed["adapter"]["files"][0]["sha256"] = "0" * 64
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "adapter source"):
                frozen.validate_build_stamp(changed)

            changed = json.loads(json.dumps(stamp))
            changed["frozen_source"]["clean_after"] = False
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "clean"):
                frozen.validate_build_stamp(changed)

            self.assertEqual(
                stamp["executable"]["sha256"],
                hashlib.sha256(binary.read_bytes()).hexdigest(),
            )

            crossed = json.loads(json.dumps(stamp))
            crossed["implementation_id"] = "serial-0.3"
            with self.assertRaisesRegex(
                frozen.FrozenAdapterError, "capability|source"
            ):
                frozen.validate_build_stamp(crossed)

            crossed_command = json.loads(json.dumps(stamp))
            crossed_command["adapter"]["configure_command"] = [
                value.replace("QUEST_QSVT_ADAPTER_API=0.2", "QUEST_QSVT_ADAPTER_API=0.3")
                for value in crossed_command["adapter"]["configure_command"]
            ]
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "configure"):
                frozen.validate_build_stamp(crossed_command)

            omitted_source = json.loads(json.dumps(stamp))
            omitted_source["adapter"]["files"] = omitted_source["adapter"]["files"][1:]
            omitted_source["adapter"]["bundle_sha256"] = frozen._canonical_sha256(
                omitted_source["adapter"]["files"]
            )
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "source roster"):
                frozen.validate_build_stamp(omitted_source)

            crossed_toolchain = json.loads(json.dumps(stamp))
            crossed_toolchain["toolchain"]["compiler_version"] = "15.2.0"
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "live output"):
                frozen.validate_build_stamp(crossed_toolchain)

            substituted_git = json.loads(json.dumps(stamp))
            substitute = Path(toolchain["cxx_executable"])
            substituted_git["toolchain"]["git_executable"] = str(substitute)
            substituted_git["toolchain"]["git_sha256"] = hashlib.sha256(
                substitute.read_bytes()
            ).hexdigest()
            with self.assertRaisesRegex(
                frozen.FrozenAdapterError, "identity|Git"
            ):
                frozen.validate_build_stamp(substituted_git)

            claimed_flags = json.loads(json.dumps(stamp))
            claimed_flags["build_contract"]["release_flags"] = ["-O0"]
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "release flags"):
                frozen.validate_build_stamp(claimed_flags)

            claimed_dependency = json.loads(json.dumps(stamp))
            claimed_dependency["build_contract"]["dependency_set_sha256"] = "0" * 64
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "dependency set"):
                frozen.validate_build_stamp(claimed_dependency)

            dependency_path = (
                Path(stamp["toolchain"]["vcpkg_installed_dir"])
                / "x64-linux/include/dependency.hpp"
            )
            dependency_original = dependency_path.read_bytes()
            dependency_path.write_bytes(b"mutated dependency\n")
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "dependency"):
                frozen.validate_build_stamp(stamp)
            dependency_path.write_bytes(dependency_original)

            cache_path = project_build_dir / "CMakeCache.txt"
            cache_original = cache_path.read_bytes()
            cache_path.write_bytes(cache_original.replace(b"-O3", b"-O0"))
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "build tree"):
                frozen.validate_build_stamp(stamp)
            cache_path.write_bytes(cache_original)

            rules_path = build_dir / "CMakeFiles/rules.ninja"
            rules_original = rules_path.read_bytes()
            rules_path.write_text("rule CXX_COMPILER\n  command = ccache /usr/bin/g++\n")
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "build tree"):
                frozen.validate_build_stamp(stamp)
            rules_path.write_bytes(rules_original)

            subprocess.run(
                [
                    "git",
                    "-C",
                    str(frozen_source_dir),
                    "checkout",
                    "-q",
                    "--detach",
                    "37b5f974a77dceefb53f5c5f60cbc1fef13e21a3",
                ],
                check=True,
            )
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "frozen source"):
                frozen.validate_build_stamp(stamp)
            subprocess.run(
                [
                    "git",
                    "-C",
                    str(frozen_source_dir),
                    "checkout",
                    "-q",
                    "--detach",
                    "a932e7e081ac3766cad19ad6f8f4b920c8fa7fcf",
                ],
                check=True,
            )
            untracked = frozen_source_dir / "untracked"
            untracked.write_text("dirty\n")
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "frozen source"):
                frozen.validate_build_stamp(stamp)
            untracked.unlink()

            dependency_manifest = Path(
                stamp["toolchain"]["dependency_manifest_path"]
            )
            dependency_original = dependency_manifest.read_bytes()
            dependency_manifest.write_bytes(b'{"mutated":true}\n')
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "dependency manifest"):
                frozen.validate_build_stamp(stamp)
            dependency_manifest.write_bytes(dependency_original)

            vcpkg_untracked = Path(stamp["toolchain"]["vcpkg_root"]) / "untracked"
            vcpkg_untracked.write_text("dirty\n")
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "vcpkg"):
                frozen.validate_build_stamp(stamp)
            vcpkg_untracked.unlink()

            source.write_text("mutated after stamp")
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "live file"):
                frozen.validate_build_stamp(stamp)

    def test_stamp_requires_complete_installed_package_and_exact_backend(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            source_dir, adapter_sources = _fake_adapter_sources(root)
            source = source_dir / "api_0_3.cpp"
            prefix, packages = _fake_install(root, "0.3.0")
            toolchain = _fake_toolchain(root)
            project_build_dir = _fake_build_tree(
                root,
                "project-build",
                cxx=Path(toolchain["cxx_executable"]),
                install_files=packages,
            )
            build_dir = _fake_build_tree(
                root,
                "adapter-build",
                cxx=Path(toolchain["cxx_executable"]),
                translation_unit=source,
            )
            binary = build_dir / "adapter-build"
            binary.write_bytes(b"adapter")
            frozen_source_dir = _fake_frozen_source(
                root, "37b5f974a77dceefb53f5c5f60cbc1fef13e21a3"
            )
            description = _description("0.3")
            command = frozen.adapter_configure_command(
                generation="0.3",
                source=source_dir,
                build=build_dir,
                prefix=prefix,
                cmake=Path(toolchain["cmake_executable"]),
                ninja=Path(toolchain["ninja_executable"]),
                toolchain=Path(toolchain["vcpkg_toolchain_file"]),
                installed=Path(toolchain["vcpkg_installed_dir"]),
                cxx=Path(toolchain["cxx_executable"]),
                triplet="x64-linux",
                identity_sha256=description["build_identity_sha256"],
                release_flags=_RELEASE_FLAGS,
                interprocedural_optimization=False,
            )
            stamp = frozen.make_build_stamp(
                build_id="serial-0.3-pocketfft",
                implementation_id="serial-0.3",
                implementation_commit="37b5f974a77dceefb53f5c5f60cbc1fef13e21a3",
                implementation_tree="c061a9cf7831b11745c6b362f87ec447550b408d",
                frozen_source_dir=frozen_source_dir,
                source_clean_before=True,
                source_clean_after=True,
                install_prefix=prefix,
                package_version="0.3.0",
                package_files=packages,
                adapter_sources=adapter_sources,
                adapter_source_dir=source_dir,
                adapter_build_dir=build_dir,
                configure_command=command,
                project_build_dir=project_build_dir,
                project_configure_command=frozen.project_configure_command(
                    source=frozen_source_dir,
                    build=project_build_dir,
                    install=prefix,
                    cxx=Path(toolchain["cxx_executable"]),
                    cmake=Path(toolchain["cmake_executable"]),
                    ninja=Path(toolchain["ninja_executable"]),
                    toolchain=Path(toolchain["vcpkg_toolchain_file"]),
                    installed=Path(toolchain["vcpkg_installed_dir"]),
                    triplet="x64-linux",
                    openmp=False,
                    release_flags=_RELEASE_FLAGS,
                    interprocedural_optimization=False,
                ),
                configure_release_flags=_RELEASE_FLAGS,
                interprocedural_optimization=False,
                toolchain=toolchain,
                executable=binary,
                description=_description("0.3"),
            )

            missing = json.loads(json.dumps(stamp))
            missing["install"]["files"] = [
                record
                for record in missing["install"]["files"]
                if record["role"] != "generated_backend"
            ]
            missing["install"]["bundle_sha256"] = frozen._canonical_sha256(
                missing["install"]["files"]
            )
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "incomplete"):
                frozen.validate_build_stamp(missing)

            wrong_backend = json.loads(json.dumps(stamp))
            wrong_backend["install"]["fft_backend"] = "fftw"
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "identity"):
                frozen.validate_build_stamp(wrong_backend)

            def reattest_package_file(
                changed: dict[str, object], relative: str, content: str
            ) -> None:
                path = prefix / relative
                path.write_text(content)
                record = next(
                    item
                    for item in changed["install"]["files"]
                    if item["path"] == relative
                )
                record["sha256"] = hashlib.sha256(path.read_bytes()).hexdigest()
                changed["install"]["bundle_sha256"] = frozen._canonical_sha256(
                    changed["install"]["files"]
                )

            version_path = "lib/cmake/quest_qsvt/quest_qsvtConfigVersion.cmake"
            wrong_version = json.loads(json.dumps(stamp))
            reattest_package_file(
                wrong_version, version_path, 'set(PACKAGE_VERSION "0.2.0")\n'
            )
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "version/backend"):
                frozen.validate_build_stamp(wrong_version)
            (prefix / version_path).write_text('set(PACKAGE_VERSION "0.3.0")\n')

            backend_path = "include/config/eigen.hpp"
            wrong_backend_header = json.loads(json.dumps(stamp))
            reattest_package_file(
                wrong_backend_header, backend_path, "#define EIGEN_FFTW_DEFAULT\n"
            )
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "targets/backend"):
                frozen.validate_build_stamp(wrong_backend_header)

    def test_exact_package_configure_command_is_generation_and_runtime_bound(self) -> None:
        command = frozen.adapter_configure_command(
            generation="0.3",
            source=Path("/adapter/api_0_3"),
            build=Path("/build/api_0_3"),
            prefix=Path("/install/api_0_3"),
            cmake=Path("/usr/bin/cmake"),
            ninja=Path("/usr/bin/ninja"),
            toolchain=Path("/vcpkg/scripts/buildsystems/vcpkg.cmake"),
            installed=Path("/vcpkg-installed"),
            cxx=Path("/usr/bin/g++"),
            triplet="x64-linux",
            identity_sha256="a" * 64,
            release_flags=_RELEASE_FLAGS,
            interprocedural_optimization=True,
        )
        self.assertIn("-DQUEST_QSVT_ADAPTER_API=0.3", command)
        self.assertIn("-Dquest_qsvt_DIR=/install/api_0_3/lib/cmake/quest_qsvt", command)
        self.assertIn("-DCMAKE_PREFIX_PATH=/install/api_0_3", command)
        self.assertIn("-DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=ON", command)
        self.assertIn("-DCMAKE_DISABLE_FIND_PACKAGE_MPI=ON", command)
        self.assertIn("-DBUILD_SHARED_LIBS=OFF", command)
        self.assertIn("-DCMAKE_CXX_FLAGS=", command)
        self.assertIn(
            "-DCMAKE_CXX_FLAGS_RELEASE=-O3 -DNDEBUG -march=native", command
        )
        self.assertIn("-DCMAKE_CXX_COMPILER_LAUNCHER=", command)
        self.assertIn("-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=ON", command)
        self.assertIn("-DCMAKE_EXE_LINKER_FLAGS=", command)
        self.assertIn("-DCMAKE_EXE_LINKER_FLAGS_RELEASE=", command)
        self.assertEqual(
            [arg for arg in command if arg.startswith("-DVCPKG_MANIFEST_INSTALL=")],
            ["-DVCPKG_MANIFEST_INSTALL=OFF"],
        )
        self.assertNotIn("0.2", " ".join(command))

        project_command = frozen.project_configure_command(
            source=Path("/source/api_0_3"),
            build=Path("/build/project_0_3"),
            install=Path("/install/api_0_3"),
            cmake=Path("/usr/bin/cmake"),
            ninja=Path("/usr/bin/ninja"),
            toolchain=Path("/vcpkg/scripts/buildsystems/vcpkg.cmake"),
            installed=Path("/vcpkg-installed"),
            cxx=Path("/usr/bin/g++"),
            triplet="x64-linux",
            openmp=False,
            release_flags=_RELEASE_FLAGS,
            interprocedural_optimization=True,
        )
        self.assertEqual(
            [
                arg
                for arg in project_command
                if arg.startswith("-DVCPKG_MANIFEST_INSTALL=")
            ],
            ["-DVCPKG_MANIFEST_INSTALL=OFF"],
        )

        openmp = frozen.adapter_configure_command(
            generation="0.4",
            source=Path("/adapter/api_0_4"),
            build=Path("/build/api_0_4"),
            prefix=Path("/install/api_0_4"),
            cmake=Path("/usr/bin/cmake"),
            ninja=Path("/usr/bin/ninja"),
            toolchain=Path("/vcpkg/scripts/buildsystems/vcpkg.cmake"),
            installed=Path("/vcpkg-installed"),
            cxx=Path("/usr/bin/g++"),
            triplet="x64-linux",
            identity_sha256="b" * 64,
            release_flags=["-O3", "-DNDEBUG"],
            interprocedural_optimization=False,
        )
        self.assertIn("-DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=OFF", openmp)
        self.assertIn("-DCMAKE_DISABLE_FIND_PACKAGE_MPI=ON", openmp)
        self.assertIn("-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=OFF", openmp)

        with self.assertRaisesRegex(frozen.FrozenAdapterError, "release flag"):
            frozen.adapter_configure_command(
                generation="0.4",
                source=Path("/adapter/api_0_4"),
                build=Path("/build/api_0_4"),
                prefix=Path("/install/api_0_4"),
                cmake=Path("/usr/bin/cmake"),
                ninja=Path("/usr/bin/ninja"),
                toolchain=Path("/vcpkg/scripts/buildsystems/vcpkg.cmake"),
                installed=Path("/vcpkg-installed"),
                cxx=Path("/usr/bin/g++"),
                triplet="x64-linux",
                identity_sha256="b" * 64,
                release_flags=["-O3;CMAKE_CXX_COMPILER_LAUNCHER=ccache"],
                interprocedural_optimization=False,
            )

        for unsafe in (
            "-ffast-math",
            "-funsafe-math-optimizations",
            "-ffinite-math-only",
            "-fno-signed-zeros",
            "-ffp-contract=fast",
        ):
            with self.subTest(flag=unsafe), self.assertRaisesRegex(
                frozen.FrozenAdapterError, "release flag"
            ):
                frozen.normalize_release_flags(["-O3", "-DNDEBUG", unsafe])

    def test_dependency_root_symlink_is_rejected_before_resolution(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            installed = root / "installed"
            dependency = installed / "x64-linux/include/dependency.hpp"
            dependency.parent.mkdir(parents=True)
            dependency.write_text("dependency\n")
            alias = root / "installed-alias"
            alias.symlink_to(installed, target_is_directory=True)
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "root"):
                frozen.dependency_tree_records(alias)

            internal = installed / "x64-linux/include/dependency-alias.hpp"
            internal.symlink_to("dependency.hpp")
            records = frozen.dependency_tree_records(installed)
            symlink = next(record for record in records if record["kind"] == "symlink")
            self.assertEqual(symlink["target"], "x64-linux/include/dependency.hpp")
            original_digest = frozen._canonical_sha256(records)
            dependency.write_text("mutated dependency\n")
            self.assertNotEqual(
                frozen._canonical_sha256(frozen.dependency_tree_records(installed)),
                original_digest,
            )

            versioned = installed / "x64-linux/lib/libchain.so.1.2"
            versioned.parent.mkdir()
            versioned.write_bytes(b"versioned library")
            soname = versioned.with_name("libchain.so.1")
            soname.symlink_to(versioned.name)
            linker_name = versioned.with_name("libchain.so")
            linker_name.symlink_to(soname.name)
            chain_records = frozen.dependency_tree_records(installed)
            top = next(
                record
                for record in chain_records
                if record["path"] == "x64-linux/lib/libchain.so"
            )
            self.assertEqual(top["target"], "x64-linux/lib/libchain.so.1")
            missing_hop = [
                record
                for record in chain_records
                if record["path"] != "x64-linux/lib/libchain.so.1"
            ]
            with self.assertRaisesRegex(
                frozen.FrozenAdapterError, "independently bound"
            ):
                frozen._validate_dependency_records(missing_hop)

            external = root / "external"
            external.write_text("external\n")
            escaping = installed / "x64-linux/include/escaping"
            escaping.symlink_to(external)
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "escapes"):
                frozen.dependency_tree_records(installed)
            escaping.unlink()

            dangling = installed / "x64-linux/include/dangling"
            dangling.symlink_to("missing")
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "dangling"):
                frozen.dependency_tree_records(installed)

    def test_generated_ninja_rules_reject_hidden_flags_and_wrappers(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            legitimate = _fake_build_tree(
                root,
                "legitimate",
                cxx=cxx,
                extra_flags=[
                    "-std=c++23",
                    "-fvisibility=hidden",
                    "-Wall",
                    "-frounding-math",
                ],
                link_libraries=[
                    "-latomic",
                    "-lgcc_s_asneeded",
                    "-lgcc_s_asneeded",
                ],
            )
            evidence = frozen._build_tree_evidence(
                legitimate,
                ["cmake", "-S", "/source"],
                release_flags=_RELEASE_FLAGS,
                interprocedural_optimization=False,
                openmp=False,
                expected_cxx=cxx,
                expected_cmake=Path(toolchain["cmake_executable"]),
                expected_ninja=Path(toolchain["ninja_executable"]),
                attested_include_roots=(legitimate,),
                attested_library_roots=(legitimate,),
            )
            self.assertIn("rules", evidence)
            self.assertEqual(
                [item["path"] for item in evidence["rules"]["linked_files"]],
                ["-latomic", "-lgcc_s_asneeded"],
            )

            unsafe = _fake_build_tree(
                root, "unsafe", cxx=cxx, extra_flags=["-ffast-math"]
            )
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "compile flags"):
                frozen._build_tree_evidence(
                    unsafe,
                    ["cmake", "-S", "/source"],
                    release_flags=_RELEASE_FLAGS,
                    interprocedural_optimization=False,
                    openmp=False,
                    expected_cxx=cxx,
                    expected_cmake=Path(toolchain["cmake_executable"]),
                    expected_ninja=Path(toolchain["ninja_executable"]),
                    attested_include_roots=(unsafe,),
                    attested_library_roots=(unsafe,),
                )

            linked = _fake_build_tree(
                root, "linked", cxx=cxx, link_flags=["-Wl,--wrap=malloc"]
            )
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "linker flags"):
                frozen._build_tree_evidence(
                    linked,
                    ["cmake", "-S", "/source"],
                    release_flags=_RELEASE_FLAGS,
                    interprocedural_optimization=False,
                    openmp=False,
                    expected_cxx=cxx,
                    expected_cmake=Path(toolchain["cmake_executable"]),
                    expected_ninja=Path(toolchain["ninja_executable"]),
                    attested_include_roots=(linked,),
                    attested_library_roots=(linked,),
                )

            wrapped = _fake_build_tree(
                root, "wrapped", cxx=cxx, compiler_prefix="ccache "
            )
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "launcher"):
                frozen._build_tree_evidence(
                    wrapped,
                    ["cmake", "-S", "/source"],
                    release_flags=_RELEASE_FLAGS,
                    interprocedural_optimization=False,
                    openmp=False,
                    expected_cxx=cxx,
                    expected_cmake=Path(toolchain["cmake_executable"]),
                    expected_ninja=Path(toolchain["ninja_executable"]),
                    attested_include_roots=(wrapped,),
                    attested_library_roots=(wrapped,),
                )

            literal = _fake_build_tree(
                root, "literal", cxx=cxx, command_extra=" -ffast-math"
            )
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "unsafe"):
                frozen._build_tree_evidence(
                    literal,
                    ["cmake", "-S", "/source"],
                    release_flags=_RELEASE_FLAGS,
                    interprocedural_optimization=False,
                    openmp=False,
                    expected_cxx=cxx,
                    expected_cmake=Path(toolchain["cmake_executable"]),
                    expected_ninja=Path(toolchain["ninja_executable"]),
                    attested_include_roots=(literal,),
                    attested_library_roots=(literal,),
                )

            external_include = root / "external-include"
            external_include.mkdir()
            external_library = root / "libevil.a"
            external_library.write_bytes(b"evil archive")
            external_search = root / "outside-search"
            external_search.mkdir()
            for name, arguments in (
                ("definition", {"definitions": ["-DFIXTURE=1", "-ffast-math"]}),
                ("include", {"includes": ["-I/source", "-ffast-math"]}),
                ("literal-ofast", {"command_extra": " -Ofast"}),
                ("response", {"command_extra": " @compiler-flags.rsp"}),
                (
                    "preprocessor-pass-through",
                    {"extra_flags": ["-Wp,-include,evil.h"]},
                ),
                ("assembler-pass-through", {"extra_flags": ["-Wa,--fatal-warnings"]}),
                ("linker-pass-through", {"extra_flags": ["-Wl,--wrap=malloc"]}),
                ("wrong-scan", {"scan_cxx": Path("/wrong/g++")}),
                ("wrong-linker", {"link_cxx": Path("/wrong/g++")}),
                ("wrong-dyndep-response", {"dyndep_response": "@flags.rsp"}),
                ("link-library-command", {"link_libraries": ["lib.a", "&&", "/evil"]}),
                ("link-library-semicolon", {"link_libraries": ["lib.a;evil"]}),
                ("link-library-plugin", {"link_libraries": ["-Wl,--plugin=/evil"]}),
                ("link-library-wrap", {"link_libraries": ["-Wl,--wrap=malloc"]}),
                ("unapproved-runtime", {"link_libraries": ["-levil"]}),
                ("link-path-command", {"link_paths": ["-L/dependency", "|evil"]}),
                ("external-header", {"includes": [f"-I{external_include}"]}),
                ("external-library", {"link_libraries": [str(external_library)]}),
                ("external-search", {"link_paths": [f"-L{external_search}"]}),
                ("wrong-ar", {"ar": Path("/tmp/ar")}),
            ):
                with self.subTest(injection=name):
                    injected = _fake_build_tree(root, name, cxx=cxx, **arguments)
                    with self.assertRaises(frozen.FrozenAdapterError):
                        frozen._build_tree_evidence(
                            injected,
                            ["cmake", "-S", "/source"],
                            release_flags=_RELEASE_FLAGS,
                            interprocedural_optimization=False,
                            openmp=False,
                            expected_cxx=cxx,
                            expected_cmake=Path(toolchain["cmake_executable"]),
                            expected_ninja=Path(toolchain["ninja_executable"]),
                            attested_include_roots=(injected,),
                            attested_library_roots=(injected,),
                        )

    def test_frozen_sources_are_typed_and_production_neutral(self) -> None:
        source = Path(__file__).with_name("frozen_adapter")
        cmake = (source / "CMakeLists.txt").read_text()
        self.assertIn("EXACT CONFIG REQUIRED", cmake)
        self.assertIn("NO_DEFAULT_PATH", cmake)
        self.assertIn("quest_qsvt::qsp_utils", cmake)
        self.assertNotIn("quest_qsvt::qsp_tools", cmake)
        for generation in ("0_2", "0_3", "0_4"):
            self.assertTrue((source / f"api_{generation}.cpp").is_file())
            self.assertTrue((source / f"api_{generation}.hpp").is_file())
        forbidden = {
            "nlft_bench_campaign.hpp",
            "nlft_bench_io.hpp",
            "nlft_bench_models.hpp",
        }
        for path in source.glob("*.hpp"):
            text = path.read_text()
            for header in forbidden:
                self.assertNotIn(header, text, path.name)


if __name__ == "__main__":
    unittest.main()
