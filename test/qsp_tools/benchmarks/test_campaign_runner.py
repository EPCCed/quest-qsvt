from __future__ import annotations

import copy
import hashlib
import contextlib
import io
import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

import run_nlft_openmp_campaign as runner
import campaign_validation as contract
import frozen_adapter_contract as frozen
import dependency_provenance as dependencies
import native_build_contract as native
from campaign_test_fixtures import (
    SYSTEM_ALLOCATOR_IDENTITY,
    make_fixture,
    make_row,
    write_campaign,
)
from campaign_validation import load_campaign


_REPOSITORY = Path(__file__).resolve().parents[3]


def _measurement_contract(build: dict[str, object]) -> dict[str, object]:
    allocator = {
        "schema_version": "nlft-allocator-1",
        "kind": "system",
        "provider": "libc",
        "version": "system-default",
        "library": None,
        "configuration": {},
    }
    assert contract.canonical_sha256(allocator) == SYSTEM_ALLOCATOR_IDENTITY
    return {
        "instrumentation_kind": build["instrumentation_kind"],
        "allocator": allocator,
        "allocator_identity_sha256": SYSTEM_ALLOCATOR_IDENTITY,
    }


def _frozen_source(root: Path, commit: str) -> Path:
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


def _expected_build_identity(
    manifest: dict[str, object],
    implementation: dict[str, object],
    build: dict[str, object],
) -> str:
    semantic_build = {
        key: value
        for key, value in build.items()
        if key not in {"binary_sha256", "build_stamp_sha256"}
    }
    return contract.canonical_sha256(
        {
            "schema_version": manifest["schema_version"],
            "campaign_id": manifest["campaign_id"],
            "implementation": implementation,
            "build": semantic_build,
        }
    )


def _expected_description(
    manifest: dict[str, object],
    implementation: dict[str, object],
    build: dict[str, object],
) -> dict[str, object]:
    api_generation = implementation["api_generation"]
    build_identity = _expected_build_identity(manifest, implementation, build)
    cutoffs = (
        {
            "nlft_coefficients": 2048,
            "weiss_pointwise": 16384,
            "weiss_residual_pairs": 65536,
        }
        if api_generation == "0.4"
        else None
    )
    if implementation["id"] in frozen.implementation_capabilities():
        uses_openmp = api_generation == "0.4"
        return {
            "api_generation": api_generation,
            "build_identity_sha256": build_identity,
            "cplusplus": build["cplusplus"],
            "cutoffs": cutoffs if uses_openmp else None,
            "fft_backend": build["fft_backend"],
            "instrumentation_kind": build["instrumentation_kind"],
            "allocator_identity_sha256": build["allocator_identity_sha256"],
            "openmp_compiled": uses_openmp,
            "uses_openmp": uses_openmp,
            "project_version": f'{implementation["project_generation"]}.0',
            "schema_version": "0.4.0",
        }
    return {
        "api_generation": api_generation,
        "build_identity_sha256": build_identity,
        "cplusplus": build["cplusplus"],
        "cutoffs": cutoffs,
        "fft_backend": build["fft_backend"],
        "instrumentation_kind": build["instrumentation_kind"],
        "instrumentation_identity_sha256": build[
            "instrumentation_identity_sha256"
        ],
        "allocator_identity_sha256": build["allocator_identity_sha256"],
        "executor_runtime": "hpx" if build["task_runtime"] == "hpx" else "sequenced",
        "hpx_version": (
            build["provenance"]["runtime"]["version"]
            if build["task_runtime"] == "hpx"
            else None
        ),
        "project_version": f'{implementation["project_generation"]}.0',
        "schema_version": "0.4.0",
    }


def _fixture_toolchain(stamp: Path):
    shared_toolchain = stamp.parent / ".shared-stamp-toolchain"
    dependency_prefix = shared_toolchain / "dependencies"
    dependency_prefix.mkdir(parents=True, exist_ok=True)
    dependency_file = dependency_prefix / "include/dependency.hpp"
    dependency_file.parent.mkdir(parents=True, exist_ok=True)
    dependency_file.write_text("fixture dependency\n")
    tools = shared_toolchain / "tools"
    tools.mkdir(parents=True, exist_ok=True)
    tool_files = {
        "cxx": tools / "cxx",
        "cmake": tools / "cmake",
        "ninja": tools / "ninja",
    }
    tool_files["cxx"].write_text(
        "#!/bin/sh\n"
        "case \"$1\" in\n"
        "  -dumpfullversion) printf '16.1.1\\n' ;;\n"
        "  -dumpmachine) printf 'x86_64-linux-gnu\\n' ;;\n"
        "  --version) printf 'g++ (fixture) 16.1.1\\n' ;;\n"
        "esac\n"
    )
    tool_files["cmake"].write_text(
        "#!/bin/sh\nprintf 'cmake version 4.1.0\\n'\n"
    )
    tool_files["ninja"].write_text(
        "#!/bin/sh\n"
        "if [ \"$4\" = \"deps\" ]; then\n"
        f"  printf 'object: deps\\n    {dependency_file}\\n'\n"
        "else printf '1.13.1\\n'; fi\n"
    )

    for path in tool_files.values():
        path.chmod(0o755)
    digest = lambda path: hashlib.sha256(path.read_bytes()).hexdigest()
    dependency_fragment = dependencies.capture_dependencies([dependency_prefix])
    compiler_inputs = dependencies.capture_toolchain(tool_files["cxx"], tool_files["cxx"], {})
    toolchain = {
        "compiler_id": "GNU",
        "compiler_version": "16.1.1",
        "compiler_target": "x86_64-linux-gnu",
        "cxx_executable": str(tool_files["cxx"].resolve()),
        "cxx_sha256": digest(tool_files["cxx"]),
        "cmake_executable": str(tool_files["cmake"].resolve()),
        "cmake_version": "cmake version 4.1.0",
        "cmake_sha256": digest(tool_files["cmake"]),
        "ninja_executable": str(tool_files["ninja"].resolve()),
        "ninja_version": "1.13.1",
        "ninja_sha256": digest(tool_files["ninja"]),
        "git_executable": str(frozen._TRUSTED_GIT),
        "git_version": subprocess.run(
            [str(frozen._TRUSTED_GIT), "--version"],
            check=True,
            capture_output=True,
            text=True,
            env=frozen._git_environment(),
        ).stdout.strip(),
        "git_sha256": digest(frozen._TRUSTED_GIT),
        "generator": "Ninja",
        **dependency_fragment,
        "toolchain_provenance": compiler_inputs,
    }
    return tool_files, toolchain, dependency_fragment, compiler_inputs


