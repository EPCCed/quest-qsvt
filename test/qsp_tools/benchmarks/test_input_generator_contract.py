from __future__ import annotations

from concurrent.futures import ThreadPoolExecutor
import hashlib
import inspect
import json
import os
from pathlib import Path
import shutil
import shlex
import subprocess
import tempfile
from typing import Callable
import unittest
from unittest import mock

import input_generator_contract as contract
import materialize_input_generator_stamp as materializer


_GENERATOR_TU = "test/qsp_tools/nlft_bench_input_generator.cpp"


def _run(*command: str, cwd: Path | None = None) -> str:
    return subprocess.run(
        command,
        cwd=cwd,
        check=True,
        capture_output=True,
        text=True,
    ).stdout.strip()


def _write_executable(path: Path, body: str) -> None:
    path.write_text("#!/bin/sh\nset -eu\n" + body)
    path.chmod(0o755)


def _git_repository(root: Path, files: dict[str, str]) -> Path:
    repository = root / "source"
    repository.mkdir(parents=True)
    _run("git", "init", "-q", str(repository))
    _run("git", "config", "user.email", "fixture@example.invalid", cwd=repository)
    _run("git", "config", "user.name", "Fixture", cwd=repository)
    _run("git", "config", "commit.gpgsign", "false", cwd=repository)
    for relative, contents in files.items():
        path = repository / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(contents)
    _run("git", "add", ".", cwd=repository)
    _run("git", "commit", "-qm", "fixture", cwd=repository)
    return repository


def _hpx_install(root: Path) -> Path:
    prefix = root / "hpx"
    hpx_dir = prefix / "lib64/cmake/HPX"
    hpx_dir.mkdir(parents=True)
    (hpx_dir / "HPXConfig.cmake").write_text("set(HPX_FOUND TRUE)\n")
    (hpx_dir / "HPXConfigVersion.cmake").write_text(
        'set(PACKAGE_VERSION "1.11.0")\n'
    )
    (hpx_dir / "HPXTargets.cmake").write_text("add_library(HPX::hpx UNKNOWN)\n")
    include = prefix / "include/hpx"
    include.mkdir(parents=True)
    (include / "config.hpp").write_text("#pragma once\n")
    (include / "execution.hpp").write_text("#pragma once\n")
    library = prefix / "lib64"
    (library / "libhpx.a").write_bytes(b"fixture hpx archive\n")
    (library / "libhpx_core.so.1.11.0").write_bytes(b"fixture hpx core\n")
    (library / "libhpx_core.so").symlink_to("libhpx_core.so.1.11.0")
    pkgconfig = library / "pkgconfig"
    pkgconfig.mkdir()
    (pkgconfig / "hpx_application.pc").write_text("Name: HPX\nVersion: 1.11.0\n")
    return hpx_dir


def _toolchain(
    root: Path,
    *,
    prepare_installed: Callable[[Path], None] | None = None,
    prepare_hpx: Callable[[Path], None] | None = None,
) -> dict[str, object]:
    tools = root / "tools"
    tools.mkdir()
    cxx = tools / "c++"
    cmake = tools / "cmake"
    ninja = tools / "ninja"
    archive = tools / "ar"
    ranlib = tools / "ranlib"
    compiler_archive = tools / "gcc-ar"
    compiler_ranlib = tools / "gcc-ranlib"
    _write_executable(
        cxx,
        'case "${1:-}" in\n'
        "  --version) echo 'g++ fixture compiler';;\n"
        "  -dumpfullversion) echo '14.2.0';;\n"
        "  -dumpmachine) echo 'x86_64-fixture-linux-gnu';;\n"
        "  *) exit 2;;\n"
        "esac\n",
    )
    _write_executable(cmake, "echo 'cmake version 4.1.0'\n")
    _write_executable(ninja, "echo '1.12.1'\n")
    for tool in (archive, ranlib, compiler_archive, compiler_ranlib):
        _write_executable(tool, "exit 0\n")

    vcpkg = _git_repository(
        root / "vcpkg-parent",
        {"scripts/buildsystems/vcpkg.cmake": "fixture toolchain\n"},
    )
    installed = root / "installed"
    (installed / "vcpkg/info").mkdir(parents=True)
    (installed / "vcpkg/status").write_text("Package: eigen3\nVersion: 3.4.0\n")
    (installed / "vcpkg/info/eigen3.list").write_text("include/Eigen/Core\n")
    (installed / "x64-linux/include/Eigen").mkdir(parents=True)
    (installed / "x64-linux/include/Eigen/Core").write_text("fixture Eigen\n")
    if prepare_installed is not None:
        prepare_installed(installed)

    manifests = root / "manifests"
    manifests.mkdir()
    (manifests / "vcpkg.json").write_text('{"name":"fixture"}\n')
    (manifests / "vcpkg-configuration.json").write_text(
        '{"default-registry":{"kind":"builtin"}}\n'
    )
    hpx_dir = _hpx_install(root)
    if prepare_hpx is not None:
        prepare_hpx(root / "hpx")
    return contract.inspect_build_inputs(
        cxx=cxx,
        cmake=cmake,
        ninja=ninja,
        vcpkg_root=vcpkg,
        vcpkg_installed_dir=installed,
        vcpkg_triplet="x64-linux",
        dependency_manifests=[
            manifests / "vcpkg.json",
            manifests / "vcpkg-configuration.json",
        ],
        hpx_dir=hpx_dir,
    )


def _description(
    source: dict[str, object], build_identity: str, dependency_identity: str
) -> dict[str, object]:
    return {
        "schema_version": contract.DESCRIPTION_SCHEMA,
        "input_schema_version": "nlft-input-bundle-1",
        "attested_build": True,
        "generator_commit": source["commit"],
        "generator_tree": source["tree"],
        "source_inventory_sha256": source["inventory_sha256"],
        "build_identity_sha256": build_identity,
        "dependency_identity_sha256": dependency_identity,
        "cplusplus": 202302,
    }


def _generator(path: Path, description: dict[str, object]) -> None:
    encoded = json.dumps(description, sort_keys=True, separators=(",", ":"))
    _write_executable(
        path,
        'test "${1:-}" = --describe-generator\n'
        + "printf '%s\\n' "
        + repr(encoded)
        + "\n",
    )


