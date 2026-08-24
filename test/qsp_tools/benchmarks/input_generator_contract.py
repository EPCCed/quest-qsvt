#!/usr/bin/env python3
"""Live attestation contract for the schema-0.4 NLFT input generator."""

from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
from typing import Any, Callable, Iterable

import frozen_adapter_contract as frozen_contract


STAMP_SCHEMA = "nlft-input-generator-build-stamp-1"
DESCRIPTION_SCHEMA = "nlft-input-generator-description-1"
IMPLEMENTATION_ID = "native-input-generator"
_RELEASE_FLAGS = ("-O3", "-DNDEBUG")
_TRUSTED_GIT = Path("/usr/bin/git").resolve()


class GeneratorStampError(RuntimeError):
    """The generator build stamp disagrees with a live build input."""


_COMMIT = re.compile(r"[0-9a-f]{40}\Z")
_SHA256 = re.compile(r"[0-9a-f]{64}\Z")
_SOURCE_KEYS = {
    "repository_root",
    "commit",
    "tree",
    "clean",
    "inventory_sha256",
    "files_sha256",
    "files",
}
_DESCRIPTION_KEYS = {
    "schema_version",
    "input_schema_version",
    "attested_build",
    "generator_commit",
    "generator_tree",
    "source_inventory_sha256",
    "build_identity_sha256",
    "dependency_identity_sha256",
    "cplusplus",
}


def _sha256_bytes(contents: bytes) -> str:
    return hashlib.sha256(contents).hexdigest()


def _sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        while block := source.read(1024 * 1024):
            digest.update(block)
    return digest.hexdigest()


def _canonical_bytes(value: Any) -> bytes:
    return json.dumps(value, sort_keys=True, separators=(",", ":")).encode()


def _canonical_sha256(value: Any) -> str:
    return _sha256_bytes(_canonical_bytes(value))


def _exact_object(value: Any, keys: set[str], where: str) -> dict[str, Any]:
    if not isinstance(value, dict) or set(value) != keys:
        raise GeneratorStampError(f"{where} has unexpected fields")
    return value


def _git_environment() -> dict[str, str]:
    return {
        "GIT_CONFIG_GLOBAL": os.devnull,
        "GIT_CONFIG_NOSYSTEM": "1",
        "GIT_OPTIONAL_LOCKS": "0",
        "GIT_TERMINAL_PROMPT": "0",
        "LANG": "C",
        "LC_ALL": "C",
        "PATH": str(_TRUSTED_GIT.parent),
        "TZ": "UTC",
    }


def _git_bytes(repository: Path, *arguments: str) -> bytes:
    try:
        return subprocess.run(
            [
                str(_TRUSTED_GIT),
                "-c",
                "core.fsmonitor=false",
                "-c",
                "core.untrackedCache=false",
                "-c",
                f"core.hooksPath={os.devnull}",
                "-C",
                str(repository),
                *arguments,
            ],
            check=True,
            capture_output=True,
            env=_git_environment(),
        ).stdout
    except (OSError, subprocess.CalledProcessError) as error:
        raise GeneratorStampError(
            f"cannot inspect Git repository: {repository}"
        ) from error


def _git_text(repository: Path, *arguments: str) -> str:
    try:
        return _git_bytes(repository, *arguments).decode("utf-8").strip()
    except UnicodeDecodeError as error:
        raise GeneratorStampError("Git identity is not UTF-8") from error


def _tracked_records(repository: Path, inventory: bytes) -> list[dict[str, str]]:
    records: list[dict[str, str]] = []
    for encoded in inventory.split(b"\0"):
        if not encoded:
            continue
        try:
            metadata, raw_path = encoded.split(b"\t", 1)
            mode, object_type, git_object = metadata.decode("ascii").split(" ")
            relative = raw_path.decode("utf-8")
        except (UnicodeDecodeError, ValueError) as error:
            raise GeneratorStampError(
                "tracked source inventory is malformed"
            ) from error
        if (
            mode not in {"100644", "100755", "120000"}
            or object_type != "blob"
            or _COMMIT.fullmatch(git_object) is None
            or not relative
            or Path(relative).is_absolute()
            or ".." in Path(relative).parts
        ):
            raise GeneratorStampError("tracked source inventory is unsupported")
        path = repository / relative
        if mode == "120000":
            if not path.is_symlink():
                raise GeneratorStampError(f"tracked source link is absent: {relative}")
            live_contents = os.fsencode(os.readlink(path))
        else:
            if not path.is_file() or path.is_symlink():
                raise GeneratorStampError(f"tracked source file is absent: {relative}")
            live_contents = path.read_bytes()
        header = f"blob {len(live_contents)}\0".encode("ascii")
        if hashlib.sha1(header + live_contents).hexdigest() != git_object:
            raise GeneratorStampError(
                f"tracked source live bytes disagree with Git blob: {relative}"
            )
        records.append(
            {
                "path": relative,
                "mode": mode,
                "git_object": git_object,
                "sha256": _sha256_bytes(live_contents),
            }
        )
    if not records or [record["path"] for record in records] != sorted(
        record["path"] for record in records
    ):
        raise GeneratorStampError("tracked source inventory is empty or unsorted")
    return records


def inspect_clean_source(repository: Path) -> dict[str, Any]:
    """Capture the complete live tracked tree of one clean source checkout."""

    root = Path(
        _git_text(repository, "rev-parse", "--show-toplevel")
    ).resolve()
    status = _git_bytes(
        root, "status", "--porcelain=v1", "-z", "--untracked-files=all"
    )
    if status:
        raise GeneratorStampError("source repository is not clean")
    commit = _git_text(root, "rev-parse", "HEAD")
    tree = _git_text(root, "rev-parse", "HEAD^{tree}")
    if _COMMIT.fullmatch(commit) is None or _COMMIT.fullmatch(tree) is None:
        raise GeneratorStampError("source commit or tree identity is invalid")
    inventory = _git_bytes(root, "ls-tree", "-r", "--full-tree", "HEAD")
    parse_inventory = _git_bytes(
        root, "ls-tree", "-r", "--full-tree", "-z", "HEAD"
    )
    files = _tracked_records(root, parse_inventory)
    return {
        "repository_root": str(root),
        "commit": commit,
        "tree": tree,
        "clean": True,
        "inventory_sha256": _sha256_bytes(inventory),
        "files_sha256": _canonical_sha256(files),
        "files": files,
    }


def _command_line(
    command: list[str],
    where: str,
    *,
    environment: dict[str, str] | None = None,
) -> str:
    try:
        completed = subprocess.run(
            command,
            check=True,
            capture_output=True,
            text=True,
            env=environment,
        )
    except (OSError, subprocess.CalledProcessError) as error:
        raise GeneratorStampError(f"cannot inspect live {where}") from error
    lines = completed.stdout.strip().splitlines()
    if not lines:
        raise GeneratorStampError(f"live {where} produced no identity")
    return lines[0]


