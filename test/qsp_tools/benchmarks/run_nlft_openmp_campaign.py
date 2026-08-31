#!/usr/bin/env python3
"""Compatibility entry point for the executor-neutral NLFT campaign runner."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import platform
import re
import selectors
import shlex
import stat
import struct
import subprocess
import sys
import tempfile
from collections.abc import Callable
from dataclasses import dataclass
from datetime import UTC, datetime
from pathlib import Path
from typing import Any

import campaign_sidecars as sidecars
import campaign_validation as contract
import frozen_adapter_contract as frozen_adapter
import input_generator_contract as generator_contract


_AMBIENT_BUILD_VARIABLES = {
    "AR",
    "CC",
    "CFLAGS",
    "CMAKE_PREFIX_PATH",
    "CMAKE_TOOLCHAIN_FILE",
    "COMPILER_PATH",
    "CXX",
    "CXXFLAGS",
    "CPPFLAGS",
    "LDFLAGS",
    "LIBRARY_PATH",
    "LD",
    "NM",
    "CPATH",
    "C_INCLUDE_PATH",
    "CPLUS_INCLUDE_PATH",
    "GCC_EXEC_PREFIX",
    "OBJC_INCLUDE_PATH",
    "PKG_CONFIG_LIBDIR",
    "PKG_CONFIG_PATH",
    "PKG_CONFIG_SYSROOT_DIR",
    "RANLIB",
    "SDKROOT",
    "STRIP",
    "MACOSX_DEPLOYMENT_TARGET",
    "VCPKG_ROOT",
    "VCPKG_OVERLAY_PORTS",
    "VCPKG_OVERLAY_TRIPLETS",
}
_UNSAFE_LOADER_VARIABLES = {
    "LD_AUDIT",
    "LD_PRELOAD",
    "DYLD_FORCE_FLAT_NAMESPACE",
    "DYLD_INSERT_LIBRARIES",
}
_UNDECLARED_RUNTIME_PREFIXES = (
    "OMP_",
    "KMP_",
    "GOMP_",
    "HPX_",
    "TBB_",
    "MIMALLOC_",
    "TCMALLOC_",
    "JEMALLOC_",
    "MALLOC_",
    "OPENBLAS_",
    "MKL_",
    "BLIS_",
    "VECLIB_",
    "NUMEXPR_",
)
_UNDECLARED_RUNTIME_VARIABLES = {
    "GLIBC_TUNABLES",
    "MALLOC_CONF",
}

_BUILD_DESCRIPTION_KEYS = {
    "schema_version",
    "build_identity_sha256",
    "api_generation",
    "project_version",
    "executor_runtime",
    "hpx_version",
    "cutoffs",
    "fft_backend",
    "instrumentation_kind",
    "instrumentation_identity_sha256",
    "allocator_identity_sha256",
    "cplusplus",
}
_BUILD_CUTOFF_KEYS = {
    "nlft_coefficients",
    "weiss_pointwise",
    "weiss_residual_pairs",
}
_BUILD_STAMP_KEYS = {
    "schema_version",
    "build_id",
    "implementation_id",
    "implementation_commit",
    "build_identity_sha256",
    "executable",
    "describe",
    "measurement_contract",
}
_EXECUTABLE_IDENTITY_KEYS = {"absolute_path", "sha256"}
_MEASUREMENT_CONTRACT_KEYS = {
    "instrumentation_kind",
    "allocator",
    "allocator_identity_sha256",
}
_ALLOCATOR_KEYS = {
    "schema_version",
    "kind",
    "provider",
    "version",
    "library",
    "configuration",
}
_ALLOCATOR_LIBRARY_KEYS = {"absolute_path", "sha256"}
_BUNDLE_GENERATOR_KEYS = {
    "implementation_id",
    "commit",
    "tree",
    "source_inventory_sha256",
    "build_identity_sha256",
    "dependency_identity_sha256",
    "binary_sha256",
    "stamp_sha256",
}
_INPUT_INVENTORY_KEYS = {
    "schema_version",
    "corpus_sha256",
    "ordered_case_ids_sha256",
    "ordered_entry_ids_sha256",
    "entry_count",
    "files",
    "generator",
}
_INPUT_EVIDENCE_KEYS = {
    "schema_version",
    "identity",
    "input_sha256",
    "reference_sha256",
    "reference_authority",
    "resource_policy",
    "expected_failure",
    "generator",
}
_INPUT_IDENTITY_KEYS = {"corpus_sha256", "case_id", "scope_id", "degree"}
_INPUT_RESOURCE_KEYS = {
    "policy_id",
    "admitted",
    "logical_work",
    "work_limit",
    "workspace_limit_bytes",
}
_INPUT_FAILURE_KEYS = {"stage", "code", "admission"}
_INPUT_INVENTORY_SCHEMA = "nlft-input-bundle-1"
_INPUT_EVIDENCE_SCHEMA = "nlft-input-1"
_MAXIMUM_INVENTORY_BYTES = 16 << 20
_MAXIMUM_SCIENTIFIC_FILE_BYTES = (1 << 64) - 1
_COMMON_WORK_LIMIT = 1 << 33
_COMMON_WORKSPACE_LIMIT = 1 << 30
_RAW_CHANNEL_LIMIT = 1 << 20


class CampaignRunError(RuntimeError):
    """The live environment or requested run disagrees with the manifest."""


@dataclass(frozen=True)
class BoundedCapture:
    prefix: bytes
    observed_bytes: int

    @property
    def truncated(self) -> bool:
        return self.observed_bytes > len(self.prefix)


@dataclass(frozen=True)
class ChildCapture:
    returncode: int
    stdout: BoundedCapture
    stderr: BoundedCapture


def read_bounded_file(
    path: Path, *, limit: int = _RAW_CHANNEL_LIMIT
) -> BoundedCapture:
    """Read one ordinary regular file while retaining only a bounded prefix."""

    if (
        isinstance(limit, bool)
        or not isinstance(limit, int)
        or not 1 <= limit <= _RAW_CHANNEL_LIMIT
    ):
        raise CampaignRunError("captured file limit exceeds the fixed channel cap")

    try:
        with path.open("rb") as source:
            metadata = os.fstat(source.fileno())
            if not stat.S_ISREG(metadata.st_mode) or metadata.st_size < 0:
                raise CampaignRunError(
                    f"captured path is not a regular file: {path}"
                )
            prefix = source.read(limit)
            observed = max(metadata.st_size, len(prefix))
    except CampaignRunError:
        raise
    except OSError as error:
        raise CampaignRunError(f"cannot open captured file {path}: {error}") from error
    return BoundedCapture(prefix, observed)


def read_child_evidence(path: Path) -> tuple[dict[str, Any] | None, str | None]:
    """Read one bounded child document and classify structural failures."""

    try:
        capture = read_bounded_file(path)
    except CampaignRunError as error:
        if isinstance(error.__cause__, FileNotFoundError):
            return None, "rss.child_evidence_missing"
        return None, "rss.child_evidence_malformed"
    if capture.truncated or b"\0" in capture.prefix or not capture.prefix.endswith(b"\n"):
        return None, "rss.child_evidence_malformed"
    try:
        text = capture.prefix.decode("utf-8")
        decoder = json.JSONDecoder(object_pairs_hook=contract._strict_object)
        stripped = text.lstrip()
        value, end = decoder.raw_decode(stripped)
        remainder = stripped[end:].strip()
        if remainder:
            try:
                decoder.raw_decode(remainder)
            except (json.JSONDecodeError, contract.ValidationError):
                return None, "rss.child_evidence_malformed"
            return None, "rss.child_evidence_multiple"
    except (UnicodeDecodeError, json.JSONDecodeError, contract.ValidationError):
        return None, "rss.child_evidence_malformed"
    if not isinstance(value, dict):
        return None, "rss.child_evidence_malformed"
    return value, None


def execute_bounded_child(
    command: list[str],
    *,
    environment: dict[str, str],
    affinity: set[int],
    limit: int = _RAW_CHANNEL_LIMIT,
    popen_factory: Callable[..., Any] = subprocess.Popen,
) -> ChildCapture:
    """Run one child while draining both pipes and retaining bounded prefixes."""

    if (
        not command
        or not affinity
        or isinstance(limit, bool)
        or not isinstance(limit, int)
        or not 1 <= limit <= _RAW_CHANNEL_LIMIT
    ):
        raise CampaignRunError("bounded child launch contract is invalid")

    def apply_affinity() -> None:
        os.sched_setaffinity(0, affinity)

    try:
        process = popen_factory(
            command,
            env=environment,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            bufsize=0,
            preexec_fn=apply_affinity,
        )
    except OSError as error:
        raise CampaignRunError(f"cannot launch RSS child: {error}") from error
    if process.stdout is None or process.stderr is None:
        process.kill()
        process.wait()
        raise CampaignRunError("RSS child pipes are unavailable")

    streams = {process.stdout: [bytearray(), 0], process.stderr: [bytearray(), 0]}
    selector = selectors.DefaultSelector()
    try:
        for stream in streams:
            selector.register(stream, selectors.EVENT_READ)
        while selector.get_map():
            for key, _ in selector.select():
                stream = key.fileobj
                try:
                    block = os.read(stream.fileno(), 64 * 1024)
                except OSError as error:
                    process.kill()
                    process.wait()
                    raise CampaignRunError(f"cannot drain RSS child output: {error}") from error
                if not block:
                    selector.unregister(stream)
                    stream.close()
                    continue
                prefix, observed = streams[stream]
                streams[stream][1] = observed + len(block)
                if len(prefix) < limit:
                    prefix.extend(block[: limit - len(prefix)])
        returncode = process.wait()
    finally:
        selector.close()
    stdout_prefix, stdout_observed = streams[process.stdout]
    stderr_prefix, stderr_observed = streams[process.stderr]
    return ChildCapture(
        returncode=int(returncode),
        stdout=BoundedCapture(bytes(stdout_prefix), int(stdout_observed)),
        stderr=BoundedCapture(bytes(stderr_prefix), int(stderr_observed)),
    )


def inspect_live_host(
    *,
    platform_name: str | None = None,
    command_output: Callable[[list[str], str], str] | None = None,
    text_reader: Callable[[Path], str] | None = None,
    affinity_reader: Callable[[], set[int]] | None = None,
    cpu_count_reader: Callable[[], int | None] | None = None,
    machine_reader: Callable[[], str] | None = None,
    kernel_release_reader: Callable[[], str] | None = None,
) -> dict[str, Any]:
    """Derive a platform-native, allocation-aware host identity."""

    selected_platform = sys.platform if platform_name is None else platform_name

    def output(command: list[str], label: str) -> str:
        if command_output is not None:
            value = command_output(command, label).strip()
        else:
            try:
                value = subprocess.run(
                    command, check=True, capture_output=True, text=True
                ).stdout.strip()
            except (OSError, subprocess.CalledProcessError) as error:
                raise CampaignRunError(f"cannot inspect host {label}: {error}") from error
        if not value:
            raise CampaignRunError(f"host {label} is empty")
        return value

    kernel_release = (
        platform.uname().release
        if kernel_release_reader is None
        else kernel_release_reader()
    )
    if selected_platform == "darwin":
        logical_cores = (
            os.cpu_count() if cpu_count_reader is None else cpu_count_reader()
        )
        if logical_cores is None or logical_cores < 1:
            raise CampaignRunError("host logical core count is unavailable")
        return {
            "cpu_model": output(
                ["/usr/sbin/sysctl", "-n", "machdep.cpu.brand_string"], "CPU model"
            ),
            "cpu_arch": output(
                ["/usr/sbin/sysctl", "-n", "hw.machine"], "architecture"
            ),
            "logical_cores": logical_cores,
            "os_name": "macOS",
            "os_version": output(
                ["/usr/bin/sw_vers", "-productVersion"], "OS version"
            ),
            "kernel_version": kernel_release,
        }
    if selected_platform.startswith("linux"):
        read_text = (
            (lambda path: path.read_text(encoding="utf-8"))
            if text_reader is None
            else text_reader
        )
        try:
            cpuinfo = read_text(Path("/proc/cpuinfo"))
            os_release = read_text(Path("/etc/os-release"))
        except OSError as error:
            raise CampaignRunError(f"cannot inspect Linux host: {error}") from error
        cpu_fields = {
            key.strip(): value.strip()
            for line in cpuinfo.splitlines()
            for key, separator, value in [line.partition(":")]
            if separator and value.strip()
        }
        cpu_model = next(
            (
                cpu_fields[key]
                for key in ("model name", "Hardware", "Processor", "cpu", "model")
                if key in cpu_fields
            ),
            "",
        )
        release_fields: dict[str, str] = {}
        try:
            for line in os_release.splitlines():
                if not line or line.lstrip().startswith("#"):
                    continue
                key, separator, value = line.partition("=")
                if not separator:
                    continue
                parsed = shlex.split(value)
                if len(parsed) != 1:
                    raise ValueError(f"invalid os-release field {key}")
                release_fields[key] = parsed[0]
        except ValueError as error:
            raise CampaignRunError(f"cannot parse Linux os-release: {error}") from error
        affinity = (
            set(os.sched_getaffinity(0))
            if affinity_reader is None
            else set(affinity_reader())
        )
        if not affinity:
            raise CampaignRunError("Linux CPU affinity is empty")
        architecture = platform.machine() if machine_reader is None else machine_reader()
        os_name = release_fields.get("NAME", "")
        os_version = release_fields.get("VERSION_ID", "")
        if not all((cpu_model, architecture, os_name, os_version, kernel_release)):
            raise CampaignRunError("Linux host identity is incomplete")
        return {
            "cpu_model": cpu_model,
            "cpu_arch": architecture,
            "logical_cores": len(affinity),
            "os_name": os_name,
            "os_version": os_version,
            "kernel_version": kernel_release,
        }
    raise CampaignRunError(
        f"campaign host inspection is unsupported on {selected_platform}"
    )


def verify_live_identity(
    expected: dict[str, Any], *, inspector: Callable[[], dict[str, Any]]
) -> dict[str, Any]:
    actual = inspector()
    if actual != expected:
        raise CampaignRunError(
            f"live identity mismatch: expected={expected} actual={actual}"
        )
    return actual


def verify_live_host(
    expected: dict[str, Any],
    inspector: Callable[[], dict[str, Any]] = inspect_live_host,
) -> dict[str, Any]:
    try:
        return verify_live_identity(expected, inspector=inspector)
    except CampaignRunError as error:
        raise CampaignRunError(str(error).replace("live identity", "host identity")) from error


def _ambient_environment_keys(environment: dict[str, str]) -> set[str]:
    return {
        key
        for key in environment
        if key.startswith(_UNDECLARED_RUNTIME_PREFIXES)
        or key in _UNDECLARED_RUNTIME_VARIABLES
        or key in _AMBIENT_BUILD_VARIABLES
        or key in _UNSAFE_LOADER_VARIABLES
        or key.startswith(("LD_", "DYLD_"))
    }


def campaign_environment(
    inherited: dict[str, str],
    executor: dict[str, Any],
    declared: dict[str, Any] | None = None,
) -> dict[str, str]:
    unexpected = _ambient_environment_keys(inherited)
    if unexpected:
        raise CampaignRunError(
            f"inherited campaign environment is not clean: {sorted(unexpected)}"
        )
    try:
        expected = contract.canonical_run_environment(executor)
    except contract.ValidationError as error:
        raise CampaignRunError(str(error)) from error
    if declared is not None and declared != expected:
        raise CampaignRunError("declared campaign environment disagrees with executor")
    # Executables and tools are passed by absolute path. Deliberately do not
    # copy PATH, locale, loader, compiler, allocator, or ambient runtime state.
    return dict(expected["variables"])


def _measurement_tool_version(path: Path) -> bytes:
    try:
        completed = subprocess.run(
            [str(path), "--version"],
            check=False,
            capture_output=True,
            env={"LC_ALL": "C"},
        )
    except OSError as error:
        raise CampaignRunError(f"cannot execute measurement tool: {error}") from error
    if completed.returncode != 0 or completed.stderr:
        raise CampaignRunError("measurement tool version probe failed")
    return bytes(completed.stdout)


def attest_measurement_tool(
    tool: dict[str, Any],
    *,
    version_runner: Callable[[Path], bytes] = _measurement_tool_version,
) -> dict[str, Any]:
    """Re-attest one manifest-declared GNU Time executable and version bytes."""

    path = Path(tool["absolute_path"])
    resolved = Path(tool["resolved_path"])
    if not path.is_absolute() or not resolved.is_absolute():
        raise CampaignRunError("measurement tool paths must be absolute")
    try:
        live_resolved = path.resolve(strict=True)
    except OSError as error:
        raise CampaignRunError(f"cannot inspect measurement tool: {error}") from error
    if (
        not live_resolved.is_file()
        or not os.access(path, os.X_OK)
        or live_resolved != resolved
    ):
        raise CampaignRunError(
            "measurement tool path does not resolve to the declared executable"
        )
    if (
        _sha256_file(live_resolved, "measurement tool binary")
        != tool["binary_sha256"]
    ):
        raise CampaignRunError("measurement tool binary SHA-256 mismatch")
    version_output = version_runner(path)
    if not isinstance(version_output, bytes) or not version_output.endswith(b"\n"):
        raise CampaignRunError("measurement tool version output is malformed")
    if hashlib.sha256(version_output).hexdigest() != tool["version_output_sha256"]:
        raise CampaignRunError("measurement tool version output SHA-256 mismatch")
    try:
        first_line = version_output.decode("utf-8").splitlines()[0]
    except (UnicodeDecodeError, IndexError) as error:
        raise CampaignRunError("measurement tool version output is malformed") from error
    if first_line != tool["version"]:
        raise CampaignRunError("measurement tool version mismatch")
    return tool


def _canonical_cpu_affinity(cpus: set[int]) -> str:
    ordered = sorted(cpus)
    groups: list[str] = []
    start = previous = ordered[0]
    for cpu in ordered[1:]:
        if cpu == previous + 1:
            previous = cpu
            continue
        groups.append(str(start) if start == previous else f"{start}-{previous}")
        start = previous = cpu
    groups.append(str(start) if start == previous else f"{start}-{previous}")
    return "cpu-set:" + ",".join(groups)


def parse_cpu_affinity(value: str) -> set[int]:
    """Parse and require the canonical Linux ``cpu-set:`` representation."""

    try:
        ranges = contract.parse_cpu_affinity_ranges(value)
    except contract.ValidationError as error:
        raise CampaignRunError(str(error)) from error
    cpus = {
        cpu
        for first, last in ranges
        for cpu in range(first, last + 1)
    }
    if value != _canonical_cpu_affinity(cpus):
        raise CampaignRunError("affinity CPU set is not canonical")
    return cpus


def attest_cpu_affinity(
    value: str,
    *,
    affinity_reader: Callable[[], set[int]] | None = None,
) -> set[int]:
    """Require the declared Linux CPU set to fit the live allocation."""

    requested = parse_cpu_affinity(value)
    if affinity_reader is None:
        if not hasattr(os, "sched_getaffinity"):
            raise CampaignRunError("CPU affinity attestation is unavailable")
        affinity_reader = lambda: set(os.sched_getaffinity(0))
    available = affinity_reader()
    if not available or not requested <= available:
        raise CampaignRunError(
            "declared affinity is outside the live process CPU allocation"
        )
    return requested


def _sha256_file(path: Path, label: str) -> str:
    digest = hashlib.sha256()
    try:
        with path.open("rb") as source:
            metadata = os.fstat(source.fileno())
            if (
                not stat.S_ISREG(metadata.st_mode)
                or metadata.st_size <= 0
                or metadata.st_size > _MAXIMUM_SCIENTIFIC_FILE_BYTES
            ):
                raise CampaignRunError(
                    f"{label} must be a non-empty bounded regular file"
                )
            for block in iter(lambda: source.read(1024 * 1024), b""):
                digest.update(block)
    except CampaignRunError:
        raise
    except OSError as error:
        raise CampaignRunError(f"cannot read {label} {path}: {error}") from error
    return digest.hexdigest()


def verify_build_artifacts(
    build: dict[str, Any], *, binary: Path, build_stamp: Path
) -> None:
    if _sha256_file(binary, "binary") != build["binary_sha256"]:
        raise CampaignRunError("binary SHA-256 disagrees with manifest build")
    if _sha256_file(build_stamp, "build stamp") != build["build_stamp_sha256"]:
        raise CampaignRunError("build-stamp SHA-256 disagrees with manifest build")


def attest_measurement_contract(
    value: Any, build: dict[str, Any]
) -> dict[str, Any]:
    """Validate allocator/instrumentation evidence and rehash named libraries."""

    measurement = _exact_object(
        value, _MEASUREMENT_CONTRACT_KEYS, "build stamp.measurement_contract"
    )
    if measurement["instrumentation_kind"] != build["instrumentation_kind"]:
        raise CampaignRunError("build stamp instrumentation kind disagrees with manifest")
    allocator = _exact_object(
        measurement["allocator"], _ALLOCATOR_KEYS, "build stamp allocator"
    )
    if allocator["schema_version"] != "nlft-allocator-1":
        raise CampaignRunError("build stamp allocator schema is unsupported")
    if allocator["kind"] not in {"system", "jemalloc", "tcmalloc", "mimalloc"}:
        raise CampaignRunError("build stamp allocator kind is unsupported")
    for key in ("provider", "version"):
        _nonempty_string(allocator[key], f"build stamp allocator.{key}")
    configuration = allocator["configuration"]
    if not isinstance(configuration, dict):
        raise CampaignRunError("build stamp allocator.configuration must be an object")
    for key, item in configuration.items():
        _nonempty_string(key, "build stamp allocator.configuration key")
        _nonempty_string(item, f"build stamp allocator.configuration.{key}")
    library = allocator["library"]
    if allocator["kind"] == "system":
        if library is not None:
            raise CampaignRunError("system allocator must not name a library")
    else:
        library = _exact_object(
            library, _ALLOCATOR_LIBRARY_KEYS, "build stamp allocator.library"
        )
        library_path = Path(
            _nonempty_string(
                library["absolute_path"], "build stamp allocator.library.absolute_path"
            )
        )
        if not library_path.is_absolute():
            raise CampaignRunError("allocator library path must be absolute")
        try:
            resolved_library = library_path.resolve(strict=True)
        except OSError as error:
            raise CampaignRunError(
                f"cannot inspect allocator library: {error}"
            ) from error
        if not resolved_library.is_file():
            raise CampaignRunError("allocator library path must name a regular file")
        _sha256(library["sha256"], "build stamp allocator.library.sha256")
        if (
            _sha256_file(resolved_library, "allocator library")
            != library["sha256"]
        ):
            raise CampaignRunError("allocator library SHA-256 mismatch")
    identity = contract.canonical_sha256(allocator)
    if (
        measurement["allocator_identity_sha256"] != identity
        or build["allocator_identity_sha256"] != identity
    ):
        raise CampaignRunError("allocator identity SHA-256 disagrees with manifest")
    return measurement


def _exact_object(value: Any, keys: set[str], where: str) -> dict[str, Any]:
    try:
        return contract._exact_keys(value, keys, where)
    except contract.ValidationError as error:
        raise CampaignRunError(str(error)) from error


def _nonempty_string(value: Any, where: str) -> str:
    if not isinstance(value, str) or not value:
        raise CampaignRunError(f"{where} must be a non-empty string")
    return value


def _sha256(value: Any, where: str) -> str:
    text = _nonempty_string(value, where)
    if re.fullmatch(r"[0-9a-f]{64}", text) is None:
        raise CampaignRunError(f"{where} must be a lowercase SHA-256")
    return text


def _integer(value: Any, where: str, minimum: int = 0) -> int:
    if isinstance(value, bool) or not isinstance(value, int) or value < minimum:
        raise CampaignRunError(f"{where} must be an integer >= {minimum}")
    return value


def _build_description_object(value: Any) -> dict[str, Any]:
    description = _exact_object(value, _BUILD_DESCRIPTION_KEYS, "described build")
    for key in ("schema_version", "api_generation", "project_version", "fft_backend"):
        _nonempty_string(description[key], f"described build.{key}")
    _sha256(
        description["build_identity_sha256"],
        "described build.build_identity_sha256",
    )
    _integer(description["cplusplus"], "described build.cplusplus", 202302)
    if description["instrumentation_kind"] not in contract.INSTRUMENTATION_KINDS:
        raise CampaignRunError("described build.instrumentation_kind is unsupported")
    _sha256(
        description["instrumentation_identity_sha256"],
        "described build.instrumentation_identity_sha256",
    )
    _sha256(
        description["allocator_identity_sha256"],
        "described build.allocator_identity_sha256",
    )
    if description["executor_runtime"] not in {"sequenced", "hpx"}:
        raise CampaignRunError("described build.executor_runtime is unsupported")
    hpx_version = description["hpx_version"]
    if hpx_version is not None:
        _nonempty_string(hpx_version, "described build.hpx_version")
    if (description["executor_runtime"] == "hpx") != (hpx_version is not None):
        raise CampaignRunError(
            "described build HPX version disagrees with executor_runtime"
        )
    cutoffs = description["cutoffs"]
    if cutoffs is not None:
        cutoff_record = _exact_object(
            cutoffs, _BUILD_CUTOFF_KEYS, "described build.cutoffs"
        )
        for key in _BUILD_CUTOFF_KEYS:
            _integer(cutoff_record[key], f"described build.cutoffs.{key}", 1)
    return description


def _parse_build_description_json(encoded: str) -> dict[str, Any]:
    try:
        value = json.loads(encoded, object_pairs_hook=contract._strict_object)
    except (json.JSONDecodeError, contract.ValidationError) as error:
        raise CampaignRunError(f"cannot parse described build: {error}") from error
    if not isinstance(value, dict):
        raise CampaignRunError("described build must be a JSON object")
    return value


def parse_build_description(encoded: str) -> dict[str, Any]:
    """Parse one exact native schema-0.4 harness self-description."""

    value = _parse_build_description_json(encoded)
    return _build_description_object(value)


def run_build_description(
    executable: Path, environment: dict[str, str]
) -> dict[str, Any]:
    """Execute the supplied binary's fixed self-description endpoint."""

    try:
        completed = subprocess.run(
            [str(executable), "--describe-build"],
            env=environment,
            capture_output=True,
            text=True,
        )
    except OSError as error:
        raise CampaignRunError(f"cannot execute described build: {error}") from error
    if completed.returncode != 0:
        raise CampaignRunError(
            f"described build exited with status {completed.returncode}"
        )
    # Schema dispatch belongs to attest_build_contract(): native HPX and frozen
    # historical adapters deliberately expose different closed descriptions.
    return _parse_build_description_json(completed.stdout)


