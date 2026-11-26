from __future__ import annotations

import hashlib
import json
import os
import shutil
import subprocess
import tempfile
import unittest
from itertools import product
from pathlib import Path

import frozen_adapter_contract as frozen


_RELEASE_FLAGS = ["-O3", "-DNDEBUG", "-march=native"]
_REPOSITORY = Path(__file__).resolve().parents[3]
_GIT = Path(shutil.which("git") or "git").resolve(strict=True)


def _fake_frozen_source(root: Path, commit: str) -> Path:
    source = root / "frozen-source"
    git = [
        str(_GIT),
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
    scientific_runtime = root / "lib/libscientific.so"
    gcc_runtime = root / "lib/libgcc.a"
    gcc_s_runtime = root / "lib/libgcc_s.so.1"
    gcc_s_terminal = root / "lib/libgcc_s-16-20260824.so.1"
    math_runtime = root / "lib/libm.so"
    math_terminal = root / "lib/libm.so.6"
    math_vector = root / "lib/libmvec.so.1"
    pthread_runtime = root / "lib/libpthread.a"
    libc_runtime = root / "lib/libc.so"
    libc_terminal = root / "lib/libc.so.6"
    runtime.parent.mkdir()
    runtime.write_text("GROUP ( libgcc_s.so.1 -lgcc )\n")
    math_runtime.write_text("GROUP ( libm.so.6 AS_NEEDED ( libmvec.so.1 ) )\n")
    libc_runtime.write_text("GROUP ( libc.so.6 )\n")
    for terminal in (
        atomic_runtime,
        scientific_runtime,
        gcc_runtime,
        gcc_s_terminal,
        math_terminal,
        math_vector,
        pthread_runtime,
        libc_terminal,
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
        f"  -print-file-name=libscientific.so) printf '{scientific_runtime}\\n' ;;\n"
        f"  -print-file-name=libgcc.a) printf '{gcc_runtime}\\n' ;;\n"
        f"  -print-file-name=libgcc_s_asneeded.so) printf '{runtime}\\n' ;;\n"
        f"  -print-file-name=libm.so) printf '{math_runtime}\\n' ;;\n"
        f"  -print-file-name=libpthread.a) printf '{pthread_runtime}\\n' ;;\n"
        f"  -print-file-name=libc.so) printf '{libc_runtime}\\n' ;;\n"
        "  -dumpspecs) printf '*lib:\\n%%{pthread:-lpthread} -lc\\n' ;;\n"
        "  -print-file-name=*) printf '%s\\n' \"${1#-print-file-name=}\" ;;\n"
        "  --version) printf 'g++ (fixture) 16.1.1\\n' ;;\n"
        "esac\n"
    )
    files["cmake"].write_text("#!/bin/sh\nprintf 'cmake version 4.1.0\\n'\n")
    files["ninja"].write_text('#!/bin/sh\nif [ "$1" = -C ]; then cat "$2/fixture-deps.txt"; else printf "1.13.1\\n"; fi\n')
    for path in files.values():
        path.chmod(0o755)
    installed = root / "dependencies"
    dependency = installed / "include/dependency.hpp"
    dependency.parent.mkdir(parents=True)
    dependency.write_text("fixture dependency\n")
    metadata = installed / "metadata.json"
    metadata.write_text('{}\n')
    second = root / "additional-prefix"
    second.mkdir()
    (second / "package.cmake").write_text("# second package\n")
    dependency_records = frozen.provenance.capture_dependencies([installed, second])
    git = _GIT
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
        **dependency_records,
        "toolchain_provenance": frozen.provenance.capture_toolchain(files["cxx"], files["cxx"], {}),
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
        "CMAKE_AR": str(ar.resolve()),
        "BUILD_SHARED_LIBS": "OFF",
        "CMAKE_BUILD_TYPE": "Release",
        "CMAKE_CXX_COMPILER": str(cxx.resolve()),
        "CMAKE_CXX_COMPILER_LAUNCHER": "",
        "CMAKE_CXX_COMPILER_AR": str(ar.resolve()),
        "CMAKE_CXX_COMPILER_RANLIB": str(ranlib.resolve()),
        "CMAKE_CXX_FLAGS": "",
        "CMAKE_CXX_FLAGS_RELEASE": " ".join(flags),
        "CMAKE_DISABLE_FIND_PACKAGE_MPI": "ON",
        "CMAKE_EXE_LINKER_FLAGS": "",
        "CMAKE_EXE_LINKER_FLAGS_RELEASE": "",
        "CMAKE_INTERPROCEDURAL_OPTIMIZATION": "ON" if ipo else "OFF",
        "CMAKE_MAKE_PROGRAM": str(cxx.with_name("ninja").resolve()),
        "CMAKE_MODULE_LINKER_FLAGS": "",
        "CMAKE_MODULE_LINKER_FLAGS_RELEASE": "",
        "CMAKE_RANLIB": str(ranlib.resolve()),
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
    (build / "fixture-deps.txt").write_text("object: #deps 1\n    " + str(source.resolve()) + "\n")
    return build


def _fake_hpx_link_package(root: Path) -> tuple[Path, list[Path]]:
    """Relevant imported records from the pinned HPX 2.0 generated package."""
    prefix = root / "hpx"
    config = prefix / "lib/cmake/HPX"
    config.mkdir(parents=True)
    libraries = [prefix / "lib" / name for name in (
        "libhpx.so.2.0.0", "libhpx_core.so", "libhpx_init.a",
    )]
    for library in libraries:
        library.write_bytes(b"!<arch>\nfixture HPX library\n")
    (config / "HPXInternalTargets.cmake").write_text(
        'set_target_properties(HPXInternal::hpx_private_flags PROPERTIES\n'
        '  INTERFACE_LINK_OPTIONS "\\$<\\$<STREQUAL:\\$<TARGET_PROPERTY:TYPE>,SHARED_LIBRARY>:-Wl,-z,defs>;'
        '\\$<\\$<STREQUAL:\\$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:-Wl,-z,defs>;'
        '\\$<\\$<STREQUAL:\\$<TARGET_PROPERTY:TYPE>,SHARED_LIBRARY>:-fvisibility=hidden>;'
        '\\$<\\$<STREQUAL:\\$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:-fvisibility=hidden>"\n)\n'
        'set_target_properties(HPXInternal::hpx_public_flags PROPERTIES\n'
        '  INTERFACE_LINK_OPTIONS "-pthread"\n)\n'
        'set_target_properties(HPXInternal::hpx_full PROPERTIES\n'
        '  INTERFACE_LINK_LIBRARIES "HPXInternal::hpx_public_flags;HPXInternal::hpx_core"\n)\n'
        'set_target_properties(HPXInternal::hpx_init PROPERTIES\n'
        '  INTERFACE_LINK_LIBRARIES "\\$<LINK_ONLY:HPXInternal::hpx_full>;\\$<LINK_ONLY:HPXInternal::hpx_private_flags>"\n)\n'
    )
    (config / "HPXInternalTargets-release.cmake").write_text("".join(
        f'set_target_properties(HPXInternal::{target} PROPERTIES\n'
        f'  IMPORTED_LOCATION_RELEASE "{library}"\n)\n'
        for target, library in zip(("hpx_full", "hpx_core", "hpx_init"), libraries)
    ))
    return prefix, libraries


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
    def test_dependency_prefix_order_and_second_prefix_are_attested(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            toolchain = _fake_toolchain(root)
            frozen._validate_toolchain(toolchain)
            prefixes = [Path(path) for path in toolchain["dependency_prefixes"]]
            reversed_bundle = frozen.provenance.capture_dependencies(list(reversed(prefixes)))
            self.assertNotEqual(reversed_bundle["dependency_set_sha256"], toolchain["dependency_set_sha256"])
            (prefixes[1] / "package.cmake").write_text("# changed package\n")
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "dependency"):
                frozen._validate_toolchain(toolchain)

    def test_compiler_wrapper_support_inputs_are_revalidated(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            toolchain = _fake_toolchain(root)
            compiler = Path(toolchain["cxx_executable"])
            actual_root = root / "actual-compiler"
            (actual_root / "bin").mkdir(parents=True)
            shutil.copy2(compiler, actual_root / "bin" / compiler.name)
            support = root / "nix-support"
            support.mkdir()
            (support / "orig-cc").write_text(str(actual_root))
            flags = support / "cc-cflags"
            flags.write_text("-isystem /recorded/include\n")
            toolchain["toolchain_provenance"] = frozen.provenance.capture_toolchain(compiler, compiler, {"NIX_CFLAGS_COMPILE": "-O2"})
            frozen._validate_toolchain(toolchain)
            flags.write_text("-ffast-math\n")
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "compiler|toolchain"):
                frozen._validate_toolchain(toolchain)

    def test_only_explicit_nix_environment_controls_are_admitted(self) -> None:
        self.assertEqual(frozen.validated_toolchain_environment({"NIX_CFLAGS_COMPILE": "-O2"}), {"NIX_CFLAGS_COMPILE": "-O2"})
        for variable in ("CFLAGS", "CMAKE_CXX_COMPILER_LAUNCHER", "CCC_OVERRIDE_OPTIONS"):
            with self.subTest(variable=variable), self.assertRaisesRegex(frozen.FrozenAdapterError, "environment"):
                frozen.validated_toolchain_environment({variable: "-ffast-math"})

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

    def test_definition_tokens_preserve_cmake_definitions(self) -> None:
        self.assertEqual(
            frozen._definition_tokens(
                '-DPRIVATE_HEADER="<semantic_view.hpp>"', "fixture DEFINES"
            ),
            ["-DPRIVATE_HEADER=<semantic_view.hpp>"],
        )
        with self.assertRaisesRegex(frozen.FrozenAdapterError, "definition"):
            frozen._definition_tokens("-DFAST_MATH=1", "fixture DEFINES")

    def test_executable_target_file_disambiguates_catch_discovery_outputs(self) -> None:
        """Catches treating Catch2's generated test list as another executable."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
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


    def test_project_install_manifest_exactly_binds_package_files(self) -> None:
        """Catches installed package bytes without a recorded producer install."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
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
            root = Path(directory).resolve()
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

    def test_archive_tool_symlinks_preserve_exact_rule_matching(self) -> None:
        """Catches host-dependent archive fixtures and weakened rule matching."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            archive = root / "tools/archive-terminal"
            ranlib = root / "tools/ranlib-terminal"
            archive_alias = root / "tools/archive-alias"
            ranlib_alias = root / "tools/ranlib-alias"
            wrong_tool = root / "tools/wrong-tool"
            for tool in (archive, ranlib, wrong_tool):
                tool.write_text("#!/bin/sh\nexit 0\n")
                tool.chmod(0o755)
            archive_alias.symlink_to(archive.name)
            ranlib_alias.symlink_to(ranlib.name)

            for ipo in (False, True):
                with self.subTest(ipo=ipo):
                    build = _fake_build_tree(
                        root,
                        "ipo" if ipo else "plain",
                        cxx=cxx,
                        ipo=ipo,
                        ar=archive_alias,
                        ranlib=ranlib_alias,
                    )

                    def inspect() -> dict[str, object]:
                        return frozen._build_tree_evidence(
                            build,
                            ["cmake", "-S", "/source"],
                            release_flags=_RELEASE_FLAGS,
                            interprocedural_optimization=ipo,
                            openmp=False,
                            expected_cxx=cxx,
                            expected_cmake=Path(toolchain["cmake_executable"]),
                            expected_ninja=Path(toolchain["ninja_executable"]),
                            attested_include_roots=(build,),
                            attested_library_roots=(build,),
                        )

                    evidence = inspect()
                    self.assertEqual(
                        {
                            item["role"]: (item["path"], item["resolved_path"])
                            for item in evidence["archive_tools"]
                        },
                        {
                            "ar": (str(archive), str(archive)),
                            "ranlib": (str(ranlib), str(ranlib)),
                            "cxx_compiler_ar": (str(archive), str(archive)),
                            "cxx_compiler_ranlib": (str(ranlib), str(ranlib)),
                        },
                    )
                    rules = build / "CMakeFiles/rules.ninja"
                    original = rules.read_text()
                    for mutation, before, after in (
                        ("wrong-ar", f"{archive} qc", f"{wrong_tool} qc"),
                        ("wrong-ranlib", f"{ranlib} $TARGET_FILE", f"{wrong_tool} $TARGET_FILE"),
                        ("ar-alias", f"{archive} qc", f"{archive_alias} qc"),
                        ("ranlib-alias", f"{ranlib} $TARGET_FILE", f"{ranlib_alias} $TARGET_FILE"),
                        ("injected-command", f"{ranlib} $TARGET_FILE", f"{ranlib} $TARGET_FILE && {wrong_tool}"),
                    ):
                        with self.subTest(mutation=mutation):
                            rules.write_text(original.replace(before, after))
                            with self.assertRaisesRegex(
                                frozen.FrozenAdapterError, "static-link command"
                            ):
                                inspect()
                    rules.write_text(original)

    def test_build_tree_binds_the_expected_executable_to_a_validated_rule(self) -> None:
        """Catches a frozen adapter binary produced by an unvalidated rule."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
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

    def test_build_tree_admits_only_attested_hpx_rpath(self) -> None:
        """Catches rejecting the real HPX RPATH or accepting an external one."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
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

    def test_build_tree_attests_declared_hpx_link_options_and_pthread_bytes(self) -> None:
        """The actual HPX executable option vector needs package and runtime evidence."""
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            hpx, libraries = _fake_hpx_link_package(root)
            flags = ["-pthread", "-Wl,-z,defs", "-fvisibility=hidden"]
            build = _fake_build_tree(
                root, "hpx-flags", cxx=cxx, link_flags=flags,
                link_libraries=[str(path) for path in libraries],
            )
            evidence = frozen._build_tree_evidence(
                build, ["cmake", "-S", "/source"],
                release_flags=_RELEASE_FLAGS,
                interprocedural_optimization=False, openmp=False,
                expected_cxx=cxx,
                expected_cmake=Path(toolchain["cmake_executable"]),
                expected_ninja=Path(toolchain["ninja_executable"]),
                attested_include_roots=(build,),
                attested_library_roots=(build, hpx),
                attested_dependency_roots=(hpx,),
                expected_executable_output="hpx-flags",
            )
            self.assertIn(flags, evidence["rules"]["link_flag_sets"])
            linked = {record["path"]: record for record in evidence["rules"]["linked_files"]}
            self.assertEqual(
                linked["-lpthread"]["sha256"],
                hashlib.sha256((root / "lib/libpthread.a").read_bytes()).hexdigest(),
            )
            self.assertEqual(
                {Path(record["resolved_path"]).name for record in linked["-lc"]["closure"]},
                {"libc.so", "libc.so.6"},
            )
            declarations = evidence["rules"]["declared_link_options"]
            self.assertEqual(declarations[0]["options"], flags)
            self.assertEqual(
                {Path(item["path"]).name for item in declarations[0]["package_files"]},
                {"HPXInternalTargets.cmake", "HPXInternalTargets-release.cmake"},
            )

    def test_runtime_link_evidence_rejects_implicit_runtime_flags(self) -> None:
        """Catches compiler-selected runtime libraries without byte evidence."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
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

    def test_hpx_link_options_reject_injection_and_incomplete_provenance(self) -> None:
        for mutation in (
            "unknown-option", "missing-vector", "partial-vector", "duplicate-option",
            "missing-package", "missing-import", "foreign-import", "changed-declaration",
            "undeclared-prefix", "compiler-expansion", "missing-runtime", "openmp-option",
        ):
            with self.subTest(mutation=mutation), tempfile.TemporaryDirectory() as directory:
                root = Path(directory).resolve()
                toolchain = _fake_toolchain(root)
                cxx = Path(toolchain["cxx_executable"])
                hpx, libraries = _fake_hpx_link_package(root)
                flags = ["-pthread", "-Wl,-z,defs", "-fvisibility=hidden"]
                if mutation == "unknown-option":
                    flags += ["-Wl,--wrap=malloc"]
                elif mutation == "missing-vector":
                    flags = []
                elif mutation == "partial-vector":
                    flags.pop()
                elif mutation == "duplicate-option":
                    flags.append("-pthread")
                elif mutation == "openmp-option":
                    flags.append("-fopenmp")
                config = hpx / "lib/cmake/HPX/HPXInternalTargets.cmake"
                imports = config.with_name("HPXInternalTargets-release.cmake")
                if mutation == "missing-package":
                    config.unlink()
                elif mutation == "missing-import":
                    libraries.pop()
                elif mutation == "foreign-import":
                    foreign = root / "lib/libforeign.so"
                    foreign.write_bytes(b"!<arch>\nforeign library\n")
                    imports.write_text(imports.read_text().replace(str(libraries[0]), str(foreign)))
                elif mutation == "changed-declaration":
                    config.write_text(config.read_text().replace("-Wl,-z,defs", "-Wl,--wrap=malloc"))
                elif mutation == "compiler-expansion":
                    cxx.write_text(cxx.read_text().replace("pthread:-lpthread", "pthread:-levil"))
                elif mutation == "missing-runtime":
                    (root / "lib/libpthread.a").unlink()
                build = _fake_build_tree(
                    root, "hpx-negative", cxx=cxx, link_flags=flags,
                    link_libraries=[str(path) for path in libraries],
                )
                with self.assertRaises(frozen.FrozenAdapterError):
                    frozen._build_tree_evidence(
                        build, [], release_flags=_RELEASE_FLAGS,
                        interprocedural_optimization=False, openmp=False,
                        expected_cxx=cxx,
                        expected_cmake=Path(toolchain["cmake_executable"]),
                        expected_ninja=Path(toolchain["ninja_executable"]),
                        attested_include_roots=(build,), attested_library_roots=(build, hpx),
                        attested_dependency_roots=() if mutation == "undeclared-prefix" else (hpx,),
                        expected_executable_output="hpx-negative",
                    )

    def test_hpx_consumption_binds_package_and_compiler_runtime_closure(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            hpx, libraries = _fake_hpx_link_package(root)
            pthread = root / "lib/libpthread.so"
            pthread_terminal = root / "lib/libpthread.so.0"
            pthread_terminal.write_bytes(b"\x7fELFfixture shared pthread\n")
            pthread.symlink_to(pthread_terminal.name)
            cxx.write_text(cxx.read_text().replace(
                "  -print-file-name=*)",
                f"  -print-file-name=libpthread.so) printf '{pthread}\\n' ;;\n"
                "  -print-file-name=*)",
            ))
            toolchain["toolchain_provenance"] = frozen.provenance.capture_toolchain(cxx, cxx, {})
            pinned = {**toolchain, **frozen.provenance.capture_dependencies([hpx])}
            build = _fake_build_tree(
                root, "hpx-consumption", cxx=cxx,
                link_flags=["-pthread", "-Wl,-z,defs", "-fvisibility=hidden"],
                link_libraries=[str(path) for path in libraries],
            )
            evidence = frozen._build_tree_evidence(
                build, [], release_flags=_RELEASE_FLAGS,
                interprocedural_optimization=False, openmp=False,
                expected_cxx=cxx,
                expected_cmake=Path(toolchain["cmake_executable"]),
                expected_ninja=Path(toolchain["ninja_executable"]),
                attested_include_roots=(build,), attested_library_roots=(build, hpx),
                attested_dependency_roots=(hpx,), expected_executable_output="hpx-consumption",
            )
            consumed = frozen.attest_build_dependency_usage(evidence, pinned, (build,))
            paths = {record["path"] for record in consumed}
            self.assertTrue({str(pthread_terminal), str(root / "lib/libc.so.6")}.issubset(paths))
            self.assertIn(str(hpx / "lib/cmake/HPX/HPXInternalTargets.cmake"), paths)
            for path in (
                pthread_terminal, root / "lib/libc.so.6",
                hpx / "lib/cmake/HPX/HPXInternalTargets.cmake", cxx,
            ):
                with self.subTest(drift=path.name):
                    original = path.read_bytes()
                    path.write_bytes(original + b"\nchanged input\n")
                    with self.assertRaises(frozen.FrozenAdapterError):
                        frozen.attest_build_dependency_usage(evidence, pinned, (build,))
                    path.write_bytes(original)
            altered = dict(pinned)
            inventory = pinned["dependency_provenance"]
            payload = {"roots": inventory["roots"], "identity_files": [
                item for item in inventory["identity_files"] if not item["path"].endswith("HPXInternalTargets.cmake")
            ]}
            digest = frozen.provenance._canonical_sha256(payload)
            altered["dependency_provenance"] = {**payload, "canonical_sha256": digest}
            altered["dependency_set_sha256"] = digest
            with self.assertRaises(frozen.FrozenAdapterError):
                frozen.attest_build_dependency_usage(evidence, altered, (build,))

    def test_runtime_link_evidence_rejects_implicit_library_selection(self) -> None:
        """Catches runtime bytes selected without an exact linked-file identity."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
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

    def test_selected_executable_attests_linked_archive_flags_and_headers(self) -> None:
        """CMake records archive inputs after | and again in LINK_LIBRARIES."""
        for spelling, mutation in product(
            ("canonical", "dot-relative", "absolute"),
            ("safe", "hidden-flag", "hidden-header"),
        ):
            with self.subTest(spelling=spelling, mutation=mutation), tempfile.TemporaryDirectory() as directory:
                root = Path(directory).resolve()
                toolchain = _fake_toolchain(root)
                cxx = Path(toolchain["cxx_executable"])
                archive_operand = {
                    "canonical": "libarchive-closure.a",
                    "dot-relative": "./libarchive-closure.a",
                    "absolute": str(root / "archive-closure/libarchive-closure.a"),
                }[spelling]
                build = _fake_build_tree(root, "archive-closure", cxx=cxx, link_libraries=[archive_operand])
                archive_source = build / "archive.cpp"
                archive_source.write_text("int archive() { return 1; }\n")
                archive_object = "CMakeFiles/archive-closure.dir/archive.cpp.o"
                (build / archive_object).write_bytes(b"fixture archive object\n")
                graph = build / "build.ninja"
                contents = graph.read_text().replace(
                    "build libarchive-closure.a: CXX_STATIC_LIBRARY_LINKER CMakeFiles/archive-closure.dir/fixture.cpp.o",
                    "build libarchive-closure.a: CXX_STATIC_LIBRARY_LINKER " + archive_object,
                ).replace(
                    "build archive-closure: CXX_EXECUTABLE_LINKER CMakeFiles/archive-closure.dir/fixture.cpp.o\n",
                    "build archive-closure: CXX_EXECUTABLE_LINKER CMakeFiles/archive-closure.dir/fixture.cpp.o | libarchive-closure.a\n",
                )
                archive_flags = " ".join(_RELEASE_FLAGS) + (" -ffast-math" if mutation == "hidden-flag" else "")
                graph.write_text(contents + f"build {archive_object}: CXX_COMPILER archive.cpp\n  DEFINES = -DFIXTURE=1\n  FLAGS = {archive_flags}\n  INCLUDES = -I{build}\n")
                hidden = root / "unattested.hpp"
                hidden.write_text("unattested header\n")
                (build / "archive-deps.txt").write_text(
                    "object: #deps 2\n    " + str(archive_source) + "\n"
                    + ("    " + str(hidden) + "\n" if mutation == "hidden-header" else "")
                )
                ninja = Path(toolchain["ninja_executable"])
                ninja.write_text(
                    '#!/bin/sh\nif [ "$1" = -C ]; then\n'
                    f'  if [ "$5" = "{archive_object}" ]; then cat "$2/archive-deps.txt"; else cat "$2/fixture-deps.txt"; fi\n'
                    'else printf "1.13.1\\n"; fi\n'
                )
                def inspect():
                    evidence = frozen._build_tree_evidence(
                        build, [], release_flags=_RELEASE_FLAGS,
                        interprocedural_optimization=False, openmp=False,
                        expected_cxx=cxx, expected_cmake=Path(toolchain["cmake_executable"]), expected_ninja=ninja,
                        attested_include_roots=(build,), attested_library_roots=(build,),
                        expected_executable_output="archive-closure",
                    )
                    usage = frozen.attest_build_dependency_usage(evidence, toolchain, (build,))
                    return evidence, usage
                if mutation == "safe":
                    evidence, usage = inspect()
                    self.assertIn(str(archive_source), {item["resolved_path"] for item in evidence["rules"]["compile_inputs"]})
                    self.assertIn(str(archive_source), {item["path"] for item in usage})
                else:
                    with self.assertRaises(frozen.FrozenAdapterError):
                        inspect()

    def test_runtime_link_evidence_closes_gnu_linker_scripts(self) -> None:
        """Catches hashing a linker script without its terminal runtime bytes."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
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

    def test_runtime_linker_script_records_external_reference(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            runtime = root / "lib/libm.so"
            (root / "outside").mkdir()
            terminal = root / "outside/libscientific_runtime.so"
            terminal.write_bytes(b"!<arch>\nexternal runtime\n")
            runtime.write_text(f"GROUP ( {terminal} )\n")
            build = _fake_build_tree(
                root, "external-runtime", cxx=cxx, link_libraries=["-lm"]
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
            linked = next(
                item for item in evidence["rules"]["linked_files"]
                if item["path"] == "-lm"
            )
            self.assertIn(str(terminal), {
                item["resolved_path"] for item in linked["closure"]
            })
            self.assertEqual(
                next(
                    item["sha256"] for item in linked["closure"]
                    if item["resolved_path"] == str(terminal)
                ),
                hashlib.sha256(terminal.read_bytes()).hexdigest(),
            )

    def test_runtime_soname_symlink_records_its_actual_terminal(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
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
            linked = next(
                item for item in evidence["rules"]["linked_files"]
                if item["path"] == "-lgcc_s_asneeded"
            )
            terminal = next(
                item for item in linked["closure"]
                if item["resolved_path"] == str(unrelated)
            )
            self.assertEqual(
                terminal["sha256"], hashlib.sha256(unrelated.read_bytes()).hexdigest()
            )

    def test_build_tree_binds_compile_inputs_and_selected_adapter_tu(self) -> None:
        """Catches an unrecorded TU or a different API shim producing the adapter."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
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
            self.assertEqual(
                {
                    item["resolved_path"]
                    for item in evidence["rules"]["compile_inputs"]
                },
                {str(source.resolve()), str(extra_source.resolve())},
            )

    def test_build_tree_rejects_unattested_inputs_and_unproduced_artifacts(self) -> None:
        """Catches compile/link operands that do not have validated producers."""

        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory).resolve()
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
                    contents = graph.read_text().replace(old, new)
                    if name == "unproduced-archive-input":
                        object_file = f"CMakeFiles/{name}.dir/fixture.cpp.o"
                        contents = contents.replace(
                            f"build {name}: CXX_EXECUTABLE_LINKER {object_file}",
                            f"build {name}: CXX_EXECUTABLE_LINKER "
                            f"{object_file} lib{name}.a",
                        )
                    graph.write_text(contents)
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
                        "forward_reference_role",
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
                        "forward_reference_role",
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
                        "forward_reference_role",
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
            root = Path(temporary).resolve()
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
                dependency_prefixes=[Path(p) for p in toolchain["dependency_prefixes"]],
                cxx=Path(toolchain["cxx_executable"]),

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
                dependency_prefixes=[Path(p) for p in toolchain["dependency_prefixes"]],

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
                Path(stamp["toolchain"]["dependency_prefixes"][0])
                / "include/dependency.hpp"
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
                Path(stamp["toolchain"]["dependency_prefixes"][0]) / "metadata.json"
            )
            dependency_original = dependency_manifest.read_bytes()
            dependency_manifest.write_bytes(b'{"mutated":true}\n')
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "dependency"):
                frozen.validate_build_stamp(stamp)
            dependency_manifest.write_bytes(dependency_original)

            dependency_untracked = Path(stamp["toolchain"]["dependency_prefixes"][1]) / "untracked"
            dependency_untracked.write_text("dirty\n")
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "dependency"):
                frozen.validate_build_stamp(stamp)
            dependency_untracked.unlink()

            source.write_text("mutated after stamp")
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "live file"):
                frozen.validate_build_stamp(stamp)

    def test_stamp_requires_complete_installed_package_and_exact_backend(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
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
                dependency_prefixes=[Path(p) for p in toolchain["dependency_prefixes"]],
                cxx=Path(toolchain["cxx_executable"]),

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
                    dependency_prefixes=[Path(p) for p in toolchain["dependency_prefixes"]],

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
            dependency_prefixes=[Path("/dependencies"), Path("/second-prefix")],
            cxx=Path("/usr/bin/g++"),

            identity_sha256="a" * 64,
            release_flags=_RELEASE_FLAGS,
            interprocedural_optimization=True,
        )
        self.assertIn("-DQUEST_QSVT_ADAPTER_API=0.3", command)
        self.assertIn("-Dquest_qsvt_DIR=/install/api_0_3/lib/cmake/quest_qsvt", command)
        self.assertIn("-DCMAKE_PREFIX_PATH=/install/api_0_3;/dependencies;/second-prefix", command)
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
            [],
        )
        self.assertNotIn("0.2", " ".join(command))

        project_command = frozen.project_configure_command(
            source=Path("/source/api_0_3"),
            build=Path("/build/project_0_3"),
            install=Path("/install/api_0_3"),
            cmake=Path("/usr/bin/cmake"),
            ninja=Path("/usr/bin/ninja"),
            dependency_prefixes=[Path("/dependencies"), Path("/second-prefix")],
            cxx=Path("/usr/bin/g++"),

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
            [],
        )

        openmp = frozen.adapter_configure_command(
            generation="0.4",
            source=Path("/adapter/api_0_4"),
            build=Path("/build/api_0_4"),
            prefix=Path("/install/api_0_4"),
            cmake=Path("/usr/bin/cmake"),
            ninja=Path("/usr/bin/ninja"),
            dependency_prefixes=[Path("/dependencies"), Path("/second-prefix")],
            cxx=Path("/usr/bin/g++"),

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
                dependency_prefixes=[Path("/dependencies"), Path("/second-prefix")],
                cxx=Path("/usr/bin/g++"),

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

    def test_dependency_aliases_and_symlinks_preserve_bytes(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            installed = root / "installed"
            dependency = installed / "include/dependency.hpp"
            dependency.parent.mkdir(parents=True)
            dependency.write_text("dependency\n")
            alias = root / "installed-alias"
            alias.symlink_to(installed, target_is_directory=True)
            self.assertEqual(
                frozen.dependency_tree_records(alias),
                frozen.dependency_tree_records(installed),
            )

            internal = installed / "include/dependency-alias.hpp"
            internal.symlink_to("dependency.hpp")
            records = frozen.dependency_tree_records(installed)
            symlink = next(record for record in records if record["kind"] == "symlink")
            self.assertEqual(symlink["target"], "dependency.hpp")
            original_digest = frozen._canonical_sha256(records)
            dependency.write_text("mutated dependency\n")
            self.assertNotEqual(
                frozen._canonical_sha256(frozen.dependency_tree_records(installed)),
                original_digest,
            )

            versioned = installed / "lib/libchain.so.1.2"
            versioned.parent.mkdir(parents=True)
            versioned.write_bytes(b"versioned library")
            soname = versioned.with_name("libchain.so.1")
            soname.symlink_to(versioned.name)
            linker_name = versioned.with_name("libchain.so")
            linker_name.symlink_to(soname.name)
            chain_records = frozen.dependency_tree_records(installed)
            top = next(
                record
                for record in chain_records
                if record["path"] == "lib/libchain.so"
            )
            self.assertEqual(top["target"], "libchain.so.1")
            missing_hop = [
                record
                for record in chain_records
                if record["path"] != "lib/libchain.so.1"
            ]
            self.assertEqual(
                frozen._validate_dependency_records(missing_hop), missing_hop
            )

            external = root / "external"
            external.write_text("external\n")
            escaping = installed / "include/escaping"
            escaping.symlink_to(external)
            external_record = next(
                record
                for record in frozen.dependency_tree_records(installed)
                if record["path"] == "include/escaping"
            )
            self.assertEqual(external_record["target"], str(external))
            self.assertEqual(
                external_record["target_sha256"],
                hashlib.sha256(external.read_bytes()).hexdigest(),
            )
            escaping.unlink()

            dangling = installed / "include/dangling"
            dangling.symlink_to("missing")
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "unavailable"):
                frozen.dependency_tree_records(installed)

    def test_flags_allow_only_the_attested_external_autodiff_proxy(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            toolchain = _fake_toolchain(root)
            cxx = Path(toolchain["cxx_executable"])
            prefix = Path(toolchain["dependency_prefixes"][0])
            external = prefix / "include/autodiff"
            (external / "forward").mkdir(parents=True)
            (external / "forward/dual.hpp").write_text("// external autodiff\n")
            build = _fake_build_tree(root, "proxy-flags", cxx=cxx)
            proxy = build / "nlft_bench_external_autodiff_include"
            proxy.mkdir()
            (proxy / "autodiff").symlink_to(external, target_is_directory=True)
            graph = build / "build.ninja"
            original = graph.read_text()
            graph.write_text(original.replace("FLAGS = " + " ".join(_RELEASE_FLAGS), "FLAGS = " + " ".join(_RELEASE_FLAGS) + f" -I{proxy}"))
            def inspect():
                return frozen._build_tree_evidence(
                    build, ["cmake", "-S", "/source"], release_flags=_RELEASE_FLAGS,
                    interprocedural_optimization=False, openmp=False, expected_cxx=cxx,
                    expected_cmake=Path(toolchain["cmake_executable"]),
                    expected_ninja=Path(toolchain["ninja_executable"]),
                    attested_include_roots=(build, prefix), attested_library_roots=(build,),
                    attested_dependency_roots=(prefix,),
                )
            self.assertIn("rules", inspect())
            (proxy / "autodiff").unlink()
            local = build / "local/autodiff"
            (local / "forward").mkdir(parents=True)
            (local / "forward/dual.hpp").write_text("// unrecorded project override\n")
            (proxy / "autodiff").symlink_to(local, target_is_directory=True)
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "unattested"):
                inspect()
            graph.write_text(original.replace("FLAGS = " + " ".join(_RELEASE_FLAGS), "FLAGS = " + " ".join(_RELEASE_FLAGS) + f" -I{prefix}"))
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "unapproved extra"):
                inspect()

    def test_generated_ninja_rules_reject_hidden_flags_and_wrappers(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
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
                    "-lscientific",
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
                ["-latomic", "-lgcc_s_asneeded", "-lscientific"],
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
            external_build = _fake_build_tree(
                root,
                "external-library",
                cxx=cxx,
                link_libraries=[str(external_library)],
            )
            external_evidence = frozen._build_tree_evidence(
                external_build,
                ["cmake", "-S", "/source"],
                release_flags=_RELEASE_FLAGS,
                interprocedural_optimization=False,
                openmp=False,
                expected_cxx=cxx,
                expected_cmake=Path(toolchain["cmake_executable"]),
                expected_ninja=Path(toolchain["ninja_executable"]),
                attested_include_roots=(external_build,),
                attested_library_roots=(external_build,),
            )
            self.assertIn(
                {
                    "path": str(external_library),
                    "resolved_path": str(external_library),
                    "sha256": hashlib.sha256(external_library.read_bytes()).hexdigest(),
                },
                external_evidence["rules"]["linked_files"],
            )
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
                ("link-library-plugin", {"link_libraries": ["-Wl,--plugin=/evil"]}),
                ("link-library-wrap", {"link_libraries": ["-Wl,--wrap=malloc"]}),
                ("external-header", {"includes": [f"-I{external_include}"]}),
                ("external-search", {"link_paths": [f"-L{external_search}"]}),
                ("missing-ar", {"ar": root / "tools/missing-ar"}),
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