def _write_actual_configure_outputs(
    build: Path,
    *,
    source: Path,
    build_inputs: dict[str, object],
    extra_flags: tuple[str, ...] = (),
) -> None:
    toolchain = build_inputs["toolchain"]
    dependencies = build_inputs["dependencies"]
    cxx = Path(toolchain["cxx"]["path"]).resolve()
    cmake = Path(toolchain["cmake"]["path"]).resolve()
    tools = cxx.parent
    archive = tools / "ar"
    ranlib = tools / "ranlib"
    compiler_archive = tools / "gcc-ar"
    compiler_ranlib = tools / "gcc-ranlib"
    hpx = dependencies["hpx"]
    hpx_library = Path(hpx["library_dir"]) / "libhpx.a"
    installed_include = Path(dependencies["installed_root"]) / "x64-linux/include"
    rules = build / "CMakeFiles/rules.ninja"
    rules.parent.mkdir(parents=True, exist_ok=True)
    cache = {
        "CMAKE_AR": archive,
        "BUILD_SHARED_LIBS": "OFF",
        "CMAKE_BUILD_TYPE": "Release",
        "CMAKE_CXX_COMPILER": cxx,
        "CMAKE_CXX_COMPILER_LAUNCHER": "",
        "CMAKE_CXX_COMPILER_AR": compiler_archive,
        "CMAKE_CXX_COMPILER_RANLIB": compiler_ranlib,
        "CMAKE_CXX_FLAGS": "",
        "CMAKE_CXX_FLAGS_RELEASE": "-O3 -DNDEBUG",
        "CMAKE_DISABLE_FIND_PACKAGE_MPI": "ON",
        "CMAKE_EXE_LINKER_FLAGS": "",
        "CMAKE_EXE_LINKER_FLAGS_RELEASE": "",
        "CMAKE_INTERPROCEDURAL_OPTIMIZATION": "OFF",
        "CMAKE_MAKE_PROGRAM": Path(toolchain["ninja"]["path"]).resolve(),
        "CMAKE_MODULE_LINKER_FLAGS": "",
        "CMAKE_MODULE_LINKER_FLAGS_RELEASE": "",
        "CMAKE_RANLIB": ranlib,
        "CMAKE_SHARED_LINKER_FLAGS": "",
        "CMAKE_SHARED_LINKER_FLAGS_RELEASE": "",
    }
    (build / "CMakeCache.txt").write_text(
        "".join(f"{key}:STRING={value}\n" for key, value in cache.items())
    )
    flags = " ".join(("-O3", "-DNDEBUG", *extra_flags))
    target_directory = build / "test/qsp_tools"
    target_directory.mkdir(parents=True, exist_ok=True)
    source_identity = contract.inspect_clean_source(source)
    guard_command = (
        str(cmake),
        f"-DGIT_EXECUTABLE={Path(toolchain['git']['path']).resolve()}",
        f"-DSOURCE_DIR={source.resolve()}",
        f"-DEXPECTED_COMMIT={source_identity['commit']}",
        f"-DEXPECTED_TREE={source_identity['tree']}",
        f"-DEXPECTED_INVENTORY_SHA256={source_identity['inventory_sha256']}",
        "-DATTESTED_BUILD=ON",
        "-P",
        str(
            source.resolve()
            / "test/qsp_tools/VerifyNlftBenchGeneratorSource.cmake"
        ),
    )
    guard = (
        f"cd {shlex.quote(str(target_directory.resolve()))} && "
        + shlex.join(guard_command)
    )
    object_file = (
        "test/qsp_tools/CMakeFiles/nlft_bench_input_generator.dir/"
        "nlft_bench_input_generator.cpp.o"
    )
    target = "test/qsp_tools/nlft_bench_input_generator"
    object_path = build / object_file
    object_path.parent.mkdir(parents=True, exist_ok=True)
    object_path.write_bytes(b"fixture generator object\n")
    auxiliary = (
        "${cmake_ninja_workdir}test/qsp_tools/"
        "nlft_bench_input_generator_tests.cmake"
    )
    rpath_flags = (
        f"-Wl,-rpath -Wl,{Path(hpx['library_dir']).resolve()} "
        "-Wl,--enable-new-dtags"
    )
    (build / "build.ninja").write_text(
        "include CMakeFiles/rules.ninja\n"
        f"build {object_file}: CXX_COMPILER {source.resolve() / _GENERATOR_TU}\n"
        "  DEFINES = -DGENERATOR_FIXTURE=1\n"
        f"  FLAGS = {flags}\n"
        f"  INCLUDES = -I{source.resolve()} -isystem {installed_include.resolve()} "
        f"-isystem {Path(hpx['include_dir']).resolve().parent}\n"
        f"build {target} {auxiliary}: CXX_EXECUTABLE_LINKER {object_file}\n"
        f"  FLAGS = {flags}\n"
        f"  LINK_FLAGS = {rpath_flags}\n"
        f"  LINK_LIBRARIES = {hpx_library.resolve()}\n"
        f"  TARGET_FILE = {target}\n"
        f"  PRE_LINK = {guard}\n"
        f"  POST_BUILD = {guard}\n"
    )
    (build / "cmake_install.cmake").write_text("# generator fixture install graph\n")
    rules.write_text(
        "rule CXX_SCAN\n"
        f"  command = {cxx} $DEFINES $INCLUDES $FLAGS -E -x c++ $in "
        "-MT $DYNDEP_INTERMEDIATE_FILE -MD -MF $DEP_FILE -fmodules-ts "
        "-fdeps-file=$DYNDEP_INTERMEDIATE_FILE -fdeps-target=$OBJ_FILE "
        "-fdeps-format=p1689r5 -o $PREPROCESSED_OUTPUT_FILE\n"
        "rule CXX_DYNDEP\n"
        f"  command = {cmake} -E cmake_ninja_dyndep "
        "--tdi=CMakeFiles/generator.dir/CXXDependInfo.json --lang=CXX "
        "--modmapfmt=gcc --dd=$out @$out.rsp\n"
        "rule CXX_COMPILER\n"
        f"  command = {cxx} $DEFINES $INCLUDES $FLAGS "
        "-MD -MT $out -MF $DEP_FILE -o $out -c $in\n"
        "rule CXX_EXECUTABLE_LINKER\n"
        f"  command = $PRE_LINK && {cxx} $FLAGS $LINK_FLAGS $in "
        "-o $TARGET_FILE $LINK_PATH $LINK_LIBRARIES && $POST_BUILD\n"
        "rule CXX_STATIC_LIBRARY_LINKER\n"
        f"  command = $PRE_LINK && {cmake} -E rm -f $TARGET_FILE && "
        f"{archive.resolve()} qc $TARGET_FILE $LINK_FLAGS $in && "
        f"{ranlib.resolve()} $TARGET_FILE && $POST_BUILD\n"
    )


def _commands(
    source: Path,
    build: Path,
    build_inputs: dict[str, object],
    source_identity: dict[str, object],
    build_identity: str,
) -> tuple[list[str], list[str]]:
    toolchain = build_inputs["toolchain"]
    dependencies = build_inputs["dependencies"]
    configure = materializer.generator_configure_command(
        source=source,
        build=build,
        cmake=Path(toolchain["cmake"]["path"]),
        ninja=Path(toolchain["ninja"]["path"]),
        cxx=Path(toolchain["cxx"]["path"]),
        toolchain=Path(toolchain["vcpkg_toolchain"]["path"]),
        installed=Path(dependencies["installed_root"]),
        hpx_dir=Path(dependencies["hpx"]["config_dir"]),
        triplet=toolchain["vcpkg_triplet"],
        expected_commit=source_identity["commit"],
        expected_tree=source_identity["tree"],
        source_inventory_sha256=source_identity["inventory_sha256"],
        build_identity_sha256=build_identity,
        dependency_identity_sha256=build_inputs["dependency_identity_sha256"],
    )
    return configure, materializer.generator_build_command(
        cmake=Path(toolchain["cmake"]["path"]), build=build
    )


