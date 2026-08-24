#!/usr/bin/env python3
"""Pure, fail-closed mechanics for NLFT RSS and profile sidecars.

This module deliberately owns no subprocess policy.  The campaign runner supplies
already captured bytes and child evidence; these functions bound, parse, validate,
publish, re-attest, and load the resulting immutable records.
"""

from __future__ import annotations

import base64
import binascii
import errno
import hashlib
import json
import math
import os
import re
import stat
import tempfile
from collections import defaultdict
from collections.abc import Iterable, Mapping, Sequence
from dataclasses import dataclass
from pathlib import Path, PurePosixPath
from typing import Any, Final

import campaign_validation as contract


SCHEMA_VERSION: Final = "0.4.0"
RAW_CHANNEL_LIMIT_BYTES: Final = 1024 * 1024
MAX_SIDECAR_BYTES: Final = 8 * 1024 * 1024
UINT64_MAX: Final = (1 << 64) - 1
RSS_CHILD_EVIDENCE_SCHEMA: Final = "nlft-child-evidence-1"
RSS_LAUNCH_ORDER: Final = "alternating-control-case-v1"
PROFILE_SIDECAR_SCHEMA_VERSION: Final = 1

SHA256_PATTERN: Final = re.compile(r"[0-9a-f]{64}\Z")
TIMESTAMP_PATTERN: Final = re.compile(
    r"\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}Z\Z"
)
GIT_COMMIT_PATTERN: Final = re.compile(r"[0-9a-f]{40,64}\Z")

RSS_CHILD_OPTION_NAMES: Final = (
    "corpus",
    "input-root",
    "corpus-record-path",
    "corpus-sha256",
    "case-id",
    "scope",
    "run-id",
    "implementation-id",
    "build-id",
    "implementation-commit",
    "binary-sha256",
    "build-stamp-sha256",
    "provenance-sha256",
    "executor-kind",
    "effective-workers",
    "measurement-kind",
    "observation-role",
    "child-evidence-output",
    "environment-sha256",
    "mode",
    "input-generator-implementation-id",
    "input-generator-commit",
    "input-generator-tree",
    "input-generator-source-inventory-sha256",
    "input-generator-build-identity-sha256",
    "input-generator-dependency-identity-sha256",
    "input-generator-binary-sha256",
    "input-generator-build-stamp-sha256",
    "input-inventory-sha256",
)
RSS_EXECUTOR_OPTION_NAMES: Final = (
    "requested-workers",
    "scheduler",
    "pool",
)
RSS_TIMING_OPTION_NAMES: Final = frozenset(
    {"output", "warmup-count", "sample-count", "dry-run"}
)

RAW_CHANNEL_KEYS: Final = frozenset(
    {
        "observed_bytes",
        "captured_bytes",
        "truncated",
        "captured_prefix_base64",
        "captured_prefix_sha256",
    }
)
GNU_TIME_REPORT_KEYS: Final = frozenset(
    {
        "peak_rss_bytes",
        "native_value",
        "native_unit",
        "exit_status",
        "command_signal",
        "command_nonzero_status",
    }
)
PROCESS_STATUS_KEYS: Final = frozenset(
    {
        "wrapper_returncode",
        "wrapper_exit_code",
        "wrapper_signal",
        "report_exit_status",
        "report_signal",
        "report_nonzero_status",
    }
)
CHANNEL_SET_KEYS: Final = frozenset({"time_report", "stdout", "stderr"})
CHILD_EVIDENCE_KEYS: Final = frozenset(
    {
        "schema_version",
        "measurement_kind",
        "observation_role",
        "implementation_id",
        "build_id",
        "run_id",
        "case_id",
        "scope_id",
        "timed_input_sha256",
        "input_inventory_sha256",
        "environment_sha256",
        "executor",
        "affinity",
        "setup_status",
        "execution_count",
        "validation_count",
        "correctness",
        "unavailable_evidence",
    }
)
CHILD_EVIDENCE_ERROR_CODES: Final = (
    "rss.child_evidence_missing",
    "rss.child_evidence_malformed",
    "rss.child_evidence_multiple",
)
RSS_CAPTURE_ERROR_CODES: Final = frozenset({"rss.time_report_capture_failed"})
RSS_POSTFLIGHT_ERROR_CODES: Final = frozenset(
    {
        "rss.identity.postflight_build_mismatch",
        "rss.identity.postflight_measurement_tool_mismatch",
        "rss.identity.postflight_input_mismatch",
    }
)
CHILD_EXECUTOR_KEYS: Final = frozenset(
    {"kind", "requested_workers", "observed_workers"}
)
AFFINITY_EVIDENCE_KEYS: Final = frozenset({"kind", "cpus"})
CORRECTNESS_KEYS: Final = frozenset(
    {"passed", "error_stage", "error_code", "evidence"}
)
CORRECTNESS_EVIDENCE_KEYS: Final = (
    "completion_error_l2",
    "inlft_error_l2",
    "inlft_error_linf",
    "forward_error_linf",
    "gamma_count",
    "solver_response_linf",
)
CORRECTNESS_EVIDENCE_KEY_SET: Final = frozenset(CORRECTNESS_EVIDENCE_KEYS)
SUCCESS_REQUIRED_CORRECTNESS_EVIDENCE: Final = frozenset({"gamma_count"})
ALLOCATION_TELEMETRY_KEYS: Final = frozenset(
    {"allocated_bytes", "allocation_count", "peak_live_bytes"}
)
EXECUTOR_KEYS: Final = frozenset(
    {
        "kind",
        "requested_workers",
        "effective_workers",
        "scheduler",
        "pool",
    }
)
ENVIRONMENT_KEYS: Final = frozenset({"policy_id", "variables", "sha256"})
MEASUREMENT_TOOL_KEYS: Final = frozenset(
    {
        "id",
        "adapter_kind",
        "invocation",
        "absolute_path",
        "resolved_path",
        "version",
        "version_output_sha256",
        "binary_sha256",
        "native_unit",
    }
)
ROW_CORPUS_KEYS: Final = frozenset(
    {"path", "sha256", "bytes", "schema_version", "profile", "seed"}
)
RSS_RECORD_KEYS: Final = frozenset(
    {
        "schema_version",
        "record_kind",
        "campaign_id",
        "manifest_sha256",
        "plan_id",
        "plan_sha256",
        "implementation_id",
        "build_id",
        "run_id",
        "binary_sha256",
        "build_stamp_sha256",
        "provenance_sha256",
        "corpus",
        "case_id",
        "family",
        "source_basis",
        "degree",
        "scope",
        "scope_contract_id",
        "timed_input_sha256",
        "input_inventory_sha256",
        "mode",
        "pair_index",
        "pair_id",
        "pair_contract_sha256",
        "observation_role",
        "logical_launch_index",
        "fft_backend",
        "executor",
        "affinity",
        "environment",
        "allocator_identity_sha256",
        "measurement_tool",
        "argv",
        "command_sha256",
        "process_status",
        "raw_channels",
        "child_evidence",
        "child_evidence_error",
        "capture_error",
        "postflight_error",
        "status",
        "error_stage",
        "error_code",
        "peak_rss_bytes",
        "correctness_passed",
        "allocation_telemetry",
        "unavailable_evidence",
        "timestamp_utc",
    }
)
RSS_PAIR_ALLOWED_DIFFERENCES: Final = frozenset(
    {
        "observation_role",
        "logical_launch_index",
        "argv",
        "command_sha256",
        "process_status",
        "raw_channels",
        "child_evidence",
        "child_evidence_error",
        "capture_error",
        "postflight_error",
        "status",
        "error_stage",
        "error_code",
        "peak_rss_bytes",
        "correctness_passed",
        "allocation_telemetry",
        "unavailable_evidence",
        "timestamp_utc",
    }
)
RSS_PAIR_INVARIANT_KEYS: Final = RSS_RECORD_KEYS - RSS_PAIR_ALLOWED_DIFFERENCES

HPX_COUNTER_KEYS: Final = (
    "executed_threads",
    "executed_thread_phases",
    "stolen_from_pending",
    "stolen_to_pending",
    "stolen_from_staged",
    "stolen_to_staged",
)
HPX_COUNTER_KEY_SET: Final = frozenset(HPX_COUNTER_KEYS)
PROFILER_KEYS: Final = frozenset(
    {"name", "sidecar_schema_version", "format", "configuration_sha256"}
)
PROCESS_SHARD_KEYS: Final = frozenset({"mpi_enabled", "rank", "size"})
PROFILE_ARTIFACT_KEYS: Final = frozenset(
    {"relative_path", "absolute_path", "bytes", "sha256"}
)
PROFILE_RECORD_KEYS: Final = frozenset(
    {
        "schema_version",
        "record_kind",
        "campaign_id",
        "manifest_sha256",
        "plan_id",
        "plan_sha256",
        "group_id",
        "profile_id",
        "implementation_id",
        "build_id",
        "run_id",
        "binary_sha256",
        "build_stamp_sha256",
        "provenance_sha256",
        "corpus",
        "case_id",
        "family",
        "source_basis",
        "degree",
        "scope",
        "scope_contract_id",
        "timed_input_sha256",
        "input_inventory_sha256",
        "mode",
        "fft_backend",
        "executor",
        "affinity",
        "environment",
        "allocator_identity_sha256",
        "profiler",
        "requested_profiler_configuration_sha256",
        "effective_profiler_configuration_sha256",
        "process_shard",
        "artifact",
        "correctness_passed",
        "hpx_counter_deltas",
        "unavailable_evidence",
        "timestamp_utc",
    }
)


class SidecarValidationError(ValueError):
    """A sidecar or associated artifact violates the frozen contract."""


class GnuTimeParseError(SidecarValidationError):
    """A typed GNU Time report failure."""

    def __init__(self, code: str, detail: str) -> None:
        super().__init__(f"{code}: {detail}")
        self.code = code


class PublicationConflict(SidecarValidationError):
    """An immutable output path already contains different bytes."""


@dataclass(frozen=True)
class ChildEvidenceInspection:
    """Typed classification used by both the runner and record validator."""

    child_evidence_error: str | None
    identity_error: str | None
    correctness_passed: bool | None


def canonical_json_bytes(value: Any) -> bytes:
    """Return the one canonical sidecar encoding, including its final newline."""

    try:
        encoded = json.dumps(
            value,
            ensure_ascii=False,
            allow_nan=False,
            separators=(",", ":"),
            sort_keys=True,
        ).encode("utf-8")
    except (TypeError, ValueError) as error:
        raise SidecarValidationError(f"record is not canonical JSON: {error}") from error
    return encoded + b"\n"


def canonical_sha256(value: Any) -> str:
    """Hash canonical JSON without a framing newline."""

    return hashlib.sha256(canonical_json_bytes(value)[:-1]).hexdigest()


def command_sha256(argv: Sequence[str]) -> str:
    """Hash an exact argv vector without shell or string-joining ambiguity."""

    if not argv or any(not isinstance(argument, str) or not argument for argument in argv):
        raise SidecarValidationError("command argv must be a non-empty string array")
    return canonical_sha256(list(argv))