def attest_input_generator(
    manifest: dict[str, Any],
    executable: Path,
    build_stamp: Path,
    environment: dict[str, str],
) -> dict[str, str]:
    """Validate the externally pinned generator stamp and its live binary."""

    descriptor = manifest["input_generator"]
    try:
        stamp = generator_contract.load_and_validate_build_stamp(
            build_stamp,
            expected_sha256=descriptor["stamp_sha256"],
            expected_commit=descriptor["commit"],
            expected_tree=descriptor["tree"],
            expected_build_identity_sha256=descriptor["build_identity_sha256"],
            description_runner=lambda path: generator_contract.run_generator_description(
                path, environment=environment
            ),
        )
        identity = generator_contract.generator_identity(
            stamp, stamp_sha256=descriptor["stamp_sha256"]
        )
    except (generator_contract.GeneratorStampError, OSError) as error:
        raise CampaignRunError(f"input generator build stamp is invalid: {error}") from error
    expected = _manifest_generator_identity(manifest)
    stamped_executable = Path(stamp["executable"]["absolute_path"]).resolve()
    if identity != expected or stamped_executable != executable.resolve():
        raise CampaignRunError(
            "input generator stamp disagrees with the manifest or supplied executable"
        )
    return _bundle_generator(identity, "attested input generator")