def _actual_evidence_stamp(
    root: Path,
    *,
    extra_flags: tuple[str, ...] = (),
    graph_mutator: Callable[[Path, Path], None] | None = None,
) -> dict[str, object]:
    repository = _git_repository(
        root / "repository-parent",
        {
            _GENERATOR_TU: "int main() {}\n",
            "test/qsp_tools/wrong_generator.cpp": "int wrong() { return 1; }\n",
        },
    )
    toolchain_root = root / "toolchain"
    toolchain_root.mkdir()
    inputs = _toolchain(toolchain_root)
    source = contract.inspect_clean_source(repository)
    build_identity = contract.generator_build_identity(source, inputs)
    description = _description(
        source, build_identity, inputs["dependency_identity_sha256"]
    )
    build_dir = root / "build"
    executable = build_dir / "test/qsp_tools/nlft_bench_input_generator"
    executable.parent.mkdir(parents=True)
    _generator(executable, description)
    _write_actual_configure_outputs(
        build_dir,
        source=repository,
        build_inputs=inputs,
        extra_flags=extra_flags,
    )
    if graph_mutator is not None:
        graph_mutator(build_dir, repository)
    configure, build_command = _commands(
        repository, build_dir, inputs, source, build_identity
    )
    return contract.make_build_stamp(
        source_before=source,
        source_after=contract.inspect_clean_source(repository),
        build_inputs=inputs,
        source_dir=repository,
        build_dir=build_dir,
        configure_command=configure,
        build_command=build_command,
        build_identity_sha256=build_identity,
        executable=executable,
        description=description,
        build_environment=contract.generator_environment(inputs),
    )


