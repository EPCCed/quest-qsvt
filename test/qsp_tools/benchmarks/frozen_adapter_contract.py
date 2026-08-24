#!/usr/bin/env python3
"""Exact frozen-adapter identities and build-stamp helpers."""

from __future__ import annotations

import hashlib
import json
from pathlib import Path
import re
from typing import Any, Iterable


class FrozenAdapterError(RuntimeError):
    """Frozen source, install, or adapter evidence is inconsistent."""


_SHA256 = re.compile(r"[0-9a-f]{64}\Z")
_COMMIT = re.compile(r"[0-9a-f]{40}\Z")

_FROZEN_IDENTITY = {
    "main-0.2": {
        "api_generation": "0.2",
        "project_version": "0.2.0",
        "package_version": "0.2.0",
        "fft_backend": "pocketfft",
        "commit": "a932e7e081ac3766cad19ad6f8f4b920c8fa7fcf",
        "tree": "197677b853cb071da43dcfc2f2f4a48890f7cfd2",
    },
    "serial-0.3": {
        "api_generation": "0.3",
        "project_version": "0.3.0",
        "package_version": "0.3.0",
        "fft_backend": "pocketfft",
        "commit": "37b5f974a77dceefb53f5c5f60cbc1fef13e21a3",
        "tree": "c061a9cf7831b11745c6b362f87ec447550b408d",
    },
    "openmp-0.4": {
        "api_generation": "0.4",
        "project_version": "0.4.0",
        "package_version": "0.4.0",
        "fft_backend": "pocketfft",
        "commit": "a073b3352f7d5f8ef4582f460485ca6e8cbf2f8e",
        "tree": "589774186885fbb52253ae6c457d38e1f7859224",
    },
}

_FROZEN = {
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
}


def implementation_capabilities() -> dict[str, dict[str, Any]]:
    """Return an owned copy of the closed frozen capability matrix."""

    return json.loads(json.dumps(_FROZEN))


def frozen_identity(implementation_id: str) -> dict[str, Any]:
    """Return the closed source/package identity for one frozen adapter."""

    try:
        return dict(_FROZEN_IDENTITY[implementation_id])
    except KeyError as error:
        raise FrozenAdapterError(
            f"unknown frozen implementation: {implementation_id}"
        ) from error


def _sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as source:
        while block := source.read(1024 * 1024):
            digest.update(block)
    return digest.hexdigest()


def _canonical_sha256(value: Any) -> str:
    encoded = json.dumps(value, sort_keys=True, separators=(",", ":")).encode()
    return hashlib.sha256(encoded).hexdigest()


def _install_role(path: Path) -> str:
    name = path.name
    relative = path.as_posix()
    if name == "quest_qsvtConfig.cmake":
        return "config"
    if name == "quest_qsvtConfigVersion.cmake":
        return "version"
    if name.startswith("quest_qsvtTargets") and name.endswith(".cmake"):
        return "targets"
    if relative.endswith("/config/eigen.hpp") or name == "pocketfft_hdronly.h":
        return "generated_backend"
    if path.suffix in {".a", ".so", ".dylib", ".lib"}:
        return "library"
    if path.suffix in {".h", ".hpp"}:
        return "header"
    return "package_metadata"


def _file_records(
    paths: Iterable[Path], root: Path | None = None, *, install_roles: bool = False
) -> list[dict[str, str]]:
    records = []
    for path in sorted((item.resolve() for item in paths), key=str):
        if not path.is_file():
            raise FrozenAdapterError(f"attested file does not exist: {path}")
        record_path = (
            path.relative_to(root.resolve()).as_posix() if root is not None else str(path)
        )
        record = {"path": record_path, "sha256": _sha256_file(path)}
        if install_roles:
            record["role"] = _install_role(Path(record_path))
        records.append(record)
    if not records:
        raise FrozenAdapterError("attested file set is empty")
    return records