def _input_case_key(value: str) -> str:
    return hashlib.sha256(value.encode()).hexdigest()


def _input_file(
    root: Path,
    corpus_sha256: str,
    case_id: str,
    scope: str,
    role: str = "input",
) -> Path:
    role_key = hashlib.sha256(scope.encode() + b"\0" + role.encode()).hexdigest()
    return root / corpus_sha256 / _input_case_key(case_id) / f"{role_key}.qnlft"


def _strict_json_file(path: Path, maximum_bytes: int, label: str) -> Any:
    try:
        with path.open("rb") as source:
            if not stat.S_ISREG(os.fstat(source.fileno()).st_mode):
                raise CampaignRunError(f"{label} must be a regular file")
            encoded = source.read(maximum_bytes + 1)
    except CampaignRunError:
        raise
    except OSError as error:
        raise CampaignRunError(f"cannot read {label} {path}: {error}") from error
    if not encoded or len(encoded) > maximum_bytes:
        raise CampaignRunError(f"{label} has an invalid bounded size")
    try:
        value = json.loads(
            encoded.decode("utf-8"), object_pairs_hook=contract._strict_object
        )
    except (UnicodeDecodeError, json.JSONDecodeError, contract.ValidationError) as error:
        raise CampaignRunError(f"cannot parse {label}: {error}") from error
    try:
        canonical = (
            json.dumps(
                value,
                ensure_ascii=False,
                allow_nan=False,
                separators=(",", ":"),
            )
            + "\n"
        ).encode()
    except (TypeError, ValueError) as error:
        raise CampaignRunError(f"cannot canonicalize {label}: {error}") from error
    if encoded != canonical:
        raise CampaignRunError(f"{label} is not exact canonical JSON")
    return value


def _common_policy_id(degree: int) -> str:
    tolerance = 1.0e-12 if degree <= 10_000 else 1.0e-10
    tolerance_bits = struct.unpack(">Q", struct.pack(">d", tolerance))[0]
    return (
        "weiss-v1-independent-stage-caps-tolerance-binary64-"
        f"{tolerance_bits:016x}-max-iterations-10-grid-1048576-"
        "workspace-1073741824-work-8589934592"
    )


def _validate_input_evidence_shape(
    evidence: dict[str, Any], scope: str, degree: int
) -> None:
    resource = evidence["resource_policy"]
    if resource is not None:
        resource = _exact_object(resource, _INPUT_RESOURCE_KEYS, "input resource policy")
        admitted = resource["admitted"]
        work = resource["logical_work"]
        if (
            resource["policy_id"] != _common_policy_id(degree)
            or admitted not in {True, False}
            or not isinstance(admitted, bool)
            or not isinstance(resource["work_limit"], int)
            or resource["work_limit"] != _COMMON_WORK_LIMIT
            or isinstance(resource["work_limit"], bool)
            or not isinstance(resource["workspace_limit_bytes"], int)
            or resource["workspace_limit_bytes"] != _COMMON_WORKSPACE_LIMIT
            or isinstance(resource["workspace_limit_bytes"], bool)
            or (
                admitted
                and (
                    not isinstance(work, int)
                    or isinstance(work, bool)
                    or work <= 0
                    or work > _COMMON_WORK_LIMIT
                )
            )
            or (not admitted and work is not None)
        ):
            raise CampaignRunError("input resource policy is invalid")

    failure = evidence["expected_failure"]
    if failure is not None:
        failure = _exact_object(failure, _INPUT_FAILURE_KEYS, "expected input failure")
        printable = lambda value: isinstance(value, str) and value and all(
            0x21 <= ord(character) <= 0x7E for character in value
        )
        if (
            failure["admission"] is not True
            or not printable(failure["stage"])
            or not printable(failure["code"])
            or scope == "forward_only"
            or resource is None
            or resource["admitted"] is not False
        ):
            raise CampaignRunError("expected input failure evidence is invalid")
    elif scope == "inverse_only":
        if resource is None or resource["admitted"] is not True:
            raise CampaignRunError("successful inverse resource evidence is invalid")
    elif resource is not None:
        raise CampaignRunError("untimed completion resource evidence is invalid")

    paired_reference = (evidence["reference_sha256"] is None) == (
        evidence["reference_authority"] is None
    )
    if not paired_reference:
        raise CampaignRunError("input reference identity is incomplete")
    if scope == "forward_only":
        if evidence["reference_authority"] not in {
            "independent-direct-recurrence-v1",
            "attested-current-api-v1",
        }:
            raise CampaignRunError("forward reference authority is invalid")
    elif evidence["reference_sha256"] is not None:
        raise CampaignRunError("non-forward evidence has a reference")


def _bundle_generator(value: Any, where: str) -> dict[str, str]:
    generator = _exact_object(value, _BUNDLE_GENERATOR_KEYS, where)
    if generator["implementation_id"] != "native-input-generator":
        raise CampaignRunError(f"{where} implementation is unsupported")
    for key in ("commit", "tree"):
        text = _nonempty_string(generator[key], f"{where}.{key}")
        if re.fullmatch(r"[0-9a-f]{40}", text) is None:
            raise CampaignRunError(f"{where}.{key} is not a lowercase Git identity")
    for key in (
        "source_inventory_sha256",
        "build_identity_sha256",
        "dependency_identity_sha256",
        "binary_sha256",
        "stamp_sha256",
    ):
        _sha256(generator[key], f"{where}.{key}")
    return generator


def _manifest_generator_identity(manifest: dict[str, Any]) -> dict[str, str]:
    return _bundle_generator(
        dict(manifest["input_generator"]), "manifest.input_generator"
    )


def attest_input_bundle(
    manifest: dict[str, Any],
    input_root: Path,
    generator: dict[str, str],
) -> None:
    """Validate the declared canonical inventory and every live input hash."""

    corpus_sha256 = manifest["corpus"]["sha256"]
    bundle_root = input_root / corpus_sha256
    inventory_path = bundle_root / "bundle.json"
    inventory = _exact_object(
        _strict_json_file(
            inventory_path, _MAXIMUM_INVENTORY_BYTES, "input inventory"
        ),
        _INPUT_INVENTORY_KEYS,
        "input inventory",
    )
    case_ids = [case["case_id"] for case in manifest["cases"]]
    entry_ids = [
        f"{case['case_id']}|{case['degree']}|{scope}"
        for case in manifest["cases"]
        for scope in contract.SCOPES
    ]
    expected_inventory = {
        "schema_version": _INPUT_INVENTORY_SCHEMA,
        "corpus_sha256": corpus_sha256,
        "ordered_case_ids_sha256": contract.canonical_sha256(case_ids),
        "ordered_entry_ids_sha256": contract.canonical_sha256(entry_ids),
        "entry_count": len(entry_ids),
    }
    if (
        {key: inventory[key] for key in expected_inventory} != expected_inventory
        or _bundle_generator(inventory["generator"], "input inventory.generator")
        != generator
    ):
        raise CampaignRunError("input inventory disagrees with corpus or generator")

    expected_files: list[Path] = []
    for case in manifest["cases"]:
        for scope in contract.SCOPES:
            input_path = _input_file(
                input_root, corpus_sha256, case["case_id"], scope
            )
            evidence_path = input_path.with_suffix(".evidence.json")
            expected_files.extend((input_path, evidence_path))
            evidence = _exact_object(
                _strict_json_file(evidence_path, 64 << 10, "input evidence"),
                _INPUT_EVIDENCE_KEYS,
                "input evidence",
            )
            expected_identity = {
                "corpus_sha256": corpus_sha256,
                "case_id": case["case_id"],
                "scope_id": scope,
                "degree": case["degree"],
            }
            identity = _exact_object(
                evidence["identity"], _INPUT_IDENTITY_KEYS, "input identity"
            )
            if (
                evidence["schema_version"] != _INPUT_EVIDENCE_SCHEMA
                or identity != expected_identity
                or _bundle_generator(evidence["generator"], "input evidence.generator")
                != generator
                or _sha256_file(input_path, "common input")
                != _sha256(evidence["input_sha256"], "common input SHA-256")
            ):
                raise CampaignRunError(
                    f"input evidence disagrees with live bytes for {case['case_id']}:{scope}"
                )
            _validate_input_evidence_shape(evidence, scope, case["degree"])
            if scope == "forward_only":
                reference = _input_file(
                    input_root,
                    corpus_sha256,
                    case["case_id"],
                    scope,
                    "reference",
                )
                expected_files.append(reference)
                if (
                    _sha256_file(reference, "forward reference")
                    != _sha256(
                        evidence["reference_sha256"], "forward reference SHA-256"
                    )
                ):
                    raise CampaignRunError("forward reference evidence is invalid")

    expected_records = [
        {
            "path": path.relative_to(bundle_root).as_posix(),
            "sha256": _sha256_file(path, "inventoried input file"),
        }
        for path in sorted(expected_files, key=str)
    ]
    records = inventory["files"]
    if not isinstance(records, list) or records != expected_records:
        raise CampaignRunError("input inventory file records disagree with live bytes")