def _absolute_file_record(path: Path) -> dict[str, str]:
    resolved = path.resolve()
    if not resolved.is_file():
        raise GeneratorStampError(f"attested file does not exist: {resolved}")
    return {"path": str(resolved), "sha256": _sha256_file(resolved)}


def _relative_file_records(root: Path) -> list[dict[str, str]]:
    lexical = Path(os.path.abspath(root))
    try:
        resolved = lexical.resolve(strict=True)
    except OSError as error:
        raise GeneratorStampError(
            f"dependency root does not exist: {lexical}"
        ) from error
    if lexical != resolved or lexical.is_symlink() or not lexical.is_dir():
        raise GeneratorStampError(
            "installed dependency root must be a non-symlink directory"
        )
    paths = sorted(
        (
            item
            for item in lexical.rglob("*")
            if item.is_file() or item.is_symlink()
        ),
        key=str,
    )
    records = [
        {
            "path": path.relative_to(lexical).as_posix(),
            "kind": "symlink" if path.is_symlink() else "file",
            "sha256": (
                _sha256_bytes(os.fsencode(os.readlink(path)))
                if path.is_symlink()
                else _sha256_file(path)
            ),
        }
        for path in paths
    ]
    if not records:
        raise GeneratorStampError("installed dependency inventory is empty")
    _validate_symlink_closure(lexical, records, "installed dependency")
    return records


def _symlink_target_relative(
    root: Path, path: Path, relative: str, where: str
) -> str:
    try:
        raw_target = os.readlink(path)
    except OSError as error:
        raise GeneratorStampError(
            f"{where} inventory entry is not a symlink: {relative}"
        ) from error
    target = Path(os.fsdecode(raw_target))
    lexical_target = Path(
        os.path.abspath(target if target.is_absolute() else path.parent / target)
    )
    if not lexical_target.is_relative_to(root):
        raise GeneratorStampError(f"{where} symlink escaped its prefix: {relative}")
    try:
        resolved_parent = lexical_target.parent.resolve(strict=True)
    except (OSError, RuntimeError) as error:
        raise GeneratorStampError(f"{where} symlink is dangling: {relative}") from error
    if not resolved_parent.is_relative_to(root):
        raise GeneratorStampError(f"{where} symlink escaped its prefix: {relative}")
    if resolved_parent != lexical_target.parent:
        raise GeneratorStampError(
            f"{where} symlink target crosses a symlinked directory: {relative}"
        )
    if not os.path.lexists(lexical_target):
        raise GeneratorStampError(f"{where} symlink is dangling: {relative}")
    if not lexical_target.is_symlink() and not lexical_target.is_file():
        raise GeneratorStampError(
            f"{where} symlink target is not a regular file: {relative}"
        )
    return lexical_target.relative_to(root).as_posix()


def _validate_symlink_closure(
    root: Path, records: Iterable[dict[str, str]], where: str
) -> None:
    closed_records = list(records)
    paths = [record["path"] for record in closed_records]
    if len(paths) != len(set(paths)):
        raise GeneratorStampError(f"{where} inventory has duplicate paths")
    records_by_path = {record["path"]: record for record in closed_records}
    targets: dict[str, str] = {}
    for record in closed_records:
        if record["kind"] != "symlink":
            continue
        path = root / record["path"]
        target = _symlink_target_relative(root, path, record["path"], where)
        if _sha256_bytes(os.fsencode(os.readlink(path))) != record["sha256"]:
            raise GeneratorStampError(
                f"{where} symlink live hash mismatch: {record['path']}"
            )
        target_record = records_by_path.get(target)
        if target_record is None:
            raise GeneratorStampError(
                f"{where} symlink target is not independently inventoried: "
                f"{record['path']}"
            )
        target_path = root / target
        target_kind = "symlink" if target_path.is_symlink() else "file"
        if target_record["kind"] != target_kind:
            raise GeneratorStampError(
                f"{where} symlink target kind disagrees with inventory: "
                f"{record['path']}"
            )
        targets[record["path"]] = target

    for origin in targets:
        current = origin
        visited: set[str] = set()
        while current in targets:
            if current in visited:
                raise GeneratorStampError(
                    f"{where} symlink chain contains a cycle: {origin}"
                )
            visited.add(current)
            current = targets[current]
        if records_by_path[current]["kind"] != "file":
            raise GeneratorStampError(
                f"{where} symlink chain has no regular-file target: {origin}"
            )


def _hpx_file_record(prefix: Path, path: Path) -> dict[str, str]:
    try:
        relative = path.relative_to(prefix).as_posix()
    except ValueError as error:
        raise GeneratorStampError("HPX inventory escaped its prefix") from error
    if not relative or ".." in Path(relative).parts:
        raise GeneratorStampError("HPX inventory path is invalid")
    if path.is_symlink():
        target = os.readlink(path)
        return {
            "path": relative,
            "kind": "symlink",
            "sha256": _sha256_bytes(os.fsencode(target)),
        }
    if not path.is_file():
        raise GeneratorStampError(f"HPX inventory entry is not a file: {relative}")
    return {
        "path": relative,
        "kind": "file",
        "sha256": _sha256_file(path),
    }


def _hpx_file_records(
    prefix: Path, paths: Iterable[Path], where: str
) -> list[dict[str, str]]:
    records = sorted(
        (_hpx_file_record(prefix, path) for path in paths),
        key=lambda record: record["path"],
    )
    if not records:
        raise GeneratorStampError(f"HPX {where} inventory is empty")
    if len({record["path"] for record in records}) != len(records):
        raise GeneratorStampError(f"HPX {where} inventory has duplicate paths")
    return records


def _validated_hpx_include_root(
    prefix: Path,
    include_dir: Path,
    header_files: list[dict[str, str]],
) -> Path:
    include_root = include_dir.parent
    if include_root.is_symlink() or not include_root.is_dir():
        raise GeneratorStampError("HPX include root is absent or symlinked")
    complete = _hpx_file_records(
        prefix,
        (
            path
            for path in include_root.rglob("*")
            if path.is_file() or path.is_symlink()
        ),
        "include-root",
    )
    if complete != header_files:
        raise GeneratorStampError(
            "HPX include root contains bytes outside the header inventory"
        )
    return include_root