def make_build_stamp(
    *,
    build_id: str,
    implementation_id: str,
    implementation_commit: str,
    implementation_tree: str,
    source_clean_before: bool,
    source_clean_after: bool,
    install_prefix: Path,
    package_version: str,
    package_files: Iterable[Path],
    adapter_sources: Iterable[Path],
    configure_command: list[str],
    toolchain: dict[str, Any],
    executable: Path,
    description: dict[str, Any],
) -> dict[str, Any]:
    """Create the strict external stamp bound by the closed manifest record."""

    prefix = install_prefix.resolve()
    identity = frozen_identity(implementation_id)
    if implementation_commit != identity["commit"]:
        raise FrozenAdapterError("frozen commit disagrees with implementation ID")
    if implementation_tree != identity["tree"]:
        raise FrozenAdapterError("frozen tree disagrees with implementation ID")
    if package_version != identity["package_version"]:
        raise FrozenAdapterError("package version disagrees with implementation ID")
    package_records = _file_records(package_files, prefix, install_roles=True)
    source_records = _file_records(adapter_sources)
    executable_path = executable.resolve()
    if not executable_path.is_file():
        raise FrozenAdapterError(f"adapter executable does not exist: {executable_path}")
    return {
        "stamp_version": 1,
        "schema_version": "0.4.0",
        "build_id": build_id,
        "implementation_id": implementation_id,
        "capabilities_sha256": _canonical_sha256(_FROZEN[implementation_id]),
        "frozen_source": {
            "commit": implementation_commit,
            "tree": implementation_tree,
            "clean_before": source_clean_before,
            "clean_after": source_clean_after,
        },
        "install": {
            "prefix": str(prefix),
            "package_version": package_version,
            "fft_backend": identity["fft_backend"],
            "files": package_records,
            "bundle_sha256": _canonical_sha256(package_records),
        },
        "adapter": {
            "files": source_records,
            "bundle_sha256": _canonical_sha256(source_records),
            "configure_command": configure_command,
        },
        "toolchain": toolchain,
        "executable": {
            "absolute_path": str(executable_path),
            "sha256": _sha256_file(executable_path),
        },
        "describe": description,
    }


def _require_exact_keys(value: Any, keys: set[str], where: str) -> dict[str, Any]:
    if not isinstance(value, dict) or set(value) != keys:
        raise FrozenAdapterError(f"{where} has unexpected fields")
    return value


def _validate_records(
    value: Any, where: str, *, install_roles: bool = False
) -> list[dict[str, str]]:
    if not isinstance(value, list) or not value:
        raise FrozenAdapterError(f"{where} is empty")
    result = []
    seen: set[str] = set()
    for index, item in enumerate(value):
        keys = {"path", "sha256", "role"} if install_roles else {"path", "sha256"}
        record = _require_exact_keys(item, keys, f"{where}[{index}]")
        if (
            not isinstance(record["path"], str)
            or not record["path"]
            or record["path"] in seen
            or not isinstance(record["sha256"], str)
            or _SHA256.fullmatch(record["sha256"]) is None
        ):
            raise FrozenAdapterError(f"{where}[{index}] is invalid")
        if install_roles and record["role"] != _install_role(Path(record["path"])):
            raise FrozenAdapterError(f"{where}[{index}] role is invalid")
        seen.add(record["path"])
        result.append(record)
    if [item["path"] for item in result] != sorted(seen):
        raise FrozenAdapterError(f"{where} is not sorted")
    return result


def _rehash_records(
    records: list[dict[str, str]], where: str, root: Path | None = None
) -> None:
    for record in records:
        path = Path(record["path"])
        if root is not None:
            if path.is_absolute() or ".." in path.parts:
                raise FrozenAdapterError(f"{where} path escapes its root")
            path = root / path
        if not path.is_file() or _sha256_file(path) != record["sha256"]:
            raise FrozenAdapterError(f"{where} live file hash mismatch: {path}")


_TOOLCHAIN_KEYS = {
    "compiler_id",
    "compiler_version",
    "compiler_target",
    "cxx_executable",
    "cxx_sha256",
    "cmake_executable",
    "cmake_version",
    "cmake_sha256",
    "ninja_executable",
    "ninja_version",
    "ninja_sha256",
    "generator",
    "vcpkg_commit",
    "vcpkg_clean",
    "vcpkg_toolchain_file",
    "vcpkg_toolchain_sha256",
    "vcpkg_triplet",
    "dependency_manifest_sha256",
}