class InputGeneratorContractTests(unittest.TestCase):
    def test_actual_build_evidence_rejects_hidden_fast_math_edge(self) -> None:
        """Catches accepting unsafe flags injected into the generated Ninja edge."""

        with tempfile.TemporaryDirectory() as directory:
            with self.assertRaisesRegex(
                contract.GeneratorStampError, "compile flags"
            ):
                _actual_evidence_stamp(
                    Path(directory), extra_flags=("-ffast-math",)
                )

    def test_actual_build_evidence_records_realistic_safe_tree(self) -> None:
        """Catches replacing semantic cache/rule evidence with opaque file hashes."""

        with tempfile.TemporaryDirectory() as directory:
            stamp = _actual_evidence_stamp(Path(directory))
            evidence = stamp["build"]["configure_outputs"]
            self.assertEqual(
                evidence["cache"]["cxx_flags_release"], "-O3 -DNDEBUG"
            )
            self.assertEqual(
                evidence["cache"]["disable_find_package_mpi"], "ON"
            )
            self.assertEqual(
                evidence["rules"]["compile_flag_sets"],
                [["-O3", "-DNDEBUG"]],
            )
            self.assertEqual(
                evidence["rules"]["target_guard"]["target_output"],
                "test/qsp_tools/nlft_bench_input_generator",
            )
            self.assertEqual(
                set(evidence["rules"]["target_guard"]["commands"]),
                {"PRE_LINK", "POST_BUILD"},
            )
            self.assertEqual(
                evidence["rules"]["attested_include_roots"][-1],
                str(
                    Path(stamp["build_inputs"]["dependencies"]["hpx"]["include_dir"])
                    .resolve()
                    .parent
                ),
            )
            self.assertEqual(
                evidence["rules"]["rpath_directories"][0]["path"],
                stamp["build_inputs"]["dependencies"]["hpx"]["library_dir"],
            )
            contract.validate_build_stamp(stamp)

    def test_actual_build_evidence_requires_exact_generator_object_set(self) -> None:
        """Catches a wrong or additional TU linked directly into the generator."""

        def replace_generator_tu(build: Path, source: Path) -> None:
            graph = build / "build.ninja"
            graph.write_text(
                graph.read_text().replace(
                    str((source / _GENERATOR_TU).resolve()),
                    str((source / "test/qsp_tools/wrong_generator.cpp").resolve()),
                )
            )

        def add_direct_object(build: Path, source: Path) -> None:
            graph = build / "build.ninja"
            extra = (
                "test/qsp_tools/CMakeFiles/nlft_bench_input_generator.dir/"
                "wrong_generator.cpp.o"
            )
            primary = (
                "test/qsp_tools/CMakeFiles/nlft_bench_input_generator.dir/"
                "nlft_bench_input_generator.cpp.o"
            )
            contents = graph.read_text().replace(
                "build test/qsp_tools/nlft_bench_input_generator "
                "${cmake_ninja_workdir}test/qsp_tools/"
                "nlft_bench_input_generator_tests.cmake: "
                f"CXX_EXECUTABLE_LINKER {primary}",
                "build test/qsp_tools/nlft_bench_input_generator "
                "${cmake_ninja_workdir}test/qsp_tools/"
                "nlft_bench_input_generator_tests.cmake: "
                f"CXX_EXECUTABLE_LINKER {primary} {extra}",
            )
            extra_path = build / extra
            extra_path.write_bytes(b"extra generator object\n")
            graph.write_text(
                contents
                + f"build {extra}: CXX_COMPILER "
                + str((source / "test/qsp_tools/wrong_generator.cpp").resolve())
                + "\n  FLAGS = -O3 -DNDEBUG\n"
            )

        for name, mutation in (
            ("wrong-tu", replace_generator_tu),
            ("extra-direct-object", add_direct_object),
        ):
            with self.subTest(name=name), tempfile.TemporaryDirectory() as directory:
                with self.assertRaisesRegex(
                    contract.GeneratorStampError, "direct object producer"
                ):
                    _actual_evidence_stamp(
                        Path(directory), graph_mutator=mutation
                    )

    def test_materializer_requires_a_fresh_external_build_directory(self) -> None:
        """Catches reusing cache state, source-tree builds, or symlinked build roots."""

        self.assertTrue(hasattr(contract, "validate_fresh_build_directory"))
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source = root / "source"
            source.mkdir()
            absent = root / "absent-build"
            contract.validate_fresh_build_directory(source, absent)
            empty = root / "empty-build"
            empty.mkdir()
            contract.validate_fresh_build_directory(source, empty)

            (empty / "CMakeCache.txt").write_text("stale\n")
            with self.assertRaisesRegex(contract.GeneratorStampError, "empty"):
                contract.validate_fresh_build_directory(source, empty)
            with self.assertRaisesRegex(contract.GeneratorStampError, "source"):
                contract.validate_fresh_build_directory(source, source / "build")
            symlink = root / "build-link"
            symlink.symlink_to(root / "missing-target", target_is_directory=True)
            with self.assertRaisesRegex(contract.GeneratorStampError, "symlink"):
                contract.validate_fresh_build_directory(source, symlink)

            repository = _git_repository(
                root / "repository-parent", {"generator.cpp": "int main() {}\n"}
            )
            toolchain_parent = root / "toolchain-parent"
            toolchain_parent.mkdir()
            inputs = _toolchain(toolchain_parent)
            toolchain = inputs["toolchain"]
            dependencies = inputs["dependencies"]
            stale = root / "stale-build"
            stale.mkdir()
            (stale / "CMakeCache.txt").write_text("stale\n")
            commands: list[list[str]] = []
            with self.assertRaisesRegex(contract.GeneratorStampError, "empty"):
                materializer.materialize(
                    source=repository,
                    build=stale,
                    stamp_path=root / "stamp.json",
                    cxx=Path(toolchain["cxx"]["path"]),
                    cmake=Path(toolchain["cmake"]["path"]),
                    ninja=Path(toolchain["ninja"]["path"]),
                    vcpkg_root=Path(toolchain["vcpkg_source"]["repository_root"]),
                    vcpkg_installed_dir=Path(dependencies["installed_root"]),
                    vcpkg_triplet=toolchain["vcpkg_triplet"],
                    hpx_dir=Path(dependencies["hpx"]["config_dir"]),
                    dependency_manifests=[
                        Path(record["path"])
                        for record in dependencies["manifest_files"]
                    ],
                    command_runner=lambda command, environment: commands.append(
                        command
                    ),
                )
            self.assertEqual(commands, [])

    def test_hpx_prefix_inventory_is_closed_and_live_rehashed(self) -> None:
        """Catches accepting an unpinned HPX package or post-stamp HPX mutation."""

        self.assertTrue(hasattr(contract, "inspect_hpx_install"))
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            inputs = _toolchain(root)
            hpx = inputs["dependencies"]["hpx"]
            self.assertEqual(
                hpx["config_dir"], str((root / "hpx/lib64/cmake/HPX").resolve())
            )
            self.assertEqual(hpx["prefix"], str((root / "hpx").resolve()))
            self.assertEqual(
                [record["path"] for record in hpx["config_files"]],
                [
                    "lib64/cmake/HPX/HPXConfig.cmake",
                    "lib64/cmake/HPX/HPXConfigVersion.cmake",
                    "lib64/cmake/HPX/HPXTargets.cmake",
                ],
            )
            self.assertEqual(
                [record["path"] for record in hpx["header_files"]],
                ["include/hpx/config.hpp", "include/hpx/execution.hpp"],
            )
            self.assertEqual(
                [record["path"] for record in hpx["library_files"]],
                [
                    "lib64/libhpx.a",
                    "lib64/libhpx_core.so",
                    "lib64/libhpx_core.so.1.11.0",
                ],
            )
            self.assertEqual(hpx["library_files"][1]["kind"], "symlink")
            contract._validate_build_inputs_live(inputs)

            mutations = [
                root / "hpx/lib64/cmake/HPX/HPXConfig.cmake",
                root / "hpx/include/hpx/config.hpp",
                root / "hpx/lib64/libhpx.a",
                root / "hpx/lib64/pkgconfig/hpx_application.pc",
            ]
            for path in mutations:
                with self.subTest(path=path):
                    original = path.read_bytes()
                    path.write_bytes(original + b"mutation\n")
                    with self.assertRaisesRegex(contract.GeneratorStampError, "HPX"):
                        contract._validate_build_inputs_live(inputs)
                    path.write_bytes(original)
            link = root / "hpx/lib64/libhpx_core.so"
            link.unlink()
            link.symlink_to("libhpx.a")
            with self.assertRaisesRegex(contract.GeneratorStampError, "HPX"):
                contract._validate_build_inputs_live(inputs)

    def test_hpx_inventory_rejects_dangling_and_escaping_symlinks(self) -> None:
        """Catches HPX inventory links whose target bytes are outside its prefix."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            hpx_dir = _hpx_install(root)
            library = root / "hpx/lib64"
            dangling = library / "libhpx_dangling.so"
            dangling.symlink_to("libhpx_missing.so")
            with self.assertRaisesRegex(
                contract.GeneratorStampError, "dangling"
            ):
                contract.inspect_hpx_install(hpx_dir)
            dangling.unlink()
            external = root / "external-hpx-library.so"
            external.write_text("mutable external HPX bytes\n")
            escaping = library / "libhpx_escape.so"
            escaping.symlink_to(external)
            with self.assertRaisesRegex(
                contract.GeneratorStampError, "escaped"
            ):
                contract.inspect_hpx_install(hpx_dir)

    def test_hpx_include_parent_rejects_uninventoried_sibling_bytes(self) -> None:
        """Catches broad `<prefix>/include` admission with mutable siblings."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            hpx_dir = _hpx_install(root)
            (root / "hpx/include/unattested.hpp").write_text("mutable\n")
            with self.assertRaisesRegex(
                contract.GeneratorStampError, "include root"
            ):
                contract.inspect_hpx_install(hpx_dir)

    def test_hpx_rpath_inventory_captures_all_top_level_library_bytes(self) -> None:
        """Catches an RPATH-visible non-HPX soname omitted from the stamp."""

        def add_runtime(prefix: Path) -> None:
            (prefix / "lib64/libdependency.so").write_bytes(b"runtime\n")

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            inputs = _toolchain(root, prepare_hpx=add_runtime)
            records = inputs["dependencies"]["hpx"]["library_files"]
            self.assertIn(
                "lib64/libdependency.so",
                {record["path"] for record in records},
            )
            (root / "hpx/lib64/libdependency.so").write_bytes(b"changed\n")
            with self.assertRaisesRegex(contract.GeneratorStampError, "HPX"):
                contract._validate_build_inputs_live(inputs)

    def test_hpx_inventory_rejects_uninventoried_internal_symlink_target(
        self,
    ) -> None:
        """Catches mutable HPX target bytes omitted from every closed inventory."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            hpx_dir = _hpx_install(root)
            library = root / "hpx/lib64"
            hidden_target = library / "private/runtime-bytes"
            hidden_target.parent.mkdir()
            hidden_target.write_text("first mutable payload\n")
            (library / "libhpx_hidden.so").symlink_to("private/runtime-bytes")

            hidden_target.write_text("second mutable payload\n")
            with self.assertRaisesRegex(
                contract.GeneratorStampError, "independently inventoried"
            ):
                contract.inspect_hpx_install(hpx_dir)

    def test_hpx_inventory_admits_exact_closed_two_link_chain(self) -> None:
        """Catches rejecting a fully inventoried acyclic HPX soname chain."""

        def add_soname_link(prefix: Path) -> None:
            library = prefix / "lib64"
            link = library / "libhpx_core.so"
            link.unlink()
            link.symlink_to("libhpx_core.so.1")
            (library / "libhpx_core.so.1").symlink_to(
                "libhpx_core.so.1.11.0"
            )

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            inputs = _toolchain(root, prepare_hpx=add_soname_link)
            records = {
                record["path"]: record
                for record in inputs["dependencies"]["hpx"]["library_files"]
            }
            self.assertEqual(records["lib64/libhpx_core.so"]["kind"], "symlink")
            self.assertEqual(
                records["lib64/libhpx_core.so.1"]["kind"], "symlink"
            )
            self.assertEqual(
                records["lib64/libhpx_core.so.1.11.0"]["kind"], "file"
            )
            contract._validate_build_inputs_live(inputs)

            ultimate = root / "hpx/lib64/libhpx_core.so.1.11.0"
            ultimate.write_bytes(b"mutated ultimate HPX bytes\n")
            with self.assertRaisesRegex(contract.GeneratorStampError, "HPX"):
                contract._validate_build_inputs_live(inputs)

    def test_hpx_inventory_rejects_missing_chain_hop_and_cycle(self) -> None:
        """Catches HPX chains with an uninventoried hop or recursive link cycle."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            hpx_dir = _hpx_install(root)
            library = root / "hpx/lib64"
            link = library / "libhpx_core.so"
            link.unlink()
            (library / "private").mkdir()
            link.symlink_to("private/private-soname-hop")
            (library / "private/private-soname-hop").symlink_to(
                "libhpx_core.so.1.11.0"
            )
            with self.assertRaisesRegex(
                contract.GeneratorStampError, "independently inventoried"
            ):
                contract.inspect_hpx_install(hpx_dir)

            link.unlink()
            (library / "private/private-soname-hop").unlink()
            link.symlink_to("libhpx_cycle.so")
            (library / "libhpx_cycle.so").symlink_to("libhpx_core.so")
            with self.assertRaisesRegex(contract.GeneratorStampError, "cycle"):
                contract.inspect_hpx_install(hpx_dir)

    def test_hpx_stamp_shape_requires_symlink_target_record(self) -> None:
        """Catches a self-consistent stamp that drops an HPX link target record."""

        with tempfile.TemporaryDirectory() as directory:
            inputs = _toolchain(Path(directory))
            dependencies = inputs["dependencies"]
            hpx = dependencies["hpx"]
            hpx["library_files"] = [
                record
                for record in hpx["library_files"]
                if record["path"] != "lib64/libhpx_core.so.1.11.0"
            ]
            hpx["inventory_sha256"] = contract._canonical_sha256(
                {
                    key: value
                    for key, value in hpx.items()
                    if key != "inventory_sha256"
                }
            )
            inputs["dependency_identity_sha256"] = contract._canonical_sha256(
                dependencies
            )
            with self.assertRaisesRegex(
                contract.GeneratorStampError, "independently inventoried"
            ):
                contract._validate_build_inputs_shape(inputs)

    def test_vcpkg_inventory_rejects_dangling_and_escaping_symlinks(self) -> None:
        """Catches installed dependency links that hide absent or external bytes."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            installed = root / "installed"
            installed.mkdir()
            dangling = installed / "dangling.hpp"
            dangling.symlink_to("missing.hpp")
            with self.assertRaisesRegex(
                contract.GeneratorStampError, "dangling"
            ):
                contract._relative_file_records(installed)

            dangling.unlink()
            external = root / "external.hpp"
            external.write_text("mutable external dependency bytes\n")
            (installed / "escape.hpp").symlink_to(external)
            with self.assertRaisesRegex(
                contract.GeneratorStampError, "escaped"
            ):
                contract._relative_file_records(installed)

    def test_vcpkg_inventory_admits_closed_internal_file_symlink(self) -> None:
        """Catches omitting an internal link or its independently hashed target."""

        def add_internal_link(installed: Path) -> None:
            library = installed / "x64-linux/lib"
            library.mkdir(parents=True)
            (library / "libfixture.so.1").write_text("versioned library bytes\n")
            (library / "libfixture.so").symlink_to("libfixture.so.1")

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            inputs = _toolchain(root, prepare_installed=add_internal_link)
            installed = inputs["dependencies"]["installed_files"]
            records = {record["path"]: record for record in installed}
            self.assertEqual(
                records["x64-linux/lib/libfixture.so"]["kind"], "symlink"
            )
            self.assertEqual(
                records["x64-linux/lib/libfixture.so.1"]["kind"], "file"
            )
            contract._validate_build_inputs_live(inputs)

            target = root / "installed/x64-linux/lib/libfixture.so.1"
            target.write_text("mutated versioned library bytes\n")
            with self.assertRaisesRegex(
                contract.GeneratorStampError, "dependency installed"
            ):
                contract._validate_build_inputs_live(inputs)

    def test_vcpkg_inventory_admits_exact_closed_two_link_chain(self) -> None:
        """Catches rejecting a fully inventoried installed soname chain."""

        def add_internal_chain(installed: Path) -> None:
            library = installed / "x64-linux/lib"
            library.mkdir(parents=True)
            (library / "libfixture.so.1.2").write_text("ultimate library bytes\n")
            (library / "libfixture.so.1").symlink_to("libfixture.so.1.2")
            (library / "libfixture.so").symlink_to("libfixture.so.1")

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            inputs = _toolchain(root, prepare_installed=add_internal_chain)
            records = {
                record["path"]: record
                for record in inputs["dependencies"]["installed_files"]
            }
            self.assertEqual(
                records["x64-linux/lib/libfixture.so"]["kind"], "symlink"
            )
            self.assertEqual(
                records["x64-linux/lib/libfixture.so.1"]["kind"], "symlink"
            )
            self.assertEqual(
                records["x64-linux/lib/libfixture.so.1.2"]["kind"], "file"
            )
            contract._validate_build_inputs_live(inputs)

            ultimate = root / "installed/x64-linux/lib/libfixture.so.1.2"
            ultimate.write_text("mutated ultimate library bytes\n")
            with self.assertRaisesRegex(
                contract.GeneratorStampError, "dependency installed"
            ):
                contract._validate_build_inputs_live(inputs)

    def test_vcpkg_inventory_rejects_missing_chain_hop_and_cycle(self) -> None:
        """Catches installed chains with an omitted hop or recursive link cycle."""

        def add_internal_chain(installed: Path) -> None:
            library = installed / "x64-linux/lib"
            library.mkdir(parents=True)
            (library / "libfixture.so.1.2").write_text("ultimate library bytes\n")
            (library / "libfixture.so.1").symlink_to("libfixture.so.1.2")
            (library / "libfixture.so").symlink_to("libfixture.so.1")

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            inputs = _toolchain(root, prepare_installed=add_internal_chain)
            dependencies = inputs["dependencies"]
            dependencies["installed_files"] = [
                record
                for record in dependencies["installed_files"]
                if record["path"] != "x64-linux/lib/libfixture.so.1"
            ]
            dependencies["installed_files_sha256"] = contract._canonical_sha256(
                dependencies["installed_files"]
            )
            inputs["dependency_identity_sha256"] = contract._canonical_sha256(
                dependencies
            )
            with self.assertRaisesRegex(
                contract.GeneratorStampError, "independently inventoried"
            ):
                contract._validate_build_inputs_shape(inputs)

        with tempfile.TemporaryDirectory() as directory:
            installed = Path(directory) / "installed"
            installed.mkdir()
            (installed / "libcycle-a.so").symlink_to("libcycle-b.so")
            (installed / "libcycle-b.so").symlink_to("libcycle-a.so")
            with self.assertRaisesRegex(contract.GeneratorStampError, "cycle"):
                contract._relative_file_records(installed)

    def test_vcpkg_stamp_shape_requires_symlink_target_record(self) -> None:
        """Catches a self-consistent stamp that drops an installed link target."""

        def add_internal_link(installed: Path) -> None:
            library = installed / "x64-linux/lib"
            library.mkdir(parents=True)
            (library / "libfixture.so.1").write_text("versioned library bytes\n")
            (library / "libfixture.so").symlink_to("libfixture.so.1")

        with tempfile.TemporaryDirectory() as directory:
            inputs = _toolchain(
                Path(directory), prepare_installed=add_internal_link
            )
            dependencies = inputs["dependencies"]
            dependencies["installed_files"] = [
                record
                for record in dependencies["installed_files"]
                if record["path"] != "x64-linux/lib/libfixture.so.1"
            ]
            dependencies["installed_files_sha256"] = contract._canonical_sha256(
                dependencies["installed_files"]
            )
            inputs["dependency_identity_sha256"] = contract._canonical_sha256(
                dependencies
            )
            with self.assertRaisesRegex(
                contract.GeneratorStampError, "independently inventoried"
            ):
                contract._validate_build_inputs_shape(inputs)

    def test_generator_environment_is_derived_and_excludes_ambient_injection(
        self,
    ) -> None:
        """Catches CMake, compiler, or HPX selection through inherited variables."""

        self.assertTrue(hasattr(contract, "generator_environment"))
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            inputs = _toolchain(root)
            environment = contract.generator_environment(inputs)
            self.assertEqual(set(environment), {"LANG", "LC_ALL", "LD_LIBRARY_PATH", "PATH", "TZ"})
            self.assertEqual(environment["LANG"], "C")
            self.assertEqual(environment["LC_ALL"], "C")
            self.assertEqual(environment["TZ"], "UTC")
            self.assertEqual(
                environment["LD_LIBRARY_PATH"],
                inputs["dependencies"]["hpx"]["library_dir"],
            )
            path_entries = environment["PATH"].split(os.pathsep)
            self.assertEqual(path_entries, list(dict.fromkeys(path_entries)))
            self.assertNotIn("CMAKE_PREFIX_PATH", environment)
            self.assertNotIn("CXXFLAGS", environment)
            self.assertNotIn("HPX_DIR", environment)
            self.assertNotIn("VCPKG_ROOT", environment)

    def test_source_snapshot_is_complete_and_rejects_any_dirty_state(self) -> None:
        """Catches stamping only selected generator files or tolerating source drift."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            repository = _git_repository(
                root,
                {
                    "CMakeLists.txt": "project(fixture)\n",
                    "src/generator.cpp": "int main() {}\n",
                    "include/dependency.hpp": "#pragma once\n",
                },
            )
            snapshot = contract.inspect_clean_source(repository)
            self.assertEqual(
                [record["path"] for record in snapshot["files"]],
                ["CMakeLists.txt", "include/dependency.hpp", "src/generator.cpp"],
            )
            self.assertEqual(
                snapshot["commit"],
                _run("git", "rev-parse", "HEAD", cwd=repository),
            )
            self.assertEqual(
                snapshot["tree"],
                _run("git", "rev-parse", "HEAD^{tree}", cwd=repository),
            )
            self.assertEqual(len(snapshot["inventory_sha256"]), 64)
            self.assertEqual(len(snapshot["files_sha256"]), 64)

            (repository / "include/dependency.hpp").write_text("changed\n")
            with self.assertRaisesRegex(contract.GeneratorStampError, "clean"):
                contract.inspect_clean_source(repository)
            _run("git", "restore", "include/dependency.hpp", cwd=repository)
            (repository / "untracked.txt").write_text("untracked\n")
            with self.assertRaisesRegex(contract.GeneratorStampError, "clean"):
                contract.inspect_clean_source(repository)

    def test_source_snapshot_ignores_path_git_wrapper_and_attests_git(self) -> None:
        """Catches deriving source identity from an ambient PATH Git wrapper."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            repository = _git_repository(
                root / "repository-parent", {"tracked.txt": "trusted bytes\n"}
            )
            wrapper_dir = root / "wrapper-bin"
            wrapper_dir.mkdir()
            _write_executable(wrapper_dir / "git", "exit 91\n")
            with mock.patch.dict(os.environ, {"PATH": str(wrapper_dir)}):
                snapshot = contract.inspect_clean_source(repository)
            self.assertEqual(
                snapshot["commit"],
                _run("/usr/bin/git", "rev-parse", "HEAD", cwd=repository),
            )

            toolchain_root = root / "toolchain-root"
            toolchain_root.mkdir()
            inputs = _toolchain(toolchain_root)
            git = inputs["toolchain"]["git"]
            self.assertEqual(git["path"], str(Path("/usr/bin/git").resolve()))
            self.assertEqual(
                git["sha256"],
                hashlib.sha256(Path(git["path"]).read_bytes()).hexdigest(),
            )

    def test_tracked_inventory_rejects_live_bytes_with_forged_blob_id(self) -> None:
        """Catches trusting ls-tree object IDs without proving raw live bytes."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            repository = _git_repository(
                root,
                {
                    "tracked.txt": "trusted file bytes\n",
                    "target.txt": "target bytes\n",
                },
            )
            link = repository / "tracked-link"
            link.symlink_to("target.txt")
            _run("git", "add", "tracked-link", cwd=repository)
            _run("git", "commit", "-qm", "add symlink", cwd=repository)

            for mode, relative in (
                ("100644", "tracked.txt"),
                ("120000", "tracked-link"),
            ):
                with self.subTest(relative=relative):
                    forged = (
                        f"{mode} blob {'0' * 40}\t{relative}\0".encode()
                    )
                    with self.assertRaisesRegex(
                        contract.GeneratorStampError, "Git blob"
                    ):
                        contract._tracked_records(repository, forged)

    def test_stamp_revalidates_all_live_inputs(self) -> None:
        """Catches a shape-only stamp validator that does not rehash live inputs."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            repository = _git_repository(
                root,
                {
                    "CMakeLists.txt": "project(fixture)\n",
                    _GENERATOR_TU: "int main() {}\n",
                },
            )
            source = contract.inspect_clean_source(repository)
            build_inputs = _toolchain(root)
            build_identity = contract.generator_build_identity(source, build_inputs)
            description = _description(
                source, build_identity, build_inputs["dependency_identity_sha256"]
            )
            build_dir = root / "build"
            executable = build_dir / "test/qsp_tools/nlft_bench_input_generator"
            executable.parent.mkdir(parents=True)
            _generator(executable, description)
            _write_actual_configure_outputs(
                build_dir,
                source=repository,
                build_inputs=build_inputs,
            )
            configure, build_command = _commands(
                repository,
                build_dir,
                build_inputs,
                source,
                build_identity,
            )
            stamp = contract.make_build_stamp(
                source_before=source,
                source_after=contract.inspect_clean_source(repository),
                build_inputs=build_inputs,
                source_dir=repository,
                build_dir=build_dir,
                configure_command=configure,
                build_command=build_command,
                build_identity_sha256=build_identity,
                executable=executable,
                description=description,
                build_environment=contract.generator_environment(build_inputs),
            )
            self.assertEqual(
                contract.validate_build_stamp(stamp)["executable"]["sha256"],
                hashlib.sha256(executable.read_bytes()).hexdigest(),
            )

            dependency = (
                Path(build_inputs["dependencies"]["installed_root"])
                / "vcpkg/status"
            )
            original_dependency = dependency.read_bytes()
            dependency.write_text("mutated\n")
            with self.assertRaisesRegex(contract.GeneratorStampError, "dependency"):
                contract.validate_build_stamp(stamp)
            dependency.write_bytes(original_dependency)

            original_binary = executable.read_bytes()
            executable.write_bytes(original_binary + b"# mutation\n")
            with self.assertRaisesRegex(contract.GeneratorStampError, "executable"):
                contract.validate_build_stamp(stamp)
            executable.write_bytes(original_binary)
            executable.chmod(0o755)

            wrong = dict(description)
            wrong["build_identity_sha256"] = "b" * 64
            with self.assertRaisesRegex(contract.GeneratorStampError, "description"):
                contract.validate_build_stamp(
                    stamp, description_runner=lambda executable: wrong
                )

            tampered_command = json.loads(json.dumps(stamp))
            tampered_command["build"]["configure_command"] = configure[:-1]
            with self.assertRaisesRegex(
                contract.GeneratorStampError, "build evidence"
            ):
                contract.validate_build_stamp(tampered_command)

            (repository / _GENERATOR_TU).write_text("changed\n")
            with self.assertRaisesRegex(contract.GeneratorStampError, "source"):
                contract.validate_build_stamp(stamp)

    def test_external_stamp_hash_and_candidate_pin_are_required(self) -> None:
        """Catches loading an unhashed stamp or accepting another candidate commit."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            repository = _git_repository(root, {_GENERATOR_TU: "int main() {}\n"})
            source = contract.inspect_clean_source(repository)
            build_inputs = _toolchain(root)
            build_identity = contract.generator_build_identity(source, build_inputs)
            description = _description(
                source, build_identity, build_inputs["dependency_identity_sha256"]
            )
            build_dir = root / "build"
            executable = build_dir / "test/qsp_tools/nlft_bench_input_generator"
            executable.parent.mkdir(parents=True)
            _generator(executable, description)
            _write_actual_configure_outputs(
                build_dir,
                source=repository,
                build_inputs=build_inputs,
            )
            configure, build_command = _commands(
                repository,
                build_dir,
                build_inputs,
                source,
                build_identity,
            )
            stamp = contract.make_build_stamp(
                source_before=source,
                source_after=source,
                build_inputs=build_inputs,
                source_dir=repository,
                build_dir=build_dir,
                configure_command=configure,
                build_command=build_command,
                build_identity_sha256=build_identity,
                executable=executable,
                description=description,
                build_environment=contract.generator_environment(build_inputs),
            )
            stamp_path = root / "generator-stamp.json"
            digest = contract.write_build_stamp(stamp_path, stamp)
            loaded = contract.load_and_validate_build_stamp(
                stamp_path,
                expected_sha256=digest,
                expected_commit=source["commit"],
                expected_build_identity_sha256=build_identity,
            )
            self.assertEqual(
                contract.generator_identity(loaded),
                {
                    "implementation_id": contract.IMPLEMENTATION_ID,
                    "commit": source["commit"],
                    "tree": source["tree"],
                    "source_inventory_sha256": source["inventory_sha256"],
                    "binary_sha256": stamp["executable"]["sha256"],
                    "build_identity_sha256": build_identity,
                    "dependency_identity_sha256": build_inputs[
                        "dependency_identity_sha256"
                    ],
                    "stamp_sha256": digest,
                },
            )
            with self.assertRaisesRegex(contract.GeneratorStampError, "stamp SHA"):
                contract.load_and_validate_build_stamp(
                    stamp_path, expected_sha256="d" * 64
                )
            with self.assertRaisesRegex(
                contract.GeneratorStampError, "candidate commit"
            ):
                contract.load_and_validate_build_stamp(
                    stamp_path,
                    expected_sha256=digest,
                    expected_commit="e" * 40,
                )
            concurrent_path = root / "concurrent-stamp.json"
            with ThreadPoolExecutor(max_workers=2) as executor:
                digests = list(
                    executor.map(
                        lambda _: contract.write_build_stamp(concurrent_path, stamp),
                        range(2),
                    )
                )
            self.assertEqual(digests, [digests[0], digests[0]])
            self.assertEqual(
                hashlib.sha256(concurrent_path.read_bytes()).hexdigest(), digests[0]
            )
            duplicate = stamp_path.read_text().replace(
                '"stamp_version":1', '"stamp_version":1,"stamp_version":1', 1
            )
            stamp_path.write_text(duplicate)
            with self.assertRaisesRegex(contract.GeneratorStampError, "duplicate"):
                contract.load_and_validate_build_stamp(
                    stamp_path,
                    expected_sha256=hashlib.sha256(stamp_path.read_bytes()).hexdigest(),
                )

    def test_configure_command_pins_source_and_build_identities(self) -> None:
        """Catches configure commands that silently use whatever source is present."""

        command = materializer.generator_configure_command(
            source=Path("/source"),
            build=Path("/build"),
            cmake=Path("/tools/cmake"),
            ninja=Path("/tools/ninja"),
            cxx=Path("/tools/c++"),
            toolchain=Path("/vcpkg/scripts/buildsystems/vcpkg.cmake"),
            installed=Path("/installed"),
            hpx_dir=Path("/hpx/lib64/cmake/HPX"),
            triplet="x64-linux",
            expected_commit="1" * 40,
            expected_tree="2" * 40,
            source_inventory_sha256="3" * 64,
            build_identity_sha256="4" * 64,
            dependency_identity_sha256="5" * 64,
        )
        self.assertEqual(
            command[:6],
            ["/tools/cmake", "-S", "/source", "-B", "/build", "-G"],
        )
        self.assertIn(
            "-DQUEST_QSVT_BENCH_GENERATOR_EXPECTED_COMMIT=" + "1" * 40,
            command,
        )
        self.assertIn("-DQUEST_QSVT_BENCH_GENERATOR_EXPECTED_TREE=" + "2" * 40, command)
        self.assertIn(
            "-DQUEST_QSVT_BENCH_GENERATOR_SOURCE_INVENTORY_SHA256=" + "3" * 64,
            command,
        )
        self.assertIn(
            "-DQUEST_QSVT_BENCH_GENERATOR_BUILD_IDENTITY_SHA256=" + "4" * 64,
            command,
        )
        self.assertIn(
            "-DQUEST_QSVT_BENCH_GENERATOR_DEPENDENCY_IDENTITY_SHA256="
            + "5" * 64,
            command,
        )
        self.assertIn("-DVCPKG_MANIFEST_INSTALL=OFF", command)
        self.assertIn("-DBUILD_TESTING=ON", command)
        self.assertIn("-DQUEST_QSVT_BENCH_GENERATOR_ATTESTED_BUILD=ON", command)
        self.assertIn("-DHPX_DIR=/hpx/lib64/cmake/HPX", command)
        self.assertIn(f"-DGIT_EXECUTABLE={contract._TRUSTED_GIT}", command)
        self.assertIn("-DCMAKE_DISABLE_FIND_PACKAGE_MPI=ON", command)
        self.assertIn("-DCMAKE_CXX_FLAGS=", command)
        self.assertIn("-DCMAKE_CXX_FLAGS_RELEASE=-O3 -DNDEBUG", command)
        self.assertIn("-DCMAKE_EXE_LINKER_FLAGS=", command)
        self.assertIn("-DCMAKE_EXE_LINKER_FLAGS_RELEASE=", command)
        self.assertIn("-Dquest_qsvt_ENABLE_IPO=OFF", command)
        self.assertIn("-Dquest_qsvt_ENABLE_CACHE=OFF", command)
        self.assertIn("-Dquest_qsvt_FETCH_DEPS=OFF", command)
        self.assertIn(
            "jobs",
            inspect.signature(materializer.generator_build_command).parameters,
        )
        self.assertEqual(
            materializer.generator_build_command(
                cmake=Path("/tools/cmake"), build=Path("/build"), jobs=3
            )[-2:],
            ["--parallel", "3"],
        )
        with self.assertRaisesRegex(contract.GeneratorStampError, "jobs"):
            materializer.generator_build_command(
                cmake=Path("/tools/cmake"), build=Path("/build"), jobs=0
            )

    def test_materializer_rejects_configure_dependency_drift_before_build(self) -> None:
        """Catches compiling after configure changed an attested dependency input."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            repository = _git_repository(
                root, {_GENERATOR_TU: "int main() {}\n"}
            )
            inputs = _toolchain(root)
            toolchain = inputs["toolchain"]
            dependencies = inputs["dependencies"]
            commands: list[list[str]] = []

            def mutate_after_configure(
                command: list[str], environment: dict[str, str]
            ) -> None:
                commands.append(command)
                if len(commands) != 1:
                    self.fail("build started after configure changed dependencies")
                installed = Path(dependencies["installed_root"])
                (installed / "vcpkg/status").write_text("mutated\n")

            with self.assertRaisesRegex(
                contract.GeneratorStampError, "configuration"
            ):
                materializer.materialize(
                    source=repository,
                    build=root / "build",
                    stamp_path=root / "stamp.json",
                    cxx=Path(toolchain["cxx"]["path"]),
                    cmake=Path(toolchain["cmake"]["path"]),
                    ninja=Path(toolchain["ninja"]["path"]),
                    vcpkg_root=Path(
                        toolchain["vcpkg_source"]["repository_root"]
                    ),
                    vcpkg_installed_dir=Path(dependencies["installed_root"]),
                    vcpkg_triplet=toolchain["vcpkg_triplet"],
                    hpx_dir=Path(dependencies["hpx"]["config_dir"]),
                    dependency_manifests=[
                        Path(record["path"])
                        for record in dependencies["manifest_files"]
                    ],
                    command_runner=mutate_after_configure,
                )
            self.assertEqual(len(commands), 1)

    def test_materializer_publishes_one_live_validated_stamp(self) -> None:
        """Catches a materializer whose emitted stamp cannot attest its binary."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            repository = _git_repository(
                root, {_GENERATOR_TU: "int main() {}\n"}
            )
            source = contract.inspect_clean_source(repository)
            inputs = _toolchain(root)
            toolchain = inputs["toolchain"]
            dependencies = inputs["dependencies"]
            build = root / "build"
            build_identity = contract.generator_build_identity(source, inputs)
            description = _description(
                source, build_identity, inputs["dependency_identity_sha256"]
            )
            commands: list[tuple[list[str], dict[str, str] | None]] = []

            def materialize_binary(
                command: list[str], environment: dict[str, str] | None = None
            ) -> None:
                commands.append((command, environment))
                if "--build" not in command:
                    _write_actual_configure_outputs(
                        build,
                        source=repository,
                        build_inputs=inputs,
                    )
                if "--build" in command:
                    executable = (
                        build / "test/qsp_tools/nlft_bench_input_generator"
                    )
                    executable.parent.mkdir(parents=True, exist_ok=True)
                    _generator(executable, description)

            stamp_path = root / "stamp.json"
            stamp, digest = materializer.materialize(
                source=repository,
                build=build,
                stamp_path=stamp_path,
                cxx=Path(toolchain["cxx"]["path"]),
                cmake=Path(toolchain["cmake"]["path"]),
                ninja=Path(toolchain["ninja"]["path"]),
                vcpkg_root=Path(toolchain["vcpkg_source"]["repository_root"]),
                vcpkg_installed_dir=Path(dependencies["installed_root"]),
                vcpkg_triplet=toolchain["vcpkg_triplet"],
                hpx_dir=Path(dependencies["hpx"]["config_dir"]),
                dependency_manifests=[
                    Path(record["path"])
                    for record in dependencies["manifest_files"]
                ],
                command_runner=materialize_binary,
            )
            self.assertEqual(len(commands), 2)
            expected_environment = contract.generator_environment(inputs)
            self.assertEqual(
                [environment for _, environment in commands],
                [expected_environment, expected_environment],
            )
            self.assertIn("configure_outputs", stamp["build"])
            self.assertEqual(
                set(stamp["build"]["configure_outputs"]),
                {
                    "archive_tools",
                    "build_dir",
                    "bundle_sha256",
                    "cache",
                    "configure_command",
                    "files",
                    "rules",
                },
            )
            (build / "CMakeFiles/rules.ninja").write_text("mutated rules\n")
            with self.assertRaisesRegex(
                contract.GeneratorStampError, "cache/Ninja build evidence"
            ):
                contract.validate_build_stamp(stamp)
            self.assertEqual(
                contract.generator_identity(stamp, stamp_sha256=digest)[
                    "source_inventory_sha256"
                ],
                source["inventory_sha256"],
            )
            self.assertEqual(
                hashlib.sha256(stamp_path.read_bytes()).hexdigest(), digest
            )

    def test_generator_description_rejects_stderr_and_uses_supplied_environment(
        self,
    ) -> None:
        with tempfile.TemporaryDirectory() as directory:
            executable = Path(directory) / "generator"
            executable.write_text(
                "#!/usr/bin/env python3\n"
                "import json, os, sys\n"
                "if os.environ.get('GENERATOR_MARKER') != 'clean':\n"
                "    raise SystemExit(4)\n"
                "print(json.dumps({'schema_version': 'probe'}))\n"
                "print('unexpected diagnostic', file=sys.stderr)\n"
            )
            executable.chmod(0o755)
            with self.assertRaisesRegex(
                contract.GeneratorStampError, "wrote to stderr"
            ):
                contract.run_generator_description(
                    executable,
                    environment={
                        "PATH": os.environ["PATH"],
                        "GENERATOR_MARKER": "clean",
                    },
                )

    def test_cmake_source_guard_rejects_post_configure_drift(self) -> None:
        """Catches a build guard that checks source identity only at configure time."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            repository = _git_repository(root, {"generator.cpp": "int main() {}\n"})
            source = contract.inspect_clean_source(repository)
            script = Path(__file__).parents[1] / "VerifyNlftBenchGeneratorSource.cmake"
            command = [
                "cmake",
                f"-DGIT_EXECUTABLE={shutil.which('git') or 'git'}",
                f"-DSOURCE_DIR={repository}",
                f"-DEXPECTED_COMMIT={source['commit']}",
                f"-DEXPECTED_TREE={source['tree']}",
                f"-DEXPECTED_INVENTORY_SHA256={source['inventory_sha256']}",
                "-DATTESTED_BUILD=ON",
                "-P",
                str(script),
            ]
            subprocess.run(command, check=True, capture_output=True, text=True)
            (repository / "generator.cpp").write_text("changed\n")
            failed = subprocess.run(
                command, check=False, capture_output=True, text=True
            )
            self.assertNotEqual(failed.returncode, 0)
            self.assertIn("not clean", failed.stderr)
            ordinary = subprocess.run(
                [
                    "-DATTESTED_BUILD=OFF" if item == "-DATTESTED_BUILD=ON" else item
                    for item in command
                ],
                check=False,
                capture_output=True,
                text=True,
            )
            self.assertEqual(ordinary.returncode, 0, ordinary.stderr)


if __name__ == "__main__":
    unittest.main()