def inspect_hpx_install(hpx_dir: Path) -> dict[str, Any]:
    """Capture the exact HPX CMake package, headers, and libraries in one prefix."""

    lexical = Path(os.path.abspath(hpx_dir))
    resolved = lexical.resolve()
    if lexical != resolved or lexical.is_symlink() or not lexical.is_dir():
        raise GeneratorStampError("HPX_DIR must be a non-symlink directory")
    if (
        lexical.name != "HPX"
        or lexical.parent.name != "cmake"
        or lexical.parents[1].name not in {"lib", "lib64"}
    ):
        raise GeneratorStampError("HPX_DIR is not an exact HPX package directory")
    library_dir = lexical.parents[1]
    prefix = lexical.parents[2]
    include_dir = prefix / "include/hpx"
    if not include_dir.is_dir() or include_dir.is_symlink():
        raise GeneratorStampError("HPX header directory is absent or symlinked")
    required_config = {
        "HPXConfig.cmake",
        "HPXConfigVersion.cmake",
        "HPXTargets.cmake",
    }
    config_files = _hpx_file_records(
        prefix,
        (
            path
            for path in lexical.rglob("*")
            if path.is_file() or path.is_symlink()
        ),
        "Config/package",
    )
    if not required_config.issubset(
        {Path(record["path"]).name for record in config_files}
    ):
        raise GeneratorStampError("HPX Config/package inventory is incomplete")
    header_files = _hpx_file_records(
        prefix,
        (
            path
            for path in include_dir.rglob("*")
            if path.is_file() or path.is_symlink()
        ),
        "header",
    )
    _validated_hpx_include_root(prefix, include_dir, header_files)
    library_files = _hpx_file_records(
        prefix,
        (
            path for path in library_dir.iterdir()
            if path.is_file() or path.is_symlink()
        ),
        "library",
    )
    package_files = _hpx_file_records(
        prefix,
        (
            path
            for path in (library_dir / "pkgconfig").glob("hpx*.pc")
            if path.is_file() or path.is_symlink()
        ),
        "pkg-config package",
    )
    _validate_symlink_closure(
        prefix,
        (*config_files, *header_files, *library_files, *package_files),
        "HPX",
    )
    inventory = {
        "prefix": str(prefix),
        "config_dir": str(lexical),
        "include_dir": str(include_dir),
        "library_dir": str(library_dir),
        "config_files": config_files,
        "header_files": header_files,
        "library_files": library_files,
        "package_files": package_files,
    }
    return {**inventory, "inventory_sha256": _canonical_sha256(inventory)}


def validate_fresh_build_directory(source: Path, build: Path) -> None:
    """Require one absent-or-empty non-symlink build directory outside source."""

    source_root = source.resolve()
    build_path = Path(os.path.abspath(build))
    if not source_root.is_dir():
        raise GeneratorStampError("generator source directory is absent")
    if build_path.is_symlink():
        raise GeneratorStampError("generator build directory is a symlink")
    build_root = build_path.resolve()
    if build_root == source_root or build_root.is_relative_to(source_root):
        raise GeneratorStampError("generator build directory is inside the source")
    if build_path.exists():
        if not build_path.is_dir():
            raise GeneratorStampError("generator build path is not a directory")
        if next(build_path.iterdir(), None) is not None:
            raise GeneratorStampError("generator build directory is not empty")


def inspect_build_inputs(
    *,
    cxx: Path,
    cmake: Path,
    ninja: Path,
    vcpkg_root: Path,
    vcpkg_installed_dir: Path,
    vcpkg_triplet: str,
    dependency_manifests: Iterable[Path],
    hpx_dir: Path,
) -> dict[str, Any]:
    """Capture compiler, build-tool, vcpkg, and installed dependency bytes."""

    cxx_record = _absolute_file_record(cxx)
    cmake_record = _absolute_file_record(cmake)
    ninja_record = _absolute_file_record(ninja)
    git_record = _absolute_file_record(_TRUSTED_GIT)
    vcpkg_source = inspect_clean_source(vcpkg_root)
    toolchain_path = Path(vcpkg_source["repository_root"]) / (
        "scripts/buildsystems/vcpkg.cmake"
    )
    toolchain_record = _absolute_file_record(toolchain_path)
    if not isinstance(vcpkg_triplet, str) or not vcpkg_triplet:
        raise GeneratorStampError("vcpkg triplet is empty")
    toolchain = {
        "compiler_id": "GNU",
        "compiler_version": _command_line(
            [cxx_record["path"], "-dumpfullversion"], "compiler version"
        ),
        "compiler_target": _command_line(
            [cxx_record["path"], "-dumpmachine"], "compiler target"
        ),
        "compiler_banner": _command_line(
            [cxx_record["path"], "--version"], "compiler"
        ),
        "cxx": cxx_record,
        "cmake_version": _command_line(
            [cmake_record["path"], "--version"], "CMake"
        ),
        "cmake": cmake_record,
        "ninja_version": _command_line(
            [ninja_record["path"], "--version"], "Ninja"
        ),
        "ninja": ninja_record,
        "git_version": _command_line(
            [git_record["path"], "--version"],
            "Git",
            environment=_git_environment(),
        ),
        "git": git_record,
        "cmake_generator": "Ninja",
        "vcpkg_source": vcpkg_source,
        "vcpkg_toolchain": toolchain_record,
        "vcpkg_triplet": vcpkg_triplet,
    }
    manifest_records = sorted(
        (_absolute_file_record(path) for path in dependency_manifests),
        key=lambda record: record["path"],
    )
    if not manifest_records:
        raise GeneratorStampError("dependency manifest inventory is empty")
    installed_root = Path(os.path.abspath(vcpkg_installed_dir))
    installed_records = _relative_file_records(installed_root)
    dependencies = {
        "installed_root": str(installed_root),
        "installed_files": installed_records,
        "installed_files_sha256": _canonical_sha256(installed_records),
        "manifest_files": manifest_records,
        "manifest_files_sha256": _canonical_sha256(manifest_records),
        "hpx": inspect_hpx_install(hpx_dir),
    }
    return {
        "toolchain": toolchain,
        "dependencies": dependencies,
        "toolchain_identity_sha256": _canonical_sha256(toolchain),
        "dependency_identity_sha256": _canonical_sha256(dependencies),
    }


def generator_build_identity(
    source: dict[str, Any], build_inputs: dict[str, Any]
) -> str:
    """Derive the generator build key without including its output binary."""

    _validate_source_snapshot(source, "source")
    _validate_build_inputs_shape(build_inputs)
    return _canonical_sha256(
        {
            "identity_version": 2,
            "target": "nlft_bench_input_generator",
            "source": {
                "commit": source["commit"],
                "tree": source["tree"],
                "inventory_sha256": source["inventory_sha256"],
                "files_sha256": source["files_sha256"],
            },
            "toolchain_identity_sha256": build_inputs[
                "toolchain_identity_sha256"
            ],
            "dependency_identity_sha256": build_inputs[
                "dependency_identity_sha256"
            ],
            "build_type": "Release",
            "cmake_generator": "Ninja",
            "cplusplus": 202302,
        }
    )


def generator_environment(build_inputs: dict[str, Any]) -> dict[str, str]:
    """Derive the closed environment used for configure, build, and description."""

    inputs = _validate_build_inputs_shape(build_inputs)
    toolchain = inputs["toolchain"]
    path_entries = list(
        dict.fromkeys(
            [
                str(Path(toolchain[key]["path"]).parent)
                for key in ("cmake", "ninja", "cxx")
            ]
            + ["/usr/bin", "/bin"]
        )
    )
    return {
        "LANG": "C",
        "LC_ALL": "C",
        "LD_LIBRARY_PATH": inputs["dependencies"]["hpx"]["library_dir"],
        "PATH": os.pathsep.join(path_entries),
        "TZ": "UTC",
    }