def _validate_toolchain(value: Any) -> dict[str, Any]:
    toolchain = _require_exact_keys(value, _TOOLCHAIN_KEYS, "toolchain")
    for key in _TOOLCHAIN_KEYS - {"vcpkg_clean"}:
        if not isinstance(toolchain[key], str) or not toolchain[key]:
            raise FrozenAdapterError(f"toolchain.{key} is invalid")
    for key in ("cxx_sha256", "cmake_sha256", "ninja_sha256", "vcpkg_toolchain_sha256", "dependency_manifest_sha256"):
        if _SHA256.fullmatch(toolchain[key]) is None:
            raise FrozenAdapterError(f"toolchain.{key} is invalid")
    if _COMMIT.fullmatch(toolchain["vcpkg_commit"]) is None:
        raise FrozenAdapterError("toolchain.vcpkg_commit is invalid")
    if toolchain["vcpkg_clean"] is not True or toolchain["generator"] != "Ninja":
        raise FrozenAdapterError("toolchain cleanliness or generator is invalid")
    for path_key, hash_key in (
        ("cxx_executable", "cxx_sha256"),
        ("cmake_executable", "cmake_sha256"),
        ("ninja_executable", "ninja_sha256"),
        ("vcpkg_toolchain_file", "vcpkg_toolchain_sha256"),
    ):
        path = Path(toolchain[path_key])
        if not path.is_absolute() or not path.is_file() or _sha256_file(path) != toolchain[hash_key]:
            raise FrozenAdapterError(f"toolchain live identity mismatch: {path_key}")
    return toolchain


def _validate_description(value: Any, identity: dict[str, Any]) -> dict[str, Any]:
    description = _require_exact_keys(
        value,
        {
            "schema_version",
            "build_identity_sha256",
            "api_generation",
            "project_version",
            "fft_backend",
            "openmp_compiled",
            "uses_openmp",
            "cutoffs",
            "cplusplus",
        },
        "adapter description",
    )
    expected_openmp = identity["api_generation"] == "0.4"
    if (
        description["schema_version"] != "0.4.0"
        or description["api_generation"] != identity["api_generation"]
        or description["project_version"] != identity["project_version"]
        or description["fft_backend"] != identity["fft_backend"]
        or description["openmp_compiled"] is not expected_openmp
        or description["uses_openmp"] is not expected_openmp
        or not isinstance(description["cplusplus"], int)
        or isinstance(description["cplusplus"], bool)
        or description["cplusplus"] < 202302
        or _SHA256.fullmatch(description["build_identity_sha256"]) is None
    ):
        raise FrozenAdapterError("adapter description disagrees with frozen identity")
    expected_cutoffs = (
        {
            "nlft_coefficients": 2048,
            "weiss_pointwise": 16384,
            "weiss_residual_pairs": 65536,
        }
        if expected_openmp
        else None
    )
    if description["cutoffs"] != expected_cutoffs:
        raise FrozenAdapterError("adapter description cutoffs are invalid")
    return description