def materialize_input_bundle(
    manifest_path: Path,
    manifest: dict[str, Any],
    generator_executable: Path,
    generator_build_stamp: Path,
    environment: dict[str, str],
    *,
    subprocess_runner: Callable[..., Any] = subprocess.run,
) -> tuple[Path, dict[str, str]]:
    """Attest, run, re-attest, and validate the complete input generator."""

    generator = attest_input_generator(
        manifest, generator_executable, generator_build_stamp, environment
    )
    corpus_path = Path(manifest["corpus"]["path"])
    if not corpus_path.is_absolute():
        corpus_path = (manifest_path.parent / corpus_path).resolve()
    input_root = (manifest_path.parent / "inputs").resolve()
    command = [
        str(generator_executable.resolve()),
        f"--corpus={corpus_path}",
        f"--output-root={input_root}",
        f"--corpus-sha256={manifest['corpus']['sha256']}",
        f"--generator-implementation-id={generator['implementation_id']}",
        f"--generator-commit={generator['commit']}",
        f"--generator-tree={generator['tree']}",
        "--generator-source-inventory-sha256="
        + generator["source_inventory_sha256"],
        f"--generator-build-identity-sha256={generator['build_identity_sha256']}",
        "--generator-dependency-identity-sha256="
        + generator["dependency_identity_sha256"],
        f"--generator-binary-sha256={generator['binary_sha256']}",
        f"--generator-build-stamp-sha256={generator['stamp_sha256']}",
    ]
    completed = subprocess_runner(command, env=environment)
    if completed.returncode != 0:
        raise CampaignRunError(
            f"input generator exited with status {completed.returncode}"
        )
    if (
        attest_input_generator(
            manifest, generator_executable, generator_build_stamp, environment
        )
        != generator
    ):
        raise CampaignRunError("input generator changed during materialization")
    attest_input_bundle(manifest, input_root, generator)
    return input_root, generator


def build_identity_sha256(
    manifest: dict[str, Any],
    implementation: dict[str, Any],
    build: dict[str, Any],
) -> str:
    """Bind one compiled harness to worker-independent build semantics."""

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


def expected_build_description(
    manifest: dict[str, Any],
    implementation: dict[str, Any],
    build: dict[str, Any],
) -> dict[str, Any]:
    generation = implementation["project_generation"]
    if re.fullmatch(r"\d+\.\d+", generation) is None:
        raise CampaignRunError(
            "implementation project_generation cannot identify project version"
        )
    api_generation = implementation["api_generation"]
    build_identity = build_identity_sha256(manifest, implementation, build)
    cutoffs = (
        {
            "nlft_coefficients": 2048,
            "weiss_pointwise": 16384,
            "weiss_residual_pairs": 65536,
        }
        if api_generation == "0.4"
        else None
    )
    if implementation["id"] in frozen_adapter.implementation_capabilities():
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
            "project_version": f"{generation}.0",
            "schema_version": manifest["schema_version"],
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
        "project_version": f"{generation}.0",
        "schema_version": manifest["schema_version"],
    }


def _attest_frozen_implementation(implementation: dict[str, Any]) -> None:
    capabilities = frozen_adapter.implementation_capabilities()
    known_commits = {
        frozen_adapter.frozen_identity(implementation_id)["commit"]: implementation_id
        for implementation_id in capabilities
    }
    if implementation["id"] not in capabilities:
        if implementation["git_commit"] in known_commits:
            raise CampaignRunError(
                "known frozen commit is published under an unrecognized implementation ID"
            )
        return
    closed = capabilities[implementation["id"]]
    identity = frozen_adapter.frozen_identity(implementation["id"])
    expected = {
        "scope_contract_ids": closed["scopes"],
        "executor_kinds": closed["executors"],
        "fft_backends": [identity["fft_backend"]],
        "evidence": {
            "correctness": closed["correctness"],
            "resource_policy": closed["resource_policy"],
            "task_policy": closed["task_policy"],
        },
    }
    if (
        implementation["git_commit"] != identity["commit"]
        or implementation["git_dirty"] is not False
        or implementation["api_generation"] != identity["api_generation"]
        or implementation["project_generation"] != identity["api_generation"]
        or implementation["capabilities"] != expected
    ):
        raise CampaignRunError(
            "manifest frozen implementation disagrees with the closed adapter matrix"
        )


def _attest_frozen_toolchain(
    stamp: dict[str, Any], build: dict[str, Any]
) -> None:
    toolchain = stamp["toolchain"]
    provenance = build["provenance"]
    compiler = provenance["compiler"]
    build_provenance = provenance["build"]
    effective_build = stamp["build_contract"]
    vcpkg = build_provenance["vcpkg_provenance"]
    dependency_manifest = Path(toolchain["dependency_manifest_path"])
    dependency_records = vcpkg["dependency_manifest_files"]
    expected_manifest_record = {
        "path": dependency_manifest.name,
        "sha256": toolchain["dependency_manifest_sha256"],
    }
    if (
        toolchain["compiler_id"] != compiler["id"]
        or toolchain["compiler_version"] != compiler["version"]
        or toolchain["compiler_target"] != compiler["target"]
        or toolchain["cxx_executable"] != compiler["cxx_executable"]
        or toolchain["generator"] != build_provenance["cmake_generator"]
        or toolchain["vcpkg_toolchain_file"]
        != build_provenance["vcpkg_toolchain_file"]
        or toolchain["vcpkg_installed_dir"]
        != build_provenance["vcpkg_installed_dir"]
        or toolchain["vcpkg_triplet"]
        != build_provenance["vcpkg_target_triplet"]
        or str(dependency_manifest.parent.resolve())
        != str(Path(build_provenance["dependency_manifest_dir"]).resolve())
        or toolchain["vcpkg_root"] != vcpkg["repository_root"]
        or toolchain["vcpkg_commit"] != vcpkg["git_commit"]
        or vcpkg["git_dirty"] is not False
        or vcpkg["modified_paths"] != []
        or toolchain["vcpkg_toolchain_sha256"] != vcpkg["toolchain_sha256"]
        or dependency_records != [expected_manifest_record]
        or vcpkg["dependency_manifest_bundle_sha256"]
        != contract.canonical_sha256(dependency_records)
        or effective_build["configure_release_flags"]
        != build_provenance["configure_release_flags"]
        or effective_build["release_flags"] != build_provenance["release_flags"]
        or effective_build["interprocedural_optimization"]
        != build_provenance["interprocedural_optimization"]
        or effective_build["shared_libraries"]
        != build_provenance["shared_libraries"]
        or effective_build["compiler_cache"]
        != build_provenance["compiler_cache"]
        or effective_build["dependency_set_sha256"]
        != build_provenance["dependency_set_sha256"]
    ):
        raise CampaignRunError(
            "frozen build stamp toolchain disagrees with manifest provenance"
        )


def attest_build_contract(
    manifest: dict[str, Any],
    implementation: dict[str, Any],
    build: dict[str, Any],
    binary: Path,
    build_stamp: Path,
    environment: dict[str, str],
    *,
    description_runner: Callable[[Path, dict[str, str]], dict[str, Any]] = (
        run_build_description
    ),
) -> None:
    """Bind a hash-attested stamp and live binary description to the manifest."""

    _attest_frozen_implementation(implementation)
    verify_build_artifacts(build, binary=binary, build_stamp=build_stamp)
    try:
        stamp_value = contract._read_json(build_stamp)
    except contract.ValidationError as error:
        raise CampaignRunError(f"cannot parse build stamp: {error}") from error
    expected_description = expected_build_description(
        manifest, implementation, build
    )
    if implementation["id"] in frozen_adapter.implementation_capabilities():
        try:
            stamp = frozen_adapter.validate_build_stamp(
                stamp_value,
                expected_build_id=build["id"],
                expected_implementation_id=implementation["id"],
            )
        except frozen_adapter.FrozenAdapterError as error:
            raise CampaignRunError(f"frozen build stamp is invalid: {error}") from error
        _attest_frozen_toolchain(stamp, build)
        attest_measurement_contract(stamp["measurement_contract"], build)
        if stamp["describe"] != expected_description:
            raise CampaignRunError("build stamp disagrees with manifest or binary")
        try:
            actual_description = frozen_adapter._validate_description(
                description_runner(binary, environment),
                frozen_adapter.frozen_identity(implementation["id"]),
            )
        except frozen_adapter.FrozenAdapterError as error:
            raise CampaignRunError(
                f"described frozen build is invalid: {error}"
            ) from error
        if actual_description != expected_description:
            raise CampaignRunError("described build disagrees with manifest build")
        verify_build_artifacts(build, binary=binary, build_stamp=build_stamp)
        return

    stamp = _exact_object(stamp_value, _BUILD_STAMP_KEYS, "build stamp")
    executable = _exact_object(
        stamp["executable"], _EXECUTABLE_IDENTITY_KEYS, "build stamp.executable"
    )
    expected_stamp = {
        "schema_version": manifest["schema_version"],
        "build_id": build["id"],
        "implementation_id": implementation["id"],
        "implementation_commit": implementation["git_commit"],
        "build_identity_sha256": expected_description["build_identity_sha256"],
        "executable": {
            "absolute_path": str(binary.resolve()),
            "sha256": build["binary_sha256"],
        },
        "describe": expected_description,
        "measurement_contract": stamp["measurement_contract"],
    }
    _nonempty_string(executable["absolute_path"], "build stamp executable path")
    _sha256(executable["sha256"], "build stamp executable SHA-256")
    _build_description_object(stamp["describe"])
    attest_measurement_contract(stamp["measurement_contract"], build)
    if stamp != expected_stamp:
        raise CampaignRunError("build stamp disagrees with manifest or binary")
    actual_description = _build_description_object(
        description_runner(binary, environment)
    )
    if actual_description != expected_description:
        raise CampaignRunError("described build disagrees with manifest build")
    verify_build_artifacts(build, binary=binary, build_stamp=build_stamp)


def _git_output(repository: Path, arguments: list[str], *, binary: bool = False) -> Any:
    try:
        completed = subprocess.run(
            ["git", *arguments],
            cwd=repository,
            check=True,
            capture_output=True,
            text=not binary,
        )
    except (OSError, subprocess.CalledProcessError) as error:
        raise CampaignRunError(f"cannot inspect vcpkg repository: {error}") from error
    return completed.stdout if binary else completed.stdout.strip()


def _relative_file_records(
    root: Path, relative_paths: list[str]
) -> list[dict[str, str]]:
    records = []
    for relative in sorted(relative_paths):
        path = root / relative
        if (
            Path(relative).is_absolute()
            or ".." in Path(relative).parts
            or not path.is_file()
        ):
            raise CampaignRunError(f"vcpkg identity file is invalid: {relative}")
        records.append({"path": relative, "sha256": _sha256_file(path, "vcpkg file")})
    return records


def _relative_bundle_sha256(root: Path, records: list[dict[str, str]]) -> str:
    digest = hashlib.sha256()
    for record in records:
        path = root / record["path"]
        digest.update(record["path"].encode())
        digest.update(b"\0")
        digest.update(path.read_bytes())
    return digest.hexdigest()