def _validate_generator_environment(
    value: Any, build_inputs: dict[str, Any]
) -> dict[str, str]:
    environment = _exact_object(
        value, {"LANG", "LC_ALL", "LD_LIBRARY_PATH", "PATH", "TZ"},
        "generator build environment",
    )
    if (
        not all(isinstance(item, str) and item for item in environment.values())
        or environment != generator_environment(build_inputs)
    ):
        raise GeneratorStampError("generator build environment is not exact")
    return environment


def generator_configure_command(
    *,
    source: Path,
    build: Path,
    cmake: Path,
    ninja: Path,
    cxx: Path,
    toolchain: Path,
    installed: Path,
    hpx_dir: Path,
    triplet: str,
    expected_commit: str,
    expected_tree: str,
    source_inventory_sha256: str,
    build_identity_sha256: str,
    dependency_identity_sha256: str,
) -> list[str]:
    """Return the one configure command admitted by the generator stamp."""

    if (
        _COMMIT.fullmatch(expected_commit) is None
        or _COMMIT.fullmatch(expected_tree) is None
        or _SHA256.fullmatch(source_inventory_sha256) is None
        or _SHA256.fullmatch(build_identity_sha256) is None
        or _SHA256.fullmatch(dependency_identity_sha256) is None
        or not triplet
    ):
        raise GeneratorStampError("generator configure identity is invalid")
    return [
        str(cmake.resolve()),
        "-S",
        str(source.resolve()),
        "-B",
        str(build.resolve()),
        "-G",
        "Ninja",
        f"-DCMAKE_MAKE_PROGRAM={ninja.resolve()}",
        "-DCMAKE_BUILD_TYPE=Release",
        "-DBUILD_SHARED_LIBS=OFF",
        f"-DCMAKE_CXX_COMPILER={cxx.resolve()}",
        f"-DCMAKE_TOOLCHAIN_FILE={toolchain.resolve()}",
        f"-DVCPKG_INSTALLED_DIR={installed.resolve()}",
        f"-DVCPKG_TARGET_TRIPLET={triplet}",
        "-DVCPKG_MANIFEST_INSTALL=OFF",
        f"-DHPX_DIR={hpx_dir.resolve()}",
        f"-DGIT_EXECUTABLE={_TRUSTED_GIT}",
        "-DCMAKE_CXX_COMPILER_LAUNCHER=",
        "-DCMAKE_CXX_FLAGS=",
        "-DCMAKE_CXX_FLAGS_RELEASE=-O3 -DNDEBUG",
        "-DCMAKE_EXE_LINKER_FLAGS=",
        "-DCMAKE_EXE_LINKER_FLAGS_RELEASE=",
        "-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=OFF",
        "-DBUILD_TESTING=ON",
        "-Dquest_qsvt_ENABLE_BENCHMARKS=ON",
        "-Dquest_qsvt_ENABLE_QUEST=OFF",
        "-Dquest_qsvt_ENABLE_IO_TESTS=OFF",
        "-Dquest_qsvt_ENABLE_MPI_TESTS=OFF",
        "-Dquest_qsvt_ENABLE_DOCS=OFF",
        "-Dquest_qsvt_ENABLE_INSTALL=OFF",
        "-Dquest_qsvt_ENABLE_IPO=OFF",
        "-Dquest_qsvt_ENABLE_CACHE=OFF",
        "-Dquest_qsvt_FETCH_DEPS=OFF",
        "-Dquest_qsvt_FFT_BACKEND=POCKETFFT",
        "-DCMAKE_DISABLE_FIND_PACKAGE_MPI=ON",
        "-DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=ON",
        "-DQUEST_QSVT_BENCH_GENERATOR_ATTESTED_BUILD=ON",
        f"-DQUEST_QSVT_BENCH_GENERATOR_EXPECTED_COMMIT={expected_commit}",
        f"-DQUEST_QSVT_BENCH_GENERATOR_EXPECTED_TREE={expected_tree}",
        "-DQUEST_QSVT_BENCH_GENERATOR_SOURCE_INVENTORY_SHA256="
        + source_inventory_sha256,
        f"-DQUEST_QSVT_BENCH_GENERATOR_BUILD_IDENTITY_SHA256={build_identity_sha256}",
        "-DQUEST_QSVT_BENCH_GENERATOR_DEPENDENCY_IDENTITY_SHA256="
        + dependency_identity_sha256,
    ]


def generator_build_command(
    *, cmake: Path, build: Path, jobs: int = 2
) -> list[str]:
    """Return the one single-target build command admitted by the stamp."""

    if not isinstance(jobs, int) or isinstance(jobs, bool) or jobs <= 0:
        raise GeneratorStampError("generator build jobs must be positive")
    return [
        str(cmake.resolve()),
        "--build",
        str(build.resolve()),
        "--config",
        "Release",
        "--target",
        "nlft_bench_input_generator",
        "--parallel",
        str(jobs),
    ]


def _configure_outputs(
    build: Path,
    configure_command: list[str],
    source: Path,
    build_inputs: dict[str, Any],
) -> dict[str, Any]:
    inputs = _validate_build_inputs_shape(build_inputs)
    dependencies = inputs["dependencies"]
    source_identity = inspect_clean_source(source)
    hpx = dependencies["hpx"]
    hpx_include_root = _validated_hpx_include_root(
        Path(hpx["prefix"]),
        Path(hpx["include_dir"]),
        hpx["header_files"],
    )
    target_directory = build.resolve() / "test/qsp_tools"
    guard_policy = frozen_contract.NinjaTargetGuardPolicy(
        target_output="test/qsp_tools/nlft_bench_input_generator",
        working_directory=target_directory,
        command=(
            str(Path(inputs["toolchain"]["cmake"]["path"]).resolve()),
            f"-DGIT_EXECUTABLE={Path(inputs['toolchain']['git']['path']).resolve()}",
            f"-DSOURCE_DIR={source.resolve()}",
            f"-DEXPECTED_COMMIT={source_identity['commit']}",
            f"-DEXPECTED_TREE={source_identity['tree']}",
            "-DEXPECTED_INVENTORY_SHA256="
            + str(source_identity["inventory_sha256"]),
            "-DATTESTED_BUILD=ON",
            "-P",
            str(
                source.resolve()
                / "test/qsp_tools/VerifyNlftBenchGeneratorSource.cmake"
            ),
        ),
    )
    try:
        return frozen_contract._build_tree_evidence(
            build,
            configure_command,
            release_flags=_RELEASE_FLAGS,
            interprocedural_optimization=False,
            openmp=False,
            expected_cxx=Path(inputs["toolchain"]["cxx"]["path"]),
            expected_cmake=Path(inputs["toolchain"]["cmake"]["path"]),
            expected_ninja=Path(inputs["toolchain"]["ninja"]["path"]),
            attested_include_roots=(
                source,
                build,
                Path(dependencies["installed_root"]),
                hpx_include_root,
            ),
            attested_compile_roots=(source, build),
            attested_library_roots=(
                build,
                Path(dependencies["installed_root"]),
                Path(hpx["library_dir"]),
            ),
            target_guard_policy=guard_policy,
            expected_executable_producer=(
                frozen_contract.NinjaExecutableProducerPolicy(
                    target_output=guard_policy.target_output,
                    translation_unit=(
                        source.resolve()
                        / "test/qsp_tools/nlft_bench_input_generator.cpp"
                    ),
                )
            ),
        )
    except frozen_contract.FrozenAdapterError as error:
        raise GeneratorStampError(
            f"generator actual cache/Ninja build evidence is invalid: {error}"
        ) from error