def _write_build_tree_fixture(
    tool_files, release_flags, ipo,
    directory: Path,
    install_files: list[Path] | None = None,
    executable_output: str = "fixture-target",
    translation_unit: Path | None = None,
) -> None:
    rules = directory / "CMakeFiles/rules.ninja"
    rules.parent.mkdir(parents=True, exist_ok=True)
    include = directory / "include"
    library_dir = directory / "lib"
    include.mkdir()
    library_dir.mkdir()
    library = library_dir / "libfixture.a"
    library.write_bytes(b"fixture archive")
    source = translation_unit or (directory / "fixture.cpp")
    if translation_unit is None:
        source.write_text("int fixture() { return 0; }\n")
    source_operand = (
        str(source.resolve()) if translation_unit is not None else "fixture.cpp"
    )
    object_file = directory / "CMakeFiles/fixture.dir/fixture.cpp.o"
    object_file.parent.mkdir(parents=True)
    object_file.write_bytes(b"fixture object\n")
    (directory / "libfixture-target.a").write_bytes(b"fixture archive\n")
    (directory / executable_output).write_bytes(b"fixture executable\n")
    cache = {
        "CMAKE_AR": "/usr/bin/ar",
        "BUILD_SHARED_LIBS": "OFF",
        "CMAKE_BUILD_TYPE": "Release",
        "CMAKE_CXX_COMPILER": tool_files["cxx"].resolve(),
        "CMAKE_CXX_COMPILER_AR": "/usr/bin/ar",
        "CMAKE_CXX_COMPILER_LAUNCHER": "",
        "CMAKE_CXX_COMPILER_RANLIB": "/usr/bin/ranlib",
        "CMAKE_CXX_FLAGS": "",
        "CMAKE_CXX_FLAGS_RELEASE": " ".join(release_flags),
        "CMAKE_DISABLE_FIND_PACKAGE_MPI": "ON",
        "CMAKE_EXE_LINKER_FLAGS": "",
        "CMAKE_EXE_LINKER_FLAGS_RELEASE": "",
        "CMAKE_INTERPROCEDURAL_OPTIMIZATION": "ON" if ipo else "OFF",
        "CMAKE_MAKE_PROGRAM": tool_files["ninja"].resolve(),
        "CMAKE_MODULE_LINKER_FLAGS": "",
        "CMAKE_MODULE_LINKER_FLAGS_RELEASE": "",
        "CMAKE_RANLIB": "/usr/bin/ranlib",
        "CMAKE_SHARED_LINKER_FLAGS": "",
        "CMAKE_SHARED_LINKER_FLAGS_RELEASE": "",
    }
    (directory / "CMakeCache.txt").write_text(
        "".join(f"{key}:STRING={value}\n" for key, value in cache.items())
    )
    (directory / "build.ninja").write_text(
        "include CMakeFiles/rules.ninja\n"
        "build CMakeFiles/fixture.dir/fixture.cpp.o: CXX_COMPILER "
        f"{source_operand}\n"
        "  DEFINES = -DFIXTURE=1\n"
        f"  FLAGS = {' '.join(release_flags)}\n"
        f"  INCLUDES = -I{include}\n"
        "build libfixture-target.a: CXX_STATIC_LIBRARY_LINKER "
        "CMakeFiles/fixture.dir/fixture.cpp.o\n"
        "  TARGET_FILE = libfixture-target.a\n"
        "  PRE_LINK = :\n"
        "  POST_BUILD = :\n"
        f"build {executable_output}: CXX_EXECUTABLE_LINKER "
        "CMakeFiles/fixture.dir/fixture.cpp.o\n"
        f"  FLAGS = {' '.join(release_flags)}\n"
        f"  LINK_LIBRARIES = {library}\n"
        f"  TARGET_FILE = {executable_output}\n"
        "  PRE_LINK = :\n"
        "  POST_BUILD = :\n"
    )
    (directory / "cmake_install.cmake").write_text(
        "# fixture install graph\n"
    )
    if install_files is not None:
        (directory / "install_manifest.txt").write_text(
            "\n".join(str(path.resolve()) for path in install_files)
            + "\n"
        )
    archive = "/usr/bin/ar" if ipo else "/usr/bin/ar"
    ranlib = "/usr/bin/ranlib" if ipo else "/usr/bin/ranlib"
    rules.write_text(
        "rule CXX_SCAN\n"
        f"  command = {tool_files['cxx'].resolve()} $DEFINES $INCLUDES "
        "$FLAGS -E -x c++ $in -MT $DYNDEP_INTERMEDIATE_FILE -MD "
        "-MF $DEP_FILE -fmodules-ts -fdeps-file=$DYNDEP_INTERMEDIATE_FILE "
        "-fdeps-target=$OBJ_FILE -fdeps-format=p1689r5 "
        "-o $PREPROCESSED_OUTPUT_FILE\n"
        "rule CXX_DYNDEP\n"
        f"  command = {tool_files['cmake'].resolve()} -E cmake_ninja_dyndep "
        "--tdi=CMakeFiles/fixture.dir/CXXDependInfo.json --lang=CXX "
        "--modmapfmt=gcc --dd=$out @$out.rsp\n"
        "rule CXX_COMPILER\n"
        f"  command = {tool_files['cxx'].resolve()} $DEFINES $INCLUDES "
        "$FLAGS -MD -MT $out -MF $DEP_FILE -o $out -c $in\n"
        "rule CXX_EXECUTABLE_LINKER\n"
        f"  command = $PRE_LINK && {tool_files['cxx'].resolve()} $FLAGS "
        "$LINK_FLAGS $in -o $TARGET_FILE $LINK_PATH $LINK_LIBRARIES "
        "&& $POST_BUILD\n"
        "rule CXX_STATIC_LIBRARY_LINKER\n"
        f"  command = $PRE_LINK && {tool_files['cmake'].resolve()} -E rm -f "
        f"$TARGET_FILE && {archive} qc $TARGET_FILE $LINK_FLAGS $in && "
        f"{ranlib} $TARGET_FILE && $POST_BUILD\n"
    )


def _write_bound_stamp(
    stamp: Path,
    binary: Path,
    manifest: dict[str, object],
    implementation: dict[str, object],
    build: dict[str, object],
    description: dict[str, object],
) -> None:
    if implementation["id"] in frozen.implementation_capabilities():
        evidence = Path(
            tempfile.mkdtemp(
                prefix=f'.{build["id"]}-stamp-evidence.', dir=stamp.parent
            )
        )
        install = evidence / "install"
        identity = frozen.frozen_identity(implementation["id"])
        package_contents = {
            "lib/cmake/quest_qsvt/quest_qsvtConfig.cmake": (
                "include(quest_qsvtTargets.cmake)\n"
            ),
            "lib/cmake/quest_qsvt/quest_qsvtConfigVersion.cmake": (
                f'set(PACKAGE_VERSION "{identity["package_version"]}")\n'
            ),
            "lib/cmake/quest_qsvt/quest_qsvtTargets.cmake": (
                "add_library(quest_qsvt::qsp_utils STATIC IMPORTED)\n"
            ),
            "include/nlft.hpp": "header",
            "include/config/eigen.hpp": "#define EIGEN_POCKETFFT_DEFAULT",
            "lib/libqsp_utils.a": "library",
        }
        package_files = []
        for relative, content in package_contents.items():
            path = install / relative
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(content)
            package_files.append(path)
        neutral_source_dir = evidence / "test/qsp_tools"
        adapter_source_dir = neutral_source_dir / "benchmarks/frozen_adapter"
        adapter_source_dir.mkdir(parents=True, exist_ok=True)
        adapter_sources = []
        for name in sorted(frozen._ADAPTER_SOURCE_NAMES):
            path = adapter_source_dir / name
            path.write_text(f"fixture {name}\n")
            adapter_sources.append(path)
        for name in sorted(frozen._NEUTRAL_SOURCE_NAMES):
            path = neutral_source_dir / name
            path.write_text(f"fixture {name}\n")
            adapter_sources.append(path)
        project_build_dir = evidence / "project-build"
        adapter_build_dir = evidence / "adapter-build"
        tool_files, toolchain, dependency_fragment, compiler_inputs = _fixture_toolchain(stamp)
        build["provenance"]["compiler"].update(
            {
                "id": toolchain["compiler_id"],
                "version": toolchain["compiler_version"],
                "target": toolchain["compiler_target"],
                "c_executable": toolchain["cxx_executable"],
                "cxx_executable": toolchain["cxx_executable"],
            }
        )
        build_provenance = build["provenance"]["build"]
        build_provenance.update(dependency_fragment)
        build_provenance["toolchain_provenance"] = compiler_inputs
        build_provenance["cmake_generator"] = toolchain["generator"]
        description.clear()
        description.update(_expected_description(manifest, implementation, build))
        release_flags = build_provenance["configure_release_flags"]
        ipo = build_provenance["interprocedural_optimization"]


        _write_build_tree_fixture(tool_files, release_flags, ipo, project_build_dir, package_files)
        _write_build_tree_fixture(
            tool_files, release_flags, ipo, adapter_build_dir,
            executable_output=binary.name,
            translation_unit=adapter_source_dir
            / ("api_" + identity["api_generation"].replace(".", "_") + ".cpp"),
        )
        configure_command = frozen.adapter_configure_command(
            generation=identity["api_generation"],
            source=adapter_source_dir,
            build=adapter_build_dir,
            prefix=install,
            cmake=tool_files["cmake"],
            ninja=tool_files["ninja"],
            dependency_prefixes=[Path(path) for path in dependency_fragment["dependency_prefixes"]],
            cxx=tool_files["cxx"],
            identity_sha256=description["build_identity_sha256"],
            release_flags=release_flags,
            interprocedural_optimization=ipo,
        )
        frozen_source_dir = _frozen_source(evidence, identity["commit"])
        project_configure_command = frozen.project_configure_command(
            source=frozen_source_dir,
            build=project_build_dir,
            install=install,
            cxx=tool_files["cxx"],
            cmake=tool_files["cmake"],
            ninja=tool_files["ninja"],
            dependency_prefixes=[Path(path) for path in dependency_fragment["dependency_prefixes"]],
            openmp=identity["api_generation"] == "0.4",
            release_flags=release_flags,
            interprocedural_optimization=ipo,
        )
        executable = adapter_build_dir / binary.name
        executable.write_bytes(binary.read_bytes())
        binary.unlink()
        binary.symlink_to(executable)
        record = frozen.make_build_stamp(
            build_id=build["id"],
            implementation_id=implementation["id"],
            implementation_commit=identity["commit"],
            implementation_tree=identity["tree"],
            frozen_source_dir=frozen_source_dir,
            source_clean_before=True,
            source_clean_after=True,
            install_prefix=install,
            package_version=identity["package_version"],
            package_files=package_files,
            adapter_sources=adapter_sources,
            adapter_source_dir=adapter_source_dir,
            adapter_build_dir=adapter_build_dir,
            configure_command=configure_command,
            project_build_dir=project_build_dir,
            project_configure_command=project_configure_command,
            configure_release_flags=release_flags,
            interprocedural_optimization=ipo,
            toolchain=toolchain,
            executable=executable,
            description=description,
        )
    else:
        tool_files, toolchain, dependency_fragment, compiler_inputs = _fixture_toolchain(stamp)
        build["provenance"]["compiler"].update({
            "id": toolchain["compiler_id"], "version": toolchain["compiler_version"],
            "target": toolchain["compiler_target"], "c_executable": toolchain["cxx_executable"],
            "cxx_executable": toolchain["cxx_executable"],
        })
        provenance = build["provenance"]["build"]
        provenance.update(dependency_fragment)
        provenance["toolchain_provenance"] = compiler_inputs
        description.clear()
        description.update(_expected_description(manifest, implementation, build))
        evidence = Path(tempfile.mkdtemp(prefix=f'.{build["id"]}-native.', dir=stamp.parent))
        source = stamp.parent / ".shared-native-source"
        translation_unit = source / "test/qsp_tools/nlft_bench_harness.cpp"
        if not source.exists():
            translation_unit.parent.mkdir(parents=True)
            translation_unit.write_text("int main() {}\n")
            subprocess.run(["git", "init", "-q", str(source)], check=True)
            subprocess.run(["git", "-C", str(source), "add", "."], check=True)
            subprocess.run(["git", "-C", str(source), "-c", "user.name=Fixture", "-c", "user.email=fixture@example.invalid", "-c", "commit.gpgsign=false", "commit", "-qm", "native fixture"], check=True)
        implementation["git_commit"] = subprocess.check_output(["git", "-C", str(source), "rev-parse", "HEAD"], text=True).strip()
        description.clear()
        description.update(_expected_description(manifest, implementation, build))
        build_directory = evidence / "build"
        _write_build_tree_fixture(tool_files, provenance["configure_release_flags"], provenance["interprocedural_optimization"], build_directory, executable_output=binary.name, translation_unit=translation_unit)
        executable = build_directory / binary.name
        executable.write_bytes(binary.read_bytes())
        binary.unlink()
        binary.symlink_to(executable)
        native_contract = native.capture_native_contract(
            source=source, build_directory=build_directory, binary=binary,
            build=build, configure_command=[str(tool_files["cmake"]), "-S", str(source), "-B", str(build_directory)],
            cmake=tool_files["cmake"], ninja=tool_files["ninja"],
        )
        record = {
            "schema_version": "0.4.0",
            "build_id": build["id"],
            "implementation_id": implementation["id"],
            "implementation_commit": implementation["git_commit"],
            "build_identity_sha256": description["build_identity_sha256"],
            "executable": {
                "absolute_path": str(binary.resolve()),
                "sha256": build["binary_sha256"],
            },
            "describe": description,
            "measurement_contract": _measurement_contract(build),
            "build_contract": native_contract,
        }
    record.setdefault("measurement_contract", _measurement_contract(build))
    encoded = json.dumps(record, sort_keys=True, separators=(",", ":")) + "\n"
    stamp.write_text(encoded)
    build["build_stamp_sha256"] = hashlib.sha256(encoded.encode()).hexdigest()