def inspect_vcpkg_provenance(build: dict[str, Any]) -> dict[str, Any]:
    """Recompute the configured vcpkg repository and manifest identities."""

    toolchain = Path(build["vcpkg_toolchain_file"]).resolve()
    manifest_root = Path(build["dependency_manifest_dir"]).resolve()
    repository = Path(
        _git_output(toolchain.parent, ["rev-parse", "--show-toplevel"])
    ).resolve()
    if toolchain != repository / "scripts" / "buildsystems" / "vcpkg.cmake":
        raise CampaignRunError("vcpkg toolchain path does not identify repository root")
    commit = _git_output(repository, ["rev-parse", "HEAD"])
    status_bytes = _git_output(
        repository,
        ["status", "--porcelain=v1", "--untracked-files=all"],
        binary=True,
    )
    try:
        status_lines = status_bytes.decode().splitlines()
    except UnicodeDecodeError as error:
        raise CampaignRunError("vcpkg status is not UTF-8") from error
    if untracked := [line[3:] for line in status_lines if line.startswith("?? ")]:
        raise CampaignRunError(f"untracked vcpkg paths are unsupported: {untracked}")
    modified_paths = []
    for line in status_lines:
        if len(line) < 4 or " -> " in line[3:]:
            raise CampaignRunError("vcpkg status record is malformed")
        modified_paths.append(line[3:])
    modified_paths.sort()
    diff = _git_output(repository, ["diff", "--binary", "HEAD"], binary=True)
    if bool(modified_paths) != bool(diff):
        raise CampaignRunError("vcpkg dirty status and diff disagree")
    triplet_name = f"{build['vcpkg_target_triplet']}.cmake"
    candidates = [
        f"triplets/{triplet_name}",
        f"triplets/community/{triplet_name}",
    ]
    triplets = [relative for relative in candidates if (repository / relative).is_file()]
    if len(triplets) != 1:
        raise CampaignRunError("vcpkg target triplet must resolve to exactly one file")
    platform_toolchain = (
        "scripts/toolchains/osx.cmake"
        if sys.platform == "darwin"
        else "scripts/toolchains/linux.cmake"
        if sys.platform.startswith("linux")
        else None
    )
    if platform_toolchain is None:
        raise CampaignRunError(f"vcpkg platform is unsupported on {sys.platform}")
    platform_records = _relative_file_records(repository, [platform_toolchain])
    triplet_records = _relative_file_records(repository, triplets)
    manifest_names = [
        name
        for name in ("vcpkg.json", "vcpkg-configuration.json")
        if (manifest_root / name).is_file()
    ]
    if "vcpkg.json" not in manifest_names:
        raise CampaignRunError("dependency manifest bundle misses vcpkg.json")
    manifest_records = _relative_file_records(manifest_root, manifest_names)
    return {
        "repository_root": str(repository),
        "git_commit": commit,
        "git_dirty": bool(modified_paths),
        "git_diff_sha256": hashlib.sha256(diff).hexdigest() if diff else None,
        "modified_paths": modified_paths,
        "toolchain_sha256": _sha256_file(toolchain, "vcpkg toolchain"),
        "platform_toolchain_files": platform_records,
        "triplet_files": triplet_records,
        "triplet_bundle_sha256": _relative_bundle_sha256(repository, triplet_records),
        "overlay_ports": [],
        "overlay_triplets": [],
        "dependency_manifest_files": manifest_records,
        "dependency_manifest_bundle_sha256": contract.canonical_sha256(
            manifest_records
        ),
    }


def inspect_compiler_provenance(expected: dict[str, Any]) -> dict[str, Any]:
    identities = []
    for key in ("c_executable", "cxx_executable"):
        executable = Path(expected[key])
        try:
            version_line = subprocess.run(
                [str(executable), "--version"],
                check=True,
                capture_output=True,
                text=True,
            ).stdout.splitlines()[0]
            target = subprocess.run(
                [str(executable), "-dumpmachine"],
                check=True,
                capture_output=True,
                text=True,
            ).stdout.strip()
        except (OSError, subprocess.CalledProcessError, IndexError) as error:
            raise CampaignRunError(f"cannot inspect compiler identity: {error}") from error
        lowered = version_line.lower()
        compiler_id = (
            "AppleClang"
            if "apple clang" in lowered
            else "Clang"
            if "clang" in lowered
            else "GNU"
            if "gcc" in lowered or "g++" in lowered
            else ""
        )
        match = re.search(r"(?:version\s+|\)\s+)(\d+\.\d+(?:\.\d+)?)", version_line)
        if not compiler_id or match is None or not target:
            raise CampaignRunError(f"unrecognized compiler identity: {version_line}")
        identities.append((compiler_id, match.group(1), target))
    expected_identity = (expected["id"], expected["version"], expected["target"])
    if any(identity != expected_identity for identity in identities):
        raise CampaignRunError("compiler identity mismatch")
    return expected.copy()


def inspect_runtime_provenance(expected: dict[str, Any]) -> dict[str, Any]:
    runtime = Path(expected["absolute_path"])
    if not runtime.is_absolute() or not runtime.is_file():
        raise CampaignRunError(f"task runtime is missing: {runtime}")
    actual = expected.copy()
    actual["absolute_path"] = str(runtime.resolve())
    actual["sha256"] = _sha256_file(runtime.resolve(), "task runtime")
    return actual


def attest_live_build(
    build: dict[str, Any],
    binary: Path,
    build_stamp: Path,
    *,
    host_inspector: Callable[[], dict[str, Any]] = inspect_live_host,
    compiler_inspector: Callable[[dict[str, Any]], dict[str, Any]] = (
        inspect_compiler_provenance
    ),
    vcpkg_inspector: Callable[[dict[str, Any]], dict[str, Any]] | None = None,
    runtime_inspector: Callable[[dict[str, Any]], dict[str, Any]] = (
        inspect_runtime_provenance
    ),
) -> None:
    """Re-attest mutable host/toolchain/runtime inputs and supplied artifacts."""

    verify_build_artifacts(build, binary=binary, build_stamp=build_stamp)
    provenance = build["provenance"]
    verify_live_host(provenance["host"], host_inspector)
    verify_live_identity(
        provenance["compiler"],
        inspector=lambda: compiler_inspector(provenance["compiler"]),
    )
    build_provenance = provenance["build"]
    expected_vcpkg = build_provenance["vcpkg_provenance"]
    verify_live_identity(
        expected_vcpkg,
        inspector=lambda: (
            inspect_vcpkg_provenance(build_provenance)
            if vcpkg_inspector is None
            else vcpkg_inspector(expected_vcpkg)
        ),
    )
    runtime = provenance["runtime"]
    if runtime is not None:
        verify_live_identity(runtime, inspector=lambda: runtime_inspector(runtime))


def load_validated_manifest(path: str | Path) -> dict[str, Any]:
    manifest_path = Path(path)
    try:
        return contract._validate_manifest(contract._read_json(manifest_path), manifest_path)
    except contract.ValidationError as error:
        raise CampaignRunError(str(error)) from error


def _indexed_manifest(
    manifest: dict[str, Any],
) -> tuple[dict[str, Any], dict[str, Any], dict[str, Any]]:
    implementations = {item["id"]: item for item in manifest["implementations"]}
    builds = {item["id"]: item for item in manifest["builds"]}
    runs = {item["id"]: item for item in manifest["runs"]}
    return implementations, builds, runs


def _harness_command(
    *,
    harness: Path,
    manifest_path: Path,
    manifest: dict[str, Any],
    implementation: dict[str, Any],
    build: dict[str, Any],
    run: dict[str, Any],
    case: dict[str, Any],
    scope: str,
    output: Path = Path("/dev/null"),
    dry_run: bool = True,
) -> list[str]:
    corpus_path = Path(manifest["corpus"]["path"])
    if not corpus_path.is_absolute():
        corpus_path = (manifest_path.parent / corpus_path).resolve()
    executor = run["executor"]
    command = [
        str(harness),
        f"--corpus={corpus_path}",
        f"--input-root={(manifest_path.parent / 'inputs').resolve()}",
        f"--corpus-record-path={manifest['corpus']['path']}",
        f"--corpus-sha256={manifest['corpus']['sha256']}",
        f"--case-id={case['case_id']}",
        f"--scope={scope}",
        f"--run-id={run['id']}",
        f"--implementation-id={implementation['id']}",
        f"--build-id={build['id']}",
        f"--implementation-commit={implementation['git_commit']}",
        f"--binary-sha256={build['binary_sha256']}",
        f"--build-stamp-sha256={build['build_stamp_sha256']}",
        "--provenance-sha256="
        + contract.canonical_sha256(
            {"implementation": implementation, "build": build, "run": run}
        ),
        f"--executor-kind={executor['kind']}",
        f"--effective-workers={executor['effective_workers']}",
        "--measurement-kind=timing",
        f"--warmup-count={manifest['warmup_count']}",
        f"--sample-count={manifest['sample_count']}",
        "--mode=canonical",
        f"--output={output}",
    ]
    for name in ("requested_workers", "scheduler", "pool"):
        value = executor[name]
        if value is not None:
            command.append(f"--{name.replace('_', '-')}={value}")
    if dry_run:
        command.append("--dry-run")
    return command


def _rss_harness_command(
    *,
    harness: Path,
    manifest_path: Path,
    manifest: dict[str, Any],
    implementation: dict[str, Any],
    build: dict[str, Any],
    run: dict[str, Any],
    case: dict[str, Any],
    scope: str,
    role: str,
    tool: dict[str, Any],
    report: str = "{time-report}",
    child_evidence: str = "{child-evidence}",
    inventory_sha256: str = "{input-inventory-sha256}",
) -> list[str]:
    """Create one wrapper command for one fresh RSS child observation."""

    if role not in {"control", "case"}:
        raise CampaignRunError(f"unsupported RSS observation role: {role}")
    corpus_path = Path(manifest["corpus"]["path"])
    if not corpus_path.is_absolute():
        corpus_path = (manifest_path.parent / corpus_path).resolve()
    executor = run["executor"]
    generator = manifest["input_generator"]
    child = [
        str(harness),
        f"--corpus={corpus_path}",
        f"--input-root={(manifest_path.parent / 'inputs').resolve()}",
        f"--corpus-record-path={manifest['corpus']['path']}",
        f"--corpus-sha256={manifest['corpus']['sha256']}",
        f"--case-id={case['case_id']}",
        f"--scope={scope}",
        f"--run-id={run['id']}",
        f"--implementation-id={implementation['id']}",
        f"--build-id={build['id']}",
        f"--implementation-commit={implementation['git_commit']}",
        f"--binary-sha256={build['binary_sha256']}",
        f"--build-stamp-sha256={build['build_stamp_sha256']}",
        "--provenance-sha256="
        + contract.canonical_sha256(
            {"implementation": implementation, "build": build, "run": run}
        ),
        f"--executor-kind={executor['kind']}",
        f"--effective-workers={executor['effective_workers']}",
        "--measurement-kind=rss",
        f"--observation-role={role}",
        f"--child-evidence-output={child_evidence}",
        f"--environment-sha256={run['environment']['sha256']}",
        "--mode=canonical",
        "--input-generator-implementation-id=" + generator["implementation_id"],
        "--input-generator-commit=" + generator["commit"],
        "--input-generator-tree=" + generator["tree"],
        "--input-generator-source-inventory-sha256="
        + generator["source_inventory_sha256"],
        "--input-generator-build-identity-sha256="
        + generator["build_identity_sha256"],
        "--input-generator-dependency-identity-sha256="
        + generator["dependency_identity_sha256"],
        "--input-generator-binary-sha256=" + generator["binary_sha256"],
        "--input-generator-build-stamp-sha256=" + generator["stamp_sha256"],
        f"--input-inventory-sha256={inventory_sha256}",
    ]
    for name in ("requested_workers", "scheduler", "pool"):
        value = executor[name]
        if value is not None:
            child.append(f"--{name.replace('_', '-')}={value}")
    invocation = [report if item == "{report}" else item for item in tool["invocation"]]
    return [tool["resolved_path"], *invocation, *child]


def rss_dry_run_plan(
    manifest_path: str | Path,
    harnesses: dict[str, Path],
    *,
    plan_id: str | None = None,
) -> list[list[str]]:
    """Return explicit alternating fresh-process RSS leaves without executing."""

    path = Path(manifest_path)
    harnesses = {
        build_id: Path(harness).absolute()
        for build_id, harness in harnesses.items()
    }
    manifest = load_validated_manifest(path)
    implementations, builds, runs = _indexed_manifest(manifest)
    plans = {item["id"]: item for item in manifest["rss_plans"]}
    if plan_id is not None and plan_id not in plans:
        raise CampaignRunError(f"unknown RSS plan: {plan_id}")
    selected = [
        plan for plan in manifest["rss_plans"] if plan_id is None or plan["id"] == plan_id
    ]
    if not selected:
        raise CampaignRunError("manifest has no selected RSS plan")
    expected_builds = {runs[plan["run_id"]]["build_id"] for plan in selected}
    supplied_builds = set(harnesses)
    if missing := expected_builds - supplied_builds:
        raise CampaignRunError(f"missing harness mapping for builds: {sorted(missing)}")
    if unknown := supplied_builds - expected_builds:
        raise CampaignRunError(f"harness mapping names unknown build IDs: {sorted(unknown)}")
    tools = {item["id"]: item for item in manifest["measurement_tools"]}
    cases = {item["case_id"]: item for item in manifest["cases"]}
    commands: list[list[str]] = []
    for plan in selected:
        run = runs[plan["run_id"]]
        build = builds[run["build_id"]]
        implementation = implementations[build["implementation_id"]]
        case = cases[plan["case_id"]]
        tool = tools[plan["measurement_tool_id"]]
        for pair_index in range(plan["pair_count"]):
            roles = ("control", "case") if pair_index % 2 == 0 else ("case", "control")
            commands.extend(
                _rss_harness_command(
                    harness=harnesses[build["id"]],
                    manifest_path=path,
                    manifest=manifest,
                    implementation=implementation,
                    build=build,
                    run=run,
                    case=case,
                    scope=plan["scope_contract_id"],
                    role=role,
                    tool=tool,
                )
                for role in roles
            )
    return commands