def run_provenance_sha256(
    implementation: Mapping[str, Any],
    build: Mapping[str, Any],
    run: Mapping[str, Any],
) -> str:
    """Bind the exact implementation/build/run provenance used by timing rows."""

    return canonical_sha256(
        {"implementation": implementation, "build": build, "run": run}
    )


def _strict_object(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
    result: dict[str, Any] = {}
    for key, value in pairs:
        if key in result:
            raise SidecarValidationError(f"duplicate JSON key: {key}")
        result[key] = value
    return result


def _reject_json_constant(value: str) -> None:
    raise SidecarValidationError(f"non-finite JSON number is forbidden: {value}")


def _decode_json(data: bytes, where: str) -> dict[str, Any]:
    try:
        value = json.loads(
            data,
            object_pairs_hook=_strict_object,
            parse_constant=_reject_json_constant,
        )
    except SidecarValidationError:
        raise
    except (UnicodeDecodeError, json.JSONDecodeError) as error:
        raise SidecarValidationError(f"{where} is not strict UTF-8 JSON: {error}") from error
    if not isinstance(value, dict):
        raise SidecarValidationError(f"{where} must contain one JSON object")
    return value


def _exact_object(value: Any, keys: frozenset[str], where: str) -> dict[str, Any]:
    if not isinstance(value, dict):
        raise SidecarValidationError(f"{where} must be an object")
    actual = frozenset(value)
    missing = sorted(keys - actual)
    unknown = sorted(actual - keys)
    if missing:
        raise SidecarValidationError(f"{where} is missing keys: {', '.join(missing)}")
    if unknown:
        raise SidecarValidationError(f"{where} has unknown keys: {', '.join(unknown)}")
    return value


def _string(value: Any, where: str) -> str:
    if not isinstance(value, str) or not value:
        raise SidecarValidationError(f"{where} must be a non-empty string")
    return value


def _integer(value: Any, where: str, minimum: int = 0) -> int:
    if isinstance(value, bool) or not isinstance(value, int) or value < minimum:
        raise SidecarValidationError(f"{where} must be an integer >= {minimum}")
    return value


def _nullable_integer(value: Any, where: str, minimum: int = 0) -> int | None:
    return None if value is None else _integer(value, where, minimum)


def _boolean(value: Any, where: str) -> bool:
    if not isinstance(value, bool):
        raise SidecarValidationError(f"{where} must be a boolean")
    return value


def _sha256(value: Any, where: str) -> str:
    if not isinstance(value, str) or SHA256_PATTERN.fullmatch(value) is None:
        raise SidecarValidationError(f"{where} must be a lowercase SHA-256")
    return value


def _timestamp(value: Any, where: str) -> str:
    if not isinstance(value, str) or TIMESTAMP_PATTERN.fullmatch(value) is None:
        raise SidecarValidationError(f"{where} must be a UTC second timestamp")
    return value


def _sorted_unique_strings(value: Any, where: str) -> list[str]:
    if not isinstance(value, list) or any(
        not isinstance(item, str) or not item for item in value
    ):
        raise SidecarValidationError(f"{where} must be an array of non-empty strings")
    if value != sorted(set(value)):
        raise SidecarValidationError(f"{where} must be sorted and unique")
    return value


def capture_channel(data: bytes, observed_bytes: int | None = None) -> dict[str, Any]:
    """Capture and attest at most the first 1 MiB of one raw byte channel."""

    if not isinstance(data, bytes):
        raise SidecarValidationError("channel data must be bytes")
    observed = len(data) if observed_bytes is None else observed_bytes
    if (
        isinstance(observed, bool)
        or not isinstance(observed, int)
        or observed < len(data)
    ):
        raise SidecarValidationError(
            "observed_bytes must be an integer no smaller than supplied data"
        )
    captured = data[:RAW_CHANNEL_LIMIT_BYTES]
    return {
        "observed_bytes": observed,
        "captured_bytes": len(captured),
        "truncated": observed > len(captured),
        "captured_prefix_base64": base64.b64encode(captured).decode("ascii"),
        "captured_prefix_sha256": hashlib.sha256(captured).hexdigest(),
    }


def decode_channel(value: Any, where: str = "raw channel") -> bytes:
    """Validate a captured channel and return its attested prefix."""

    channel = _exact_object(value, RAW_CHANNEL_KEYS, where)
    observed = _integer(channel["observed_bytes"], f"{where}.observed_bytes")
    captured_size = _integer(channel["captured_bytes"], f"{where}.captured_bytes")
    if captured_size > RAW_CHANNEL_LIMIT_BYTES or observed < captured_size:
        raise SidecarValidationError(f"{where} has inconsistent byte counts")
    truncated = _boolean(channel["truncated"], f"{where}.truncated")
    if truncated != (observed > captured_size):
        raise SidecarValidationError(f"{where}.truncated disagrees with byte counts")
    encoded = channel["captured_prefix_base64"]
    if not isinstance(encoded, str):
        raise SidecarValidationError(f"{where}.captured_prefix_base64 must be a string")
    try:
        captured = base64.b64decode(encoded, validate=True)
    except (ValueError, binascii.Error) as error:
        raise SidecarValidationError(
            f"{where}.captured_prefix_base64 is not canonical base64"
        ) from error
    if len(captured) != captured_size:
        raise SidecarValidationError(f"{where}.captured_bytes disagrees with payload")
    if base64.b64encode(captured).decode("ascii") != encoded:
        raise SidecarValidationError(f"{where}.captured_prefix_base64 is noncanonical")
    expected_hash = _sha256(
        channel["captured_prefix_sha256"], f"{where}.captured_prefix_sha256"
    )
    if hashlib.sha256(captured).hexdigest() != expected_hash:
        raise SidecarValidationError(f"{where}.captured_prefix_sha256 disagrees")
    return captured


_GNU_COMMAND_RE = re.compile(rb"^[ \t]*Command being timed: .+$", re.MULTILINE)
_GNU_RSS_RE = re.compile(
    rb"^[ \t]*Maximum resident set size \(([^)]*)\): (.*)$", re.MULTILINE
)
_GNU_EXIT_RE = re.compile(rb"^[ \t]*Exit status: ([0-9]+)$", re.MULTILINE)
_GNU_SIGNAL_RE = re.compile(rb"\ACommand terminated by signal ([0-9]+)\n")
_GNU_NONZERO_RE = re.compile(
    rb"\ACommand exited with non-zero status ([0-9]+)\n"
)


def _gnu_parse_error(code: str, detail: str) -> GnuTimeParseError:
    return GnuTimeParseError(f"rss.time_report_{code}", detail)


def _gnu_process_markers(raw: bytes) -> tuple[dict[str, int | None], bool]:
    signal = _GNU_SIGNAL_RE.match(raw)
    nonzero = _GNU_NONZERO_RE.match(raw)
    exit_fields = list(_GNU_EXIT_RE.finditer(raw))
    final_line = raw.rstrip(b"\n").split(b"\n")[-1] if raw else b""
    exit_status = (
        exit_fields[0]
        if len(exit_fields) == 1
        and exit_fields[0].group(0).strip() == final_line.strip()
        else None
    )

    def bounded_value(
        match: re.Match[bytes] | None, *, allow_zero: bool = False
    ) -> int | None:
        if match is None:
            return None
        digits = match.group(1)
        if len(digits) > 3:
            return None
        value = int(digits)
        lower = 0 if allow_zero else 1
        return value if lower <= value <= 255 else None

    signal_value = bounded_value(signal)
    nonzero_value = bounded_value(nonzero)
    exit_value = bounded_value(exit_status, allow_zero=True)
    invalid = (
        (signal is not None and signal_value is None)
        or (nonzero is not None and nonzero_value is None)
        or (exit_status is not None and exit_value is None)
        or (signal is not None and nonzero is not None)
    )
    return (
        {
            "exit_status": exit_value,
            "command_signal": signal_value,
            "command_nonzero_status": nonzero_value,
        },
        invalid,
    )


def gnu_time_process_markers(
    channel_or_bytes: Mapping[str, Any] | bytes,
) -> dict[str, int | None]:
    """Extract anchored process markers from a bounded report prefix."""

    if isinstance(channel_or_bytes, bytes):
        raw = channel_or_bytes
        if len(raw) > RAW_CHANNEL_LIMIT_BYTES:
            raise _gnu_parse_error(
                "oversize", "direct report exceeds the 1 MiB channel cap"
            )
    else:
        try:
            raw = decode_channel(channel_or_bytes, "GNU Time report channel")
        except SidecarValidationError as error:
            raise _gnu_parse_error("channel", str(error)) from error
    markers, _ = _gnu_process_markers(raw)
    # A byte-zero process marker is complete in a captured prefix; a trailer is
    # authoritative only when the report channel itself is complete.
    if not isinstance(channel_or_bytes, bytes) and channel_or_bytes["truncated"]:
        markers["exit_status"] = None
    return markers


def parse_gnu_time_report(channel_or_bytes: Mapping[str, Any] | bytes) -> dict[str, Any]:
    """Parse one complete GNU ``time -v`` report with checked KiB conversion."""

    if isinstance(channel_or_bytes, bytes):
        raw = channel_or_bytes
        if len(raw) > RAW_CHANNEL_LIMIT_BYTES:
            raise _gnu_parse_error(
                "oversize", "direct report exceeds the 1 MiB channel cap"
            )
    else:
        try:
            raw = decode_channel(channel_or_bytes, "GNU Time report channel")
        except SidecarValidationError as error:
            raise _gnu_parse_error("channel", str(error)) from error
        if channel_or_bytes["truncated"]:
            raise _gnu_parse_error("truncated", "captured report is a prefix")
    if b"\0" in raw:
        raise _gnu_parse_error("nul", "report contains NUL")
    if not raw.endswith(b"\n"):
        raise _gnu_parse_error("missing_final_newline", "report lacks final newline")

    commands = list(_GNU_COMMAND_RE.finditer(raw))
    if len(commands) != 1:
        raise _gnu_parse_error(
            "command_header", f"expected one command header, observed {len(commands)}"
        )

    rss_fields = list(_GNU_RSS_RE.finditer(raw))
    if not rss_fields:
        raise _gnu_parse_error("missing_rss", "maximum RSS field is absent")
    if len(rss_fields) != 1:
        raise _gnu_parse_error(
            "duplicate_rss", f"observed {len(rss_fields)} maximum RSS fields"
        )
    unit, digits = rss_fields[0].groups()
    if unit != b"kbytes":
        raise _gnu_parse_error(
            "unit_mismatch", f"expected kbytes, observed {unit!r}"
        )
    if re.fullmatch(rb"[0-9]+", digits) is None:
        raise _gnu_parse_error("malformed_rss", "maximum RSS is not decimal digits")
    native_value = int(digits)
    if native_value == 0:
        raise _gnu_parse_error("nonpositive", "successful peak RSS must be positive")
    if native_value > UINT64_MAX // 1024:
        raise _gnu_parse_error("overflow", "KiB-to-byte conversion exceeds uint64")

    exit_fields = list(_GNU_EXIT_RE.finditer(raw))
    if len(exit_fields) != 1:
        raise _gnu_parse_error(
            "exit_trailer", f"expected one exit trailer, observed {len(exit_fields)}"
        )
    final_line = raw.rstrip(b"\n").split(b"\n")[-1]
    if exit_fields[0].group(0).strip() != final_line.strip():
        raise _gnu_parse_error("exit_trailer", "exit status is not the final field")

    markers, invalid_marker = _gnu_process_markers(raw)
    if invalid_marker:
        raise _gnu_parse_error("command_marker", "command marker is ambiguous")
    if markers["exit_status"] is None:
        raise _gnu_parse_error("exit_trailer", "exit status is outside uint8")
    return {
        "peak_rss_bytes": native_value * 1024,
        "native_value": native_value,
        "native_unit": "KiB",
        "exit_status": markers["exit_status"],
        **markers,
    }


def select_rss_error(
    *,
    wrapper_signal: int | None = None,
    report_signal: int | None = None,
    wrapper_exit_code: int | None = 0,
    child_exit_code: int | None = None,
    report_exit_status: int | None = 0,
    report_nonzero_status: int | None = None,
    raw_channel_error: str | None = None,
    unexpected_stdout: bool = False,
    unexpected_stderr: bool = False,
    child_evidence_error: str | None = None,
    identity_error: str | None = None,
    correctness_passed: bool | None = True,
) -> str | None:
    """Select one stable RSS error using the frozen deterministic precedence."""

    if wrapper_signal is not None:
        return "rss.wrapper_signal"
    if report_signal is not None:
        return "rss.reported_signal"
    observed_exits = (
        wrapper_exit_code,
        child_exit_code,
        report_exit_status,
        report_nonzero_status,
    )
    if any(code not in (None, 0) for code in observed_exits):
        return "rss.nonzero_exit"
    if raw_channel_error is not None:
        return raw_channel_error
    if unexpected_stdout:
        return "rss.unexpected_stdout"
    if unexpected_stderr:
        return "rss.unexpected_stderr"
    if child_evidence_error is not None:
        return child_evidence_error
    if identity_error is not None:
        return identity_error
    if correctness_passed is False:
        return "rss.correctness_failed"
    return None


def _open_regular_nofollow(path: Path, where: str, *, max_bytes: int) -> tuple[int, os.stat_result]:
    flags = os.O_RDONLY | getattr(os, "O_CLOEXEC", 0) | getattr(os, "O_NOFOLLOW", 0)
    try:
        descriptor = os.open(path, flags)
    except OSError as error:
        if error.errno == errno.ELOOP:
            raise SidecarValidationError(f"{where} must not be a symlink") from error
        raise SidecarValidationError(f"cannot open {where} {path}: {error}") from error
    try:
        metadata = os.fstat(descriptor)
        if not stat.S_ISREG(metadata.st_mode):
            raise SidecarValidationError(f"{where} must be a regular file")
        if metadata.st_size <= 0:
            raise SidecarValidationError(f"{where} must be non-empty")
        if metadata.st_size > max_bytes:
            raise SidecarValidationError(f"{where} exceeds the byte limit")
        return descriptor, metadata
    except BaseException:
        os.close(descriptor)
        raise


def _read_attested_regular(path: Path, where: str, *, max_bytes: int) -> bytes:
    descriptor, before = _open_regular_nofollow(path, where, max_bytes=max_bytes)
    try:
        chunks: list[bytes] = []
        remaining = before.st_size
        while remaining:
            block = os.read(descriptor, min(remaining, 1024 * 1024))
            if not block:
                raise SidecarValidationError(f"{where} changed while being read")
            chunks.append(block)
            remaining -= len(block)
        if os.read(descriptor, 1):
            raise SidecarValidationError(f"{where} grew while being read")
        after = os.fstat(descriptor)
        try:
            path_after = os.stat(path, follow_symlinks=False)
        except OSError as error:
            raise SidecarValidationError(f"{where} path changed while being read") from error
    finally:
        os.close(descriptor)
    identity_fields = (
        "st_dev",
        "st_ino",
        "st_mode",
        "st_nlink",
        "st_size",
        "st_mtime_ns",
        "st_ctime_ns",
    )
    if any(getattr(before, field) != getattr(after, field) for field in identity_fields):
        raise SidecarValidationError(f"{where} changed while being read")
    if any(
        getattr(before, field) != getattr(path_after, field)
        for field in identity_fields
    ):
        raise SidecarValidationError(f"{where} path changed while being read")
    return b"".join(chunks)


def _validate_for_publication(
    record: Mapping[str, Any], *, artifact_root: Path | None = None
) -> None:
    kind = record.get("record_kind")
    if kind == "rss":
        validate_rss_record(record)
    elif kind == "profile":
        if artifact_root is None:
            raise SidecarValidationError("profile publication requires an artifact root")
        validate_profile_record(record, artifact_root=artifact_root)
    else:
        raise SidecarValidationError("record_kind must be rss or profile")


def publish_immutable_json(path: str | os.PathLike[str], record: Mapping[str, Any]) -> bool:
    """Atomically publish canonical JSON without replacement.

    ``True`` means this call published the file.  ``False`` means an identical
    canonical file already existed and was left byte-for-byte untouched.
    """

    destination = Path(path)
    if not destination.name:
        raise SidecarValidationError("sidecar path must name a file")
    expected_name = (
        rss_sidecar_filename(record)
        if record["record_kind"] == "rss"
        else profile_sidecar_filename(record)
    )
    if destination.name != expected_name:
        raise SidecarValidationError(
            f"sidecar filename must be the identity-derived {expected_name}"
        )
    parent = destination.parent
    if not parent.is_dir():
        raise SidecarValidationError(f"sidecar parent is not a directory: {parent}")
    _validate_for_publication(record, artifact_root=parent)
    payload = canonical_json_bytes(record)
    if len(payload) > MAX_SIDECAR_BYTES:
        raise SidecarValidationError("sidecar exceeds the byte limit")

    def attest_existing() -> bool:
        try:
            existing = _read_attested_regular(
                destination, "existing immutable sidecar", max_bytes=MAX_SIDECAR_BYTES
            )
        except SidecarValidationError as error:
            if isinstance(error.__cause__, FileNotFoundError):
                return False
            raise
        if existing != payload:
            raise PublicationConflict(f"immutable publication conflict at {destination}")
        return True

    try:
        if attest_existing():
            return False
    except SidecarValidationError as error:
        if not isinstance(error.__cause__, FileNotFoundError):
            raise

    descriptor, temporary_name = tempfile.mkstemp(
        dir=parent, prefix=f".{destination.name}.", suffix=".tmp"
    )
    temporary = Path(temporary_name)
    try:
        with os.fdopen(descriptor, "wb", closefd=True) as output:
            output.write(payload)
            output.flush()
            os.fsync(output.fileno())
        try:
            os.link(temporary, destination, follow_symlinks=False)
        except FileExistsError:
            if attest_existing():
                return False
            raise AssertionError("unreachable immutable publication state")
        finally:
            temporary.unlink(missing_ok=True)
        directory_fd = os.open(parent, os.O_RDONLY | getattr(os, "O_DIRECTORY", 0))
        try:
            os.fsync(directory_fd)
        finally:
            os.close(directory_fd)
        return True
    finally:
        temporary.unlink(missing_ok=True)


def _relative_artifact_path(path: Path, root: Path) -> PurePosixPath:
    if path.is_absolute():
        try:
            relative = path.relative_to(root)
        except ValueError as error:
            raise SidecarValidationError("profile artifact escapes artifact root") from error
    else:
        relative = path
    pure = PurePosixPath(relative.as_posix())
    if not pure.parts or any(part in {"", ".", ".."} for part in pure.parts):
        raise SidecarValidationError("profile artifact has an invalid relative path")
    return pure


def attest_profile_artifact(
    path: str | os.PathLike[str],
    artifact_root: str | os.PathLike[str],
    expected_size: int | None = None,
    expected_sha256: str | None = None,
) -> dict[str, Any]:
    """Securely attest one non-empty, regular, single-link profile artifact."""

    root = Path(artifact_root).absolute()
    try:
        root_metadata = root.lstat()
    except OSError as error:
        raise SidecarValidationError(f"cannot stat artifact root {root}: {error}") from error
    if stat.S_ISLNK(root_metadata.st_mode) or not stat.S_ISDIR(root_metadata.st_mode):
        raise SidecarValidationError("artifact root must be a non-symlink directory")
    supplied = Path(path)
    relative = _relative_artifact_path(supplied, root)
    absolute = root.joinpath(*relative.parts)

    directory_flags = (
        os.O_RDONLY
        | getattr(os, "O_DIRECTORY", 0)
        | getattr(os, "O_CLOEXEC", 0)
        | getattr(os, "O_NOFOLLOW", 0)
    )
    file_flags = os.O_RDONLY | getattr(os, "O_CLOEXEC", 0) | getattr(os, "O_NOFOLLOW", 0)
    descriptors: list[int] = []
    try:
        try:
            descriptors.append(os.open(root, directory_flags))
        except OSError as error:
            raise SidecarValidationError(
                f"cannot securely open artifact root {root}: {error}"
            ) from error
        for component in relative.parts[:-1]:
            try:
                descriptors.append(
                    os.open(component, directory_flags, dir_fd=descriptors[-1])
                )
            except OSError as error:
                if error.errno in {errno.ELOOP, errno.ENOTDIR}:
                    raise SidecarValidationError(
                        "profile artifact parent must not be a symlink"
                    ) from error
                raise SidecarValidationError(
                    f"cannot securely open profile artifact parent {component}: {error}"
                ) from error
        try:
            artifact_fd = os.open(relative.parts[-1], file_flags, dir_fd=descriptors[-1])
        except OSError as error:
            if error.errno == errno.ELOOP:
                raise SidecarValidationError(
                    "profile artifact must not be a symlink"
                ) from error
            raise SidecarValidationError(
                f"cannot open profile artifact {absolute}: {error}"
            ) from error
        descriptors.append(artifact_fd)
        before = os.fstat(artifact_fd)
        if not stat.S_ISREG(before.st_mode):
            raise SidecarValidationError("profile artifact must be a regular file")
        if before.st_size <= 0:
            raise SidecarValidationError("profile artifact must be non-empty")
        if before.st_nlink != 1:
            raise SidecarValidationError("profile artifact must be single-link")
        digest = hashlib.sha256()
        observed = 0
        for block in iter(lambda: os.read(artifact_fd, 1024 * 1024), b""):
            observed += len(block)
            digest.update(block)
        after = os.fstat(artifact_fd)
        try:
            path_after = os.stat(
                relative.parts[-1],
                dir_fd=descriptors[-2],
                follow_symlinks=False,
            )
        except OSError as error:
            raise SidecarValidationError(
                "profile artifact path changed during attestation"
            ) from error
        identity_fields = (
            "st_dev",
            "st_ino",
            "st_mode",
            "st_nlink",
            "st_size",
            "st_mtime_ns",
            "st_ctime_ns",
        )
        if any(getattr(before, field) != getattr(after, field) for field in identity_fields):
            raise SidecarValidationError("profile artifact changed during attestation")
        if any(
            getattr(before, field) != getattr(path_after, field)
            for field in identity_fields
        ):
            raise SidecarValidationError(
                "profile artifact path changed during attestation"
            )
        if observed != before.st_size:
            raise SidecarValidationError("profile artifact size changed during attestation")
    finally:
        for descriptor in reversed(descriptors):
            os.close(descriptor)

    actual_hash = digest.hexdigest()
    if (
        expected_size is not None
        and _integer(expected_size, "expected profile size", 1) != observed
    ):
        raise SidecarValidationError("profile artifact size disagrees with metadata")
    if expected_sha256 is not None:
        expected_hash = _sha256(expected_sha256, "expected profile SHA-256")
        if actual_hash != expected_hash:
            raise SidecarValidationError("profile artifact SHA-256 disagrees with metadata")
    return {
        "relative_path": relative.as_posix(),
        "absolute_path": str(absolute),
        "bytes": observed,
        "sha256": actual_hash,
    }


def _validate_executor(value: Any, where: str) -> dict[str, Any]:
    executor = _exact_object(value, EXECUTOR_KEYS, where)
    kind = _string(executor["kind"], f"{where}.kind")
    if kind not in {"sequenced", "openmp", "hpx"}:
        raise SidecarValidationError(f"{where}.kind is unsupported")
    effective = _integer(
        executor["effective_workers"], f"{where}.effective_workers", 1
    )
    requested = _nullable_integer(
        executor["requested_workers"], f"{where}.requested_workers", 1
    )
    if kind == "sequenced":
        if requested is not None or effective != 1:
            raise SidecarValidationError(f"{where} sequenced workers are inconsistent")
        if executor["scheduler"] is not None or executor["pool"] is not None:
            raise SidecarValidationError(f"{where} sequenced scheduler must be null")
    else:
        if requested is None:
            raise SidecarValidationError(f"{where}.requested_workers must be present")
        _string(executor["scheduler"], f"{where}.scheduler")
        _string(executor["pool"], f"{where}.pool")
    return executor


def expected_child_executor(value: Mapping[str, Any]) -> dict[str, Any]:
    """Project a declared run executor into the child's observed evidence shape."""

    executor = _validate_executor(value, "declared executor")
    return {
        "kind": executor["kind"],
        "requested_workers": executor["requested_workers"],
        "observed_workers": executor["effective_workers"],
    }


def _canonical_cpu_set(cpus: Sequence[int]) -> str:
    ranges: list[str] = []
    start = previous = cpus[0]
    for cpu in cpus[1:]:
        if cpu == previous + 1:
            previous = cpu
            continue
        ranges.append(str(start) if start == previous else f"{start}-{previous}")
        start = previous = cpu
    ranges.append(str(start) if start == previous else f"{start}-{previous}")
    return "cpu-set:" + ",".join(ranges)


def expected_child_affinity(value: str) -> dict[str, Any]:
    """Parse a canonical ``cpu-set:`` policy into observed affinity evidence."""

    try:
        ranges = contract.parse_cpu_affinity_ranges(
            value, where="declared affinity"
        )
    except contract.ValidationError as error:
        raise SidecarValidationError(str(error)) from error
    cpus = [
        cpu
        for lower, upper in ranges
        for cpu in range(lower, upper + 1)
    ]
    if _canonical_cpu_set(cpus) != value:
        raise SidecarValidationError("declared affinity CPU set is not canonical")
    return {"kind": "cpu-set", "cpus": cpus}


def _validate_environment(value: Any, where: str) -> dict[str, Any]:
    environment = _exact_object(value, ENVIRONMENT_KEYS, where)
    _string(environment["policy_id"], f"{where}.policy_id")
    variables = environment["variables"]
    if not isinstance(variables, dict) or any(
        not isinstance(key, str)
        or not key
        or not isinstance(item, str)
        or not item
        for key, item in variables.items()
    ):
        raise SidecarValidationError(
            f"{where}.variables must map non-empty strings to non-empty strings"
        )
    observed_hash = _sha256(environment["sha256"], f"{where}.sha256")
    expected_hash = canonical_sha256(
        {"policy_id": environment["policy_id"], "variables": variables}
    )
    if observed_hash != expected_hash:
        raise SidecarValidationError(f"{where}.sha256 disagrees with environment")
    return environment


def _validate_tool(value: Any, where: str) -> dict[str, Any]:
    tool = _exact_object(value, MEASUREMENT_TOOL_KEYS, where)
    _string(tool["id"], f"{where}.id")
    if tool["adapter_kind"] != "gnu-time-v1":
        raise SidecarValidationError(f"{where}.adapter_kind must be gnu-time-v1")
    if tool["invocation"] != ["-v", "-o", "{report}", "--"]:
        raise SidecarValidationError(f"{where}.invocation is not the frozen adapter")
    for key in ("absolute_path", "resolved_path"):
        path = _string(tool[key], f"{where}.{key}")
        if not Path(path).is_absolute():
            raise SidecarValidationError(f"{where}.{key} must be absolute")
    if Path(tool["absolute_path"]) != Path(tool["resolved_path"]):
        raise SidecarValidationError(f"{where} absolute/resolved paths disagree")
    _string(tool["version"], f"{where}.version")
    _sha256(tool["version_output_sha256"], f"{where}.version_output_sha256")
    _sha256(tool["binary_sha256"], f"{where}.binary_sha256")
    if tool["native_unit"] != "KiB":
        raise SidecarValidationError(f"{where}.native_unit must be KiB")
    return tool


def _validate_row_corpus(value: Any, where: str) -> dict[str, Any]:
    corpus = _exact_object(value, ROW_CORPUS_KEYS, where)
    _string(corpus["path"], f"{where}.path")
    _sha256(corpus["sha256"], f"{where}.sha256")
    _integer(corpus["bytes"], f"{where}.bytes", 1)
    _string(corpus["schema_version"], f"{where}.schema_version")
    _string(corpus["profile"], f"{where}.profile")
    _integer(corpus["seed"], f"{where}.seed")
    return corpus


def _rss_option(argument: str, name: str) -> str:
    prefix = f"--{name}="
    if not argument.startswith(prefix) or len(argument) == len(prefix):
        raise SidecarValidationError(
            f"RSS argv option order or value is invalid at {name}"
        )
    return argument.removeprefix(prefix)


def _validate_rss_argv(
    record: Mapping[str, Any],
    manifest: Mapping[str, Any] | None = None,
) -> tuple[str, tuple[tuple[str, str], ...]]:
    """Validate the exact GNU-time child command and return its pair invariant."""

    argv = record["argv"]
    if not isinstance(argv, list) or not argv or any(
        not isinstance(argument, str) or not argument for argument in argv
    ):
        raise SidecarValidationError("RSS argv must be a non-empty string array")
    tool = record["measurement_tool"]
    if len(argv) < 6 or argv[:3] != [tool["resolved_path"], "-v", "-o"]:
        raise SidecarValidationError("RSS argv wrapper prefix disagrees with GNU Time")
    report_path = Path(argv[3])
    harness = Path(argv[5])
    if argv[4] != "--" or not report_path.is_absolute() or not harness.is_absolute():
        raise SidecarValidationError("RSS argv wrapper paths or separator are invalid")

    executor = record["executor"]
    optional_names = tuple(
        name
        for name, key in zip(
            RSS_EXECUTOR_OPTION_NAMES,
            ("requested_workers", "scheduler", "pool"),
            strict=True,
        )
        if executor[key] is not None
    )
    expected_names = RSS_CHILD_OPTION_NAMES + optional_names
    child_arguments = argv[6:]
    observed_names = {
        argument[2:].partition("=")[0]
        for argument in child_arguments
        if argument.startswith("--")
    }
    if observed_names & RSS_TIMING_OPTION_NAMES:
        raise SidecarValidationError("RSS argv contains forbidden timing controls")
    if len(child_arguments) != len(expected_names):
        raise SidecarValidationError("RSS argv has an unexpected option count")
    options = {
        name: _rss_option(argument, name)
        for name, argument in zip(expected_names, child_arguments, strict=True)
    }

    expected = {
        "corpus-record-path": record["corpus"]["path"],
        "corpus-sha256": record["corpus"]["sha256"],
        "case-id": record["case_id"],
        "scope": record["scope_contract_id"],
        "run-id": record["run_id"],
        "implementation-id": record["implementation_id"],
        "build-id": record["build_id"],
        "binary-sha256": record["binary_sha256"],
        "build-stamp-sha256": record["build_stamp_sha256"],
        "provenance-sha256": record["provenance_sha256"],
        "executor-kind": executor["kind"],
        "effective-workers": str(executor["effective_workers"]),
        "measurement-kind": "rss",
        "observation-role": record["observation_role"],
        "environment-sha256": record["environment"]["sha256"],
        "mode": record["mode"],
        "input-inventory-sha256": record["input_inventory_sha256"],
    }
    for name, key in zip(
        RSS_EXECUTOR_OPTION_NAMES,
        ("requested_workers", "scheduler", "pool"),
        strict=True,
    ):
        if executor[key] is not None:
            expected[name] = str(executor[key])
    mismatch = next(
        (name for name, value in expected.items() if options.get(name) != value),
        None,
    )
    if mismatch is not None:
        raise SidecarValidationError(f"RSS argv {mismatch} disagrees with record")

    for name in ("corpus", "input-root", "child-evidence-output"):
        if not Path(options[name]).is_absolute():
            raise SidecarValidationError(f"RSS argv {name} must be absolute")
    evidence_path = Path(options["child-evidence-output"])
    if report_path.parent != evidence_path.parent:
        raise SidecarValidationError(
            "RSS argv report and child-evidence outputs must share a directory"
        )
    corpus_record_path = Path(record["corpus"]["path"])
    if corpus_record_path.is_absolute() and Path(options["corpus"]) != corpus_record_path:
        raise SidecarValidationError("RSS argv corpus path disagrees with record")

    for name in (
        "corpus-sha256",
        "binary-sha256",
        "build-stamp-sha256",
        "provenance-sha256",
        "environment-sha256",
        "input-generator-source-inventory-sha256",
        "input-generator-build-identity-sha256",
        "input-generator-dependency-identity-sha256",
        "input-generator-binary-sha256",
        "input-generator-build-stamp-sha256",
        "input-inventory-sha256",
    ):
        _sha256(options[name], f"RSS argv {name}")
    for name in (
        "implementation-commit",
        "input-generator-commit",
        "input-generator-tree",
    ):
        if GIT_COMMIT_PATTERN.fullmatch(options[name]) is None:
            raise SidecarValidationError(f"RSS argv {name} is invalid")
    _string(
        options["input-generator-implementation-id"],
        "RSS argv input-generator-implementation-id",
    )

    if manifest is not None:
        indexes = _manifest_indexes(manifest)
        implementation = indexes["implementations"].get(record["implementation_id"])
        if implementation is not None and "git_commit" in implementation:
            if options["implementation-commit"] != implementation["git_commit"]:
                raise SidecarValidationError(
                    "RSS argv implementation-commit disagrees with manifest"
                )
        generator = manifest.get("input_generator")
        if isinstance(generator, Mapping):
            generator_expected = {
                "input-generator-implementation-id": generator.get(
                    "implementation_id"
                ),
                "input-generator-commit": generator.get("commit"),
                "input-generator-tree": generator.get("tree"),
                "input-generator-source-inventory-sha256": generator.get(
                    "source_inventory_sha256"
                ),
                "input-generator-build-identity-sha256": generator.get(
                    "build_identity_sha256"
                ),
                "input-generator-dependency-identity-sha256": generator.get(
                    "dependency_identity_sha256"
                ),
                "input-generator-binary-sha256": generator.get("binary_sha256"),
                "input-generator-build-stamp-sha256": generator.get("stamp_sha256"),
            }
            mismatch = next(
                (
                    name
                    for name, value in generator_expected.items()
                    if options[name] != value
                ),
                None,
            )
            if mismatch is not None:
                raise SidecarValidationError(
                    f"RSS argv {mismatch} disagrees with manifest"
                )

    excluded = {"observation-role", "child-evidence-output"}
    invariant = tuple(
        (name, options[name]) for name in expected_names if name not in excluded
    )
    return str(harness), invariant


RSS_PAIR_CONTRACT_KEYS: Final = frozenset(
    {
        "schema_version",
        "campaign_id",
        "manifest_sha256",
        "plan_id",
        "plan_sha256",
        "implementation_id",
        "build_id",
        "run_id",
        "binary_sha256",
        "build_stamp_sha256",
        "provenance_sha256",
        "corpus",
        "case_id",
        "family",
        "source_basis",
        "degree",
        "scope",
        "scope_contract_id",
        "timed_input_sha256",
        "input_inventory_sha256",
        "mode",
        "fft_backend",
        "executor",
        "affinity",
        "environment",
        "allocator_identity_sha256",
        "measurement_tool",
    }
)


def rss_pair_contract(record: Mapping[str, Any]) -> dict[str, Any]:
    missing = sorted(RSS_PAIR_CONTRACT_KEYS - frozenset(record))
    if missing:
        raise SidecarValidationError(
            f"RSS pair contract source is missing keys: {', '.join(missing)}"
        )
    return {key: record[key] for key in sorted(RSS_PAIR_CONTRACT_KEYS)}


def rss_pair_contract_sha256(record: Mapping[str, Any]) -> str:
    return canonical_sha256(rss_pair_contract(record))


def rss_pair_id(pair_contract_sha256: str, pair_index: int) -> str:
    return canonical_sha256(
        {
            "pair_contract_sha256": _sha256(
                pair_contract_sha256, "pair_contract_sha256"
            ),
            "pair_index": _integer(pair_index, "pair_index"),
        }
    )


def rss_sidecar_filename(record: Mapping[str, Any]) -> str:
    """Return the sole collision-free filename for one RSS observation."""

    pair_id_value = _sha256(record.get("pair_id"), "RSS pair_id")
    role = record.get("observation_role")
    if role not in {"control", "case"}:
        raise SidecarValidationError("RSS observation_role must be control or case")
    logical_index = _integer(
        record.get("logical_launch_index"), "RSS logical_launch_index"
    )
    return f"{logical_index:08d}.{pair_id_value}.{role}.rss.json"


def rss_expected_role(pair_index: int, logical_launch_index: int) -> str:
    pair = _integer(pair_index, "pair_index")
    ordinal = _integer(logical_launch_index, "logical_launch_index")
    within_pair = ordinal - pair * 2
    if within_pair not in {0, 1}:
        raise SidecarValidationError("RSS logical_launch_index is outside its pair")
    first = "control" if pair % 2 == 0 else "case"
    return first if within_pair == 0 else ("case" if first == "control" else "control")


def _validate_allocation_telemetry(
    value: Any, unavailable: list[str], where: str
) -> None:
    if value is None:
        expected = ["allocation_telemetry"]
    else:
        telemetry = _exact_object(value, ALLOCATION_TELEMETRY_KEYS, where)
        expected = []
        for key in sorted(ALLOCATION_TELEMETRY_KEYS):
            item = telemetry[key]
            if item is None:
                expected.append(f"allocation_telemetry.{key}")
            else:
                _integer(item, f"{where}.{key}")
    if unavailable != expected:
        raise SidecarValidationError(
            "RSS unavailable_evidence must exactly name allocation telemetry nulls"
        )


def _validate_process_status(value: Any) -> dict[str, Any]:
    where = "RSS process_status"
    process = _exact_object(value, PROCESS_STATUS_KEYS, where)
    returncode = process["wrapper_returncode"]
    if isinstance(returncode, bool) or not isinstance(returncode, int):
        raise SidecarValidationError(f"{where}.wrapper_returncode must be an integer")
    exit_code = _nullable_integer(process["wrapper_exit_code"], f"{where}.wrapper_exit_code")
    signal = _nullable_integer(process["wrapper_signal"], f"{where}.wrapper_signal", 1)
    _nullable_integer(process["report_exit_status"], f"{where}.report_exit_status")
    _nullable_integer(process["report_signal"], f"{where}.report_signal", 1)
    _nullable_integer(
        process["report_nonzero_status"], f"{where}.report_nonzero_status", 1
    )
    if returncode < 0:
        if signal != -returncode or exit_code is not None:
            raise SidecarValidationError(f"{where} wrapper signal fields disagree")
    elif signal is not None or exit_code != returncode:
        raise SidecarValidationError(f"{where} wrapper exit fields disagree")
    return process


def _validate_child_evidence(
    value: Any, failure_claim: Any, record: Mapping[str, Any]
) -> tuple[str | None, str | None, bool | None]:
    if value is None:
        if failure_claim not in CHILD_EVIDENCE_ERROR_CODES:
            raise SidecarValidationError(
                "null RSS child_evidence requires a closed failure claim"
            )
        return failure_claim, None, None
    if failure_claim is not None:
        raise SidecarValidationError(
            "RSS child_evidence_error must be null when evidence is present"
        )
    evidence = _exact_object(value, CHILD_EVIDENCE_KEYS, "RSS child_evidence")
    if evidence["schema_version"] != RSS_CHILD_EVIDENCE_SCHEMA:
        raise SidecarValidationError("RSS child_evidence schema_version is unsupported")
    if evidence["measurement_kind"] != "rss":
        raise SidecarValidationError("RSS child_evidence measurement_kind must be rss")
    for key in (
        "observation_role",
        "implementation_id",
        "build_id",
        "run_id",
        "case_id",
        "scope_id",
        "setup_status",
    ):
        _string(evidence[key], f"RSS child_evidence.{key}")
    for key in (
        "timed_input_sha256",
        "input_inventory_sha256",
        "environment_sha256",
    ):
        _sha256(evidence[key], f"RSS child_evidence.{key}")
    child_executor = _exact_object(
        evidence["executor"], CHILD_EXECUTOR_KEYS, "RSS child_evidence.executor"
    )
    _string(child_executor["kind"], "RSS child_evidence.executor.kind")
    _nullable_integer(
        child_executor["requested_workers"],
        "RSS child_evidence.executor.requested_workers",
        1,
    )
    _integer(
        child_executor["observed_workers"],
        "RSS child_evidence.executor.observed_workers",
        1,
    )
    child_affinity = _exact_object(
        evidence["affinity"], AFFINITY_EVIDENCE_KEYS, "RSS child_evidence.affinity"
    )
    if child_affinity["kind"] != "cpu-set":
        raise SidecarValidationError("RSS child_evidence.affinity.kind must be cpu-set")
    cpus = child_affinity["cpus"]
    if (
        not isinstance(cpus, list)
        or not cpus
        or any(isinstance(cpu, bool) or not isinstance(cpu, int) or cpu < 0 for cpu in cpus)
        or cpus != sorted(set(cpus))
    ):
        raise SidecarValidationError(
            "RSS child_evidence.affinity.cpus must be sorted unique CPU indices"
        )
    executions = _integer(
        evidence["execution_count"], "RSS child_evidence.execution_count"
    )
    validations = _integer(
        evidence["validation_count"], "RSS child_evidence.validation_count"
    )
    correctness_object = _exact_object(
        evidence["correctness"], CORRECTNESS_KEYS, "RSS child_evidence.correctness"
    )
    correctness = correctness_object["passed"]
    if correctness is not None:
        _boolean(correctness, "RSS child_evidence.correctness.passed")
    error_stage = correctness_object["error_stage"]
    error_code = correctness_object["error_code"]
    if correctness is False:
        _string(error_stage, "RSS child_evidence.correctness.error_stage")
        _string(error_code, "RSS child_evidence.correctness.error_code")
    elif error_stage is not None or error_code is not None:
        raise SidecarValidationError(
            "RSS child_evidence correctness errors require passed=false"
        )
    correctness_evidence = _exact_object(
        correctness_object["evidence"],
        CORRECTNESS_EVIDENCE_KEY_SET,
        "RSS child_evidence.correctness.evidence",
    )
    for key, item in correctness_evidence.items():
        if item is None:
            continue
        if key == "gamma_count":
            _integer(item, f"RSS child_evidence.correctness.evidence.{key}")
        elif (
            isinstance(item, bool)
            or not isinstance(item, (int, float))
            or not math.isfinite(float(item))
            or float(item) < 0.0
        ):
            raise SidecarValidationError(
                f"RSS child_evidence.correctness.evidence.{key} must be nonnegative finite"
            )
    role = record["observation_role"]
    if role == "control" and any(
        item is not None for item in correctness_evidence.values()
    ):
        raise SidecarValidationError(
            "RSS control correctness evidence leaves must all be null"
        )
    if role == "case" and correctness is True:
        missing = sorted(
            key
            for key in SUCCESS_REQUIRED_CORRECTNESS_EVIDENCE
            if correctness_evidence[key] is None
        )
        if missing:
            raise SidecarValidationError(
                "RSS successful case lacks required correctness evidence: "
                + ", ".join(missing)
            )
    unavailable = _sorted_unique_strings(
        evidence["unavailable_evidence"], "RSS child_evidence.unavailable_evidence"
    )
    expected_unavailable = sorted(
        [
            f"correctness.evidence.{key}"
            for key, item in correctness_evidence.items()
            if item is None
        ]
        + (["correctness.passed"] if correctness is None else [])
        + (["correctness.error_stage"] if error_stage is None else [])
        + (["correctness.error_code"] if error_code is None else [])
        + (
            ["executor.requested_workers"]
            if child_executor["requested_workers"] is None
            else []
        )
    )
    if unavailable != expected_unavailable:
        raise SidecarValidationError(
            "RSS child_evidence unavailable_evidence must exactly name null evidence"
        )

    expected_counts = (0, 0) if role == "control" else (1, 1)
    evidence_error: str | None = None
    if evidence["setup_status"] != "ok":
        evidence_error = "rss.child_evidence_setup_failed"
    elif (executions, validations) != expected_counts:
        evidence_error = "rss.child_evidence_execution_count"
    elif role == "control" and correctness is not None:
        evidence_error = "rss.child_evidence_control_correctness"
    elif role == "case" and correctness is None:
        evidence_error = "rss.child_evidence_correctness_missing"

    identity_checks = (
        ("observation_role", role, "role_mismatch"),
        ("implementation_id", record["implementation_id"], "implementation_mismatch"),
        ("build_id", record["build_id"], "build_mismatch"),
        ("run_id", record["run_id"], "run_mismatch"),
        ("case_id", record["case_id"], "case_mismatch"),
        ("scope_id", record["scope_contract_id"], "scope_mismatch"),
        ("timed_input_sha256", record["timed_input_sha256"], "timed_input_mismatch"),
        (
            "input_inventory_sha256",
            record["input_inventory_sha256"],
            "input_inventory_mismatch",
        ),
        ("environment_sha256", record["environment"]["sha256"], "environment_mismatch"),
        ("executor", expected_child_executor(record["executor"]), "executor_mismatch"),
        ("affinity", expected_child_affinity(record["affinity"]), "affinity_mismatch"),
    )
    identity_error = next(
        (
            f"rss.identity.{suffix}"
            for key, expected, suffix in identity_checks
            if evidence[key] != expected
        ),
        None,
    )
    return evidence_error, identity_error, correctness


def inspect_child_evidence(
    evidence: Mapping[str, Any] | None,
    expected_record_identity: Mapping[str, Any],
    *,
    failure_claim: str | None = None,
) -> ChildEvidenceInspection:
    """Validate and classify one child document against expected RSS identity.

    ``expected_record_identity`` uses the same identity leaves as an RSS record:
    implementation/build/run/case/scope, timed input and inventory hashes,
    environment, executor, affinity, and observation role.
    """

    child_error, identity_error, correctness = _validate_child_evidence(
        evidence, failure_claim, expected_record_identity
    )
    return ChildEvidenceInspection(child_error, identity_error, correctness)


def rss_error_stage(code: str) -> str:
    """Map one supported RSS error code to its canonical stage."""

    if code in {"rss.wrapper_signal", "rss.reported_signal", "rss.nonzero_exit"}:
        return "process"
    if (
        code.startswith("rss.time_report_")
        or code.startswith("rss.unexpected_")
        or code in {"rss.stdout_truncated", "rss.stderr_truncated"}
    ):
        return "capture"
    if code.startswith("rss.child_evidence"):
        return "child_evidence"
    if code.startswith("rss.identity."):
        return "identity"
    if code == "rss.correctness_failed":
        return "correctness"
    raise SidecarValidationError(f"RSS error_code is unsupported: {code}")


def _unique_index(records: Any, where: str) -> dict[str, dict[str, Any]]:
    if not isinstance(records, list):
        raise SidecarValidationError(f"{where} must be an array")
    result: dict[str, dict[str, Any]] = {}
    for index, record in enumerate(records):
        if not isinstance(record, dict):
            raise SidecarValidationError(f"{where}[{index}] must be an object")
        identifier = _string(record.get("id"), f"{where}[{index}].id")
        if identifier in result:
            raise SidecarValidationError(f"{where} has duplicate id {identifier}")
        result[identifier] = record
    return result


def _coerce_manifest(value: Mapping[str, Any] | str | os.PathLike[str]) -> dict[str, Any]:
    if isinstance(value, Mapping):
        return dict(value)
    path = Path(value)
    data = _read_attested_regular(path, "campaign manifest", max_bytes=MAX_SIDECAR_BYTES)
    return _decode_json(data, str(path))


def _manifest_indexes(manifest: Mapping[str, Any]) -> dict[str, dict[str, dict[str, Any]]]:
    return {
        "implementations": _unique_index(
            manifest.get("implementations"), "manifest.implementations"
        ),
        "builds": _unique_index(manifest.get("builds"), "manifest.builds"),
        "runs": _unique_index(manifest.get("runs"), "manifest.runs"),
        "cases": _unique_index(
            [
                {**case, "id": case.get("case_id")}
                for case in manifest.get("cases", [])
                if isinstance(case, dict)
            ],
            "manifest.cases",
        ),
        "measurement_tools": _unique_index(
            manifest.get("measurement_tools"), "manifest.measurement_tools"
        ),
        "rss_plans": _unique_index(manifest.get("rss_plans"), "manifest.rss_plans"),
        "profile_plans": _unique_index(
            manifest.get("profile_plans"), "manifest.profile_plans"
        ),
    }


def _expected_row_corpus(manifest: Mapping[str, Any]) -> dict[str, Any]:
    corpus = manifest.get("corpus")
    if not isinstance(corpus, dict):
        raise SidecarValidationError("manifest.corpus must be an object")
    try:
        return {key: corpus[key] for key in ROW_CORPUS_KEYS}
    except KeyError as error:
        raise SidecarValidationError(
            f"manifest.corpus is missing {error.args[0]}"
        ) from error


def _validate_rss_manifest_identity(
    record: Mapping[str, Any], manifest: Mapping[str, Any]
) -> None:
    indexes = _manifest_indexes(manifest)
    plan = indexes["rss_plans"].get(record["plan_id"])
    if plan is None:
        raise SidecarValidationError("RSS plan_id is not declared by manifest")
    run = indexes["runs"].get(record["run_id"])
    build = indexes["builds"].get(record["build_id"])
    case = indexes["cases"].get(record["case_id"])
    tool = indexes["measurement_tools"].get(plan.get("measurement_tool_id"))
    if None in (run, build, case, tool):
        raise SidecarValidationError("RSS record references an unknown manifest identity")
    if plan.get("launch_order") != RSS_LAUNCH_ORDER:
        raise SidecarValidationError("RSS plan launch_order is unsupported")
    implementation = indexes["implementations"].get(record["implementation_id"])
    if implementation is None:
        raise SidecarValidationError("RSS implementation_id is unknown")
    expected = {
        "schema_version": manifest.get("schema_version"),
        "campaign_id": manifest.get("campaign_id"),
        "manifest_sha256": canonical_sha256(manifest),
        "plan_sha256": canonical_sha256(plan),
        "implementation_id": build.get("implementation_id"),
        "build_id": run.get("build_id"),
        "run_id": plan.get("run_id"),
        "binary_sha256": build.get("binary_sha256"),
        "build_stamp_sha256": build.get("build_stamp_sha256"),
        "provenance_sha256": run_provenance_sha256(implementation, build, run),
        "corpus": _expected_row_corpus(manifest),
        "case_id": plan.get("case_id"),
        "family": case.get("family"),
        "source_basis": case.get("source_basis"),
        "degree": case.get("degree"),
        "scope": plan.get("scope_contract_id"),
        "scope_contract_id": plan.get("scope_contract_id"),
        "mode": manifest.get("mode"),
        "fft_backend": build.get("fft_backend"),
        "executor": run.get("executor"),
        "affinity": run.get("affinity"),
        "environment": run.get("environment"),
        "allocator_identity_sha256": build.get("allocator_identity_sha256"),
        "measurement_tool": tool,
    }
    mismatch = next((key for key, value in expected.items() if record.get(key) != value), None)
    if mismatch is not None:
        raise SidecarValidationError(
            f"RSS record {mismatch} disagrees with manifest"
        )
    pair_index = _integer(record["pair_index"], "RSS pair_index")
    pair_count = _integer(plan.get("pair_count"), "RSS plan pair_count", 1)
    if pair_index >= pair_count:
        raise SidecarValidationError("RSS pair_index exceeds its plan")


def validate_rss_record(
    value: Mapping[str, Any],
    *,
    manifest: Mapping[str, Any] | str | os.PathLike[str] | None = None,
) -> dict[str, Any]:
    """Validate one RSS sidecar object and return it unchanged."""

    record = _exact_object(value, RSS_RECORD_KEYS, "RSS record")
    campaign = _coerce_manifest(manifest) if manifest is not None else None
    if record["schema_version"] != SCHEMA_VERSION:
        raise SidecarValidationError("RSS schema_version must be 0.4.0")
    if record["record_kind"] != "rss":
        raise SidecarValidationError("RSS record_kind must be rss")
    for key in (
        "campaign_id",
        "plan_id",
        "implementation_id",
        "build_id",
        "run_id",
        "case_id",
        "family",
        "source_basis",
        "scope",
        "scope_contract_id",
        "affinity",
    ):
        _string(record[key], f"RSS record.{key}")
    for key in (
        "manifest_sha256",
        "plan_sha256",
        "binary_sha256",
        "build_stamp_sha256",
        "provenance_sha256",
        "timed_input_sha256",
        "input_inventory_sha256",
        "allocator_identity_sha256",
        "command_sha256",
        "pair_contract_sha256",
        "pair_id",
    ):
        _sha256(record[key], f"RSS record.{key}")
    _validate_row_corpus(record["corpus"], "RSS record.corpus")
    _integer(record["degree"], "RSS record.degree")
    if record["scope"] != record["scope_contract_id"]:
        raise SidecarValidationError("RSS scope and scope_contract_id disagree")
    if record["mode"] != "canonical":
        raise SidecarValidationError("RSS mode must be canonical")
    role = record["observation_role"]
    if role not in {"control", "case"}:
        raise SidecarValidationError("RSS observation_role must be control or case")
    pair_index = _integer(record["pair_index"], "RSS pair_index")
    logical_launch_index = _integer(
        record["logical_launch_index"], "RSS logical_launch_index"
    )
    if rss_expected_role(pair_index, logical_launch_index) != role:
        raise SidecarValidationError("RSS role disagrees with alternating launch order")
    _string(record["fft_backend"], "RSS record.fft_backend")
    _validate_executor(record["executor"], "RSS record.executor")
    _validate_environment(record["environment"], "RSS record.environment")
    _validate_tool(record["measurement_tool"], "RSS record.measurement_tool")
    argv = record["argv"]
    _validate_rss_argv(record, campaign)
    if command_sha256(argv) != record["command_sha256"]:
        raise SidecarValidationError("RSS command_sha256 disagrees with argv")
    if rss_pair_contract_sha256(record) != record["pair_contract_sha256"]:
        raise SidecarValidationError("RSS pair_contract_sha256 disagrees")
    if rss_pair_id(record["pair_contract_sha256"], pair_index) != record["pair_id"]:
        raise SidecarValidationError("RSS pair_id disagrees")

    process = _validate_process_status(record["process_status"])
    channels = _exact_object(record["raw_channels"], CHANNEL_SET_KEYS, "RSS raw_channels")
    capture_error = record["capture_error"]
    if capture_error is not None:
        _string(capture_error, "RSS capture_error")
        if capture_error not in RSS_CAPTURE_ERROR_CODES:
            raise SidecarValidationError("RSS capture_error is unsupported")
    postflight_error = record["postflight_error"]
    if postflight_error is not None:
        _string(postflight_error, "RSS postflight_error")
        if postflight_error not in RSS_POSTFLIGHT_ERROR_CODES:
            raise SidecarValidationError("RSS postflight_error is unsupported")
    stdout = decode_channel(channels["stdout"], "RSS stdout channel")
    stderr = decode_channel(channels["stderr"], "RSS stderr channel")
    try:
        report_markers = gnu_time_process_markers(channels["time_report"])
    except GnuTimeParseError:
        report_markers = {
            "exit_status": None,
            "command_signal": None,
            "command_nonzero_status": None,
        }
    parse_error: str | None = None
    parsed: dict[str, Any] | None = None
    try:
        parsed = parse_gnu_time_report(channels["time_report"])
    except GnuTimeParseError as error:
        parse_error = error.code
    if parsed is not None:
        if record["peak_rss_bytes"] != parsed["peak_rss_bytes"]:
            raise SidecarValidationError("RSS peak_rss_bytes disagrees with GNU Time")
    elif record["peak_rss_bytes"] is not None:
        raise SidecarValidationError(
            "RSS peak_rss_bytes must be null when GNU Time parsing fails"
        )
    derived_process = {
        "report_exit_status": report_markers["exit_status"],
        "report_signal": report_markers["command_signal"],
        "report_nonzero_status": report_markers["command_nonzero_status"],
    }
    if any(process[key] != expected for key, expected in derived_process.items()):
        parse_error = "rss.time_report_status_mismatch"
    raw_channel_error = capture_error or parse_error
    if raw_channel_error is None and channels["stdout"]["truncated"]:
        raw_channel_error = "rss.stdout_truncated"
    if raw_channel_error is None and channels["stderr"]["truncated"]:
        raw_channel_error = "rss.stderr_truncated"
    if record["peak_rss_bytes"] is not None:
        _integer(record["peak_rss_bytes"], "RSS peak_rss_bytes", 1)

    child_inspection = inspect_child_evidence(
        record["child_evidence"],
        record,
        failure_claim=record["child_evidence_error"],
    )
    child_error = child_inspection.child_evidence_error
    identity_error = child_inspection.identity_error
    child_correctness = child_inspection.correctness_passed
    correctness = record["correctness_passed"]
    if correctness is not None:
        _boolean(correctness, "RSS correctness_passed")
    if correctness != child_correctness:
        identity_error = identity_error or "rss.identity.correctness_mismatch"
    identity_error = identity_error or postflight_error
    if campaign is not None:
        _validate_rss_manifest_identity(record, campaign)

    unavailable = _sorted_unique_strings(
        record["unavailable_evidence"], "RSS unavailable_evidence"
    )
    _validate_allocation_telemetry(
        record["allocation_telemetry"], unavailable, "RSS allocation_telemetry"
    )
    _timestamp(record["timestamp_utc"], "RSS timestamp_utc")

    expected_error = select_rss_error(
        wrapper_signal=process["wrapper_signal"],
        report_signal=report_markers["command_signal"],
        wrapper_exit_code=process["wrapper_exit_code"],
        report_exit_status=derived_process["report_exit_status"],
        report_nonzero_status=report_markers["command_nonzero_status"],
        raw_channel_error=raw_channel_error,
        unexpected_stdout=bool(stdout) or channels["stdout"]["observed_bytes"] > 0,
        unexpected_stderr=bool(stderr) or channels["stderr"]["observed_bytes"] > 0,
        child_evidence_error=child_error,
        identity_error=identity_error,
        correctness_passed=correctness,
    )
    status = record["status"]
    if status == "ok":
        if expected_error is not None:
            raise SidecarValidationError(
                f"RSS status ok hides {expected_error}"
            )
        if record["error_stage"] is not None or record["error_code"] is not None:
            raise SidecarValidationError("RSS ok record must have null error evidence")
        if record["peak_rss_bytes"] is None:
            raise SidecarValidationError("RSS ok record requires peak_rss_bytes")
        if role == "case" and correctness is not True:
            raise SidecarValidationError("RSS case correctness must pass")
    elif status == "error":
        code = _string(record["error_code"], "RSS error_code")
        stage = _string(record["error_stage"], "RSS error_stage")
        if expected_error is None:
            raise SidecarValidationError("RSS error_code is not derived from evidence")
        if code != expected_error:
            raise SidecarValidationError(
                f"RSS error_code must select {expected_error}"
            )
        if stage != rss_error_stage(code):
            raise SidecarValidationError("RSS error_stage disagrees with error_code")
    else:
        raise SidecarValidationError("RSS status must be ok or error")
    return record


def profile_group_id(plan: Mapping[str, Any]) -> str:
    try:
        shard = plan["process_shard"]
        projection = {
            "run_id": plan["run_id"],
            "case_id": plan["case_id"],
            "scope_contract_id": plan["scope_contract_id"],
            "profiler": plan["profiler"],
            "mpi_enabled": shard["mpi_enabled"],
            "size": shard["size"],
        }
    except (KeyError, TypeError) as error:
        raise SidecarValidationError("profile plan is missing group identity") from error
    return canonical_sha256(projection)


def profile_id(plan: Mapping[str, Any]) -> str:
    try:
        projection = {
            "group_id": profile_group_id(plan),
            "plan_id": plan["id"],
            "rank": plan["process_shard"]["rank"],
        }
    except (KeyError, TypeError) as error:
        raise SidecarValidationError("profile plan is missing profile identity") from error
    return canonical_sha256(projection)


def profile_sidecar_filename(record: Mapping[str, Any]) -> str:
    """Return the sole rank-aware filename for one profile record."""

    profile_id_value = _sha256(record.get("profile_id"), "profile_id")
    shard = _validate_process_shard(
        record.get("process_shard"), "profile process_shard"
    )
    return f"{profile_id_value}.rank-{shard['rank']}.profile.json"


def _validate_profiler(value: Any, where: str) -> dict[str, Any]:
    profiler = _exact_object(value, PROFILER_KEYS, where)
    if profiler["name"] != "caliper":
        raise SidecarValidationError(f"{where}.name must be caliper")
    if profiler["sidecar_schema_version"] != PROFILE_SIDECAR_SCHEMA_VERSION:
        raise SidecarValidationError(f"{where}.sidecar_schema_version is unsupported")
    if profiler["format"] != "cali":
        raise SidecarValidationError(f"{where}.format must be cali")
    _sha256(profiler["configuration_sha256"], f"{where}.configuration_sha256")
    return profiler


def _validate_process_shard(value: Any, where: str) -> dict[str, Any]:
    shard = _exact_object(value, PROCESS_SHARD_KEYS, where)
    mpi_enabled = _boolean(shard["mpi_enabled"], f"{where}.mpi_enabled")
    rank = _integer(shard["rank"], f"{where}.rank")
    size = _integer(shard["size"], f"{where}.size", 1)
    if rank >= size:
        raise SidecarValidationError(f"{where}.rank must be below size")
    if not mpi_enabled and (rank != 0 or size != 1):
        raise SidecarValidationError(f"{where} non-MPI shard must be rank 0 of 1")
    return shard


def _rank_aware(path: str, rank: int) -> bool:
    token = re.compile(rf"(?:^|[._-])rank(?:[._-])?{rank}(?:[._-]|$)")
    return token.search(PurePosixPath(path).name) is not None


def _validate_artifact_metadata(value: Any, where: str) -> dict[str, Any]:
    artifact = _exact_object(value, PROFILE_ARTIFACT_KEYS, where)
    relative = _string(artifact["relative_path"], f"{where}.relative_path")
    pure = PurePosixPath(relative)
    if pure.is_absolute() or any(part in {"", ".", ".."} for part in pure.parts):
        raise SidecarValidationError(f"{where}.relative_path is not normalized")
    if pure.as_posix() != relative:
        raise SidecarValidationError(f"{where}.relative_path is not canonical")
    absolute = _string(artifact["absolute_path"], f"{where}.absolute_path")
    if not Path(absolute).is_absolute():
        raise SidecarValidationError(f"{where}.absolute_path must be absolute")
    _integer(artifact["bytes"], f"{where}.bytes", 1)
    _sha256(artifact["sha256"], f"{where}.sha256")
    return artifact


def _profile_plan_from_record(record: Mapping[str, Any]) -> dict[str, Any]:
    return {
        "id": record["plan_id"],
        "run_id": record["run_id"],
        "case_id": record["case_id"],
        "scope_contract_id": record["scope_contract_id"],
        "profiler": record["profiler"],
        "process_shard": record["process_shard"],
    }


def _validate_profile_manifest_identity(
    record: Mapping[str, Any], manifest: Mapping[str, Any]
) -> None:
    indexes = _manifest_indexes(manifest)
    plan = indexes["profile_plans"].get(record["plan_id"])
    if plan is None:
        raise SidecarValidationError("profile plan_id is not declared by manifest")
    run = indexes["runs"].get(record["run_id"])
    build = indexes["builds"].get(record["build_id"])
    case = indexes["cases"].get(record["case_id"])
    implementation = indexes["implementations"].get(record["implementation_id"])
    if None in (run, build, case, implementation):
        raise SidecarValidationError("profile record references an unknown identity")
    expected = {
        "schema_version": manifest.get("schema_version"),
        "campaign_id": manifest.get("campaign_id"),
        "manifest_sha256": canonical_sha256(manifest),
        "plan_sha256": canonical_sha256(plan),
        "group_id": profile_group_id(plan),
        "profile_id": profile_id(plan),
        "implementation_id": build.get("implementation_id"),
        "build_id": run.get("build_id"),
        "run_id": plan.get("run_id"),
        "binary_sha256": build.get("binary_sha256"),
        "build_stamp_sha256": build.get("build_stamp_sha256"),
        "provenance_sha256": run_provenance_sha256(implementation, build, run),
        "corpus": _expected_row_corpus(manifest),
        "case_id": plan.get("case_id"),
        "family": case.get("family"),
        "source_basis": case.get("source_basis"),
        "degree": case.get("degree"),
        "scope": plan.get("scope_contract_id"),
        "scope_contract_id": plan.get("scope_contract_id"),
        "mode": manifest.get("mode"),
        "fft_backend": build.get("fft_backend"),
        "executor": run.get("executor"),
        "affinity": run.get("affinity"),
        "environment": run.get("environment"),
        "allocator_identity_sha256": build.get("allocator_identity_sha256"),
        "profiler": plan.get("profiler"),
        "requested_profiler_configuration_sha256": plan.get("profiler", {}).get(
            "configuration_sha256"
        ),
        "process_shard": plan.get("process_shard"),
    }
    mismatch = next((key for key, item in expected.items() if record.get(key) != item), None)
    if mismatch is not None:
        raise SidecarValidationError(
            f"profile record {mismatch} disagrees with manifest"
        )


def validate_profile_record(
    value: Mapping[str, Any],
    *,
    manifest: Mapping[str, Any] | str | os.PathLike[str] | None = None,
    artifact_root: str | os.PathLike[str] | None = None,
) -> dict[str, Any]:
    """Validate one profile-artifact sidecar and optionally re-attest its file."""

    record = _exact_object(value, PROFILE_RECORD_KEYS, "profile record")
    if record["schema_version"] != SCHEMA_VERSION:
        raise SidecarValidationError("profile schema_version must be 0.4.0")
    if record["record_kind"] != "profile":
        raise SidecarValidationError("profile record_kind must be profile")
    for key in (
        "campaign_id",
        "plan_id",
        "implementation_id",
        "build_id",
        "run_id",
        "case_id",
        "family",
        "source_basis",
        "scope",
        "scope_contract_id",
        "affinity",
    ):
        _string(record[key], f"profile record.{key}")
    for key in (
        "manifest_sha256",
        "plan_sha256",
        "group_id",
        "profile_id",
        "binary_sha256",
        "build_stamp_sha256",
        "provenance_sha256",
        "timed_input_sha256",
        "input_inventory_sha256",
        "allocator_identity_sha256",
        "requested_profiler_configuration_sha256",
        "effective_profiler_configuration_sha256",
    ):
        _sha256(record[key], f"profile record.{key}")
    _validate_row_corpus(record["corpus"], "profile record.corpus")
    _integer(record["degree"], "profile record.degree")
    if record["scope"] != record["scope_contract_id"]:
        raise SidecarValidationError("profile scope and scope_contract_id disagree")
    if record["mode"] != "canonical":
        raise SidecarValidationError("profile mode must be canonical")
    _string(record["fft_backend"], "profile record.fft_backend")
    executor = _validate_executor(record["executor"], "profile record.executor")
    _validate_environment(record["environment"], "profile record.environment")
    profiler = _validate_profiler(record["profiler"], "profile record.profiler")
    shard = _validate_process_shard(
        record["process_shard"], "profile record.process_shard"
    )
    requested = record["requested_profiler_configuration_sha256"]
    effective = record["effective_profiler_configuration_sha256"]
    if requested != profiler["configuration_sha256"] or effective != requested:
        raise SidecarValidationError(
            "profile requested/effective configuration identities disagree"
        )
    derived_plan = _profile_plan_from_record(record)
    if record["group_id"] != profile_group_id(derived_plan):
        raise SidecarValidationError("profile group_id disagrees")
    if record["profile_id"] != profile_id(derived_plan):
        raise SidecarValidationError("profile profile_id disagrees")
    if record["correctness_passed"] is not True:
        raise SidecarValidationError("profile correctness_passed must be true")

    counters = _exact_object(
        record["hpx_counter_deltas"],
        HPX_COUNTER_KEY_SET,
        "profile hpx_counter_deltas",
    )
    for key, item in counters.items():
        if item is not None:
            if isinstance(item, bool) or not isinstance(item, int) or item < 0:
                raise SidecarValidationError(
                    f"profile hpx_counter_deltas.{key} must be a nonnegative integer"
                )
    if executor["kind"] != "hpx" and any(item is not None for item in counters.values()):
        if executor["kind"] == "sequenced":
            raise SidecarValidationError(
                "sequenced profiles are non-HPX and require all HPX counters null"
            )
        raise SidecarValidationError(
            "non-HPX profiles require all HPX counters null"
        )
    unavailable = _sorted_unique_strings(
        record["unavailable_evidence"], "profile unavailable_evidence"
    )
    expected_unavailable = sorted(
        f"hpx_counter_deltas.{key}" for key, item in counters.items() if item is None
    )
    if unavailable != expected_unavailable:
        raise SidecarValidationError(
            "profile unavailable_evidence must exactly name null HPX counters"
        )
    artifact = _validate_artifact_metadata(record["artifact"], "profile artifact")
    if shard["mpi_enabled"] and not _rank_aware(
        artifact["relative_path"], shard["rank"]
    ):
        raise SidecarValidationError("MPI profile artifact name must be rank-aware")
    if artifact_root is not None:
        expected_absolute = Path(artifact_root).absolute().joinpath(
            *PurePosixPath(artifact["relative_path"]).parts
        )
        if Path(artifact["absolute_path"]) != expected_absolute:
            raise SidecarValidationError(
                "profile artifact absolute path disagrees with artifact root"
            )
        attested = attest_profile_artifact(
            artifact["relative_path"],
            artifact_root,
            expected_size=artifact["bytes"],
            expected_sha256=artifact["sha256"],
        )
        if attested != artifact:
            raise SidecarValidationError("profile artifact paths disagree with attestation")
    if manifest is not None:
        _validate_profile_manifest_identity(record, _coerce_manifest(manifest))
    _timestamp(record["timestamp_utc"], "profile timestamp_utc")
    return record


def _read_sidecar(path: Path, expected_kind: str) -> dict[str, Any]:
    data = _read_attested_regular(path, f"{expected_kind} sidecar", max_bytes=MAX_SIDECAR_BYTES)
    record = _decode_json(data, str(path))
    if canonical_json_bytes(record) != data:
        raise SidecarValidationError(f"{path} is not canonical JSON plus newline")
    if record.get("record_kind") != expected_kind:
        raise SidecarValidationError(
            f"{path} record_kind must be {expected_kind}"
        )
    return record


def validate_rss_pair(
    records: Sequence[Mapping[str, Any]],
) -> tuple[dict[str, Any], dict[str, Any]]:
    """Validate and return one matched ``(control, case)`` RSS pair."""

    if len(records) != 2:
        raise SidecarValidationError("RSS pair must contain exactly two observations")
    validated = [validate_rss_record(record) for record in records]
    roles = {record["observation_role"] for record in validated}
    if roles != {"control", "case"}:
        raise SidecarValidationError("RSS pair must contain control and case roles")
    control = next(record for record in validated if record["observation_role"] == "control")
    case = next(record for record in validated if record["observation_role"] == "case")
    mismatch = next(
        (
            key
            for key in sorted(RSS_PAIR_INVARIANT_KEYS)
            if control[key] != case[key]
        ),
        None,
    )
    if mismatch is not None:
        raise SidecarValidationError(f"RSS pair invariant {mismatch} disagrees")
    if _validate_rss_argv(control) != _validate_rss_argv(case):
        raise SidecarValidationError("RSS pair argv invariant disagrees")
    if {control["logical_launch_index"], case["logical_launch_index"]} != {
        control["pair_index"] * 2,
        control["pair_index"] * 2 + 1,
    }:
        raise SidecarValidationError("RSS pair logical launch indices are not adjacent")
    return control, case


def load_rss_sidecars(
    manifest: Mapping[str, Any] | str | os.PathLike[str],
    directory: str | os.PathLike[str],
    *,
    allow_partial: bool = False,
) -> tuple[dict[str, Any], ...]:
    """Load the explicit RSS plan matrix without admitting timing/profile data."""

    campaign = _coerce_manifest(manifest)
    indexes = _manifest_indexes(campaign)
    root = Path(directory)
    if not root.is_dir():
        raise SidecarValidationError(f"RSS sidecar directory does not exist: {root}")
    if any(root.glob("*.profile.json")):
        raise SidecarValidationError(
            "RSS sidecar directory must be homogeneous; profile sidecars are present"
        )
    paths = sorted(root.glob("*.rss.json"))
    records = [
        validate_rss_record(_read_sidecar(path, "rss"), manifest=campaign)
        for path in paths
    ]
    for path, record in zip(paths, records, strict=True):
        if path.name != rss_sidecar_filename(record):
            raise SidecarValidationError(
                f"RSS sidecar filename is not identity-derived: {path.name}"
            )
    identities: set[tuple[str, int, str]] = set()
    for record in records:
        identity = (
            record["plan_id"],
            record["pair_index"],
            record["observation_role"],
        )
        if identity in identities:
            raise SidecarValidationError(f"duplicate RSS sidecar identity: {identity}")
        identities.add(identity)

    records_by_plan: dict[str, list[dict[str, Any]]] = defaultdict(list)
    for record in records:
        records_by_plan[record["plan_id"]].append(record)
    ordered: list[dict[str, Any]] = []
    for plan_id, plan in indexes["rss_plans"].items():
        planned = sorted(
            records_by_plan.get(plan_id, []), key=lambda item: item["logical_launch_index"]
        )
        observed_indices = [item["logical_launch_index"] for item in planned]
        if observed_indices != list(range(len(planned))):
            raise SidecarValidationError(
                f"RSS plan {plan_id} records are not a logical prefix"
            )
        expected_count = _integer(plan.get("pair_count"), f"RSS plan {plan_id}.pair_count", 1) * 2
        if len(planned) > expected_count:
            raise SidecarValidationError(f"RSS plan {plan_id} has excess records")
        if not allow_partial and len(planned) != expected_count:
            raise SidecarValidationError(f"RSS plan {plan_id} is incomplete")
        for offset in range(0, len(planned) - 1, 2):
            validate_rss_pair(planned[offset : offset + 2])
        ordered.extend(planned)
    undeclared = set(records_by_plan) - set(indexes["rss_plans"])
    if undeclared:
        raise SidecarValidationError(f"undeclared RSS plans: {sorted(undeclared)}")
    return tuple(ordered)


def _validate_profile_plan_rank_matrix(plans: Iterable[Mapping[str, Any]]) -> None:
    grouped: dict[str, list[Mapping[str, Any]]] = defaultdict(list)
    for plan in plans:
        grouped[profile_group_id(plan)].append(plan)
    for group_id, group in grouped.items():
        sizes = {plan["process_shard"]["size"] for plan in group}
        ranks = [plan["process_shard"]["rank"] for plan in group]
        if len(sizes) != 1 or len(ranks) != len(set(ranks)):
            raise SidecarValidationError(
                f"profile group {group_id} has inconsistent or duplicate ranks"
            )
        size = next(iter(sizes))
        if sorted(ranks) != list(range(size)):
            raise SidecarValidationError(
                f"profile group {group_id} plans do not cover ranks [0,{size})"
            )


def load_profile_sidecars(
    manifest: Mapping[str, Any] | str | os.PathLike[str],
    directory: str | os.PathLike[str],
    *,
    allow_partial: bool = False,
) -> tuple[dict[str, Any], ...]:
    """Load and re-attest the explicit profile artifact plan matrix."""

    campaign = _coerce_manifest(manifest)
    indexes = _manifest_indexes(campaign)
    plans = list(indexes["profile_plans"].values())
    _validate_profile_plan_rank_matrix(plans)
    root = Path(directory).absolute()
    if not root.is_dir():
        raise SidecarValidationError(f"profile sidecar directory does not exist: {root}")
    if any(root.glob("*.rss.json")):
        raise SidecarValidationError(
            "profile sidecar directory must be homogeneous; RSS sidecars are present"
        )
    located = [
        (
            path,
            validate_profile_record(
                _read_sidecar(path, "profile"),
                manifest=campaign,
                artifact_root=root,
            ),
        )
        for path in sorted(root.glob("*.profile.json"))
    ]
    by_plan: dict[str, tuple[Path, dict[str, Any]]] = {}
    artifact_paths: set[str] = set()
    profile_ids: set[str] = set()
    for sidecar_path, record in located:
        plan_id = record["plan_id"]
        if plan_id in by_plan:
            raise SidecarValidationError(f"duplicate profile sidecar for plan {plan_id}")
        rank = record["process_shard"]["rank"]
        if sidecar_path.name != profile_sidecar_filename(record):
            raise SidecarValidationError(
                f"profile sidecar filename is not identity-derived: {sidecar_path.name}"
            )
        if record["process_shard"]["mpi_enabled"] and not _rank_aware(
            sidecar_path.name, rank
        ):
            raise SidecarValidationError("MPI profile sidecar name must be rank-aware")
        relative_artifact = record["artifact"]["relative_path"]
        if relative_artifact in artifact_paths:
            raise SidecarValidationError("profile records share an artifact path")
        if record["profile_id"] in profile_ids:
            raise SidecarValidationError("duplicate profile_id")
        artifact_paths.add(relative_artifact)
        profile_ids.add(record["profile_id"])
        by_plan[plan_id] = (sidecar_path, record)
    undeclared = set(by_plan) - set(indexes["profile_plans"])
    if undeclared:
        raise SidecarValidationError(f"undeclared profile plans: {sorted(undeclared)}")
    missing = set(indexes["profile_plans"]) - set(by_plan)
    if missing and not allow_partial:
        raise SidecarValidationError(f"profile campaign is incomplete: {sorted(missing)}")
    return tuple(by_plan[plan_id][1] for plan_id in indexes["profile_plans"] if plan_id in by_plan)