def _validate_configure_outputs(
    value: Any,
    build: Path,
    configure_command: list[str],
    source: Path,
    build_inputs: dict[str, Any],
) -> dict[str, Any]:
    live = _configure_outputs(
        build, configure_command, source, build_inputs
    )
    if value != live:
        raise GeneratorStampError(
            "generator actual cache/Ninja build evidence changed"
        )
    return live


def _validate_source_records(value: Any, where: str) -> list[dict[str, str]]:
    if not isinstance(value, list) or not value:
        raise GeneratorStampError(f"{where} is empty")
    records: list[dict[str, str]] = []
    seen: set[str] = set()
    for index, item in enumerate(value):
        record = _exact_object(
            item, {"path", "mode", "git_object", "sha256"}, f"{where}[{index}]"
        )
        if (
            not isinstance(record["path"], str)
            or not record["path"]
            or record["path"] in seen
            or Path(record["path"]).is_absolute()
            or ".." in Path(record["path"]).parts
            or record["mode"] not in {"100644", "100755", "120000"}
            or not isinstance(record["git_object"], str)
            or _COMMIT.fullmatch(record["git_object"]) is None
            or not isinstance(record["sha256"], str)
            or _SHA256.fullmatch(record["sha256"]) is None
        ):
            raise GeneratorStampError(f"{where}[{index}] is invalid")
        seen.add(record["path"])
        records.append(record)
    if [record["path"] for record in records] != sorted(seen):
        raise GeneratorStampError(f"{where} is not sorted")
    return records


def _validate_source_snapshot(value: Any, where: str) -> dict[str, Any]:
    source = _exact_object(value, _SOURCE_KEYS, where)
    if (
        not isinstance(source["repository_root"], str)
        or not Path(source["repository_root"]).is_absolute()
        or _COMMIT.fullmatch(str(source["commit"])) is None
        or _COMMIT.fullmatch(str(source["tree"])) is None
        or source["clean"] is not True
        or _SHA256.fullmatch(str(source["inventory_sha256"])) is None
        or _SHA256.fullmatch(str(source["files_sha256"])) is None
    ):
        raise GeneratorStampError(f"{where} identity is invalid")
    records = _validate_source_records(source["files"], f"{where}.files")
    if source["files_sha256"] != _canonical_sha256(records):
        raise GeneratorStampError(f"{where} file bundle hash mismatch")
    return source


def _validate_file_record(value: Any, where: str) -> dict[str, str]:
    record = _exact_object(value, {"path", "sha256"}, where)
    if (
        not isinstance(record["path"], str)
        or not Path(record["path"]).is_absolute()
        or not isinstance(record["sha256"], str)
        or _SHA256.fullmatch(record["sha256"]) is None
    ):
        raise GeneratorStampError(f"{where} is invalid")
    return record


def _validate_relative_records(value: Any, where: str) -> list[dict[str, str]]:
    if not isinstance(value, list) or not value:
        raise GeneratorStampError(f"{where} is empty")
    result: list[dict[str, str]] = []
    seen: set[str] = set()
    for index, item in enumerate(value):
        record = _exact_object(
            item, {"path", "kind", "sha256"}, f"{where}[{index}]"
        )
        if (
            not isinstance(record["path"], str)
            or not record["path"]
            or record["path"] in seen
            or Path(record["path"]).is_absolute()
            or ".." in Path(record["path"]).parts
            or record["kind"] not in {"file", "symlink"}
            or not isinstance(record["sha256"], str)
            or _SHA256.fullmatch(record["sha256"]) is None
        ):
            raise GeneratorStampError(f"{where}[{index}] is invalid")
        seen.add(record["path"])
        result.append(record)
    if [record["path"] for record in result] != sorted(seen):
        raise GeneratorStampError(f"{where} is not sorted")
    return result


def _validate_absolute_records(value: Any, where: str) -> list[dict[str, str]]:
    if not isinstance(value, list) or not value:
        raise GeneratorStampError(f"{where} is empty")
    records = [
        _validate_file_record(item, f"{where}[{index}]")
        for index, item in enumerate(value)
    ]
    paths = [record["path"] for record in records]
    if paths != sorted(set(paths)):
        raise GeneratorStampError(f"{where} is not sorted or unique")
    return records


def _validate_hpx_records(value: Any, where: str) -> list[dict[str, str]]:
    if not isinstance(value, list) or not value:
        raise GeneratorStampError(f"{where} is empty")
    records: list[dict[str, str]] = []
    for index, item in enumerate(value):
        record = _exact_object(
            item, {"path", "kind", "sha256"}, f"{where}[{index}]"
        )
        if (
            not isinstance(record["path"], str)
            or not record["path"]
            or Path(record["path"]).is_absolute()
            or ".." in Path(record["path"]).parts
            or record["kind"] not in {"file", "symlink"}
            or not isinstance(record["sha256"], str)
            or _SHA256.fullmatch(record["sha256"]) is None
        ):
            raise GeneratorStampError(f"{where}[{index}] is invalid")
        records.append(record)
    paths = [record["path"] for record in records]
    if paths != sorted(set(paths)):
        raise GeneratorStampError(f"{where} is not sorted or unique")
    return records


def _validate_hpx_install(value: Any) -> dict[str, Any]:
    hpx = _exact_object(
        value,
        {
            "prefix",
            "config_dir",
            "include_dir",
            "library_dir",
            "config_files",
            "header_files",
            "library_files",
            "package_files",
            "inventory_sha256",
        },
        "HPX install",
    )
    for key in ("prefix", "config_dir", "include_dir", "library_dir"):
        if not isinstance(hpx[key], str) or not Path(hpx[key]).is_absolute():
            raise GeneratorStampError(f"HPX install {key} is invalid")
    prefix = Path(hpx["prefix"])
    config_dir = Path(hpx["config_dir"])
    library_dir = Path(hpx["library_dir"])
    if (
        config_dir != library_dir / "cmake/HPX"
        or Path(hpx["include_dir"]) != prefix / "include/hpx"
        or library_dir.parent != prefix
        or library_dir.name not in {"lib", "lib64"}
    ):
        raise GeneratorStampError("HPX install prefix layout is invalid")
    inventories = {
        key: _validate_hpx_records(hpx[key], f"HPX {key}")
        for key in (
            "config_files",
            "header_files",
            "library_files",
            "package_files",
        )
    }
    if any(
        not Path(record["path"]).is_relative_to(Path("include/hpx"))
        for record in inventories["header_files"]
    ) or any(
        Path(record["path"]).parent != library_dir.relative_to(prefix)
        for record in inventories["library_files"]
    ):
        raise GeneratorStampError("HPX header or library inventory scope is invalid")
    required_config = {
        "HPXConfig.cmake",
        "HPXConfigVersion.cmake",
        "HPXTargets.cmake",
    }
    if not required_config.issubset(
        {Path(record["path"]).name for record in inventories["config_files"]}
    ):
        raise GeneratorStampError("HPX Config/package inventory is incomplete")
    _validate_symlink_closure(
        prefix,
        tuple(
            record
            for records in inventories.values()
            for record in records
        ),
        "HPX",
    )
    _validated_hpx_include_root(
        prefix, Path(hpx["include_dir"]), inventories["header_files"]
    )
    identity = {
        "prefix": hpx["prefix"],
        "config_dir": hpx["config_dir"],
        "include_dir": hpx["include_dir"],
        "library_dir": hpx["library_dir"],
        **inventories,
    }
    if hpx["inventory_sha256"] != _canonical_sha256(identity):
        raise GeneratorStampError("HPX install inventory identity mismatch")
    return hpx