def dry_run_plan(
    manifest_path: str | Path,
    harnesses: dict[str, Path],
    *,
    run_id: str | None = None,
    case_id: str | None = None,
    scope: str | None = None,
) -> list[list[str]]:
    path = Path(manifest_path)
    manifest = load_validated_manifest(path)
    implementations, builds, runs = _indexed_manifest(manifest)
    expected_builds = {
        run["build_id"] for run in manifest["runs"] if "timing" in run["record_kinds"]
    }
    supplied_builds = set(harnesses)
    if missing := expected_builds - supplied_builds:
        raise CampaignRunError(f"missing harness mapping for builds: {sorted(missing)}")
    if unknown := supplied_builds - expected_builds:
        raise CampaignRunError(f"harness mapping names unknown build IDs: {sorted(unknown)}")
    if run_id is not None and run_id not in runs:
        raise CampaignRunError(f"unknown run id: {run_id}")
    cases = {item["case_id"]: item for item in manifest["cases"]}
    if case_id is not None and case_id not in cases:
        raise CampaignRunError(f"unknown case id: {case_id}")
    if scope is not None and scope not in contract.SCOPES:
        raise CampaignRunError(f"unknown scope contract: {scope}")

    commands = []
    for run in manifest["runs"]:
        if "timing" not in run["record_kinds"]:
            continue
        if run_id is not None and run["id"] != run_id:
            continue
        build = builds[run["build_id"]]
        implementation = implementations[build["implementation_id"]]
        for case in manifest["cases"]:
            if case_id is not None and case["case_id"] != case_id:
                continue
            for selected_scope in implementation["capabilities"][
                "scope_contract_ids"
            ]:
                if scope is not None and selected_scope != scope:
                    continue
                commands.append(
                    _harness_command(
                        harness=harnesses[build["id"]],
                        manifest_path=path,
                        manifest=manifest,
                        implementation=implementation,
                        build=build,
                        run=run,
                        case=case,
                        scope=selected_scope,
                    )
                )
    if not commands:
        raise CampaignRunError("selected run/case/scope has no supported measurement")
    return commands


def _command_option(command: list[str], name: str) -> str:
    prefix = f"--{name}="
    matches = [argument[len(prefix) :] for argument in command if argument.startswith(prefix)]
    if len(matches) != 1:
        raise CampaignRunError(f"internal harness command lacks one {prefix}")
    return matches[0]


def _existing_result_keys(
    manifest_path: Path, output: Path
) -> tuple[set[tuple[str, str, str]], contract.Campaign | None]:
    if not output.exists():
        return set(), None
    try:
        campaign = contract.load_campaign(manifest_path, output, allow_partial=True)
    except contract.ValidationError as error:
        raise CampaignRunError(f"existing output is invalid: {error}") from error
    return {
        (row["run_id"], row["case_id"], row["scope_contract_id"])
        for row in campaign.rows
    }, campaign


def _validate_delta(
    manifest_path: Path,
    delta: Path,
    expected_key: tuple[str, str, str],
) -> None:
    try:
        campaign = contract.load_campaign(manifest_path, delta, allow_partial=True)
    except contract.ValidationError as error:
        raise CampaignRunError(f"harness result delta is invalid: {error}") from error
    keys = {
        (row["run_id"], row["case_id"], row["scope_contract_id"])
        for row in campaign.rows
    }
    if keys != {expected_key}:
        raise CampaignRunError(
            f"harness delta does not contain expected measurement {expected_key}"
        )


def _publish_delta(
    manifest_path: Path,
    output: Path,
    delta: Path,
    expected_key: tuple[str, str, str],
    before_publish: Callable[[], None],
) -> None:
    output.parent.mkdir(parents=True, exist_ok=True)
    observed, _ = _existing_result_keys(manifest_path, output)
    if expected_key in observed:
        raise CampaignRunError(
            f"refusing to overwrite existing measurement {expected_key}"
        )

    def append_regular(source_path: Path, destination: Any) -> None:
        try:
            with source_path.open("rb") as source:
                if not stat.S_ISREG(os.fstat(source.fileno()).st_mode):
                    raise CampaignRunError(
                        f"campaign input is not a regular file: {source_path}"
                    )
                for block in iter(lambda: source.read(1024 * 1024), b""):
                    destination.write(block)
        except CampaignRunError:
            raise
        except OSError as error:
            raise CampaignRunError(
                f"cannot read campaign input {source_path}: {error}"
            ) from error

    if output.exists():
        try:
            with output.open("rb") as existing:
                if not stat.S_ISREG(os.fstat(existing.fileno()).st_mode):
                    raise CampaignRunError("existing output is not a regular file")
                existing.seek(0, os.SEEK_END)
                if existing.tell() > 0:
                    existing.seek(-1, os.SEEK_END)
                    if existing.read(1) != b"\n":
                        raise CampaignRunError(
                            "existing output lacks a final newline"
                        )
        except CampaignRunError:
            raise
        except OSError as error:
            raise CampaignRunError(
                f"cannot inspect existing output: {error}"
            ) from error

    stage_name: str | None = None
    try:
        with tempfile.NamedTemporaryFile(
            mode="wb",
            dir=output.parent,
            prefix=f".{output.name}.stage.",
            suffix=".jsonl",
            delete=False,
        ) as stage:
            stage_name = stage.name
            if output.exists():
                append_regular(output, stage)
            append_regular(delta, stage)
            stage.flush()
            os.fsync(stage.fileno())
        stage_path = Path(stage_name)
        contract.load_campaign(manifest_path, stage_path, allow_partial=True)
        before_publish()
        os.replace(stage_path, output)
        stage_name = None
    except contract.ValidationError as error:
        raise CampaignRunError(f"merged output is invalid: {error}") from error
    finally:
        if stage_name is not None:
            Path(stage_name).unlink(missing_ok=True)


def run_campaign(
    manifest_path: str | Path,
    harnesses: dict[str, Path],
    build_stamps: dict[str, Path],
    output: str | Path,
    *,
    input_generator: Path | None = None,
    input_generator_stamp: Path | None = None,
    run_id: str | None = None,
    case_id: str | None = None,
    scope: str | None = None,
    inherited_environment: dict[str, str] | None = None,
    attestor: Callable[[dict[str, Any], Path, Path], None] = attest_live_build,
    description_runner: Callable[[Path, dict[str, str]], dict[str, Any]] = (
        run_build_description
    ),
    subprocess_runner: Callable[..., Any] = subprocess.run,
    input_preparer: Callable[
        [Path, dict[str, Any], Path, Path, dict[str, str]],
        tuple[Path, dict[str, str]],
    ] = materialize_input_bundle,
    input_generator_attestor: Callable[
        [dict[str, Any], Path, Path, dict[str, str]], dict[str, str]
    ] = attest_input_generator,
    input_bundle_attestor: Callable[
        [dict[str, Any], Path, dict[str, str]], None
    ] = attest_input_bundle,
) -> int:
    """Execute missing attested leaves and atomically resume one timing JSONL."""

    path = Path(manifest_path)
    destination = Path(output)
    manifest = load_validated_manifest(path)
    if input_generator is None or input_generator_stamp is None:
        raise CampaignRunError(
            "attested --input-generator and --input-generator-stamp are required"
        )
    implementations = {
        item["id"]: item for item in manifest["implementations"]
    }
    builds = {item["id"]: item for item in manifest["builds"]}
    runs = {item["id"]: item for item in manifest["runs"]}
    timing_builds = {
        run["build_id"] for run in manifest["runs"] if "timing" in run["record_kinds"]
    }
    if set(build_stamps) != timing_builds:
        missing = sorted(timing_builds - set(build_stamps))
        unknown = sorted(set(build_stamps) - timing_builds)
        raise CampaignRunError(
            f"build-stamp mapping differs from builds: missing={missing} unknown={unknown}"
        )
    commands = dry_run_plan(
        path,
        harnesses,
        run_id=run_id,
        case_id=case_id,
        scope=scope,
    )
    observed, existing_campaign = _existing_result_keys(path, destination)

    inherited = (
        dict(os.environ) if inherited_environment is None else inherited_environment
    )
    generator_environment = campaign_environment(
        inherited,
        {
            "kind": "sequenced",
            "requested_workers": None,
            "effective_workers": 1,
            "scheduler": None,
            "pool": None,
        },
    )
    # Input construction is setup evidence. Pin it to one worker independently
    # of every measured executor and keep it outside all timed subprocesses.
    pending = [
        command
        for command in commands
        if (
            _command_option(command, "run-id"),
            _command_option(command, "case-id"),
            _command_option(command, "scope"),
        )
        not in observed
    ]
    if pending:
        input_root, input_generator_identity = input_preparer(
            path,
            manifest,
            input_generator,
            input_generator_stamp,
            generator_environment,
        )
    else:
        input_root = (path.parent / "inputs").resolve()
        input_generator_identity = input_generator_attestor(
            manifest,
            input_generator,
            input_generator_stamp,
            generator_environment,
        )
        input_bundle_attestor(manifest, input_root, input_generator_identity)
    inventory_path = input_root / manifest["corpus"]["sha256"] / "bundle.json"
    inventory_sha256 = _sha256_file(inventory_path, "input inventory")

    def reattest_inputs() -> None:
        if (
            input_generator_attestor(
                manifest,
                input_generator,
                input_generator_stamp,
                generator_environment,
            )
            != input_generator_identity
        ):
            raise CampaignRunError("input generator identity changed")
        input_bundle_attestor(manifest, input_root, input_generator_identity)
        if _sha256_file(inventory_path, "input inventory") != inventory_sha256:
            raise CampaignRunError("input inventory changed after attestation")

    def environment_for(run: dict[str, Any]) -> dict[str, str]:
        return campaign_environment(
            inherited,
            run["executor"],
            run["environment"],
        )

    def reattest(build: dict[str, Any], run: dict[str, Any]) -> None:
        binary = harnesses[build["id"]]
        stamp = build_stamps[build["id"]]
        environment = environment_for(run)
        attestor(build, binary, stamp)
        attest_build_contract(
            manifest,
            implementations[build["implementation_id"]],
            build,
            binary,
            stamp,
            environment,
            description_runner=description_runner,
        )

    if existing_campaign is not None:
        reattest_inputs()
        existing_runs = {row["run_id"] for row in existing_campaign.rows}
        for existing_run_id in sorted(existing_runs):
            existing_run = runs[existing_run_id]
            reattest(builds[existing_run["build_id"]], existing_run)

    for dry_command in commands:
        key = (
            _command_option(dry_command, "run-id"),
            _command_option(dry_command, "case-id"),
            _command_option(dry_command, "scope"),
        )
        if key in observed:
            continue
        build_id = _command_option(dry_command, "build-id")
        build = builds[build_id]
        binary = harnesses[build_id]
        stamp = build_stamps[build_id]
        run = runs[key[0]]
        environment = environment_for(run)
        reattest(build, run)
        destination.parent.mkdir(parents=True, exist_ok=True)
        delta_name: str | None = None
        try:
            with tempfile.NamedTemporaryFile(
                mode="wb",
                dir=destination.parent,
                prefix=f".{destination.name}.delta.",
                suffix=".jsonl",
                delete=False,
            ) as delta_file:
                delta_name = delta_file.name
            delta = Path(delta_name)
            command = [
                argument
                for argument in dry_command
                if argument != "--dry-run" and not argument.startswith("--output=")
            ]
            command = [
                f"--input-root={input_root}"
                if argument.startswith("--input-root=")
                else argument
                for argument in command
            ]
            command.extend(
                [
                    "--input-generator-implementation-id="
                    + input_generator_identity["implementation_id"],
                    "--input-generator-commit="
                    + input_generator_identity["commit"],
                    "--input-generator-tree="
                    + input_generator_identity["tree"],
                    "--input-generator-source-inventory-sha256="
                    + input_generator_identity["source_inventory_sha256"],
                    "--input-generator-build-identity-sha256="
                    + input_generator_identity["build_identity_sha256"],
                    "--input-generator-dependency-identity-sha256="
                    + input_generator_identity["dependency_identity_sha256"],
                    "--input-generator-binary-sha256="
                    + input_generator_identity["binary_sha256"],
                    "--input-generator-build-stamp-sha256="
                    + input_generator_identity["stamp_sha256"],
                    f"--input-inventory-sha256={inventory_sha256}",
                ]
            )
            command.append(f"--output={delta}")
            completed = subprocess_runner(command, env=environment)
            if completed.returncode != 0:
                return int(completed.returncode)
            _validate_delta(path, delta, key)
            _publish_delta(
                path,
                destination,
                delta,
                key,
                before_publish=lambda: (reattest(build, run), reattest_inputs()),
            )
            observed.add(key)
        finally:
            if delta_name is not None:
                Path(delta_name).unlink(missing_ok=True)
    return 0