def _bind_fixture_builds(
    manifest: dict[str, object],
    harnesses: dict[str, Path],
    stamps: dict[str, Path],
) -> object:
    implementations = {
        implementation["id"]: implementation
        for implementation in manifest["implementations"]
    }
    builds = {build["id"]: build for build in manifest["builds"]}
    runs = {run["id"]: run for run in manifest["runs"]}
    descriptions: dict[Path, dict[str, object]] = {}

    for build in manifest["builds"]:
        binary = harnesses[build["id"]]
        binary.write_bytes(f'fixture:{build["id"]}'.encode())
        build["binary_sha256"] = hashlib.sha256(binary.read_bytes()).hexdigest()

    bound_builds: set[str] = set()

    def bind(build: dict[str, object]) -> None:
        binary = harnesses[build["id"]]
        implementation = implementations[build["implementation_id"]]
        description = _expected_description(manifest, implementation, build)
        _write_bound_stamp(
            stamps[build["id"]],
            binary,
            manifest,
            implementation,
            build,
            description,
        )
        descriptions[binary.resolve()] = description
        bound_builds.add(build["id"])

    frozen_ids = frozen.implementation_capabilities()
    gating_comparisons = [
        comparison
        for comparison in manifest["comparisons"]
        if comparison["comparison_class"] in contract.GATING_COMPARISON_CLASSES
    ]

    # Frozen stamps replace their nominal compiler/toolchain provenance with the
    # generated, attested fixture toolchain. Materialize reference builds first
    # so active peers can describe the same comparison environment.
    frozen_reference_ids = {
        runs[comparison["reference_run_id"]]["build_id"]
        for comparison in gating_comparisons
        if comparison["reference_run_id"] is not None
        and implementations[
            builds[runs[comparison["reference_run_id"]]["build_id"]][
                "implementation_id"
            ]
        ]["id"]
        in frozen_ids
    }
    for build_id in frozen_reference_ids:
        bind(builds[build_id])

    comparison_build_keys = (
        "build_type",
        "configure_release_flags",
        "release_flags",
        "cmake_generator",
        "dependency_prefixes",
        "dependency_provenance",
        "dependency_set_sha256",
        "toolchain_provenance",
    )
    for comparison in gating_comparisons:
        reference_run_id = comparison["reference_run_id"]
        if reference_run_id is None:
            continue
        reference = builds[runs[reference_run_id]["build_id"]]
        target = builds[runs[comparison["target_run_id"]]["build_id"]]
        if reference is target:
            continue
        reference_provenance = reference["provenance"]
        target_provenance = target["provenance"]
        target_provenance["host"] = copy.deepcopy(reference_provenance["host"])
        target_provenance["compiler"] = copy.deepcopy(
            reference_provenance["compiler"]
        )
        for key in comparison_build_keys:
            target_provenance["build"][key] = copy.deepcopy(
                reference_provenance["build"][key]
            )

    for build in manifest["builds"]:
        if build["id"] not in bound_builds:
            bind(build)

    return lambda executable, environment: descriptions[executable.resolve()]


def _input_contract(
    root: Path, manifest: dict[str, object]
) -> dict[str, object]:
    executable = root / "input-generator"
    executable.write_bytes(b"fixture input generator")
    stamp = root / "input-generator-stamp"
    stamp.write_bytes(b"fixture input generator stamp")
    identity = runner._manifest_generator_identity(manifest)
    input_root = root / "inputs"
    inventory = input_root / manifest["corpus"]["sha256"] / "bundle.json"
    inventory.parent.mkdir(parents=True, exist_ok=True)
    if not inventory.exists():
        inventory.write_bytes(b"fixture inventory\n")

    def attest_generator(*args: object) -> dict[str, str]:
        if executable.read_bytes() != b"fixture input generator" or stamp.read_bytes() != b"fixture input generator stamp":
            raise runner.CampaignRunError("fixture generator drift")
        return dict(identity)

    def attest_bundle(*args: object) -> None:
        if inventory.read_bytes() != b"fixture inventory\n":
            raise runner.CampaignRunError("fixture input drift")

    def prepare(*args: object) -> tuple[Path, dict[str, str]]:
        del args
        generator = attest_generator()
        attest_bundle()
        return input_root, generator

    return {
        "input_generator": executable,
        "input_generator_stamp": stamp,
        "input_preparer": prepare,
        "input_generator_attestor": attest_generator,
        "input_bundle_attestor": attest_bundle,
    }


def _mutate_campaign_identity(source, root, manifest, harnesses, inputs):
    if source == "build":
        next(iter(harnesses.values())).write_bytes(b"changed harness")
    elif source == "dependency":
        prefix = Path(manifest["builds"][0]["provenance"]["build"]["dependency_prefixes"][0])
        (prefix / "include/dependency.hpp").write_bytes(b"changed dependency")
    elif source == "generator":
        inputs["input_generator"].write_bytes(b"changed generator")
    else:
        (root / "inputs" / manifest["corpus"]["sha256"] / "bundle.json").write_bytes(b"changed inputs")