def _validate_build_inputs_shape(value: Any) -> dict[str, Any]:
    inputs = _exact_object(
        value,
        {
            "toolchain",
            "dependencies",
            "toolchain_identity_sha256",
            "dependency_identity_sha256",
        },
        "build inputs",
    )
    toolchain = _exact_object(
        inputs["toolchain"],
        {
            "compiler_id",
            "compiler_version",
            "compiler_target",
            "compiler_banner",
            "cxx",
            "cmake_version",
            "cmake",
            "ninja_version",
            "ninja",
            "git_version",
            "git",
            "cmake_generator",
            "vcpkg_source",
            "vcpkg_toolchain",
            "vcpkg_triplet",
        },
        "toolchain",
    )
    for key in (
        "compiler_id",
        "compiler_version",
        "compiler_target",
        "compiler_banner",
        "cmake_version",
        "ninja_version",
        "git_version",
        "vcpkg_triplet",
    ):
        if not isinstance(toolchain[key], str) or not toolchain[key]:
            raise GeneratorStampError(f"toolchain.{key} is empty")
    if toolchain["compiler_id"] != "GNU" or toolchain["cmake_generator"] != "Ninja":
        raise GeneratorStampError("toolchain compiler or generator is unsupported")
    for key in ("cxx", "cmake", "ninja", "git", "vcpkg_toolchain"):
        _validate_file_record(toolchain[key], f"toolchain.{key}")
    if Path(toolchain["git"]["path"]) != _TRUSTED_GIT:
        raise GeneratorStampError("toolchain Git executable is not trusted")
    _validate_source_snapshot(toolchain["vcpkg_source"], "toolchain.vcpkg_source")
    dependencies = _exact_object(
        inputs["dependencies"],
        {
            "installed_root",
            "installed_files",
            "installed_files_sha256",
            "manifest_files",
            "manifest_files_sha256",
            "hpx",
        },
        "dependencies",
    )
    if (
        not isinstance(dependencies["installed_root"], str)
        or not Path(dependencies["installed_root"]).is_absolute()
    ):
        raise GeneratorStampError("dependency installed root is invalid")
    installed = _validate_relative_records(
        dependencies["installed_files"], "dependency installed files"
    )
    _validate_symlink_closure(
        Path(dependencies["installed_root"]),
        installed,
        "installed dependency",
    )
    manifests = _validate_absolute_records(
        dependencies["manifest_files"], "dependency manifest files"
    )
    _validate_hpx_install(dependencies["hpx"])
    if (
        dependencies["installed_files_sha256"] != _canonical_sha256(installed)
        or dependencies["manifest_files_sha256"] != _canonical_sha256(manifests)
    ):
        raise GeneratorStampError("dependency bundle identity mismatch")
    if (
        inputs["toolchain_identity_sha256"] != _canonical_sha256(toolchain)
        or inputs["dependency_identity_sha256"] != _canonical_sha256(dependencies)
    ):
        raise GeneratorStampError("build input identity mismatch")
    return inputs


def _rehash_absolute(record: dict[str, str], where: str) -> None:
    path = Path(record["path"])
    if not path.is_file() or _sha256_file(path) != record["sha256"]:
        raise GeneratorStampError(f"{where} live file hash mismatch: {path}")


def _validate_build_inputs_live(value: Any) -> dict[str, Any]:
    inputs = _validate_build_inputs_shape(value)
    toolchain = inputs["toolchain"]
    for key in ("cxx", "cmake", "ninja", "git", "vcpkg_toolchain"):
        _rehash_absolute(toolchain[key], f"toolchain.{key}")
    live_vcpkg_source = inspect_clean_source(
        Path(toolchain["vcpkg_source"]["repository_root"])
    )
    if live_vcpkg_source != toolchain["vcpkg_source"]:
        raise GeneratorStampError("toolchain vcpkg source identity changed")
    if (
        _command_line([toolchain["cxx"]["path"], "--version"], "compiler")
        != toolchain["compiler_banner"]
        or _command_line(
            [toolchain["cxx"]["path"], "-dumpfullversion"], "compiler version"
        )
        != toolchain["compiler_version"]
        or _command_line(
            [toolchain["cxx"]["path"], "-dumpmachine"], "compiler target"
        )
        != toolchain["compiler_target"]
        or _command_line([toolchain["cmake"]["path"], "--version"], "CMake")
        != toolchain["cmake_version"]
        or _command_line([toolchain["ninja"]["path"], "--version"], "Ninja")
        != toolchain["ninja_version"]
        or _command_line(
            [toolchain["git"]["path"], "--version"],
            "Git",
            environment=_git_environment(),
        )
        != toolchain["git_version"]
    ):
        raise GeneratorStampError("toolchain live identity changed")
    dependencies = inputs["dependencies"]
    installed_root = Path(dependencies["installed_root"])
    if _relative_file_records(installed_root) != dependencies["installed_files"]:
        raise GeneratorStampError("dependency installed inventory changed")
    for record in dependencies["manifest_files"]:
        _rehash_absolute(record, "dependency manifest")
    try:
        live_hpx = inspect_hpx_install(Path(dependencies["hpx"]["config_dir"]))
    except GeneratorStampError as error:
        raise GeneratorStampError(f"HPX live identity failed: {error}") from error
    if live_hpx != dependencies["hpx"]:
        raise GeneratorStampError("HPX live inventory changed")
    return inputs


def _validate_description(
    value: Any,
    *,
    source: dict[str, Any],
    build_identity: str,
    dependency_identity: str,
) -> dict[str, Any]:
    description = _exact_object(value, _DESCRIPTION_KEYS, "generator description")
    expected = {
        "schema_version": DESCRIPTION_SCHEMA,
        "input_schema_version": "nlft-input-bundle-1",
        "attested_build": True,
        "generator_commit": source["commit"],
        "generator_tree": source["tree"],
        "source_inventory_sha256": source["inventory_sha256"],
        "build_identity_sha256": build_identity,
        "dependency_identity_sha256": dependency_identity,
        "cplusplus": description["cplusplus"],
    }
    if (
        description["attested_build"] is not True
        or not isinstance(description["cplusplus"], int)
        or isinstance(description["cplusplus"], bool)
        or description["cplusplus"] < 202302
        or description != expected
    ):
        raise GeneratorStampError("generator description disagrees with build stamp")
    return description