def _input_leaf_sha256(
    manifest: dict[str, Any], input_root: Path, case: dict[str, Any], scope: str
) -> str:
    evidence_path = _input_file(
        input_root,
        manifest["corpus"]["sha256"],
        case["case_id"],
        scope,
    ).with_suffix(".evidence.json")
    evidence = _exact_object(
        _strict_json_file(evidence_path, 64 << 10, "input evidence"),
        _INPUT_EVIDENCE_KEYS,
        "input evidence",
    )
    return _sha256(evidence["input_sha256"], "timed input SHA-256")


def _utc_timestamp() -> str:
    return datetime.now(UTC).replace(microsecond=0).strftime("%Y-%m-%dT%H:%M:%SZ")


def _sidecar_directory(path: Path, label: str) -> Path:
    if not path.is_dir():
        raise CampaignRunError(f"{label} directory must be a directory")
    return path.absolute()


def _optional_capture(path: Path) -> BoundedCapture:
    try:
        return read_bounded_file(path)
    except CampaignRunError as error:
        if isinstance(error.__cause__, FileNotFoundError):
            return BoundedCapture(b"", 0)
        raise


def _channel_record(capture: BoundedCapture) -> dict[str, Any]:
    return sidecars.capture_channel(capture.prefix, capture.observed_bytes)


def _selected_rss_plans(
    manifest: dict[str, Any], plan_id: str | None
) -> list[dict[str, Any]]:
    plans = {plan["id"]: plan for plan in manifest["rss_plans"]}
    if plan_id is not None and plan_id not in plans:
        raise CampaignRunError(f"unknown RSS plan: {plan_id}")
    selected = [
        plan
        for plan in manifest["rss_plans"]
        if plan_id is None or plan["id"] == plan_id
    ]
    if not selected:
        raise CampaignRunError("manifest has no selected RSS plan")
    return selected


def run_rss_campaign(
    manifest_path: str | Path,
    harnesses: dict[str, Path],
    build_stamps: dict[str, Path],
    output_directory: str | Path,
    *,
    input_generator: Path | None = None,
    input_generator_stamp: Path | None = None,
    plan_id: str | None = None,
    inherited_environment: dict[str, str] | None = None,
    attestor: Callable[[dict[str, Any], Path, Path], None] = attest_live_build,
    description_runner: Callable[[Path, dict[str, str]], dict[str, Any]] = (
        run_build_description
    ),
    measurement_tool_attestor: Callable[[dict[str, Any]], dict[str, Any]] = (
        attest_measurement_tool
    ),
    affinity_reader: Callable[[], set[int]] | None = None,
    child_runner: Callable[..., ChildCapture] = execute_bounded_child,
    input_preparer: Callable[
        [Path, dict[str, Any], Path, Path, dict[str, str]],
        tuple[Path, dict[str, str]],
    ] = materialize_input_bundle,
    input_generator_attestor: Callable[
        [dict[str, Any], Path, Path, dict[str, str]], dict[str, str]
    ] = attest_input_generator,
    input_bundle_attestor: Callable[
        [dict[str, Any], Path, dict[str, str]], None
    ] = attest_input_bundle,
    input_leaf_loader: Callable[
        [dict[str, Any], Path, dict[str, Any], str], str
    ] = _input_leaf_sha256,
    timestamp: Callable[[], str] = _utc_timestamp,
) -> int:
    """Run and deterministically resume fresh-process RSS observations."""

    path = Path(manifest_path)
    harnesses = {
        build_id: Path(harness).absolute()
        for build_id, harness in harnesses.items()
    }
    build_stamps = {
        build_id: Path(stamp).absolute()
        for build_id, stamp in build_stamps.items()
    }
    manifest = load_validated_manifest(path)
    destination = _sidecar_directory(Path(output_directory), "RSS sidecar")
    if input_generator is None or input_generator_stamp is None:
        raise CampaignRunError(
            "attested --input-generator and --input-generator-stamp are required"
        )
    selected = _selected_rss_plans(manifest, plan_id)
    implementations, builds, runs = _indexed_manifest(manifest)
    cases = {case["case_id"]: case for case in manifest["cases"]}
    tools = {tool["id"]: tool for tool in manifest["measurement_tools"]}
    selected_build_ids = {runs[plan["run_id"]]["build_id"] for plan in selected}
    if set(harnesses) != selected_build_ids:
        raise CampaignRunError("RSS harness mapping differs from selected builds")
    if set(build_stamps) != selected_build_ids:
        raise CampaignRunError("RSS build-stamp mapping differs from selected builds")

    try:
        existing = sidecars.load_rss_sidecars(
            manifest, destination, allow_partial=True
        )
    except sidecars.SidecarValidationError as error:
        raise CampaignRunError(f"existing RSS sidecars are invalid: {error}") from error
    existing_by_plan: dict[str, list[dict[str, Any]]] = {
        plan["id"]: [] for plan in selected
    }
    for record in existing:
        if record["plan_id"] in existing_by_plan:
            existing_by_plan[record["plan_id"]].append(record)

    inherited = dict(os.environ) if inherited_environment is None else inherited_environment
    environments: dict[str, dict[str, str]] = {}
    affinities: dict[str, set[int]] = {}
    for plan in selected:
        run = runs[plan["run_id"]]
        environment = campaign_environment(
            inherited, run["executor"], run["environment"]
        )
        environments[run["id"]] = environment
        affinities[run["id"]] = attest_cpu_affinity(
            run["affinity"], affinity_reader=affinity_reader
        )
        build = builds[run["build_id"]]
        binary = harnesses[build["id"]]
        stamp = build_stamps[build["id"]]
        attestor(build, binary, stamp)
        attest_build_contract(
            manifest,
            implementations[build["implementation_id"]],
            build,
            binary,
            stamp,
            environment,
            description_runner=description_runner,
        )
        tool = tools[plan["measurement_tool_id"]]
        if measurement_tool_attestor(tool) != tool:
            raise CampaignRunError("measurement tool attestor changed its identity")

    generator_environment = campaign_environment(
        inherited,
        {
            "kind": "sequenced",
            "requested_workers": None,
            "effective_workers": 1,
            "scheduler": None,
            "pool": None,
        },
    )
    pending = any(
        len(existing_by_plan[plan["id"]]) < plan["pair_count"] * 2
        for plan in selected
    )
    if pending:
        input_root, input_generator_identity = input_preparer(
            path,
            manifest,
            input_generator,
            input_generator_stamp,
            generator_environment,
        )
    else:
        input_root = (path.parent / "inputs").resolve()
        input_generator_identity = input_generator_attestor(
            manifest,
            input_generator,
            input_generator_stamp,
            generator_environment,
        )
        input_bundle_attestor(manifest, input_root, input_generator_identity)
    inventory_path = input_root / manifest["corpus"]["sha256"] / "bundle.json"
    inventory_sha256 = _sha256_file(inventory_path, "input inventory")

    def reattest_inputs() -> None:
        if input_generator_attestor(
            manifest,
            input_generator,
            input_generator_stamp,
            generator_environment,
        ) != input_generator_identity:
            raise CampaignRunError("input generator identity changed")
        input_bundle_attestor(manifest, input_root, input_generator_identity)
        if _sha256_file(inventory_path, "input inventory") != inventory_sha256:
            raise CampaignRunError("input inventory changed after attestation")

    def reattest_build(run: dict[str, Any], build: dict[str, Any]) -> None:
        attestor(build, harnesses[build["id"]], build_stamps[build["id"]])
        attest_build_contract(
            manifest,
            implementations[build["implementation_id"]],
            build,
            harnesses[build["id"]],
            build_stamps[build["id"]],
            environments[run["id"]],
            description_runner=description_runner,
        )

    def reattest_tool(tool: dict[str, Any]) -> None:
        if measurement_tool_attestor(tool) != tool:
            raise CampaignRunError("measurement tool identity changed")

    def reattest_leaf(
        plan: dict[str, Any],
        run: dict[str, Any],
        build: dict[str, Any],
        tool: dict[str, Any],
    ) -> None:
        del plan
        reattest_build(run, build)
        reattest_tool(tool)
        reattest_inputs()

    def classify_postflight_error(
        run: dict[str, Any], build: dict[str, Any], tool: dict[str, Any]
    ) -> str | None:
        checks = (
            (
                "rss.identity.postflight_build_mismatch",
                lambda: reattest_build(run, build),
            ),
            (
                "rss.identity.postflight_measurement_tool_mismatch",
                lambda: reattest_tool(tool),
            ),
            ("rss.identity.postflight_input_mismatch", reattest_inputs),
        )
        for error_code, check in checks:
            try:
                check()
            except CampaignRunError:
                return error_code
        return None

    for plan in selected:
        prior = sorted(
            existing_by_plan[plan["id"]],
            key=lambda record: record["logical_launch_index"],
        )
        if any(record["status"] != "ok" for record in prior):
            return 1
        run = runs[plan["run_id"]]
        build = builds[run["build_id"]]
        implementation = implementations[build["implementation_id"]]
        case = cases[plan["case_id"]]
        tool = tools[plan["measurement_tool_id"]]
        timed_input_sha256 = input_leaf_loader(
            manifest, input_root, case, plan["scope_contract_id"]
        )
        _sha256(timed_input_sha256, "timed input SHA-256")
        for logical_launch_index in range(len(prior), plan["pair_count"] * 2):
            pair_index = logical_launch_index // 2
            role = sidecars.rss_expected_role(pair_index, logical_launch_index)
            reattest_leaf(plan, run, build, tool)
            with tempfile.TemporaryDirectory(
                dir=destination, prefix=".rss-observation."
            ) as temporary_name:
                temporary = Path(temporary_name)
                report_path = temporary / "gnu-time.txt"
                child_evidence_path = temporary / "child-evidence.json"
                command = _rss_harness_command(
                    harness=harnesses[build["id"]],
                    manifest_path=path,
                    manifest=manifest,
                    implementation=implementation,
                    build=build,
                    run=run,
                    case=case,
                    scope=plan["scope_contract_id"],
                    role=role,
                    tool=tool,
                    report=str(report_path),
                    child_evidence=str(child_evidence_path),
                    inventory_sha256=inventory_sha256,
                )
                command = [
                    f"--input-root={input_root}"
                    if argument.startswith("--input-root=")
                    else argument
                    for argument in command
                ]
                capture = child_runner(
                    command,
                    environment=environments[run["id"]],
                    affinity=affinities[run["id"]],
                )
                if not isinstance(capture, ChildCapture):
                    raise CampaignRunError("RSS child runner returned invalid capture")
                capture_error: str | None = None
                try:
                    report_capture = _optional_capture(report_path)
                except CampaignRunError:
                    report_capture = BoundedCapture(b"", 0)
                    capture_error = "rss.time_report_capture_failed"
                raw_channels = {
                    "time_report": _channel_record(report_capture),
                    "stdout": _channel_record(capture.stdout),
                    "stderr": _channel_record(capture.stderr),
                }
                report_markers = sidecars.gnu_time_process_markers(
                    raw_channels["time_report"]
                )
                parsed_report: dict[str, Any] | None = None
                report_error: str | None = None
                try:
                    parsed_report = sidecars.parse_gnu_time_report(
                        raw_channels["time_report"]
                    )
                except sidecars.GnuTimeParseError as error:
                    report_error = error.code
                child_evidence, child_evidence_error = read_child_evidence(
                    child_evidence_path
                )

                record: dict[str, Any] = {
                    "schema_version": manifest["schema_version"],
                    "record_kind": "rss",
                    "campaign_id": manifest["campaign_id"],
                    "manifest_sha256": sidecars.canonical_sha256(manifest),
                    "plan_id": plan["id"],
                    "plan_sha256": sidecars.canonical_sha256(plan),
                    "implementation_id": implementation["id"],
                    "build_id": build["id"],
                    "run_id": run["id"],
                    "binary_sha256": build["binary_sha256"],
                    "build_stamp_sha256": build["build_stamp_sha256"],
                    "provenance_sha256": sidecars.run_provenance_sha256(
                        implementation, build, run
                    ),
                    "corpus": {
                        key: manifest["corpus"][key]
                        for key in sidecars.ROW_CORPUS_KEYS
                    },
                    "case_id": case["case_id"],
                    "family": case["family"],
                    "source_basis": case["source_basis"],
                    "degree": case["degree"],
                    "scope": plan["scope_contract_id"],
                    "scope_contract_id": plan["scope_contract_id"],
                    "timed_input_sha256": timed_input_sha256,
                    "input_inventory_sha256": inventory_sha256,
                    "mode": manifest["mode"],
                    "pair_index": pair_index,
                    "pair_id": "",
                    "pair_contract_sha256": "",
                    "observation_role": role,
                    "logical_launch_index": logical_launch_index,
                    "fft_backend": build["fft_backend"],
                    "executor": run["executor"],
                    "affinity": run["affinity"],
                    "environment": run["environment"],
                    "allocator_identity_sha256": build[
                        "allocator_identity_sha256"
                    ],
                    "measurement_tool": tool,
                    "argv": command,
                    "command_sha256": sidecars.canonical_sha256(command),
                    "process_status": {
                        "wrapper_returncode": capture.returncode,
                        "wrapper_exit_code": (
                            capture.returncode if capture.returncode >= 0 else None
                        ),
                        "wrapper_signal": (
                            -capture.returncode if capture.returncode < 0 else None
                        ),
                        "report_exit_status": (
                            report_markers["exit_status"]
                        ),
                        "report_signal": (
                            report_markers["command_signal"]
                        ),
                        "report_nonzero_status": (
                            report_markers["command_nonzero_status"]
                        ),
                    },
                    "raw_channels": raw_channels,
                    "child_evidence": child_evidence,
                    "child_evidence_error": child_evidence_error,
                    "capture_error": capture_error,
                    "postflight_error": None,
                    "status": "ok",
                    "error_stage": None,
                    "error_code": None,
                    "peak_rss_bytes": (
                        parsed_report["peak_rss_bytes"] if parsed_report else None
                    ),
                    "correctness_passed": None,
                    "allocation_telemetry": None,
                    "unavailable_evidence": ["allocation_telemetry"],
                    "timestamp_utc": timestamp(),
                }
                try:
                    inspection = sidecars.inspect_child_evidence(
                        child_evidence,
                        record,
                        failure_claim=child_evidence_error,
                    )
                except sidecars.SidecarValidationError:
                    child_evidence = None
                    child_evidence_error = "rss.child_evidence_malformed"
                    record["child_evidence"] = None
                    record["child_evidence_error"] = child_evidence_error
                    inspection = sidecars.inspect_child_evidence(
                        None, record, failure_claim=child_evidence_error
                    )
                record["correctness_passed"] = inspection.correctness_passed
                postflight_error = classify_postflight_error(run, build, tool)
                record["postflight_error"] = postflight_error
                raw_error = capture_error or report_error
                if raw_error is None and raw_channels["stdout"]["truncated"]:
                    raw_error = "rss.stdout_truncated"
                if raw_error is None and raw_channels["stderr"]["truncated"]:
                    raw_error = "rss.stderr_truncated"
                error_code = sidecars.select_rss_error(
                    wrapper_signal=record["process_status"]["wrapper_signal"],
                    report_signal=record["process_status"]["report_signal"],
                    wrapper_exit_code=record["process_status"]["wrapper_exit_code"],
                    report_exit_status=record["process_status"]["report_exit_status"],
                    report_nonzero_status=record["process_status"][
                        "report_nonzero_status"
                    ],
                    raw_channel_error=raw_error,
                    unexpected_stdout=capture.stdout.observed_bytes > 0,
                    unexpected_stderr=capture.stderr.observed_bytes > 0,
                    child_evidence_error=inspection.child_evidence_error,
                    identity_error=inspection.identity_error or postflight_error,
                    correctness_passed=inspection.correctness_passed,
                )
                if error_code is not None:
                    record["status"] = "error"
                    record["error_code"] = error_code
                    record["error_stage"] = sidecars.rss_error_stage(error_code)
                record["pair_contract_sha256"] = sidecars.rss_pair_contract_sha256(
                    record
                )
                record["pair_id"] = sidecars.rss_pair_id(
                    record["pair_contract_sha256"], pair_index
                )
                try:
                    sidecars.validate_rss_record(record, manifest=manifest)
                except sidecars.SidecarValidationError as error:
                    raise CampaignRunError(
                        f"constructed RSS sidecar is invalid: {error}"
                    ) from error
                sidecar_path = destination / sidecars.rss_sidecar_filename(record)
                try:
                    sidecars.publish_json(sidecar_path, record, overwrite=False)
                except sidecars.SidecarValidationError as error:
                    raise CampaignRunError(
                        f"cannot publish RSS sidecar: {error}"
                    ) from error
                if record["status"] != "ok":
                    return 1
    return 0