class CampaignRunnerTests(unittest.TestCase):
    def test_linux_host_identity_uses_allocation_visible_affinity(self) -> None:
        files = {
            Path("/proc/cpuinfo"): "model name : Test CPU\n",
            Path("/etc/os-release"): 'NAME="Test Linux"\nVERSION_ID="1"\n',
        }
        host = runner.inspect_live_host(
            platform_name="linux",
            text_reader=lambda path: files[path],
            affinity_reader=lambda: {2, 4, 6},
            machine_reader=lambda: "x86_64",
            kernel_release_reader=lambda: "6.12.0",
        )
        self.assertEqual(host["logical_cores"], 3)
        self.assertEqual(host["cpu_model"], "Test CPU")
        self.assertEqual(host["os_name"], "Test Linux")

    def test_host_identity_fails_closed_on_empty_affinity_or_mismatch(self) -> None:
        files = {
            Path("/proc/cpuinfo"): "model name : Test CPU\n",
            Path("/etc/os-release"): 'NAME="Test Linux"\nVERSION_ID="1"\n',
        }
        with self.assertRaisesRegex(runner.CampaignRunError, "affinity"):
            runner.inspect_live_host(
                platform_name="linux",
                text_reader=lambda path: files[path],
                affinity_reader=set,
            )
        with self.assertRaisesRegex(runner.CampaignRunError, "host identity mismatch"):
            runner.verify_live_host(
                {"cpu_model": "expected"}, inspector=lambda: {"cpu_model": "other"}
            )

    def test_parallel_environment_rejects_ambient_runtime_and_build_variables(self) -> None:
        for key in (
            "OMP_NUM_THREADS",
            "HPX_NUM_THREADS",
            "TBB_NUM_THREADS",
            "MALLOC_CONF",
            "MIMALLOC_VERBOSE",
            "TCMALLOC_SAMPLE_PARAMETER",
            "OPENBLAS_NUM_THREADS",
            "MKL_NUM_THREADS",
            "BLIS_NUM_THREADS",
            "VECLIB_MAXIMUM_THREADS",
            "NUMEXPR_NUM_THREADS",
            "GLIBC_TUNABLES",
            "CC",
            "LD_PRELOAD",
            "LD_LIBRARY_PATH",
            "NIX_CFLAGS_COMPILE",
            "NIX_CFLAGS_COMPILE_FOR_TARGET",
            "CMAKE_CXX_COMPILER_LAUNCHER",
            "CCC_OVERRIDE_OPTIONS",
            "CLANG_CONFIG_FILE_USER_DIR",
            "GCC_EXEC_PREFIX",
        ):
            with self.subTest(key=key), self.assertRaisesRegex(
                runner.CampaignRunError, "not clean"
            ):
                runner.campaign_environment({key: "unsafe"}, {"kind": "sequenced"})

    def test_recorded_nix_controls_are_checked_without_leaking_into_measurements(self) -> None:
        recorded = {"NIX_CFLAGS_COMPILE": "-isystem /sdk"}
        self.assertEqual(
            runner.campaign_environment(recorded, {"kind": "sequenced"}, toolchain_environment=recorded),
            {"LC_ALL": "C"},
        )
        with self.assertRaisesRegex(runner.CampaignRunError, "not clean"):
            runner.campaign_environment({"NIX_CFLAGS_COMPILE": "-ffast-math"}, {"kind": "sequenced"}, toolchain_environment=recorded)
        with self.assertRaisesRegex(runner.CampaignRunError, "unsupported"):
            runner.campaign_environment({}, {"kind": "sequenced"}, toolchain_environment={"CMAKE_CXX_COMPILER_LAUNCHER": "injected"})

    def test_removed_dependency_manager_arguments_are_rejected(self) -> None:
        for option in ("--vcpkg-root", "--vcpkg-installed-dir", "--vcpkg-toolchain-file"):
            with self.subTest(option=option), contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit) as raised:
                runner._parser().parse_args(["validate", "--manifest", "manifest.json", option, "/unused"])
            self.assertEqual(raised.exception.code, 2)

    def test_openmp_environment_is_derived_from_run_executor(self) -> None:
        executor = {
            "kind": "openmp",
            "hpx_version": None,
            "requested_workers": 4,
            "effective_workers": 4,
            "scheduler": "libomp",
            "pool": "default",
        }
        declared = contract.canonical_run_environment(executor)
        environment = runner.campaign_environment(
            {"PATH": "/bin", "UNRELATED": "not-propagated"}, executor, declared
        )
        self.assertEqual(environment["OMP_DYNAMIC"], "FALSE")
        self.assertEqual(environment["OMP_NUM_THREADS"], "4")
        self.assertEqual(environment["LC_ALL"], "C")
        self.assertNotIn("PATH", environment)
        self.assertNotIn("UNRELATED", environment)

    def test_hpx_and_sequenced_environment_do_not_fabricate_openmp_evidence(self) -> None:
        for kind, requested in (("hpx", 4), ("sequenced", None)):
            executor = {
                "kind": kind,
                "hpx_version": "1.11.0" if kind == "hpx" else None,
                "requested_workers": requested,
                "effective_workers": requested or 1,
                "scheduler": "local-priority-fifo" if kind == "hpx" else None,
                "pool": "default" if kind == "hpx" else None,
            }
            environment = runner.campaign_environment(
                {"PATH": "/bin"},
                executor,
                contract.canonical_run_environment(executor),
            )
            self.assertNotIn("OMP_NUM_THREADS", environment)
            self.assertEqual(environment, {"LC_ALL": "C"})

    def test_comparison_gate_preserves_ordered_compile_and_link_inputs(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            manifest, _ = make_fixture(Path(tmp), case_count=1)
        same = {"compile_flags": ["-O3", "-DNDEBUG"], "definitions": ["-DFIRST=1", "-DSECOND=1"], "includes": [["-I", "first"], ["-I", "second"]], "libraries": ["first.a", "second.a"]}
        builds = {build["id"]: copy.deepcopy(same) for build in manifest["builds"]}
        runner.attest_comparison_contracts(manifest, builds)
        runs = {run["id"]: run for run in manifest["runs"]}
        comparison = next(item for item in manifest["comparisons"] if item["reference_run_id"] is not None and item["comparison_class"] in contract.GATING_COMPARISON_CLASSES)
        target = runs[comparison["target_run_id"]]["build_id"]
        for key in same:
            changed = copy.deepcopy(builds)
            changed[target][key].reverse()
            with self.subTest(key=key), self.assertRaisesRegex(runner.CampaignRunError, "compile/link contracts differ"):
                runner.attest_comparison_contracts(manifest, changed)

    def test_native_stamp_requires_live_source_and_build_evidence(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            build = manifest["builds"][1]
            implementation = next(item for item in manifest["implementations"] if item["id"] == build["implementation_id"])
            binary = root / "harness"
            binary.write_bytes(b"harness")
            stamp = root / "stamp.json"
            build["binary_sha256"] = hashlib.sha256(binary.read_bytes()).hexdigest()
            description = _expected_description(manifest, implementation, build)
            _write_bound_stamp(stamp, binary, manifest, implementation, build, description)
            runner.attest_build_contract(manifest, implementation, build, binary, stamp, {"LC_ALL": "C"}, description_runner=lambda *args: description)
            recorded = json.loads(stamp.read_text())
            source = Path(recorded["build_contract"]["source_dir"])
            (source / "injected.hpp").write_text("// changed project header\n")
            with self.assertRaisesRegex(runner.CampaignRunError, "native build contract"):
                runner.attest_build_contract(manifest, implementation, build, binary, stamp, {"LC_ALL": "C"}, description_runner=lambda *args: description)
            (source / "injected.hpp").unlink()
            rules = Path(recorded["build_contract"]["build"]["build_dir"]) / "CMakeFiles/rules.ninja"
            rules.write_text(rules.read_text() + "# mutated graph\n")
            with self.assertRaisesRegex(runner.CampaignRunError, "native build contract"):
                runner.attest_build_contract(manifest, implementation, build, binary, stamp, {"LC_ALL": "C"}, description_runner=lambda *args: description)

    def test_manifest_loading_retains_corpus_and_provenance_validation(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path, _ = write_campaign(root, manifest, rows[:1])
            loaded = runner.load_validated_manifest(manifest_path)
            self.assertEqual(loaded["schema_version"], "0.4.0")

            changed = copy.deepcopy(manifest)
            changed["builds"][0]["provenance"]["build"]["cmake_generator"] = (
                "Unix Makefiles"
            )
            manifest_path, _ = write_campaign(root, changed, rows[:1])
            with self.assertRaisesRegex(runner.CampaignRunError, "Ninja"):
                runner.load_validated_manifest(manifest_path)

    def test_live_dependency_and_runtime_provenance_must_match_exactly(self) -> None:
        expected = {"git_commit": "a" * 40, "toolchain_sha256": "b" * 64}
        self.assertEqual(
            runner.verify_live_identity(expected, inspector=lambda: copy.deepcopy(expected)),
            expected,
        )
        with self.assertRaisesRegex(runner.CampaignRunError, "identity mismatch"):
            runner.verify_live_identity(
                expected,
                inspector=lambda: {
                    "git_commit": "a" * 40,
                    "toolchain_sha256": "c" * 64,
                },
            )

    def test_live_dependency_bundle_matches_frozen_stamp_contract(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            prefix = Path(tmp) / "dependencies"
            prefix.mkdir()
            (prefix / "dependency.hpp").write_text("// dependency")
            fragment = dependencies.capture_dependencies([prefix])
            observed = dependencies.inspect_dependency_provenance(fragment)
            self.assertEqual(observed, fragment["dependency_provenance"])
            self.assertEqual(observed["canonical_sha256"], fragment["dependency_set_sha256"])

    def test_binary_and_build_stamp_hashes_are_attested(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            binary = root / "harness"
            stamp = root / "build-stamp.json"
            binary.write_bytes(b"binary")
            stamp.write_bytes(b"stamp")
            build = {
                "binary_sha256": hashlib.sha256(b"binary").hexdigest(),
                "build_stamp_sha256": hashlib.sha256(b"stamp").hexdigest(),
            }
            runner.verify_build_artifacts(build, binary=binary, build_stamp=stamp)
            binary.write_bytes(b"changed")
            with self.assertRaisesRegex(runner.CampaignRunError, "binary"):
                runner.verify_build_artifacts(build, binary=binary, build_stamp=stamp)

    def test_allocator_descriptor_is_hashed_and_instrumentation_bound(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            build = manifest["builds"][0]
            measurement = _measurement_contract(build)
            self.assertEqual(
                runner.attest_measurement_contract(measurement, build), measurement
            )

            changed = copy.deepcopy(measurement)
            changed["allocator"]["provider"] = "other-libc"
            with self.assertRaisesRegex(runner.CampaignRunError, "allocator identity"):
                runner.attest_measurement_contract(changed, build)

            changed = copy.deepcopy(measurement)
            changed["instrumentation_kind"] = "profiling"
            with self.assertRaisesRegex(runner.CampaignRunError, "instrumentation"):
                runner.attest_measurement_contract(changed, build)

    def test_build_description_json_is_strict_and_type_safe(self) -> None:
        valid = {
            "api_generation": "0.4",
            "build_identity_sha256": "a" * 64,
            "cplusplus": 202302,
            "cutoffs": {
                "nlft_coefficients": 2048,
                "weiss_pointwise": 16384,
                "weiss_residual_pairs": 65536,
            },
            "fft_backend": "pocketfft",
            "instrumentation_kind": "none",
            "instrumentation_identity_sha256": "c" * 64,
            "allocator_identity_sha256": "b" * 64,
            "executor_runtime": "hpx",
            "hpx_version": "1.11.0",
            "project_version": "0.4.0",
            "schema_version": "0.4.0",
        }
        self.assertEqual(
            runner.parse_build_description(json.dumps(valid)), valid
        )
        malformed = {
            "malformed": "{",
            "duplicate": '{"schema_version":"0.4.0","schema_version":"0.4.0"}',
            "unknown": json.dumps({**valid, "unknown": 1}),
            "missing": json.dumps(
                {key: value for key, value in valid.items() if key != "cplusplus"}
            ),
            "boolean-cplusplus": json.dumps({**valid, "cplusplus": True}),
            "unknown-cutoff": json.dumps(
                {**valid, "cutoffs": {**valid["cutoffs"], "unknown": 1}}
            ),
        }
        for label, encoded in malformed.items():
            with self.subTest(label=label), self.assertRaises(
                runner.CampaignRunError
            ):
                runner.parse_build_description(encoded)

    def test_build_description_endpoint_runs_under_the_supplied_environment(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            executable = Path(tmp) / "describe-harness"
            description = {
                "api_generation": "0.4",
                "build_identity_sha256": "a" * 64,
                "cplusplus": 202302,
                "cutoffs": {
                    "nlft_coefficients": 2048,
                    "weiss_pointwise": 16384,
                    "weiss_residual_pairs": 65536,
                },
                "fft_backend": "pocketfft",
                "instrumentation_kind": "none",
                "instrumentation_identity_sha256": "c" * 64,
                "allocator_identity_sha256": "b" * 64,
                "executor_runtime": "hpx",
                "hpx_version": "1.11.0",
                "project_version": "0.4.0",
                "schema_version": "0.4.0",
            }
            executable.write_text(
                "#!/usr/bin/env python3\n"
                "import os, sys\n"
                "if sys.argv != [sys.argv[0], '--describe-build']:\n"
                "    raise SystemExit(7)\n"
                "if os.environ.get('CONTRACT_MARKER') != 'present':\n"
                "    raise SystemExit(8)\n"
                f"print({json.dumps(json.dumps(description))})\n"
            )
            executable.chmod(0o755)

            actual = runner.run_build_description(
                executable,
                {"PATH": os.environ["PATH"], "CONTRACT_MARKER": "present"},
            )

        self.assertEqual(actual, description)

    def test_bundle_generator_identity_is_strict_and_complete(self) -> None:
        valid = {
            "implementation_id": "native-input-generator",
            "commit": "a" * 40,
            "tree": "b" * 40,
            "source_inventory_sha256": "c" * 64,
            "build_identity_sha256": "d" * 64,
            "dependency_identity_sha256": "e" * 64,
            "binary_sha256": "f" * 64,
            "stamp_sha256": "0" * 64,
        }
        self.assertEqual(runner._bundle_generator(valid, "generator"), valid)
        for mutation in (
            {},
            {**valid, "unknown": "x"},
            {**valid, "implementation_id": "native-current"},
            {**valid, "commit": "0" * 39},
            {**valid, "build_identity_sha256": "A" * 64},
        ):
            with self.subTest(mutation=mutation), self.assertRaises(
                runner.CampaignRunError
            ):
                runner._bundle_generator(mutation, "generator")

    def test_input_generator_stamp_is_pinned_to_manifest_and_supplied_binary(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            executable = root / "input-generator"
            executable.write_bytes(b"generator")
            stamp_path = root / "input-generator-stamp.json"
            stamp_path.write_bytes(b"stamp")
            identity = runner._manifest_generator_identity(manifest)
            stamp = {
                "executable": {
                    "absolute_path": str(executable.resolve()),
                    "sha256": identity["binary_sha256"],
                }
            }
            with mock.patch.object(
                runner.generator_contract,
                "load_and_validate_build_stamp",
                return_value=stamp,
            ) as loader, mock.patch.object(
                runner.generator_contract,
                "generator_identity",
                return_value=identity,
            ):
                self.assertEqual(
                    runner.attest_input_generator(
                        manifest,
                        executable,
                        stamp_path,
                        {"PATH": "/sanitized"},
                    ),
                    identity,
                )
                call = loader.call_args
                self.assertEqual(call.args, (stamp_path,))
                self.assertEqual(
                    {
                        key: value
                        for key, value in call.kwargs.items()
                        if key != "description_runner"
                    },
                    {
                        "expected_sha256": manifest["input_generator"][
                            "stamp_sha256"
                        ],
                        "expected_commit": manifest["input_generator"]["commit"],
                        "expected_tree": manifest["input_generator"]["tree"],
                        "expected_build_identity_sha256": manifest[
                            "input_generator"
                        ]["build_identity_sha256"],
                    },
                )
                with mock.patch.object(
                    runner.generator_contract,
                    "run_generator_description",
                    return_value={"description": "ok"},
                ) as describe:
                    self.assertEqual(
                        call.kwargs["description_runner"](executable),
                        {"description": "ok"},
                    )
                    describe.assert_called_once_with(
                        executable, environment={"PATH": "/sanitized"}
                    )

            crossed = copy.deepcopy(manifest)
            crossed["input_generator"]["binary_sha256"] = "7" * 64
            with mock.patch.object(
                runner.generator_contract,
                "load_and_validate_build_stamp",
                return_value=stamp,
            ), mock.patch.object(
                runner.generator_contract,
                "generator_identity",
                return_value=identity,
            ), self.assertRaisesRegex(runner.CampaignRunError, "disagrees"):
                runner.attest_input_generator(
                    crossed,
                    executable,
                    stamp_path,
                    {"PATH": "/sanitized"},
                )

    def test_input_inventory_binds_generator_declared_files_and_live_hashes(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            generator = runner._manifest_generator_identity(manifest)
            corpus_sha = manifest["corpus"]["sha256"]
            bundle = root / "inputs" / corpus_sha
            case = manifest["cases"][0]
            for scope in contract.SCOPES:
                input_path = runner._input_file(
                    root / "inputs", corpus_sha, case["case_id"], scope
                )
                input_path.parent.mkdir(parents=True, exist_ok=True)
                input_path.write_bytes(f"input:{scope}".encode())
                reference_sha = None
                reference_authority = None
                if scope == "forward_only":
                    reference = runner._input_file(
                        root / "inputs",
                        corpus_sha,
                        case["case_id"],
                        scope,
                        "reference",
                    )
                    reference.write_bytes(b"reference")
                    reference_sha = hashlib.sha256(reference.read_bytes()).hexdigest()
                    reference_authority = "independent-direct-recurrence-v1"
                evidence = {
                    "schema_version": "nlft-input-1",
                    "identity": {
                        "corpus_sha256": corpus_sha,
                        "case_id": case["case_id"],
                        "scope_id": scope,
                        "degree": case["degree"],
                    },
                    "input_sha256": hashlib.sha256(input_path.read_bytes()).hexdigest(),
                    "reference_sha256": reference_sha,
                    "reference_authority": reference_authority,
                    "resource_policy": (
                        {
                            "policy_id": runner._common_policy_id(case["degree"]),
                            "admitted": True,
                            "logical_work": 1,
                            "work_limit": 1 << 33,
                            "workspace_limit_bytes": 1 << 30,
                        }
                        if scope == "inverse_only"
                        else None
                    ),
                    "expected_failure": None,
                    "generator": generator,
                }
                input_path.with_suffix(".evidence.json").write_text(
                    json.dumps(evidence, separators=(",", ":")) + "\n"
                )
            files = sorted(
                (path for path in bundle.rglob("*") if path.is_file()), key=str
            )
            case_ids = [case["case_id"]]
            entry_ids = [
                f"{case['case_id']}|{case['degree']}|{scope}"
                for scope in contract.SCOPES
            ]
            inventory = {
                "schema_version": "nlft-input-bundle-1",
                "corpus_sha256": corpus_sha,
                "ordered_case_ids_sha256": contract.canonical_sha256(case_ids),
                "ordered_entry_ids_sha256": contract.canonical_sha256(entry_ids),
                "entry_count": len(entry_ids),
                "files": [
                    {
                        "path": path.relative_to(bundle).as_posix(),
                        "sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
                    }
                    for path in files
                ],
                "generator": generator,
            }
            (bundle / "bundle.json").write_text(
                json.dumps(inventory, separators=(",", ":")) + "\n"
            )
            runner.attest_input_bundle(manifest, root / "inputs", generator)

            victim = next(path for path in files if path.suffix == ".qnlft")
            original = victim.read_bytes()
            victim.write_bytes(b"mutated")
            with self.assertRaisesRegex(runner.CampaignRunError, "live bytes"):
                runner.attest_input_bundle(manifest, root / "inputs", generator)
            victim.write_bytes(original)
            extra = bundle / "extra"
            extra.write_bytes(b"extra")
            runner.attest_input_bundle(manifest, root / "inputs", generator)

    def test_input_evidence_policy_and_failure_shapes_reject_invalid_values(self) -> None:
        valid_resource = {
            "policy_id": runner._common_policy_id(10),
            "admitted": True,
            "logical_work": 1,
            "work_limit": 1 << 33,
            "workspace_limit_bytes": 1 << 30,
        }
        base = {
            "reference_sha256": None,
            "reference_authority": None,
            "resource_policy": valid_resource,
            "expected_failure": None,
        }
        runner._validate_input_evidence_shape(base, "inverse_only", 10)

        for mutation in (
            {**base, "resource_policy": {**valid_resource, "admitted": None}},
            {**base, "resource_policy": {**valid_resource, "logical_work": 0}},
            {**base, "resource_policy": {**valid_resource, "work_limit": float(1 << 33)}},
            {
                **base,
                "resource_policy": {**valid_resource, "admitted": False},
                "expected_failure": {
                    "stage": "admission",
                    "code": "InvalidPolynomial",
                    "admission": False,
                },
            },
            {
                **base,
                "reference_sha256": "a" * 64,
                "reference_authority": None,
            },
        ):
            with self.subTest(mutation=mutation), self.assertRaises(
                runner.CampaignRunError
            ):
                runner._validate_input_evidence_shape(mutation, "inverse_only", 10)

    def test_input_json_rejects_unknown_encoding_and_trailing_bytes(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "evidence.json"
            path.write_text('{"value":1}\n')
            self.assertEqual(
                runner._strict_json_file(path, 1024, "fixture"), {"value": 1}
            )
            for encoded in ('{ "value":1}\n', '{"value":1}\n\n', '{"value":1}x'):
                path.write_text(encoded)
                with self.subTest(encoded=encoded), self.assertRaises(
                    runner.CampaignRunError
                ):
                    runner._strict_json_file(path, 1024, "fixture")

    def test_matching_stamp_and_live_description_are_bound_to_manifest(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            implementation = manifest["implementations"][0]
            build = manifest["builds"][0]
            binary = root / "harness"
            stamp = root / "build-stamp.json"
            binary.write_bytes(b"campaign harness")
            build["binary_sha256"] = hashlib.sha256(binary.read_bytes()).hexdigest()
            description = _expected_description(manifest, implementation, build)
            _write_bound_stamp(
                stamp, binary, manifest, implementation, build, description
            )

            runner.attest_build_contract(
                manifest,
                implementation,
                build,
                binary,
                stamp,
                {"LC_ALL": "C"},
                description_runner=lambda executable, environment: description,
            )

            stamp_value = json.loads(stamp.read_text())
            mutations = {
                "configure flags": ("configure_release_flags", ["-O2"]),
                "effective flags": ("release_flags", ["-O2"]),
                "dependency set": ("dependency_set_sha256", "0" * 64),
                "IPO": ("interprocedural_optimization", True),
                "shared": ("shared_libraries", True),
                "compiler cache": ("compiler_cache", "ccache"),
            }
            for label, (field, value) in mutations.items():
                changed = copy.deepcopy(build)
                changed["provenance"]["build"][field] = value
                with self.subTest(field=label), self.assertRaisesRegex(
                    runner.CampaignRunError, "toolchain disagrees"
                ):
                    runner._attest_frozen_toolchain(stamp_value, changed)

    def test_known_frozen_commit_cannot_bypass_the_closed_matrix_by_alias(self) -> None:
        implementation = {
            "id": "renamed-frozen",
            "git_commit": frozen.frozen_identity("main-0.2")["commit"],
        }
        with self.assertRaisesRegex(runner.CampaignRunError, "known frozen commit"):
            runner._attest_frozen_implementation(implementation)

    def test_stamp_and_live_description_mismatches_are_rejected(self) -> None:
        mismatch_fields = (
            ("schema", "schema_version", "0.3.0"),
            ("api", "api_generation", "0.3"),
            ("project", "project_version", "0.3.0"),
            ("executor-runtime", "executor_runtime", "sequenced"),
            ("hpx-version", "hpx_version", None),
            (
                "instrumentation-identity",
                "instrumentation_identity_sha256",
                "6" * 64,
            ),
            ("cutoff", "cutoffs", None),
            ("cplusplus", "cplusplus", 202002),
            ("instrumentation", "instrumentation_kind", "profiling"),
            ("allocator", "allocator_identity_sha256", "6" * 64),
            ("build-identity", "build_identity_sha256", "f" * 64),
        )
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            implementation = manifest["implementations"][1]
            build = manifest["builds"][1]
            binary = root / "harness"
            stamp = root / "build-stamp.json"
            binary.write_bytes(b"campaign harness")
            build["binary_sha256"] = hashlib.sha256(binary.read_bytes()).hexdigest()
            expected = _expected_description(manifest, implementation, build)
            _write_bound_stamp(stamp, binary, manifest, implementation, build, expected)
            environment = {"LC_ALL": "C"}

            for label, field, value in mismatch_fields:
                with self.subTest(label=label), self.assertRaisesRegex(
                    runner.CampaignRunError, "described build"
                ):
                    actual = {**expected, field: value}
                    runner.attest_build_contract(
                        manifest,
                        implementation,
                        build,
                        binary,
                        stamp,
                        environment,
                        description_runner=lambda executable, env, actual=actual: actual,
                    )

            changed_stamp = json.loads(stamp.read_text())
            changed_stamp["describe"]["cplusplus"] = 202002
            changed_encoded = (
                json.dumps(changed_stamp, sort_keys=True, separators=(",", ":"))
                + "\n"
            )
            stamp.write_text(changed_encoded)
            build["build_stamp_sha256"] = hashlib.sha256(
                changed_encoded.encode()
            ).hexdigest()
            with self.assertRaisesRegex(
                runner.CampaignRunError, "build stamp|described build"
            ):
                runner.attest_build_contract(
                    manifest,
                    implementation,
                    build,
                    binary,
                    stamp,
                    environment,
                    description_runner=lambda executable, env: expected,
                )

            _write_bound_stamp(stamp, binary, manifest, implementation, build, expected)

            for label, encoded in (
                ("opaque", "{}\n"),
                ("malformed", "{\n"),
                ("duplicate", '{"schema_version":"0.4.0","schema_version":"0.4.0"}\n'),
            ):
                with self.subTest(stamp=label), self.assertRaises(
                    runner.CampaignRunError
                ):
                    stamp.write_text(encoded)
                    build["build_stamp_sha256"] = hashlib.sha256(
                        encoded.encode()
                    ).hexdigest()
                    runner.attest_build_contract(
                        manifest,
                        implementation,
                        build,
                        binary,
                        stamp,
                        environment,
                        description_runner=lambda executable, env: expected,
                    )

    def test_dry_run_plan_is_declarative_and_build_reuse_is_visible(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path, _ = write_campaign(root, manifest, rows[:1])
            harnesses = {
                "serial-pocketfft": Path("/build/serial-harness"),
                "hpx-pocketfft": Path("/build/hpx-harness"),
            }
            plan = runner.dry_run_plan(manifest_path, harnesses)

        self.assertEqual(len(plan), 12)
        candidate_commands = [
            command for command in plan if "--build-id=hpx-pocketfft" in command
        ]
        self.assertEqual(len(candidate_commands), 8)
        self.assertEqual(
            {command[0] for command in candidate_commands}, {"/build/hpx-harness"}
        )
        self.assertTrue(
            any("--executor-kind=sequenced" in command for command in candidate_commands)
        )
        self.assertTrue(
            any("--requested-workers=4" in command for command in candidate_commands)
        )

    def test_dry_run_filters_run_case_and_scope_without_reserved_names(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest["runs"][2]["id"] = "renamed-run"
            for comparison in manifest["comparisons"]:
                if comparison["reference_run_id"] == "candidate-4":
                    comparison["reference_run_id"] = "renamed-run"
                if comparison["target_run_id"] == "candidate-4":
                    comparison["target_run_id"] = "renamed-run"
            manifest_path, _ = write_campaign(root, manifest, rows[:1])
            plan = runner.dry_run_plan(
                manifest_path,
                {
                    "serial-pocketfft": Path("/serial"),
                    "hpx-pocketfft": Path("/candidate"),
                },
                run_id="renamed-run",
                case_id="case_000",
                scope="forward_only",
            )
        self.assertEqual(len(plan), 1)
        self.assertIn("--run-id=renamed-run", plan[0])

    def test_missing_or_unknown_harness_build_mapping_fails_closed(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path, _ = write_campaign(root, manifest, rows[:1])
            with self.assertRaisesRegex(runner.CampaignRunError, "missing harness"):
                runner.dry_run_plan(
                    manifest_path, {"serial-pocketfft": Path("/serial")}
                )
            with self.assertRaisesRegex(runner.CampaignRunError, "unknown build"):
                runner.dry_run_plan(
                    manifest_path,
                    {
                        "serial-pocketfft": Path("/serial"),
                        "hpx-pocketfft": Path("/candidate"),
                        "unknown": Path("/unknown"),
                    },
                )

    def test_timing_plan_excludes_profile_only_builds_and_harness_mappings(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest["builds"][0]["instrumentation_kind"] = "profiling"
            manifest["runs"][0]["record_kinds"] = ["profile"]
            manifest["profile_plans"] = [
                {
                    "id": "profile-only",
                    "run_id": manifest["runs"][0]["id"],
                    "case_id": manifest["cases"][0]["case_id"],
                    "scope_contract_id": "inverse_only",
                    "profiler": {
                        "name": "caliper",
                        "sidecar_schema_version": 1,
                        "format": "cali",
                        "configuration_sha256": "7" * 64,
                    },
                    "process_shard": {
                        "mpi_enabled": False,
                        "rank": 0,
                        "size": 1,
                    },
                }
            ]
            manifest["comparisons"] = [
                comparison
                for comparison in manifest["comparisons"]
                if comparison["id"] == "raw-hpx-scaling"
            ]
            manifest_path, _ = write_campaign(root, manifest, rows[:1])
            plan = runner.dry_run_plan(
                manifest_path,
                {"hpx-pocketfft": Path("/candidate")},
            )

        self.assertEqual(len(plan), 8)
        self.assertTrue(
            all("--build-id=hpx-pocketfft" in command for command in plan)
        )

    def test_cli_dry_run_prints_only_the_validated_plan(self) -> None:
        arguments = [
            "dry-run",
            "--manifest",
            "/evidence/manifest.json",
            "--harness",
            "build-a=/build/a",
        ]
        with mock.patch.object(
            runner, "dry_run_plan", return_value=[["/build/a", "--dry-run"]]
        ) as planner, mock.patch("builtins.print") as printer:
            self.assertEqual(runner.main(arguments), 0)
        planner.assert_called_once_with(
            Path("/evidence/manifest.json"),
            {"build-a": Path("/build/a")},
            run_id=None,
            case_id=None,
            scope=None,
        )
        printer.assert_called_once_with("/build/a --dry-run")

    def test_duplicate_cli_harness_mapping_is_rejected(self) -> None:
        arguments = [
            "dry-run",
            "--manifest",
            "/evidence/manifest.json",
            "--harness",
            "build-a=/build/a",
            "--harness",
            "build-a=/build/b",
        ]
        with mock.patch("sys.stderr"):
            self.assertEqual(runner.main(arguments), 2)

    def test_supplied_attested_harness_executes_and_atomically_publishes_rows(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            manifest["comparisons"] = [manifest["comparisons"][0]]
            harnesses = {
                "serial-pocketfft": root / "serial-harness",
                "hpx-pocketfft": root / "hpx-harness",
            }
            stamps = {
                "serial-pocketfft": root / "serial-stamp",
                "hpx-pocketfft": root / "hpx-stamp",
            }
            description_runner = _bind_fixture_builds(manifest, harnesses, stamps)
            manifest_path, _ = write_campaign(root, manifest, [])
            attested: list[str] = []
            observed_environments: list[dict[str, str]] = []

            def execute(command: list[str], *, env: dict[str, str], **kwargs) -> object:
                options = dict(
                    argument[2:].split("=", maxsplit=1)
                    for argument in command[1:]
                    if argument.startswith("--") and "=" in argument
                )
                run = next(
                    item for item in manifest["runs"] if item["id"] == options["run-id"]
                )
                case = manifest["cases"][0]
                row = make_row(manifest, run, case, options["scope"])
                Path(options["output"]).write_text(json.dumps(row) + "\n")
                observed_environments.append(env)
                return SimpleNamespace(returncode=0)

            count = runner.run_campaign(
                manifest_path,
                harnesses,
                stamps,
                root / "timing.jsonl",
                run_id="candidate-1",
                case_id="case_000",
                scope="inverse_only",
                inherited_environment={"PATH": "/bin"},
                attestor=lambda build, binary, stamp: attested.append(build["id"]),
                description_runner=description_runner,
                subprocess_runner=execute,
                affinity_reader=lambda: {0, 1, 2, 3},
                **_input_contract(root, manifest),
            )
            campaign = load_campaign(
                manifest_path, root / "timing.jsonl", allow_partial=True
            )

        self.assertEqual(count, 0)
        self.assertEqual(len(campaign.rows), 1)
        self.assertEqual(attested, ["hpx-pocketfft", "serial-pocketfft", "hpx-pocketfft", "hpx-pocketfft"])
        self.assertEqual(observed_environments[0], {"LC_ALL": "C"})

    def test_resume_skips_existing_identity_and_never_overwrites_it(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            manifest["comparisons"] = [manifest["comparisons"][0]]
            harnesses = {
                "serial-pocketfft": root / "serial",
                "hpx-pocketfft": root / "hpx",
            }
            stamps = {
                "serial-pocketfft": root / "serial-stamp",
                "hpx-pocketfft": root / "hpx-stamp",
            }
            description_runner = _bind_fixture_builds(manifest, harnesses, stamps)
            existing = make_row(
                manifest,
                manifest["runs"][1],
                manifest["cases"][0],
                "inverse_only",
            )
            manifest_path, output = write_campaign(root, manifest, [existing])
            original = output.read_bytes()
            calls = 0

            def execute(command: list[str], *, env: dict[str, str]) -> object:
                del command, env
                nonlocal calls
                calls += 1
                return SimpleNamespace(returncode=0)

            inputs = _input_contract(root, manifest)
            inputs["input_preparer"] = lambda *args: self.fail(
                "no-op resume must not regenerate the common-input bundle"
            )
            count = runner.run_campaign(
                manifest_path,
                harnesses,
                stamps,
                output,
                run_id="candidate-1",
                case_id="case_000",
                scope="inverse_only",
                inherited_environment={"PATH": "/bin"},
                attestor=lambda *_: None,
                description_runner=description_runner,
                subprocess_runner=execute,
                **inputs,
            )
            unchanged = output.read_bytes()

        self.assertEqual(count, 0)
        self.assertEqual(calls, 0)
        self.assertEqual(unchanged, original)

    def test_resume_rejects_a_harness_whose_description_changed(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            manifest["comparisons"] = [manifest["comparisons"][2]]
            implementation = manifest["implementations"][1]
            build = manifest["builds"][1]
            binary = root / "openmp"
            stamp = root / "openmp-stamp.json"
            binary.write_bytes(b"campaign harness")
            build["binary_sha256"] = hashlib.sha256(binary.read_bytes()).hexdigest()
            expected = _expected_description(manifest, implementation, build)
            _write_bound_stamp(stamp, binary, manifest, implementation, build, expected)
            existing = make_row(
                manifest,
                manifest["runs"][1],
                manifest["cases"][0],
                "inverse_only",
            )
            manifest_path, output = write_campaign(root, manifest, [existing])
            mismatched = {**expected, "cplusplus": 202002}

            with self.assertRaisesRegex(runner.CampaignRunError, "described build"):
                runner.run_campaign(
                    manifest_path,
                    {
                        "serial-pocketfft": root / "serial",
                        "hpx-pocketfft": binary,
                    },
                    {
                        "serial-pocketfft": root / "serial-stamp",
                        "hpx-pocketfft": stamp,
                    },
                    output,
                    run_id="candidate-1",
                    case_id="case_000",
                    scope="inverse_only",
                    inherited_environment={"PATH": "/bin"},
                    attestor=lambda *_: None,
                    description_runner=lambda executable, environment: mismatched,
                    subprocess_runner=lambda command, *, env: self.fail(
                        "resume must not measure an existing row"
                    ),
                    **_input_contract(root, manifest),
                )

    def test_resume_rejects_identity_drift_without_touching_prior_timing_rows(self) -> None:
        for pending in (False, True):
            for source in ("build", "dependency", "generator", "input"):
                with self.subTest(pending=pending, source=source), tempfile.TemporaryDirectory() as temporary:
                    root = Path(temporary)
                    manifest, _ = make_fixture(root, case_count=1)
                    harnesses = {build["id"]: root / (build["id"] + ".harness") for build in manifest["builds"]}
                    stamps = {build["id"]: root / (build["id"] + ".stamp") for build in manifest["builds"]}
                    describe = _bind_fixture_builds(manifest, harnesses, stamps)
                    row = make_row(manifest, manifest["runs"][1], manifest["cases"][0], "inverse_only")
                    path, output = write_campaign(root, manifest, [row])
                    original = output.read_bytes()
                    inputs = _input_contract(root, manifest)
                    _mutate_campaign_identity(source, root, manifest, harnesses, inputs)
                    with self.assertRaises(runner.CampaignRunError):
                        runner.run_campaign(
                            path, harnesses, stamps, output, run_id="candidate-1",
                            case_id="case_000", scope="forward_only" if pending else "inverse_only",
                            inherited_environment={}, attestor=lambda *_: None,
                            description_runner=describe,
                            affinity_reader=lambda: {0, 1, 2, 3},
                            subprocess_runner=lambda *args, **kwargs: self.fail("drift must stop before measurement"),
                            **inputs,
                        )
                    self.assertEqual(output.read_bytes(), original)

    def test_subprocess_failure_or_mismatched_delta_cannot_mutate_output(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            manifest["comparisons"] = [manifest["comparisons"][0]]
            harnesses = {
                "serial-pocketfft": root / "serial",
                "hpx-pocketfft": root / "hpx",
            }
            build_stamps = {
                "serial-pocketfft": root / "serial-stamp",
                "hpx-pocketfft": root / "hpx-stamp",
            }
            description_runner = _bind_fixture_builds(
                manifest, harnesses, build_stamps
            )
            existing = make_row(
                manifest,
                manifest["runs"][0],
                manifest["cases"][0],
                "inverse_only",
            )
            manifest_path, output = write_campaign(root, manifest, [existing])
            original = output.read_bytes()
            common = dict(
                manifest_path=manifest_path,
                harnesses=harnesses,
                build_stamps=build_stamps,
                output=output,
                run_id="candidate-1",
                case_id="case_000",
                scope="inverse_only",
                inherited_environment={"PATH": "/bin"},
                attestor=lambda *_: None,
                description_runner=description_runner,
                affinity_reader=lambda: {0, 1, 2, 3},
                **_input_contract(root, manifest),
            )
            self.assertEqual(
                runner.run_campaign(
                    **common,
                    subprocess_runner=lambda command, *, env, **kwargs: SimpleNamespace(
                        returncode=9
                    ),
                ),
                9,
            )
            self.assertEqual(output.read_bytes(), original)

            def mismatched(command: list[str], *, env: dict[str, str], **kwargs) -> object:
                del env
                output_arg = next(
                    argument for argument in command if argument.startswith("--output=")
                )
                wrong = make_row(
                    manifest,
                    manifest["runs"][2],
                    manifest["cases"][0],
                    "inverse_only",
                )
                Path(output_arg.partition("=")[2]).write_text(json.dumps(wrong) + "\n")
                return SimpleNamespace(returncode=0)

            with self.assertRaisesRegex(runner.CampaignRunError, "expected measurement"):
                runner.run_campaign(**common, subprocess_runner=mismatched)
            self.assertEqual(output.read_bytes(), original)
            self.assertEqual(list(root.glob(".*.delta.*")), [])
            self.assertEqual(list(root.glob(".*.stage.*")), [])

    def test_existing_invalid_output_fails_before_execution(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            manifest_path, output = write_campaign(root, manifest, [])
            output.write_text("not-json\n")
            with self.assertRaisesRegex(runner.CampaignRunError, "existing output"):
                runner.run_campaign(
                    manifest_path,
                    {
                        "serial-pocketfft": root / "serial",
                        "hpx-pocketfft": root / "hpx",
                    },
                    {
                        "serial-pocketfft": root / "serial-stamp",
                        "hpx-pocketfft": root / "hpx-stamp",
                    },
                    output,
                    inherited_environment={"PATH": "/bin"},
                    attestor=lambda *_: None,
                    subprocess_runner=lambda command, *, env: SimpleNamespace(
                        returncode=0
                    ),
                    **_input_contract(root, manifest),
                )

    def test_live_attestation_checks_host_compiler_dependencies_and_runtime(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            build = manifest["builds"][1]
            binary = root / "binary"
            stamp = root / "stamp"
            binary.write_bytes(b"binary")
            stamp.write_bytes(b"stamp")
            build["binary_sha256"] = hashlib.sha256(b"binary").hexdigest()
            build["build_stamp_sha256"] = hashlib.sha256(b"stamp").hexdigest()
            observed: list[str] = []

            runner.attest_live_build(
                build,
                binary,
                stamp,
                host_inspector=lambda: copy.deepcopy(build["provenance"]["host"]),
                compiler_inspector=lambda provenance: (
                    observed.append("compiler") or copy.deepcopy(provenance)
                ),
                dependency_inspector=lambda provenance: (
                    observed.append("dependency") or copy.deepcopy(provenance["dependency_provenance"])
                ),
                toolchain_inspector=lambda provenance: (
                    observed.append("toolchain") or copy.deepcopy(provenance["toolchain_provenance"])
                ),
                runtime_inspector=lambda provenance: (
                    observed.append("runtime") or copy.deepcopy(provenance)
                ),
            )

        self.assertEqual(observed, ["compiler", "dependency", "toolchain", "runtime"])


if __name__ == "__main__":
    unittest.main()