def run_generator_description(
    executable: Path, *, environment: dict[str, str] | None = None
) -> dict[str, Any]:
    """Execute and strictly decode the generator's immutable identity endpoint."""

    try:
        completed = subprocess.run(
            [str(executable.resolve()), "--describe-generator"],
            check=True,
            capture_output=True,
            text=True,
            env=environment,
        )
    except (OSError, subprocess.CalledProcessError) as error:
        raise GeneratorStampError("cannot execute generator description") from error

    if completed.stderr:
        raise GeneratorStampError("generator description wrote to stderr")

    def object_pairs(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
        result: dict[str, Any] = {}
        for key, item in pairs:
            if key in result:
                raise GeneratorStampError("generator description has duplicate keys")
            result[key] = item
        return result

    try:
        value = json.loads(completed.stdout, object_pairs_hook=object_pairs)
    except (json.JSONDecodeError, GeneratorStampError) as error:
        raise GeneratorStampError("generator description is invalid JSON") from error
    if not isinstance(value, dict):
        raise GeneratorStampError("generator description is not an object")
    return value


def make_build_stamp(
    *,
    source_before: dict[str, Any],
    source_after: dict[str, Any],
    build_inputs: dict[str, Any],
    source_dir: Path,
    build_dir: Path,
    configure_command: list[str],
    build_command: list[str],
    build_identity_sha256: str,
    executable: Path,
    description: dict[str, Any],
    build_environment: dict[str, str],
    build_jobs: int = 2,
) -> dict[str, Any]:
    """Create an external stamp only after identical clean before/after snapshots."""

    before = _validate_source_snapshot(source_before, "source before configure")
    after = _validate_source_snapshot(source_after, "source after build")
    if before != after:
        raise GeneratorStampError("source changed between configure and build")
    inputs = _validate_build_inputs_live(build_inputs)
    environment = _validate_generator_environment(build_environment, inputs)
    expected_identity = generator_build_identity(after, inputs)
    if build_identity_sha256 != expected_identity:
        raise GeneratorStampError("generator build identity is not derived from inputs")
    executable_path = executable.resolve()
    expected_executable_path = (
        build_dir.resolve() / "test/qsp_tools/nlft_bench_input_generator"
    )
    if not executable_path.is_file():
        raise GeneratorStampError("generator executable is absent")
    if executable_path != expected_executable_path:
        raise GeneratorStampError(
            "generator executable is not the exact validated target output"
        )
    for command, where in (
        (configure_command, "configure command"),
        (build_command, "build command"),
    ):
        if not isinstance(command, list) or not command or not all(
            isinstance(item, str) and item for item in command
        ):
            raise GeneratorStampError(f"{where} is invalid")
    described = _validate_description(
        description,
        source=after,
        build_identity=expected_identity,
        dependency_identity=inputs["dependency_identity_sha256"],
    )
    expected_configure = generator_configure_command(
        source=source_dir,
        build=build_dir,
        cmake=Path(inputs["toolchain"]["cmake"]["path"]),
        ninja=Path(inputs["toolchain"]["ninja"]["path"]),
        cxx=Path(inputs["toolchain"]["cxx"]["path"]),
        toolchain=Path(inputs["toolchain"]["vcpkg_toolchain"]["path"]),
        installed=Path(inputs["dependencies"]["installed_root"]),
        hpx_dir=Path(inputs["dependencies"]["hpx"]["config_dir"]),
        triplet=inputs["toolchain"]["vcpkg_triplet"],
        expected_commit=after["commit"],
        expected_tree=after["tree"],
        source_inventory_sha256=after["inventory_sha256"],
        build_identity_sha256=expected_identity,
        dependency_identity_sha256=inputs["dependency_identity_sha256"],
    )
    if configure_command != expected_configure:
        raise GeneratorStampError("generator configure command is not exact")
    if build_command != generator_build_command(
        cmake=Path(inputs["toolchain"]["cmake"]["path"]),
        build=build_dir,
        jobs=build_jobs,
    ):
        raise GeneratorStampError("generator build command is not exact")
    return {
        "stamp_version": 1,
        "schema_version": STAMP_SCHEMA,
        "implementation_id": IMPLEMENTATION_ID,
        "source": {
            **after,
            "clean_before_configure": True,
            "clean_after_build": True,
        },
        "build_inputs": inputs,
        "build": {
            "source_dir": str(source_dir.resolve()),
            "build_dir": str(build_dir.resolve()),
            "configure_command": list(configure_command),
            "build_command": list(build_command),
            "build_type": "Release",
            "cmake_generator": "Ninja",
            "identity_sha256": expected_identity,
            "environment": environment,
            "configure_outputs": _configure_outputs(
                build_dir, configure_command, source_dir, inputs
            ),
            "jobs": build_jobs,
        },
        "executable": {
            "absolute_path": str(executable_path),
            "sha256": _sha256_file(executable_path),
        },
        "describe": described,
    }


def _validate_live_source(value: Any) -> dict[str, Any]:
    source = _exact_object(
        value,
        _SOURCE_KEYS | {"clean_before_configure", "clean_after_build"},
        "generator source",
    )
    base = {key: source[key] for key in _SOURCE_KEYS}
    _validate_source_snapshot(base, "generator source")
    if (
        source["clean_before_configure"] is not True
        or source["clean_after_build"] is not True
    ):
        raise GeneratorStampError("generator source clean checks failed")
    try:
        live = inspect_clean_source(Path(source["repository_root"]))
    except GeneratorStampError as error:
        raise GeneratorStampError(
            f"generator source live identity failed: {error}"
        ) from error
    if live != base:
        raise GeneratorStampError("generator source live identity changed")
    return base


def validate_build_stamp(
    value: Any,
    *,
    expected_commit: str | None = None,
    expected_tree: str | None = None,
    expected_build_identity_sha256: str | None = None,
    description_runner: Callable[[Path], dict[str, Any]] = run_generator_description,
) -> dict[str, Any]:
    """Validate stamp shape, identity derivation, and every mutable live input."""

    stamp = _exact_object(
        value,
        {
            "stamp_version",
            "schema_version",
            "implementation_id",
            "source",
            "build_inputs",
            "build",
            "executable",
            "describe",
        },
        "generator build stamp",
    )
    if (
        stamp["stamp_version"] != 1
        or stamp["schema_version"] != STAMP_SCHEMA
        or stamp["implementation_id"] != IMPLEMENTATION_ID
    ):
        raise GeneratorStampError("generator build stamp version is unsupported")
    source = _validate_live_source(stamp["source"])
    if expected_commit is not None and source["commit"] != expected_commit:
        raise GeneratorStampError("generator candidate commit mismatch")
    if expected_tree is not None and source["tree"] != expected_tree:
        raise GeneratorStampError("generator candidate tree mismatch")
    inputs = _validate_build_inputs_live(stamp["build_inputs"])
    build = _exact_object(
        stamp["build"],
        {
            "source_dir",
            "build_dir",
            "configure_command",
            "build_command",
            "build_type",
            "cmake_generator",
            "identity_sha256",
            "environment",
            "configure_outputs",
            "jobs",
        },
        "generator build",
    )
    if (
        build["source_dir"] != source["repository_root"]
        or not isinstance(build["build_dir"], str)
        or not Path(build["build_dir"]).is_absolute()
        or build["build_type"] != "Release"
        or build["cmake_generator"] != "Ninja"
        or not isinstance(build["configure_command"], list)
        or not isinstance(build["build_command"], list)
        or not isinstance(build["jobs"], int)
        or isinstance(build["jobs"], bool)
        or build["jobs"] <= 0
    ):
        raise GeneratorStampError("generator build provenance is invalid")
    expected_identity = generator_build_identity(source, inputs)
    if build["identity_sha256"] != expected_identity:
        raise GeneratorStampError("generator build identity mismatch")
    if (
        expected_build_identity_sha256 is not None
        and expected_identity != expected_build_identity_sha256
    ):
        raise GeneratorStampError("generator expected build identity mismatch")
    _validate_generator_environment(build["environment"], inputs)
    _validate_configure_outputs(
        build["configure_outputs"],
        Path(build["build_dir"]),
        build["configure_command"],
        Path(build["source_dir"]),
        inputs,
    )
    expected_configure = generator_configure_command(
        source=Path(build["source_dir"]),
        build=Path(build["build_dir"]),
        cmake=Path(inputs["toolchain"]["cmake"]["path"]),
        ninja=Path(inputs["toolchain"]["ninja"]["path"]),
        cxx=Path(inputs["toolchain"]["cxx"]["path"]),
        toolchain=Path(inputs["toolchain"]["vcpkg_toolchain"]["path"]),
        installed=Path(inputs["dependencies"]["installed_root"]),
        hpx_dir=Path(inputs["dependencies"]["hpx"]["config_dir"]),
        triplet=inputs["toolchain"]["vcpkg_triplet"],
        expected_commit=source["commit"],
        expected_tree=source["tree"],
        source_inventory_sha256=source["inventory_sha256"],
        build_identity_sha256=expected_identity,
        dependency_identity_sha256=inputs["dependency_identity_sha256"],
    )
    if build["configure_command"] != expected_configure:
        raise GeneratorStampError("generator configure command is not exact")
    if build["build_command"] != generator_build_command(
        cmake=Path(inputs["toolchain"]["cmake"]["path"]),
        build=Path(build["build_dir"]),
        jobs=build["jobs"],
    ):
        raise GeneratorStampError("generator build command is not exact")
    executable = _exact_object(
        stamp["executable"], {"absolute_path", "sha256"}, "generator executable"
    )
    executable_path = Path(str(executable["absolute_path"]))
    expected_executable_path = (
        Path(build["build_dir"]).resolve()
        / "test/qsp_tools/nlft_bench_input_generator"
    )
    if (
        not executable_path.is_absolute()
        or executable_path.resolve() != expected_executable_path
        or _SHA256.fullmatch(str(executable["sha256"])) is None
        or not executable_path.is_file()
        or _sha256_file(executable_path) != executable["sha256"]
    ):
        raise GeneratorStampError("generator executable live identity mismatch")
    stamped_description = _validate_description(
        stamp["describe"],
        source=source,
        build_identity=expected_identity,
        dependency_identity=inputs["dependency_identity_sha256"],
    )
    live_description = _validate_description(
        description_runner(executable_path),
        source=source,
        build_identity=expected_identity,
        dependency_identity=inputs["dependency_identity_sha256"],
    )
    if live_description != stamped_description:
        raise GeneratorStampError("generator live description changed")
    return stamp


def write_build_stamp(path: Path, value: dict[str, Any]) -> str:
    """Write canonical immutable stamp bytes and return their external digest."""

    validate_build_stamp(value)
    encoded = _canonical_bytes(value) + b"\n"
    path = path.resolve()
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary_path: Path | None = None
    try:
        with tempfile.NamedTemporaryFile(
            dir=path.parent,
            prefix=path.name + ".",
            suffix=".tmp",
            delete=False,
        ) as temporary:
            temporary_path = Path(temporary.name)
            temporary.write(encoded)
            temporary.flush()
            os.fsync(temporary.fileno())
        try:
            os.link(temporary_path, path)
        except FileExistsError:
            if path.read_bytes() != encoded:
                raise GeneratorStampError(
                    "generator stamp path contains different immutable bytes"
                )
    finally:
        if temporary_path is not None:
            temporary_path.unlink(missing_ok=True)
    return _sha256_bytes(encoded)


def load_and_validate_build_stamp(
    path: Path,
    *,
    expected_sha256: str,
    expected_commit: str | None = None,
    expected_tree: str | None = None,
    expected_build_identity_sha256: str | None = None,
    description_runner: Callable[[Path], dict[str, Any]] = run_generator_description,
) -> dict[str, Any]:
    """Load an externally hash-pinned stamp and repeat its full live attestation."""

    if _SHA256.fullmatch(expected_sha256) is None:
        raise GeneratorStampError("generator stamp SHA-256 is invalid")
    encoded = path.resolve().read_bytes()
    if _sha256_bytes(encoded) != expected_sha256:
        raise GeneratorStampError("generator stamp SHA-256 mismatch")
    def object_pairs(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
        result: dict[str, Any] = {}
        for key, item in pairs:
            if key in result:
                raise GeneratorStampError(
                    f"generator stamp has duplicate key: {key}"
                )
            result[key] = item
        return result

    try:
        value = json.loads(encoded, object_pairs_hook=object_pairs)
    except json.JSONDecodeError as error:
        raise GeneratorStampError("generator stamp is invalid JSON") from error
    return validate_build_stamp(
        value,
        expected_commit=expected_commit,
        expected_tree=expected_tree,
        expected_build_identity_sha256=expected_build_identity_sha256,
        description_runner=description_runner,
    )


def generator_identity(
    stamp: dict[str, Any], *, stamp_sha256: str | None = None
) -> dict[str, str]:
    """Project a validated stamp into the identity needed by input-bundle evidence."""

    source = stamp["source"]
    result = {
        "implementation_id": stamp["implementation_id"],
        "commit": source["commit"],
        "tree": source["tree"],
        "source_inventory_sha256": source["inventory_sha256"],
        "binary_sha256": stamp["executable"]["sha256"],
        "build_identity_sha256": stamp["build"]["identity_sha256"],
        "dependency_identity_sha256": stamp["build_inputs"][
            "dependency_identity_sha256"
        ],
        "stamp_sha256": stamp_sha256
        or _sha256_bytes(_canonical_bytes(stamp) + b"\n"),
    }
    return result