def publish_profile_sidecar(
    manifest_path: str | Path,
    submission_path: str | Path,
    output_directory: str | Path,
    *,
    overwrite: bool,
) -> int:
    """Re-check and atomically publish one already-produced profile artifact."""

    manifest = load_validated_manifest(Path(manifest_path))
    destination = _sidecar_directory(
        Path(output_directory), "profile sidecar"
    )
    try:
        sidecars.load_profile_sidecars(manifest, destination, allow_partial=True)
        submission = _strict_json_file(
            Path(submission_path), sidecars.MAX_SIDECAR_BYTES, "profile submission"
        )
        record = sidecars.validate_profile_record(
            submission,
            manifest=manifest,
            artifact_root=destination,
        )
        sidecars.publish_json(
            destination / sidecars.profile_sidecar_filename(record),
            record,
            overwrite=overwrite,
        )
        sidecars.load_profile_sidecars(manifest, destination, allow_partial=True)
    except sidecars.SidecarValidationError as error:
        raise CampaignRunError(f"profile submission is invalid: {error}") from error
    return 0


def _harness_mappings(values: list[str]) -> dict[str, Path]:
    result: dict[str, Path] = {}
    for value in values:
        build_id, separator, raw_path = value.partition("=")
        if not separator or not build_id or not raw_path:
            raise CampaignRunError("--harness must use BUILD_ID=PATH")
        if build_id in result:
            raise CampaignRunError(f"duplicate --harness build ID: {build_id}")
        result[build_id] = Path(raw_path).absolute()
    return result


def _parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="operation", required=True)
    validate = subparsers.add_parser("validate", help="validate one manifest")
    validate.add_argument("--manifest", type=Path, required=True)
    dry_run = subparsers.add_parser(
        "dry-run", help="print the exact harness DAG leaves without executing them"
    )
    dry_run.add_argument("--manifest", type=Path, required=True)
    dry_run.add_argument(
        "--harness", action="append", required=True, metavar="BUILD_ID=PATH"
    )
    dry_run.add_argument("--run-id")
    dry_run.add_argument("--case-id")
    dry_run.add_argument("--scope", choices=contract.SCOPES)
    rss_dry_run = subparsers.add_parser(
        "rss-dry-run",
        help="print explicit alternating fresh-process RSS leaves",
    )
    rss_dry_run.add_argument("--manifest", type=Path, required=True)
    rss_dry_run.add_argument(
        "--harness", action="append", required=True, metavar="BUILD_ID=PATH"
    )
    rss_dry_run.add_argument("--plan-id")
    rss_run = subparsers.add_parser(
        "rss-run",
        help="execute and deterministically resume fresh-process RSS observations",
    )
    rss_run.add_argument("--manifest", type=Path, required=True)
    rss_run.add_argument(
        "--harness", action="append", required=True, metavar="BUILD_ID=PATH"
    )
    rss_run.add_argument(
        "--build-stamp", action="append", required=True, metavar="BUILD_ID=PATH"
    )
    rss_run.add_argument("--input-generator", type=Path, required=True)
    rss_run.add_argument("--input-generator-stamp", type=Path, required=True)
    rss_run.add_argument("--output", type=Path, required=True)
    rss_run.add_argument("--plan-id")
    profile_publish = subparsers.add_parser(
        "profile-publish",
        help="re-check and atomically publish one existing profile artifact",
    )
    profile_publish.add_argument("--manifest", type=Path, required=True)
    profile_publish.add_argument("--record", type=Path, required=True)
    profile_publish.add_argument("--output", type=Path, required=True)
    profile_publish.add_argument(
        "--overwrite",
        action="store_true",
        help="replace a different valid sidecar at the same identity-derived path",
    )
    run = subparsers.add_parser(
        "run", help="execute and atomically resume supplied attested harnesses"
    )
    run.add_argument("--manifest", type=Path, required=True)
    run.add_argument(
        "--harness", action="append", required=True, metavar="BUILD_ID=PATH"
    )
    run.add_argument(
        "--build-stamp", action="append", required=True, metavar="BUILD_ID=PATH"
    )
    run.add_argument("--input-generator", type=Path, required=True)
    run.add_argument("--input-generator-stamp", type=Path, required=True)
    run.add_argument("--output", type=Path, required=True)
    run.add_argument("--run-id")
    run.add_argument("--case-id")
    run.add_argument("--scope", choices=contract.SCOPES)
    return parser


def main(argv: list[str] | None = None) -> int:
    arguments = _parser().parse_args(argv)
    try:
        if arguments.operation == "validate":
            manifest = load_validated_manifest(arguments.manifest)
            print(
                f"validated schema {manifest['schema_version']} campaign "
                f"{manifest['campaign_id']}"
            )
            return 0
        if arguments.operation == "profile-publish":
            return publish_profile_sidecar(
                arguments.manifest,
                arguments.record,
                arguments.output,
                overwrite=arguments.overwrite,
            )
        harnesses = _harness_mappings(arguments.harness)
        if arguments.operation == "rss-dry-run":
            plan = rss_dry_run_plan(
                arguments.manifest,
                harnesses,
                plan_id=arguments.plan_id,
            )
            for command in plan:
                print(shlex.join(command))
            return 0
        if arguments.operation == "rss-run":
            build_stamps = _harness_mappings(arguments.build_stamp)
            return run_rss_campaign(
                arguments.manifest,
                harnesses,
                build_stamps,
                arguments.output,
                input_generator=arguments.input_generator,
                input_generator_stamp=arguments.input_generator_stamp,
                plan_id=arguments.plan_id,
            )
        if arguments.operation == "run":
            build_stamps = _harness_mappings(arguments.build_stamp)
            return run_campaign(
                arguments.manifest,
                harnesses,
                build_stamps,
                arguments.output,
                input_generator=arguments.input_generator,
                input_generator_stamp=arguments.input_generator_stamp,
                run_id=arguments.run_id,
                case_id=arguments.case_id,
                scope=arguments.scope,
            )
        plan = dry_run_plan(
            arguments.manifest,
            harnesses,
            run_id=arguments.run_id,
            case_id=arguments.case_id,
            scope=arguments.scope,
        )
        for command in plan:
            print(shlex.join(command))
        return 0
    except (CampaignRunError, OSError) as error:
        print(f"campaign runner: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