def validate_build_stamp(
    value: Any,
    *,
    expected_build_id: str | None = None,
    expected_implementation_id: str | None = None,
) -> dict[str, Any]:
    """Validate internal stamp consistency before its file hash is published."""

    stamp = _require_exact_keys(
        value,
        {
            "stamp_version",
            "schema_version",
            "build_id",
            "implementation_id",
            "capabilities_sha256",
            "frozen_source",
            "install",
            "adapter",
            "toolchain",
            "executable",
            "describe",
        },
        "build stamp",
    )
    if stamp["stamp_version"] != 1 or stamp["schema_version"] != "0.4.0":
        raise FrozenAdapterError("build stamp version is unsupported")
    if expected_build_id is not None and stamp["build_id"] != expected_build_id:
        raise FrozenAdapterError("build stamp build ID mismatch")
    if (
        expected_implementation_id is not None
        and stamp["implementation_id"] != expected_implementation_id
    ):
        raise FrozenAdapterError("build stamp implementation ID mismatch")
    identity = frozen_identity(stamp["implementation_id"])
    if stamp["capabilities_sha256"] != _canonical_sha256(
        _FROZEN[stamp["implementation_id"]]
    ):
        raise FrozenAdapterError("frozen capability identity mismatch")
    frozen = _require_exact_keys(
        stamp["frozen_source"],
        {"commit", "tree", "clean_before", "clean_after"},
        "frozen source",
    )
    if (
        not isinstance(frozen["commit"], str)
        or _COMMIT.fullmatch(frozen["commit"]) is None
        or not isinstance(frozen["tree"], str)
        or _COMMIT.fullmatch(frozen["tree"]) is None
    ):
        raise FrozenAdapterError("frozen source identity is invalid")
    if frozen["commit"] != identity["commit"] or frozen["tree"] != identity["tree"]:
        raise FrozenAdapterError("frozen source disagrees with implementation ID")
    if frozen["clean_before"] is not True or frozen["clean_after"] is not True:
        raise FrozenAdapterError("frozen source clean checks failed")

    install = _require_exact_keys(
        stamp["install"],
        {"prefix", "package_version", "fft_backend", "files", "bundle_sha256"},
        "installed package",
    )
    prefix = Path(install["prefix"])
    if (
        not prefix.is_absolute()
        or install["package_version"] != identity["package_version"]
        or install["fft_backend"] != identity["fft_backend"]
    ):
        raise FrozenAdapterError("installed package identity is invalid")
    package_files = _validate_records(
        install["files"], "installed package files", install_roles=True
    )
    required_roles = {"config", "version", "targets", "header", "generated_backend", "library"}
    if not required_roles.issubset({record["role"] for record in package_files}):
        raise FrozenAdapterError("installed package evidence is incomplete")
    if install["bundle_sha256"] != _canonical_sha256(package_files):
        raise FrozenAdapterError("installed package bundle hash mismatch")
    _rehash_records(package_files, "installed package", prefix)
    live_install_files = {
        path.relative_to(prefix).as_posix()
        for path in prefix.rglob("*")
        if path.is_file()
    }
    if live_install_files != {record["path"] for record in package_files}:
        raise FrozenAdapterError("installed package file inventory mismatch")

    adapter = _require_exact_keys(
        stamp["adapter"],
        {"files", "bundle_sha256", "configure_command"},
        "adapter",
    )
    source_files = _validate_records(adapter["files"], "adapter source files")
    if adapter["bundle_sha256"] != _canonical_sha256(source_files):
        raise FrozenAdapterError("adapter source bundle hash mismatch")
    _rehash_records(source_files, "adapter source")
    if (
        not isinstance(adapter["configure_command"], list)
        or not adapter["configure_command"]
        or not all(isinstance(item, str) and item for item in adapter["configure_command"])
    ):
        raise FrozenAdapterError("adapter configure command is invalid")

    executable = _require_exact_keys(
        stamp["executable"], {"absolute_path", "sha256"}, "executable"
    )
    if (
        not isinstance(executable["absolute_path"], str)
        or not Path(executable["absolute_path"]).is_absolute()
        or not isinstance(executable["sha256"], str)
        or _SHA256.fullmatch(executable["sha256"]) is None
    ):
        raise FrozenAdapterError("executable identity is invalid")
    executable_path = Path(executable["absolute_path"])
    if not executable_path.is_file() or _sha256_file(executable_path) != executable["sha256"]:
        raise FrozenAdapterError("executable live file hash mismatch")
    _validate_toolchain(stamp["toolchain"])
    _validate_description(stamp["describe"], identity)
    return stamp


def adapter_configure_command(
    *,
    generation: str,
    source: Path,
    build: Path,
    prefix: Path,
    toolchain: Path,
    installed: Path,
    triplet: str,
    identity_sha256: str,
) -> list[str]:
    """Return the isolated installed-consumer configure command."""

    if generation not in {"0.2", "0.3", "0.4"}:
        raise FrozenAdapterError(f"unsupported API generation: {generation}")
    if _SHA256.fullmatch(identity_sha256) is None:
        raise FrozenAdapterError("invalid build identity SHA-256")
    openmp = "OFF" if generation == "0.4" else "ON"
    return [
        "cmake",
        "-S",
        str(source.resolve()),
        "-B",
        str(build.resolve()),
        "-G",
        "Ninja",
        "-DCMAKE_BUILD_TYPE=Release",
        "-DBUILD_SHARED_LIBS=OFF",
        f"-DCMAKE_TOOLCHAIN_FILE={toolchain.resolve()}",
        f"-DVCPKG_INSTALLED_DIR={installed.resolve()}",
        f"-DVCPKG_TARGET_TRIPLET={triplet}",
        f"-Dquest_qsvt_DIR={prefix.resolve() / 'lib/cmake/quest_qsvt'}",
        f"-DQUEST_QSVT_ADAPTER_API={generation}",
        "-DQUEST_QSVT_ADAPTER_FFT_BACKEND=POCKETFFT",
        f"-DQUEST_QSVT_ADAPTER_PACKAGE_VERSION={generation}.0",
        f"-DQUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256={identity_sha256}",
        f"-DCMAKE_DISABLE_FIND_PACKAGE_OpenMP={openmp}",
    ]
