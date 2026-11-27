#!/usr/bin/env python3
"""Exact frozen-adapter identities and build-stamp helpers."""

from __future__ import annotations

from dataclasses import dataclass
import hashlib
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
from typing import Any, Iterable
import dependency_provenance as provenance


class FrozenAdapterError(RuntimeError):
    """Frozen source, install, or adapter evidence is inconsistent."""


_SHA256 = re.compile(r"[0-9a-f]{64}\Z")
_COMMIT = re.compile(r"[0-9a-f]{40}\Z")
# Compatibility name: reproducibility binds the resolved executable bytes below.
_TRUSTED_GIT = Path(shutil.which("git") or "git").resolve(strict=True)
_SAFE_RELEASE_FLAG_VECTORS = {
    ("-O3", "-DNDEBUG"),
    ("-O3", "-DNDEBUG", "-march=native"),
}
_BUILD_CACHE_KEYS = {
    "CMAKE_AR": "ar",
    "BUILD_SHARED_LIBS": "build_shared_libs",
    "CMAKE_BUILD_TYPE": "build_type",
    "CMAKE_CXX_COMPILER": "cxx_compiler",
    "CMAKE_CXX_COMPILER_LAUNCHER": "cxx_compiler_launcher",
    "CMAKE_CXX_COMPILER_AR": "cxx_compiler_ar",
    "CMAKE_CXX_COMPILER_RANLIB": "cxx_compiler_ranlib",
    "CMAKE_CXX_FLAGS": "cxx_flags",
    "CMAKE_CXX_FLAGS_RELEASE": "cxx_flags_release",
    "CMAKE_DISABLE_FIND_PACKAGE_MPI": "disable_find_package_mpi",
    "CMAKE_EXE_LINKER_FLAGS": "exe_linker_flags",
    "CMAKE_EXE_LINKER_FLAGS_RELEASE": "exe_linker_flags_release",
    "CMAKE_INTERPROCEDURAL_OPTIMIZATION": "interprocedural_optimization",
    "CMAKE_MAKE_PROGRAM": "make_program",
    "CMAKE_MODULE_LINKER_FLAGS": "module_linker_flags",
    "CMAKE_MODULE_LINKER_FLAGS_RELEASE": "module_linker_flags_release",
    "CMAKE_RANLIB": "ranlib",
    "CMAKE_SHARED_LINKER_FLAGS": "shared_linker_flags",
    "CMAKE_SHARED_LINKER_FLAGS_RELEASE": "shared_linker_flags_release",
}
_BUILD_EVIDENCE_FILES = (
    "CMakeCache.txt",
    "build.ninja",
    "CMakeFiles/rules.ninja",
)
_SAFE_COMPILE_EXTRAS = {
    "-fPIC",
    "-fPIE",
    "-fconcepts",
    "-fcoroutines",
    "-fno-associative-math",
    "-fno-fast-math",
    "-fno-finite-math-only",
    "-fno-omit-frame-pointer",
    "-fno-reciprocal-math",
    "-fno-unsafe-math-optimizations",
    "-frounding-math",
    "-fsigned-zeros",
    "-ftrapping-math",
    "-fvisibility=hidden",
    "-fvisibility-inlines-hidden",
    "-ffp-contract=off",
    "-pedantic-errors",
    "-pipe",
    "-pthread",
    "-std=c++23",
    "-std=gnu++23",
}
_IPO_FLAGS = {"-flto", "-flto=auto", "-fno-fat-lto-objects"}
_UNSAFE_NUMERICAL_FLAGS = {
    "-fassociative-math",
    "-fapprox-func",
    "-fcx-limited-range",
    "-fexcess-precision=fast",
    "-ffast-math",
    "-ffinite-math-only",
    "-ffp-contract=fast",
    "-ffp-contract=on",
    "-fno-rounding-math",
    "-fno-signed-zeros",
    "-fno-trapping-math",
    "-freciprocal-math",
    "-funsafe-math-optimizations",
}
_UNSAFE_DEFINITION_FRAGMENTS = (
    "FAST_MATH",
    "FINITE_MATH",
    "FP_CONTRACT",
    "UNSAFE_MATH",
)
_COMPILE_RULE_SUFFIX_TOKENS = {
    "$DEP_FILE",
    "$DYNDEP_MODULE_MAP_FILE",
    "$in",
    "$out",
    "-MD",
    "-MF",
    "-MT",
    "-c",
    "-fdeps-format=p1689r5",
    "-fmodule-mapper=$DYNDEP_MODULE_MAP_FILE",
    "-fmodules-ts",
    "-o",
    "-x",
    "c++",
}
_SCAN_RULE_SUFFIX_TOKENS = {
    "$DEP_FILE",
    "$DYNDEP_INTERMEDIATE_FILE",
    "$OBJ_FILE",
    "$PREPROCESSED_OUTPUT_FILE",
    "$in",
    "-E",
    "-MD",
    "-MF",
    "-MT",
    "-fdeps-file=$DYNDEP_INTERMEDIATE_FILE",
    "-fdeps-format=p1689r5",
    "-fdeps-target=$OBJ_FILE",
    "-fmodules-ts",
    "-o",
    "-x",
    "c++",
}


@dataclass(frozen=True)
class NinjaExecutableProducerPolicy:
    """One exact executable output and a required TU in its dependency closure."""

    target_output: str
    translation_unit: Path
    require_exact_direct_object_set: bool = False


@dataclass(frozen=True)
class _NinjaEdge:
    outputs: tuple[str, ...]
    rule: str
    inputs: tuple[str, ...]
    variables: dict[str, str]


_ADAPTER_SOURCE_NAMES = {
    "CMakeLists.txt",
    "ValidateSha256.cmake",
    "api_0_2.cpp",
    "api_0_2.hpp",
    "api_0_3.cpp",
    "api_0_3.hpp",
    "api_0_4.cpp",
    "api_0_4.hpp",
    "api_common.hpp",
    "frozen_adapter_main.hpp",
    "frozen_adapter_math.hpp",
}
_NEUTRAL_SOURCE_NAMES = {
    "nlft_bench_contract.hpp",
    "nlft_bench_exchange.hpp",
    "nlft_bench_glaze.hpp",
    "nlft_bench_hash.hpp",
    "nlft_bench_file_io.hpp",
    "nlft_bench_input_bundle.hpp",
    "nlft_bench_measurement.hpp",
    "nlft_bench_process.hpp",
    "nlft_bench_schema_io.hpp",
}

_SYSTEM_ALLOCATOR_DESCRIPTOR = {
    "schema_version": "nlft-allocator-1",
    "kind": "system",
    "provider": "libc",
    "version": "system-default",
    "library": None,
    "configuration": {},
}


def system_allocator_descriptor() -> dict[str, Any]:
    """Return the closed allocator descriptor used by frozen baselines."""

    return {
        **_SYSTEM_ALLOCATOR_DESCRIPTOR,
        "configuration": dict(_SYSTEM_ALLOCATOR_DESCRIPTOR["configuration"]),
    }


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


def normalize_release_flags(value: Iterable[str]) -> list[str]:
    """Return one safe ordered compiler flag vector."""

    result = list(value)
    if tuple(result) not in _SAFE_RELEASE_FLAG_VECTORS:
        raise FrozenAdapterError("release flags vector is not an approved certified vector")
    return result


def dependency_tree_records(root: Path) -> list[dict[str, str]]:
    """Hash every regular file and symlink in an exact installed tree."""

    root = root.resolve()
    if not root.is_dir():
        raise FrozenAdapterError("installed dependency root is invalid")
    records: list[dict[str, str]] = []
    for path in sorted(root.rglob("*"), key=lambda item: item.relative_to(root).as_posix()):
        relative = path.relative_to(root).as_posix()
        if path.is_symlink():
            target = os.readlink(path)
            digest = hashlib.sha256(os.fsencode(target)).hexdigest()
            try:
                resolved_target = path.resolve(strict=True)
            except (OSError, RuntimeError) as error:
                raise FrozenAdapterError(
                    f"dependency symlink target is unavailable: {relative}"
                ) from error
            if not resolved_target.is_file():
                raise FrozenAdapterError(
                    f"dependency symlink target is not a file: {relative}"
                )
            records.append(
                {
                    "path": relative,
                    "kind": "symlink",
                    "sha256": digest,
                    "target": target,
                    "target_sha256": _sha256_file(resolved_target),
                }
            )
        elif path.is_file():
            records.append(
                {"path": relative, "kind": "file", "sha256": _sha256_file(path)}
            )
        elif not path.is_dir():
            raise FrozenAdapterError(
                f"unsupported installed dependency entry: {path}"
            )
    if not records:
        raise FrozenAdapterError("installed dependency set is empty")
    return records


def _read_cmake_cache(path: Path) -> dict[str, str]:
    try:
        lines = path.read_text(errors="strict").splitlines()
    except (OSError, UnicodeError) as error:
        raise FrozenAdapterError(f"cannot read CMake cache: {path}") from error
    values: dict[str, str] = {}
    for line in lines:
        if not line or line.startswith(("#", "//")) or "=" not in line:
            continue
        key_and_type, value = line.split("=", 1)
        key = key_and_type.split(":", 1)[0]
        if key in _BUILD_CACHE_KEYS:
            if key in values:
                raise FrozenAdapterError(f"duplicate CMake cache entry: {key}")
            values[key] = value
    if set(values) != set(_BUILD_CACHE_KEYS):
        raise FrozenAdapterError("CMake cache omits required effective build fields")
    return {_BUILD_CACHE_KEYS[key]: values[key] for key in _BUILD_CACHE_KEYS}


def _parse_flag_value(value: str, where: str) -> list[str]:
    try:
        tokens = shlex.split(value, posix=True)
    except ValueError as error:
        raise FrozenAdapterError(f"{where} is not shell-tokenizable") from error
    return tokens


def _allowed_compile_extra(
    flag: str, *, interprocedural_optimization: bool, openmp: bool
) -> bool:
    if (
        flag in _UNSAFE_NUMERICAL_FLAGS
        or flag.startswith("-O")
        or flag.startswith(("-Wp,", "-Wa,", "-Wl,"))
    ):
        return False
    if flag in _IPO_FLAGS:
        return interprocedural_optimization
    if flag == "-fopenmp":
        return openmp
    return (
        flag in _SAFE_COMPILE_EXTRAS
        or re.fullmatch(r"-W[A-Za-z0-9_+.,=:-]+", flag) is not None
        or re.fullmatch(r"-fdiagnostics-color=(?:always|auto|never)", flag)
        is not None
        or re.fullmatch(
            r"-f(?:concepts-diagnostics-depth|constexpr-depth|"
            r"constexpr-ops-limit|template-depth)=[0-9]+",
            flag,
        )
        is not None
    )


def _definition_tokens(value: str, where: str) -> list[str]:
    try:
        tokens = shlex.split(value, posix=True)
    except ValueError as error:
        raise FrozenAdapterError(f"{where} is not shell-tokenizable") from error
    for token in tokens:
        match = re.fullmatch(r"-D([A-Za-z_][A-Za-z0-9_]*)(?:=(.*))?", token)
        if match is None or any(
            fragment in match.group(1).upper()
            for fragment in _UNSAFE_DEFINITION_FRAGMENTS
        ):
            raise FrozenAdapterError(f"{where} contains an unapproved definition")
    return tokens


def _include_tokens(value: str, where: str) -> tuple[list[str], list[str]]:
    tokens = _parse_flag_value(value, where)
    paths: list[str] = []
    index = 0
    while index < len(tokens):
        token = tokens[index]
        if token in {"-I", "-iquote", "-isystem"}:
            index += 1
            if index == len(tokens):
                raise FrozenAdapterError(f"{where} has a missing include path")
            path = tokens[index]
        elif token.startswith("-I") and len(token) > 2:
            path = token[2:]
        elif token.startswith("-iquote") and len(token) > len("-iquote"):
            path = token[len("-iquote") :]
        elif token.startswith("-isystem") and len(token) > len("-isystem"):
            path = token[len("-isystem") :]
        else:
            raise FrozenAdapterError(f"{where} contains a non-include option")
        if not path or path.startswith("-"):
            raise FrozenAdapterError(f"{where} contains an invalid include path")
        paths.append(path)
        index += 1
    return tokens, paths


def _link_value_tokens(value: str, where: str, *, paths_only: bool) -> list[str]:
    tokens = _parse_flag_value(value, where)
    if paths_only and tokens:
        raise FrozenAdapterError(
            f"{where} contains an unsupported library search path"
        )
    for token in tokens:
        if token in {"-pthread", "-fopenmp"}:
            raise FrozenAdapterError(
                f"{where} selects an implicit runtime library"
            )
        if (
            token in _UNSAFE_NUMERICAL_FLAGS
            or token.startswith("-O")
            or token.startswith("-f")
            and token not in {"-fopenmp"}
        ):
            raise FrozenAdapterError(f"{where} contains an unsafe compiler option")
        if not paths_only and token.startswith("-") and not (
            re.fullmatch(r"-l[A-Za-z0-9_+.-]+", token) is not None
            or token
            in {
                "-Wl,--as-needed",
                "-Wl,--enable-new-dtags",
                "-Wl,--no-as-needed",
            }
            or token.startswith("-Wl,-rpath,")
        ):
            raise FrozenAdapterError(f"{where} contains an unapproved linker option")
    return tokens


def _resolved_roots(values: Iterable[Path], where: str) -> tuple[Path, ...]:
    roots = []
    for value in values:
        if not value.is_dir():
            raise FrozenAdapterError(f"{where} contains an invalid root")
        resolved = value.resolve()
        if resolved not in roots:
            roots.append(resolved)
    if not roots:
        raise FrozenAdapterError(f"{where} is empty")
    return tuple(roots)


def _is_below(path: Path, roots: Iterable[Path]) -> bool:
    return any(path == root or root in path.parents for root in roots)


def _edge_path(
    encoded: str,
    *,
    build_dir: Path,
    roots: tuple[Path, ...],
    expect_directory: bool,
    where: str,
) -> Path:
    lexical = Path(encoded)
    candidate = lexical if lexical.is_absolute() else build_dir / lexical
    try:
        resolved = candidate.resolve(strict=True)
    except OSError as error:
        raise FrozenAdapterError(f"{where} references a missing path") from error
    if (
        (expect_directory and not resolved.is_dir())
        or (not expect_directory and not resolved.is_file())
        or not _is_below(resolved, roots)
    ):
        raise FrozenAdapterError(f"{where} is outside the attested roots")
    return resolved


def _system_runtime_roots(compiler: Path) -> tuple[Path, ...]:
    prefix = compiler.resolve().parent.parent
    candidates = (
        Path("/lib"),
        Path("/lib64"),
        Path("/usr/lib"),
        Path("/usr/lib64"),
        prefix / "lib",
        prefix / "lib64",
    )
    return tuple(
        dict.fromkeys(
            candidate.resolve()
            for candidate in candidates
            if candidate.is_dir()
        )
    )


def _compiler_runtime_library(name: str, compiler: Path) -> Path:
    for suffix in (".so", ".a", ".dylib"):
        filename = f"lib{name}{suffix}"
        output = _command_first_line(
            [str(compiler.resolve()), f"-print-file-name={filename}"],
            f"compiler runtime -l{name}",
        )
        if output == filename:
            continue
        path = Path(output)
        try:
            if not path.is_absolute():
                raise OSError("compiler returned a relative runtime path")
            lexical = path.parent.resolve(strict=True) / path.name
        except OSError as error:
            raise FrozenAdapterError(
                f"compiler runtime -l{name} is missing"
            ) from error
        if not os.path.lexists(lexical) or not lexical.is_file():
            raise FrozenAdapterError(f"compiler runtime -l{name} is unavailable")
        return lexical
    raise FrozenAdapterError(f"compiler cannot resolve runtime -l{name}")


def _linker_script_tokens(contents: bytes, where: Path) -> list[str] | None:
    if contents.startswith((b"\x7fELF", b"!<arch>\n")):
        return None
    if contents[:4] in {
        b"\xca\xfe\xba\xbe",
        b"\xcf\xfa\xed\xfe",
        b"\xce\xfa\xed\xfe",
        b"\xfe\xed\xfa\xcf",
        b"\xfe\xed\xfa\xce",
    }:
        return None
    try:
        text = contents.decode("ascii")
    except UnicodeDecodeError:
        return None
    without_comments = re.sub(r"/[*].*?[*]/", " ", text, flags=re.DOTALL)
    if "/*" in without_comments or "*/" in without_comments:
        raise FrozenAdapterError(f"runtime linker script has an invalid comment: {where}")
    pattern = re.compile(r"-l[A-Za-z0-9_+.-]+|[A-Za-z0-9_+./:=-]+|[(),;]")
    tokens: list[str] = []
    position = 0
    for match in pattern.finditer(without_comments):
        if without_comments[position : match.start()].strip():
            raise FrozenAdapterError(
                f"runtime linker script has unsupported syntax: {where}"
            )
        tokens.append(match.group())
        position = match.end()
    if without_comments[position:].strip() or not tokens:
        raise FrozenAdapterError(f"runtime linker script is unsupported: {where}")
    return tokens


def _linker_script_references(contents: bytes, where: Path) -> list[str] | None:
    tokens = _linker_script_tokens(contents, where)
    if tokens is None:
        return None
    references: list[str] = []
    position = 0

    def skip_group() -> None:
        nonlocal position
        if position >= len(tokens) or tokens[position] != "(":
            raise FrozenAdapterError(
                f"runtime linker script directive is malformed: {where}"
            )
        depth = 0
        while position < len(tokens):
            token = tokens[position]
            position += 1
            if token == "(":
                depth += 1
            elif token == ")":
                depth -= 1
                if depth == 0:
                    return
        raise FrozenAdapterError(f"runtime linker script is unbalanced: {where}")

    def parse_inputs() -> None:
        nonlocal position
        if position >= len(tokens) or tokens[position] != "(":
            raise FrozenAdapterError(
                f"runtime linker script input directive is malformed: {where}"
            )
        position += 1
        while position < len(tokens) and tokens[position] != ")":
            token = tokens[position]
            position += 1
            if token in {",", ";"}:
                continue
            if token == "AS_NEEDED":
                parse_inputs()
                continue
            if token in {"(", ")"}:
                raise FrozenAdapterError(
                    f"runtime linker script input list is malformed: {where}"
                )
            references.append(token)
        if position >= len(tokens) or tokens[position] != ")":
            raise FrozenAdapterError(f"runtime linker script is unbalanced: {where}")
        position += 1

    saw_inputs = False
    while position < len(tokens):
        directive = tokens[position]
        position += 1
        if directive in {",", ";"}:
            continue
        if directive in {"OUTPUT_ARCH", "OUTPUT_FORMAT"}:
            skip_group()
        elif directive in {"GROUP", "INPUT"}:
            parse_inputs()
            saw_inputs = True
        else:
            raise FrozenAdapterError(
                f"runtime linker script directive is unsupported: {where}"
            )
    if not saw_inputs or not references:
        raise FrozenAdapterError(f"runtime linker script has no inputs: {where}")
    return references


def _runtime_library_evidence(token: str, compiler: Path) -> dict[str, Any]:
    name = token[2:]
    root = _compiler_runtime_library(name, compiler)
    closure: list[dict[str, str]] = []
    visited: set[Path] = set()
    active: set[Path] = set()

    def lexical_path(path: Path, *, where: str) -> Path:
        candidate = Path(os.path.abspath(path))
        try:
            lexical = candidate.parent.resolve(strict=True) / candidate.name
        except OSError as error:
            raise FrozenAdapterError(f"{where} is missing") from error
        if not os.path.lexists(lexical):
            raise FrozenAdapterError(f"{where} is missing")
        return lexical

    def resolve_reference(reference: str, parent: Path) -> Path:
        if reference.startswith("-l"):
            nested_name = reference[2:]
            return _compiler_runtime_library(nested_name, compiler)
        candidate = Path(reference)
        if not reference or reference.startswith("-"):
            raise FrozenAdapterError(
                "runtime linker script contains an invalid file reference"
            )
        lexical = candidate if candidate.is_absolute() else parent / candidate
        return lexical_path(lexical, where="runtime linker script reference")

    def visit(path: Path) -> None:
        lexical = lexical_path(path, where="runtime linker script entry")
        if lexical in active:
            raise FrozenAdapterError("runtime dependency closure contains a cycle")
        if lexical in visited:
            return
        active.add(lexical)
        if lexical.is_symlink():
            target = os.readlink(lexical)
            target_bytes = os.fsencode(target)
            closure.append(
                {
                    "kind": "symlink",
                    "resolved_path": str(lexical),
                    "target": target,
                    "sha256": hashlib.sha256(target_bytes).hexdigest(),
                }
            )
            target_path = Path(target)
            target_entry = (
                target_path
                if target_path.is_absolute()
                else lexical.parent / target_path
            )
            visit(target_entry)
            active.remove(lexical)
            visited.add(lexical)
            return
        if not lexical.is_file():
            raise FrozenAdapterError("runtime dependency is not a regular file")
        contents = lexical.read_bytes()
        references = _linker_script_references(contents, lexical)
        closure.append(
            {
                "kind": "linker_script" if references is not None else "terminal",
                "resolved_path": str(lexical),
                "sha256": hashlib.sha256(contents).hexdigest(),
            }
        )
        if references is not None:
            for reference in references:
                visit(resolve_reference(reference, lexical.parent))
        active.remove(lexical)
        visited.add(lexical)

    visit(root)
    return {
        "path": token,
        "resolved_path": str(root),
        "sha256": closure[0]["sha256"],
        "closure": closure,
    }


def _hpx_link_option_evidence(
    edge: _NinjaEdge, dependency_roots: tuple[Path, ...], compiler: Path,
) -> dict[str, Any]:
    """Bind the known GNU/Linux HPX executable options to their imported targets.

    This deliberately recognizes one package contract, not arbitrary CMake
    expressions or arbitrary options found in an installed file. The package
    files are also checked against the caller's dependency inventory below.
    """
    if not edge.rule.startswith("CXX_EXECUTABLE_LINKER"):
        raise FrozenAdapterError("HPX link options require an executable producer")
    operands = _link_value_tokens(
        edge.variables.get("LINK_LIBRARIES", ""), "HPX link operands", paths_only=False,
    )
    linked = {Path(token).resolve() for token in operands if Path(token).is_absolute()}

    def property_value(text: str, target: str, name: str) -> str:
        blocks = re.findall(
            r"set_target_properties\(" + re.escape(target)
            + r" PROPERTIES\s*\n(.*?)\n\s*\)", text, re.DOTALL,
        )
        values = re.findall(r'^\s*' + name + r' "([^"\n]*)"\s*$', blocks[0], re.MULTILINE) if len(blocks) == 1 else []
        if len(values) != 1:
            raise FrozenAdapterError("HPX imported target declaration is missing or ambiguous")
        return values[0].replace(r"\$", "$")

    candidates = []
    for root in dependency_roots:
        for lib in ("lib", "lib64"):
            config = root / lib / "cmake/HPX"
            imports = config / "HPXInternalTargets-release.cmake"
            if not imports.is_file():
                continue
            text = imports.read_text()
            full = property_value(text, "HPXInternal::hpx_full", "IMPORTED_LOCATION_RELEASE")
            full = full.replace("${_IMPORT_PREFIX}", str(root))
            if Path(full).is_absolute() and Path(full).resolve() in linked:
                candidates.append((root, config, text))
    if len(candidates) != 1:
        raise FrozenAdapterError("HPX link options lack one declared linked package")
    root, config, imports = candidates[0]
    files = (config / "HPXInternalTargets.cmake", config / "HPXInternalTargets-release.cmake")
    if any(not path.is_file() or not path.resolve().is_relative_to(root) for path in files):
        raise FrozenAdapterError("HPX imported target declaration escapes its dependency root")
    text = files[0].read_text()
    for target in ("hpx_full", "hpx_core", "hpx_init"):
        value = property_value(imports, "HPXInternal::" + target, "IMPORTED_LOCATION_RELEASE")
        path = Path(value.replace("${_IMPORT_PREFIX}", str(root)))
        if not path.is_absolute() or not path.is_file() or not path.resolve().is_relative_to(root) or path.resolve() not in linked:
            raise FrozenAdapterError("HPX imported runtime does not match the linked package")
    public_options = property_value(text, "HPXInternal::hpx_public_flags", "INTERFACE_LINK_OPTIONS")
    private_options = property_value(text, "HPXInternal::hpx_private_flags", "INTERFACE_LINK_OPTIONS")
    expected_private = ";".join(
        f"$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,{kind}>:{flag}>"
        for flag in ("-Wl,-z,defs", "-fvisibility=hidden")
        for kind in ("SHARED_LIBRARY", "EXECUTABLE")
    )
    full_dependencies = property_value(text, "HPXInternal::hpx_full", "INTERFACE_LINK_LIBRARIES").split(";")
    init_dependencies = property_value(text, "HPXInternal::hpx_init", "INTERFACE_LINK_LIBRARIES").split(";")
    if (
        public_options != "-pthread" or private_options != expected_private
        or "HPXInternal::hpx_public_flags" not in full_dependencies
        or "$<LINK_ONLY:HPXInternal::hpx_full>" not in init_dependencies
        or "$<LINK_ONLY:HPXInternal::hpx_private_flags>" not in init_dependencies
    ):
        raise FrozenAdapterError("HPX imported link option contract is unsupported")
    try:
        identity = provenance._compiler_identity(compiler)
        specs = subprocess.run(
            [str(compiler.resolve()), "-dumpspecs"], check=True, capture_output=True, text=True,
        ).stdout
    except (OSError, subprocess.CalledProcessError, provenance.CampaignRunError) as error:
        raise FrozenAdapterError("cannot inspect HPX pthread compiler contract") from error
    lib_specs = re.findall(r"^\*lib:\n([^\n]+)", specs, re.MULTILINE)
    if (
        identity["id"] != "GNU" or "linux" not in identity["target"]
        or len(lib_specs) != 1 or lib_specs[0].count("%{pthread:-lpthread}") != 1
    ):
        raise FrozenAdapterError("HPX pthread compiler runtime expansion is unsupported")
    return {
        "target_output": edge.variables.get("TARGET_FILE"),
        "options": ["-pthread", "-Wl,-z,defs", "-fvisibility=hidden"],
        "package_files": _file_records(files),
        "compiler": {"path": str(compiler.resolve()), "sha256": _sha256_file(compiler), **identity},
        "compiler_specs_sha256": hashlib.sha256(specs.encode()).hexdigest(),
        "pthread_expansion": "-lpthread",
        "runtime_libraries": [
            _runtime_library_evidence(token, compiler) for token in ("-lpthread", "-lc")
        ],
    }


def _rule_tokens(command: str, where: str) -> list[str]:
    try:
        tokens = shlex.split(command, posix=True)
    except ValueError as error:
        raise FrozenAdapterError(f"{where} is not shell-tokenizable") from error
    if not tokens:
        raise FrozenAdapterError(f"{where} is empty")
    if any(
        token.startswith("@")
        or token in _UNSAFE_NUMERICAL_FLAGS
        or token.startswith("-O")
        for token in tokens
    ):
        raise FrozenAdapterError(f"{where} injects an unsafe or indirect option")
    return tokens


def _validate_compile_or_scan_rule(
    rule_name: str, command: str, compiler: str
) -> None:
    tokens = _rule_tokens(command, rule_name)
    if rule_name.startswith("CXX_COMPILER"):
        allowed_compilers = {
            compiler,
            "${LAUNCHER}${CODE_CHECK}" + compiler,
            "$LAUNCHER$CODE_CHECK" + compiler,
        }
        suffix = _COMPILE_RULE_SUFFIX_TOKENS
        required_tail = ["-o", "$out", "-c", "$in"]
    else:
        allowed_compilers = {compiler}
        suffix = _SCAN_RULE_SUFFIX_TOKENS
        required_tail = ["-o", "$PREPROCESSED_OUTPUT_FILE"]
    if (
        tokens[0] not in allowed_compilers
        or tokens[1:4] != ["$DEFINES", "$INCLUDES", "$FLAGS"]
        or tokens[-len(required_tail) :] != required_tail
        or any(token not in suffix for token in tokens[4:])
    ):
        raise FrozenAdapterError(
            f"build tree {rule_name} has a launcher, wrong compiler, or non-CMake option"
        )


def _validate_dyndep_rule(rule_name: str, command: str, cmake: str) -> None:
    try:
        tokens = shlex.split(command, posix=True)
    except ValueError as error:
        raise FrozenAdapterError(f"{rule_name} is not shell-tokenizable") from error
    if (
        len(tokens) != 8
        or tokens[0:3] != [cmake, "-E", "cmake_ninja_dyndep"]
        or re.fullmatch(r"--tdi=[^@$]+/CXXDependInfo[.]json", tokens[3]) is None
        or tokens[4:7] != ["--lang=CXX", "--modmapfmt=gcc", "--dd=$out"]
        or tokens[7] != "@$out.rsp"
    ):
        raise FrozenAdapterError(
            f"build tree {rule_name} is not the fixed CMake dyndep response command"
        )


def _validate_link_rule(
    rule_name: str,
    command: str,
    compiler: str,
    cmake: str,
    archive: str,
    ranlib: str,
) -> None:
    if rule_name.startswith("CXX_EXECUTABLE_LINKER"):
        tokens = _rule_tokens(command, rule_name)
        expected = [
            "$PRE_LINK",
            "&&",
            compiler,
            "$FLAGS",
            "$LINK_FLAGS",
            "$in",
            "-o",
            "$TARGET_FILE",
            "$LINK_PATH",
            "$LINK_LIBRARIES",
            "&&",
            "$POST_BUILD",
        ]
        if tokens != expected:
            raise FrozenAdapterError(
                f"build tree {rule_name} has a launcher, wrong compiler, or injected option"
            )
        return
    if rule_name.startswith("CXX_STATIC_LIBRARY_LINKER"):
        tokens = _rule_tokens(command, rule_name)
        if (
            len(tokens) != 18
            or tokens[0:3] != ["$PRE_LINK", "&&", cmake]
            or tokens[3:8] != ["-E", "rm", "-f", "$TARGET_FILE", "&&"]
            or tokens[8] != archive
            or tokens[9:14]
            != ["qc", "$TARGET_FILE", "$LINK_FLAGS", "$in", "&&"]
            or tokens[14] != ranlib
            or tokens[15:] != ["$TARGET_FILE", "&&", "$POST_BUILD"]
        ):
            raise FrozenAdapterError(
                f"build tree {rule_name} is not the fixed CMake static-link command"
            )
        return
    raise FrozenAdapterError(
        f"build tree {rule_name} is incompatible with a static build"
    )


def _ninja_logical_lines(value: str) -> list[str]:
    logical: list[str] = []
    pending = ""
    for raw in value.splitlines():
        line = pending + raw.lstrip() if pending else raw
        if line.endswith("$"):
            pending = line[:-1]
            continue
        logical.append(line)
        pending = ""
    if pending:
        raise FrozenAdapterError("build.ninja has an incomplete continuation")
    return logical


def _ninja_edges(value: str) -> list[_NinjaEdge]:
    edges: list[_NinjaEdge] = []
    current: _NinjaEdge | None = None
    for line in _ninja_logical_lines(value):
        if line.startswith("build "):
            match = re.fullmatch(
                r"build ([^:]+):[ \t]+([^ \t]+)(?:[ \t]+(.*))?",
                line,
            )
            if match is None:
                current = None
                continue
            output_tokens = tuple(
                token
                for token in match.group(1).split()
                if token not in {"|", "||"}
            )
            if not output_tokens:
                current = None
                continue
            all_inputs = (match.group(3) or "").split()
            separator = next(
                (
                    index
                    for index, token in enumerate(all_inputs)
                    if token in {"|", "||"}
                ),
                len(all_inputs),
            )
            input_tokens = tuple(all_inputs[:separator])
            current = _NinjaEdge(
                output_tokens, match.group(2), input_tokens, {}
            )
            edges.append(current)
            continue
        variable = re.fullmatch(r"[ \t]+([A-Z][A-Z0-9_]*) = ?(.*)", line)
        if variable is not None and current is not None:
            name, encoded = variable.groups()
            current.variables[name] = encoded
    if not edges:
        raise FrozenAdapterError("build.ninja contains no build edges")
    return edges


def _selected_ninja_edges(
    edges: list[_NinjaEdge], expected_output: str | None, *, build_dir: Path
) -> list[_NinjaEdge]:
    """Return the dependency closure for one selected output, or all C++ edges."""

    if expected_output is None:
        return [edge for edge in edges if edge.rule.startswith("CXX_")]
    def producer_path(encoded: str) -> Path:
        path = Path(encoded)
        try:
            return (path if path.is_absolute() else build_dir / path).resolve()
        except (OSError, RuntimeError) as error:
            raise FrozenAdapterError("build.ninja producer path cannot be resolved") from error

    producers: dict[Path, list[int]] = {}
    for index, edge in enumerate(edges):
        for output in edge.outputs:
            producers.setdefault(producer_path(output), []).append(index)
    selected: set[int] = set()
    visiting: set[int] = set()

    def visit(output: str) -> None:
        candidates = producers.get(producer_path(output), [])
        if not candidates:
            return
        if len(candidates) != 1:
            raise FrozenAdapterError(
                "build.ninja selected dependency has ambiguous producers"
            )
        index = candidates[0]
        if index in visiting:
            raise FrozenAdapterError("build.ninja selected dependency has cyclic producers")
        if index in selected:
            return
        visiting.add(index)
        for input_path in edges[index].inputs:
            visit(input_path)
        # CMake puts linked archives in Ninja's implicit dependency list,
        # rather than $in. Follow their concrete link operands as producers;
        # unrelated order-only targets remain outside this selected closure.
        for operand in _link_value_tokens(
            edges[index].variables.get("LINK_LIBRARIES", ""),
            "selected archive dependencies", paths_only=False,
        ):
            if not operand.startswith("-") and producer_path(operand) in producers:
                visit(operand)
        visiting.remove(index)
        selected.add(index)

    visit(expected_output)
    if not selected:
        raise FrozenAdapterError("build.ninja expected executable has no producer")
    return [edge for index, edge in enumerate(edges) if index in selected]


def _edge_artifact_evidence(
    build_ninja: str,
    rule_roles: dict[str, set[str]],
    *,
    build_dir: Path,
    attested_compile_roots: tuple[Path, ...],
    expected_executable_output: str | None,
    expected_executable_producer: NinjaExecutableProducerPolicy | None,
) -> dict[str, Any]:
    artifacts: list[dict[str, Any]] = []
    expected_executable_edges: list[_NinjaEdge] = []
    compile_inputs: list[dict[str, str]] = []
    object_producers: dict[str, dict[str, str]] = {}
    archive_edges: list[tuple[_NinjaEdge, str]] = []
    executable_edges: list[tuple[_NinjaEdge, str]] = []
    if expected_executable_output is not None and expected_executable_producer is not None:
        raise FrozenAdapterError("expected executable policies are mutually exclusive")
    expected_output = (
        expected_executable_producer.target_output
        if expected_executable_producer is not None
        else expected_executable_output
    )
    edges = _selected_ninja_edges(_ninja_edges(build_ninja), expected_output, build_dir=build_dir)

    def artifact_output(edge: _NinjaEdge, suffixes: tuple[str, ...] | None) -> str:
        candidates = [
            output
            for output in edge.outputs
            if "$" not in output and (suffixes is None or output.endswith(suffixes))
        ]
        if suffixes is not None and len(candidates) != 1:
            raise FrozenAdapterError("build.ninja artifact output is ambiguous")
        if suffixes is None and edge.variables.get("TARGET_FILE") in candidates:
            candidates = [edge.variables["TARGET_FILE"]]
        if len(candidates) != 1:
            raise FrozenAdapterError("build.ninja artifact edge output is ambiguous")
        encoded = candidates[0]
        path = Path(encoded)
        if (
            path.is_absolute()
            or "/".join(path.parts) != encoded
            or any(part in {"", ".", ".."} for part in path.parts)
        ):
            raise FrozenAdapterError("build.ninja artifact output escapes its build root")
        parent = build_dir.joinpath(*path.parts[:-1]).resolve(strict=True)
        if not _is_below(parent, (build_dir,)):
            raise FrozenAdapterError("build.ninja artifact output escapes its build root")
        candidate = build_dir / path
        if os.path.lexists(candidate) and not candidate.resolve(
            strict=True
        ).is_relative_to(build_dir):
            raise FrozenAdapterError("build.ninja artifact output escapes its build root")
        return encoded

    def compile_input(edge: _NinjaEdge, output: str) -> dict[str, str]:
        if len(edge.inputs) != 1:
            raise FrozenAdapterError("build.ninja object edge must have one concrete TU")
        encoded = edge.inputs[0]
        if not encoded:
            raise FrozenAdapterError("build.ninja object translation unit is missing")
        lexical = Path(encoded)
        candidate = lexical if lexical.is_absolute() else build_dir / lexical
        try:
            resolved = candidate.resolve(strict=True)
        except OSError as error:
            raise FrozenAdapterError(
                "build.ninja object translation unit is missing"
            ) from error
        if not resolved.is_file() or not _is_below(resolved, attested_compile_roots):
            raise FrozenAdapterError(
                "build.ninja object translation unit is outside the attested roots"
            )
        return {
            "object_output": output,
            "path": encoded,
            "resolved_path": str(resolved),
            "sha256": _sha256_file(resolved),
        }

    for edge in edges:
        if (
            expected_output is not None
            and expected_output in edge.outputs
        ):
            expected_executable_edges.append(edge)
        object_output = any(
            output.endswith((".o", ".obj")) for output in edge.outputs
        )
        archive_output = any(
            output.endswith((".a", ".lib")) for output in edge.outputs
        )
        executable_edge = edge.rule.startswith("CXX_EXECUTABLE_LINKER")
        if object_output:
            if edge.rule not in rule_roles["compile"]:
                raise FrozenAdapterError(
                    "build.ninja object edge uses an unvalidated compiler rule"
                )
            output = artifact_output(edge, (".o", ".obj"))
            record = compile_input(edge, output)
            if output in object_producers:
                raise FrozenAdapterError("build.ninja object output has two producers")
            object_producers[output] = record
            compile_inputs.append(record)
            required = {"FLAGS"}
            recorded = {"DEFINES", "FLAGS", "INCLUDES"}
        elif archive_output:
            if edge.rule == "phony":
                required = set()
                recorded = set()
            elif edge.rule not in rule_roles["archive"]:
                raise FrozenAdapterError(
                    "build.ninja archive edge uses an unvalidated static-link rule"
                )
            else:
                output = artifact_output(edge, (".a", ".lib"))
                archive_edges.append((edge, output))
                required = {"PRE_LINK", "POST_BUILD", "TARGET_FILE"}
                recorded = {
                    "LANGUAGE_COMPILE_FLAGS",
                    "LINK_FLAGS",
                    "PRE_LINK",
                    "POST_BUILD",
                    "TARGET_FILE",
                }
        elif executable_edge:
            if edge.rule not in rule_roles["executable"]:
                raise FrozenAdapterError(
                    "build.ninja executable edge uses an unvalidated linker rule"
                )
            output = artifact_output(edge, None)
            executable_edges.append((edge, output))
            required = {
                "FLAGS",
                "LINK_LIBRARIES",
                "PRE_LINK",
                "POST_BUILD",
                "TARGET_FILE",
            }
            recorded = {
                "FLAGS",
                "LINK_FLAGS",
                "LINK_LIBRARIES",
                "LINK_PATH",
                "PRE_LINK",
                "POST_BUILD",
                "TARGET_FILE",
            }
        else:
            required = set()
            recorded = set()
        if required and not required.issubset(edge.variables):
            raise FrozenAdapterError(
                "build.ninja artifact edge omits required effective variables"
            )
        if required:
            artifacts.append(
                {
                    "outputs": list(edge.outputs),
                    "rule": edge.rule,
                    "variables": {
                        name: edge.variables.get(name, "")
                        for name in sorted(recorded)
                    },
                }
            )

    archive_producers = {output for _, output in archive_edges}
    for edge, output in archive_edges:
        if edge.variables["TARGET_FILE"] != output or not edge.inputs:
            raise FrozenAdapterError(
                "build.ninja archive TARGET_FILE or producer inputs are invalid"
            )
        if any(item not in object_producers for item in edge.inputs):
            raise FrozenAdapterError(
                "build.ninja archive consumes an object without a validated producer"
            )
    executable_producers = {output for _, output in executable_edges}
    for edge, output in executable_edges:
        if edge.variables["TARGET_FILE"] != output or not edge.inputs:
            raise FrozenAdapterError(
                "build.ninja executable TARGET_FILE or producer inputs are invalid"
            )
        if any(
            item not in object_producers and item not in archive_producers
            for item in edge.inputs
        ):
            raise FrozenAdapterError(
                "build.ninja executable consumes an artifact without a validated producer"
            )
    if expected_output is not None:
        expected_path = Path(expected_output)
        if (
            not expected_output
            or expected_path.is_absolute()
            or "/".join(expected_path.parts) != expected_output
            or any(part in {"", ".", ".."} for part in expected_path.parts)
            or len(expected_executable_edges) != 1
            or expected_executable_edges[0].rule
            not in rule_roles["executable"]
            or expected_executable_edges[0].variables.get("TARGET_FILE")
            != expected_output
            or expected_output not in executable_producers
        ):
            raise FrozenAdapterError(
                "build.ninja expected executable lacks a validated producer rule"
            )

    expected_producer_evidence: dict[str, str] | None = None
    if expected_executable_producer is not None:
        try:
            translation_unit = expected_executable_producer.translation_unit.resolve(
                strict=True
            )
        except OSError as error:
            raise FrozenAdapterError(
                "expected executable translation unit is missing"
            ) from error
        selected = [
            record
            for record in compile_inputs
            if Path(record["resolved_path"]) == translation_unit
        ]
        valid_translation_unit = (
            translation_unit.is_file()
            and _is_below(translation_unit, attested_compile_roots)
            and len(selected) == 1
        )
        if expected_executable_producer.require_exact_direct_object_set:
            direct_object_inputs = tuple(
                item
                for item in expected_executable_edges[0].inputs
                if item.endswith((".o", ".obj"))
            )
            if not valid_translation_unit or direct_object_inputs != (
                selected[0]["object_output"] if selected else "",
            ):
                raise FrozenAdapterError(
                    "expected executable translation unit direct object producer "
                    "set is not exact"
                )
        elif not valid_translation_unit:
            raise FrozenAdapterError(
                "expected executable translation unit is absent from the selected "
                "dependency closure"
            )
        expected_producer_evidence = {
            "target_output": expected_output,
            "object_output": selected[0]["object_output"],
            "translation_unit": str(translation_unit),
            "sha256": selected[0]["sha256"],
        }

    if not artifacts:
        raise FrozenAdapterError("build.ninja has no validated artifact edges")
    return {
        "artifact_edges": artifacts,
        "compile_inputs": sorted(
            compile_inputs, key=lambda record: (record["object_output"], record["path"])
        ),
        "expected_executable_producer": expected_producer_evidence,
    }


def _ninja_rule_evidence(
    build_ninja: str,
    rules_ninja: str,
    *,
    build_dir: Path,
    attested_compile_roots: tuple[Path, ...],
    attested_include_roots: tuple[Path, ...],
    attested_library_roots: tuple[Path, ...],
    attested_dependency_roots: tuple[Path, ...],
    release_flags: list[str],
    interprocedural_optimization: bool,
    openmp: bool,
    expected_cxx: Path,
    expected_cmake: Path,
    expected_archive: Path,
    expected_ranlib: Path,
    expected_executable_output: str | None,
    expected_executable_producer: NinjaExecutableProducerPolicy | None,
) -> dict[str, Any]:
    compile_sets: set[tuple[str, ...]] = set()
    definition_sets: set[tuple[str, ...]] = set()
    include_sets: set[tuple[str, ...]] = set()
    language_compile_sets: set[tuple[str, ...]] = set()
    link_sets: set[tuple[str, ...]] = set()
    link_library_sets: set[tuple[str, ...]] = set()
    link_path_sets: set[tuple[str, ...]] = set()
    linked_files: dict[str, dict[str, str]] = {}
    unmaterialized_link_artifacts: dict[str, dict[str, str]] = {}
    rpath_directories: dict[str, str] = {}
    declared_link_options: list[dict[str, Any]] = []
    system_roots = _system_runtime_roots(expected_cxx)
    selected_output = (
        expected_executable_producer.target_output
        if expected_executable_producer is not None
        else expected_executable_output
    )
    edges = _selected_ninja_edges(_ninja_edges(build_ninja), selected_output, build_dir=build_dir)
    if selected_output is not None and not any(
        selected_output in edge.outputs
        and edge.rule.startswith("CXX_EXECUTABLE_LINKER")
        for edge in edges
    ):
        raise FrozenAdapterError(
            "build.ninja expected executable lacks a C++ linker rule"
        )
    declared_archive_producers: dict[str, str] = {}
    for edge in edges:
        if not edge.rule.startswith("CXX_STATIC_LIBRARY_LINKER"):
            continue
        for output in edge.outputs:
            if "$" in output or not output.endswith((".a", ".lib")):
                continue
            if output in declared_archive_producers:
                raise FrozenAdapterError(
                    "build.ninja archive output has two producers"
                )
            declared_archive_producers[output] = edge.rule
    selected_link_operands: set[str] = set()
    if selected_output is not None:
        for edge in edges:
            if selected_output not in edge.outputs:
                continue
            selected_link_operands.update(
                _link_value_tokens(
                    edge.variables.get("LINK_LIBRARIES", ""),
                    "build.ninja selected executable LINK_LIBRARIES",
                    paths_only=False,
                )
            )
    for edge in edges:
        if not edge.rule.startswith("CXX_EXECUTABLE_LINKER"):
            continue
        operands = _link_value_tokens(
            edge.variables.get("LINK_LIBRARIES", ""), "HPX link operands", paths_only=False,
        )
        if any(re.fullmatch(r"libhpx(?:_core)?\.so(?:\.[0-9.]+)?|libhpx_init\.a", Path(token).name) for token in operands):
            flags = _parse_flag_value(edge.variables.get("LINK_FLAGS", ""), "HPX link flags")
            if "-pthread" not in flags:
                raise FrozenAdapterError("HPX linker option vector omits its declared pthread runtime")
    for edge, name, encoded in (
        (edge, name, encoded)
        for edge in edges
        for name, encoded in edge.variables.items()
    ):
        line_number = edge.rule
        if name in {"LAUNCHER", "CODE_CHECK"} and encoded:
            raise FrozenAdapterError(
                f"build tree edge {name} injects a compiler wrapper"
            )
        if name == "DEFINES":
            definition_sets.add(
                tuple(
                    _definition_tokens(
                        encoded, f"build.ninja:{line_number} {name}"
                    )
                )
            )
            continue
        if name == "INCLUDES":
            tokens, paths = _include_tokens(
                encoded, f"build.ninja:{line_number} {name}"
            )
            for path in paths:
                _edge_path(
                    path,
                    build_dir=build_dir,
                    roots=attested_include_roots,
                    expect_directory=True,
                    where=f"build.ninja:{line_number} {name}",
                )
            include_sets.add(
                tuple(tokens)
            )
            continue
        if name in {"FLAGS", "LANGUAGE_COMPILE_FLAGS"}:
            tokens = _parse_flag_value(
                encoded, f"build.ninja:{line_number} {name}"
            )
            if tokens[: len(release_flags)] != release_flags:
                raise FrozenAdapterError(
                    "build tree compile flags do not begin with the exact release vector"
                )
            extras = tokens[len(release_flags) :]
            for flag in extras:
                if _allowed_compile_extra(
                    flag,
                    interprocedural_optimization=interprocedural_optimization,
                    openmp=openmp,
                ):
                    continue
                # A real parent with one external autodiff symlink is the only
                # permitted include override in FLAGS. It must not admit an
                # arbitrary project/generated header or unrecorded prefix.
                try:
                    proxy = (
                        provenance._external_autodiff_proxy_identity(
                            flag[2:],
                            {"build": build_dir, **{
                                f"dependency_{index}": root
                                for index, root in enumerate(attested_dependency_roots)
                            }},
                        )
                        if flag.startswith("-I") and len(flag) > 2
                        else None
                    )
                except provenance.CampaignRunError as error:
                    raise FrozenAdapterError(str(error)) from error
                if proxy is None:
                    raise FrozenAdapterError(
                        "build tree compile flags contain an unapproved extra"
                    )
            destination = (
                compile_sets if name == "FLAGS" else language_compile_sets
            )
            destination.add(tuple(tokens))
            continue
        if name == "LINK_FLAGS":
            tokens = _parse_flag_value(
                encoded, f"build.ninja:{line_number} {name}"
            )
            allowed = set()
            if interprocedural_optimization:
                allowed.update(_IPO_FLAGS)
            extras: list[str] = []
            index = 0
            while index < len(tokens):
                if tokens[index] == "-Wl,-rpath":
                    if (
                        index + 2 >= len(tokens)
                        or not tokens[index + 1].startswith("-Wl,")
                        or tokens[index + 2] != "-Wl,--enable-new-dtags"
                    ):
                        raise FrozenAdapterError(
                            "build tree linker RPATH sequence is invalid"
                        )
                    encoded_path = tokens[index + 1][len("-Wl,") :]
                    resolved = _edge_path(
                        encoded_path,
                        build_dir=build_dir,
                        roots=attested_library_roots,
                        expect_directory=True,
                        where=f"build.ninja:{line_number} RPATH",
                    )
                    rpath_directories[str(resolved)] = hashlib.sha256(
                        str(resolved).encode()
                    ).hexdigest()
                    index += 3
                    continue
                extras.append(tokens[index])
                index += 1
            hpx_options = {"-pthread", "-Wl,-z,defs", "-fvisibility=hidden"}
            if any(flag in hpx_options for flag in extras):
                declaration = _hpx_link_option_evidence(edge, attested_dependency_roots, expected_cxx)
                if [flag for flag in extras if flag in hpx_options] != declaration["options"]:
                    raise FrozenAdapterError("HPX linker option vector disagrees with its declaration")
                declared_link_options.append(declaration)
                allowed.update(declaration["options"])
                for runtime in declaration["runtime_libraries"]:
                    linked_files[f"{runtime['path']}:{runtime['resolved_path']}"] = runtime
            if "-fopenmp" in extras:
                raise FrozenAdapterError(
                    "build tree linker flags select an implicit runtime library"
                )
            if any(
                flag not in allowed
                and re.fullmatch(r"-Wl,--dependency-file=[^@$]+", flag) is None
                for flag in extras
            ):
                raise FrozenAdapterError(
                    "build tree linker flags contain an unapproved extra"
                )
            link_sets.add(tuple(tokens))
            continue
        if name == "LINK_LIBRARIES":
            where = f"build.ninja:{line_number} {name}"
            tokens = _link_value_tokens(encoded, where, paths_only=False)
            for token in tokens:
                if token.startswith("-Wl,-rpath,"):
                    encoded_path = token[len("-Wl,-rpath,") :]
                    if not encoded_path:
                        raise FrozenAdapterError(
                            f"{where} contains an empty RPATH"
                        )
                    resolved = _edge_path(
                        encoded_path,
                        build_dir=build_dir,
                        roots=attested_library_roots,
                        expect_directory=True,
                        where=f"{where} RPATH",
                    )
                    rpath_directories[str(resolved)] = hashlib.sha256(
                        str(resolved).encode()
                    ).hexdigest()
                elif token.startswith("-l"):
                    runtime = _runtime_library_evidence(token, expected_cxx)
                    linked_files[f"{token}:{runtime['resolved_path']}"] = runtime
                elif not token.startswith("-"):
                    lexical = Path(token)
                    candidate = lexical if lexical.is_absolute() else build_dir / lexical
                    try:
                        resolved = candidate.resolve(strict=True)
                    except OSError as error:
                        producer = declared_archive_producers.get(token)
                        if (
                            producer is None
                            or token in selected_link_operands
                            or lexical.is_absolute()
                            or "/".join(lexical.parts) != token
                            or any(part in {"", ".", ".."} for part in lexical.parts)
                            or re.fullmatch(r"[A-Za-z0-9_./+-]+", token) is None
                            or os.path.lexists(candidate)
                        ):
                            raise FrozenAdapterError(
                                f"{where} references a missing library"
                            ) from error
                        try:
                            parent = candidate.parent.resolve(strict=True)
                        except OSError as parent_error:
                            raise FrozenAdapterError(
                                f"{where} references a missing library"
                            ) from parent_error
                        if not _is_below(parent, (build_dir,)):
                            raise FrozenAdapterError(
                                f"{where} is outside the attested library policy"
                            )
                        unmaterialized_link_artifacts[token] = {
                            "path": token,
                            "producer_rule": producer,
                        }
                        continue
                    if not resolved.is_file():
                        raise FrozenAdapterError(f"{where} is not a library file")
                    linked_files[str(candidate)] = {
                        "path": str(candidate),
                        "resolved_path": str(resolved),
                        "sha256": _sha256_file(resolved),
                    }
            link_library_sets.add(
                tuple(tokens)
            )
            continue
        if name == "LINK_PATH":
            where = f"build.ninja:{line_number} {name}"
            tokens = _link_value_tokens(encoded, where, paths_only=True)
            for token in tokens:
                _edge_path(
                    token[2:],
                    build_dir=build_dir,
                    roots=attested_library_roots + system_roots,
                    expect_directory=True,
                    where=where,
                )
            link_path_sets.add(tuple(tokens))
            continue
        if name in {"PRE_LINK", "POST_BUILD"}:
            continue
        if name.endswith("FLAGS") and encoded:
            raise FrozenAdapterError(
                f"build tree contains unapproved flag variable {name}"
            )
    if not compile_sets:
        raise FrozenAdapterError("build tree has no concrete compile flag edges")

    rule_commands: list[dict[str, str]] = []
    rule_name: str | None = None
    compiler = str(expected_cxx.resolve())
    cmake = str(expected_cmake.resolve())
    archive = str(expected_archive)
    ranlib = str(expected_ranlib)
    available_commands: dict[str, str] = {}
    for line in rules_ninja.splitlines():
        rule_match = re.fullmatch(r"rule ([A-Za-z0-9_]+)", line)
        if rule_match is not None:
            rule_name = rule_match.group(1)
            continue
        command_match = re.fullmatch(r"[ \t]+command = (.*)", line)
        if command_match is None or rule_name is None:
            continue
        available_commands[rule_name] = command_match.group(1)
    selected_rules = {
        edge.rule for edge in edges if edge.rule.startswith("CXX_")
    }
    selected_rules.update(
        name
        for name in available_commands
        if name.startswith(("CXX_SCAN", "CXX_DYNDEP"))
    )
    for rule_name in sorted(selected_rules):
        command = available_commands.get(rule_name)
        if command is None:
            raise FrozenAdapterError(
                f"selected build edge has no recorded rule command: {rule_name}"
            )
        if rule_name.startswith(("CXX_COMPILER", "CXX_SCAN")):
            _validate_compile_or_scan_rule(rule_name, command, compiler)
        elif rule_name.startswith("CXX_DYNDEP"):
            _validate_dyndep_rule(rule_name, command, cmake)
        elif "LINKER" in rule_name:
            _validate_link_rule(
                rule_name, command, compiler, cmake, archive, ranlib
            )
        else:
            raise FrozenAdapterError(f"unrecognized selected CXX Ninja rule: {rule_name}")
        rule_commands.append({"rule": rule_name, "command": command})
    compiler_commands = [
        item for item in rule_commands if item["rule"].startswith("CXX_COMPILER")
    ]
    if not compiler_commands:
        raise FrozenAdapterError("build tree has no CXX compiler rule")
    if not any("LINKER" in item["rule"] for item in rule_commands):
        raise FrozenAdapterError("build tree has no CXX linker rule")
    edge_evidence = _edge_artifact_evidence(
        build_ninja,
        {
            "compile": {
                item["rule"]
                for item in rule_commands
                if item["rule"].startswith("CXX_COMPILER")
            },
            "scan": {
                item["rule"]
                for item in rule_commands
                if item["rule"].startswith("CXX_SCAN")
            },
            "archive": {
                item["rule"]
                for item in rule_commands
                if item["rule"].startswith("CXX_STATIC_LIBRARY_LINKER")
            },
            "executable": {
                item["rule"]
                for item in rule_commands
                if item["rule"].startswith("CXX_EXECUTABLE_LINKER")
            },
        },
        build_dir=build_dir,
        attested_compile_roots=attested_compile_roots,
        expected_executable_output=expected_executable_output,
        expected_executable_producer=expected_executable_producer,
    )
    return {
        "compile_flag_sets": [list(tokens) for tokens in sorted(compile_sets)],
        "definition_sets": [list(tokens) for tokens in sorted(definition_sets)],
        "include_sets": [list(tokens) for tokens in sorted(include_sets)],
        "language_compile_flag_sets": [
            list(tokens) for tokens in sorted(language_compile_sets)
        ],
        "link_flag_sets": [list(tokens) for tokens in sorted(link_sets)],
        "declared_link_options": declared_link_options,
        "link_library_sets": [
            list(tokens) for tokens in sorted(link_library_sets)
        ],
        "link_path_sets": [list(tokens) for tokens in sorted(link_path_sets)],
        "attested_include_roots": [
            str(path) for path in attested_include_roots
        ],
        "attested_library_roots": [
            str(path) for path in attested_library_roots
        ],
        "system_runtime_roots": [str(path) for path in system_roots],
        "linked_files": [linked_files[path] for path in sorted(linked_files)],
        "unmaterialized_link_artifacts": [
            unmaterialized_link_artifacts[path]
            for path in sorted(unmaterialized_link_artifacts)
        ],
        "rpath_directories": [
            {"path": path, "identity_sha256": rpath_directories[path]}
            for path in sorted(rpath_directories)
        ],
        "cxx_rule_commands": sorted(rule_commands, key=lambda item: item["rule"]),
        **edge_evidence,
    }


def _build_tree_evidence(
    build_dir: Path,
    configure_command: list[str],
    *,
    release_flags: Iterable[str],
    interprocedural_optimization: bool,
    openmp: bool,
    expected_cxx: Path,
    expected_cmake: Path,
    expected_ninja: Path,
    attested_include_roots: Iterable[Path],
    attested_library_roots: Iterable[Path],
    attested_compile_roots: Iterable[Path] | None = None,
    attested_dependency_roots: Iterable[Path] = (),
    expected_executable_output: str | None = None,
    expected_executable_producer: NinjaExecutableProducerPolicy | None = None,
) -> dict[str, Any]:
    build = build_dir.resolve()
    if not build.is_dir() or build.is_symlink():
        raise FrozenAdapterError("build tree is missing or is a symlink")
    flags = normalize_release_flags(release_flags)
    include_roots = _resolved_roots(
        attested_include_roots, "build tree include roots"
    )
    library_roots = _resolved_roots(
        attested_library_roots, "build tree library roots"
    )
    compile_roots = _resolved_roots(
        attested_compile_roots or (build,), "build tree compile roots"
    )
    files = [build / relative for relative in _BUILD_EVIDENCE_FILES]
    install_scripts = sorted(build.rglob("cmake_install.cmake"), key=str)
    if not install_scripts:
        raise FrozenAdapterError("build tree install-script evidence is incomplete")
    files.extend(install_scripts)
    install_manifest = build / "install_manifest.txt"
    if install_manifest.is_file() and not install_manifest.is_symlink():
        files.append(install_manifest)
    if any(not path.is_file() for path in files):
        raise FrozenAdapterError("build tree cache/rule evidence is incomplete")
    cache = _read_cmake_cache(files[0])
    ninja = expected_ninja.resolve()
    expected_ipo = "ON" if interprocedural_optimization else "OFF"
    empty_keys = {
        "cxx_flags",
        "cxx_compiler_launcher",
        "exe_linker_flags",
        "exe_linker_flags_release",
        "module_linker_flags",
        "module_linker_flags_release",
        "shared_linker_flags",
        "shared_linker_flags_release",
    }
    try:
        actual_flags = shlex.split(cache["cxx_flags_release"], posix=True)
    except ValueError as error:
        raise FrozenAdapterError("effective release flags are not parseable") from error
    if (
        cache["build_type"] != "Release"
        or cache["build_shared_libs"] != "OFF"
        or cache["disable_find_package_mpi"] != "ON"
        or Path(cache["cxx_compiler"]).resolve() != expected_cxx.resolve()
        or Path(cache["make_program"]).resolve() != ninja
        or cache["interprocedural_optimization"] != expected_ipo
        or any(cache[key] for key in empty_keys)
        or actual_flags != flags
    ):
        raise FrozenAdapterError(
            "build tree effective compiler, Ninja, or configuration is invalid"
        )
    archive_keys = {
        "ar",
        "ranlib",
        "cxx_compiler_ar",
        "cxx_compiler_ranlib",
    }
    archive_tools = []
    for role in sorted(archive_keys):
        path = Path(cache[role])
        if not path.is_absolute() or not path.is_file():
            raise FrozenAdapterError("build tree archive tool is invalid")
        archive_tools.append(
            {
                "role": role,
                "path": str(path),
                "resolved_path": str(path.resolve()),
                "sha256": _sha256_file(path.resolve()),
            }
        )
    selected_archive = Path(
        cache["cxx_compiler_ar"] if interprocedural_optimization else cache["ar"]
    )
    selected_ranlib = Path(
        cache["cxx_compiler_ranlib"]
        if interprocedural_optimization
        else cache["ranlib"]
    )
    try:
        ninja_text = files[1].read_text(errors="strict")
        rules_text = files[2].read_text(errors="strict")
    except (OSError, UnicodeError) as error:
        raise FrozenAdapterError("build tree rules are unreadable") from error
    rule_evidence = _ninja_rule_evidence(
        ninja_text,
        rules_text,
        build_dir=build,
        attested_compile_roots=compile_roots,
        attested_include_roots=include_roots,
        attested_library_roots=library_roots,
        attested_dependency_roots=tuple(path.resolve() for path in attested_dependency_roots),
        release_flags=flags,
        interprocedural_optimization=interprocedural_optimization,
        openmp=openmp,
        expected_cxx=expected_cxx,
        expected_cmake=expected_cmake,
        expected_archive=selected_archive,
        expected_ranlib=selected_ranlib,
        expected_executable_output=expected_executable_output,
        expected_executable_producer=expected_executable_producer,
    )
    records = _file_records(files, build)
    return {
        "build_dir": str(build),
        "configure_command": list(configure_command),
        "cache": cache,
        "archive_tools": archive_tools,
        "rules": rule_evidence,
        "files": records,
        "bundle_sha256": _canonical_sha256(records),
    }


def attest_build_dependency_usage(
    evidence: dict[str, Any],
    build: dict[str, Any],
    project_roots: Iterable[Path],
) -> list[dict[str, str]]:
    """Bind actual Ninja header inputs and linked libraries to their file inventory."""
    build_dir = Path(evidence["build_dir"])
    ninja = Path(evidence["cache"]["make_program"])
    additional_inputs: set[str] = set()
    try:
        compilation_inputs = []
        for item in evidence["rules"]["compile_inputs"]:
            compilation_inputs.extend(provenance.inspect_compilation_dependency_inputs(
                build_dir, Path(item["object_output"]), ninja=ninja,
            ))
        declarations = evidence["rules"].get("declared_link_options", [])
        if declarations:
            roots = {item["id"]: Path(item["absolute_path"]) for item in build["dependency_provenance"]["roots"]}
            inventory = {
                str((roots[item["root_id"]] / item["path"]).resolve()): item["sha256"]
                for item in build["dependency_provenance"]["identity_files"]
            }
            for declaration in declarations:
                for item in declaration["package_files"]:
                    path = str(Path(item["path"]).resolve(strict=True))
                    if inventory.get(path) != item["sha256"] or _sha256_file(Path(path)) != item["sha256"]:
                        raise FrozenAdapterError("HPX option declaration is absent from pinned dependency evidence or changed")
                    additional_inputs.add(path)
        # These system libraries are selected by the exact compiler driver.
        # Re-resolve the complete closure; a broad filesystem prefix exemption
        # would allow an unrelated library to evade dependency admission.
        runtime_tokens = {"-lpthread", "-lc", "-ldl", "-lrt"}
        runtime_records = [item for item in evidence["rules"]["linked_files"] if item["path"] in runtime_tokens]
        if runtime_records:
            provenance.verify_toolchain_provenance(build)
            compiler = Path(evidence["cache"]["cxx_compiler"])
            if compiler.resolve() != Path(build["toolchain_provenance"]["compilers"]["cxx"]["invoked_path"]).resolve():
                raise FrozenAdapterError("runtime compiler differs from pinned toolchain")
            for item in runtime_records:
                if _runtime_library_evidence(item["path"], compiler) != item:
                    raise FrozenAdapterError("compiler runtime closure changed")
                additional_inputs.update(str(Path(member["resolved_path"]).resolve()) for member in item["closure"])
        linked = [Path(item["resolved_path"]) for item in evidence["rules"]["linked_files"] if item["path"] not in runtime_tokens]
        consumed = provenance.verify_dependency_usage_attested(
            build=build, compilation_inputs=compilation_inputs,
            link_argv=[], linked_libraries=linked,
            project_roots=tuple(project_roots), link_working_directory=build_dir,
        )
    except (provenance.CampaignRunError, KeyError, TypeError, ValueError) as error:
        raise FrozenAdapterError(f"build dependency consumption is invalid: {error}") from error
    # Generated and ignored project headers also influence compilation. Keep
    # their bytes in the live contract even though they require no external
    # dependency-prefix record.
    all_inputs = sorted(set(consumed) | additional_inputs | {str(path.resolve()) for path in compilation_inputs})
    return [{"path": value, "sha256": _sha256_file(Path(value))} for value in all_inputs]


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


def _validate_install_manifest(
    build_dir: Path,
    install_prefix: Path,
    package_paths: set[str],
) -> None:
    manifest = build_dir.resolve() / "install_manifest.txt"
    prefix = install_prefix.resolve()
    if (
        not manifest.is_file()
        or not package_paths
        or any(
            not isinstance(relative, str)
            or not relative
            or Path(relative).is_absolute()
            or ".." in Path(relative).parts
            for relative in package_paths
        )
    ):
        raise FrozenAdapterError("project install manifest evidence is invalid")
    try:
        encoded_paths = manifest.read_text(errors="strict").splitlines()
    except (OSError, UnicodeError) as error:
        raise FrozenAdapterError("project install manifest is unreadable") from error
    installed: list[str] = []
    for encoded in encoded_paths:
        path = Path(encoded)
        lexical = Path(os.path.abspath(path))
        if (
            not encoded
            or not path.is_absolute()
            or not lexical.is_relative_to(prefix)
            or not lexical.is_file()
        ):
            raise FrozenAdapterError(
                "project install manifest references an invalid package file"
            )
        installed.append(lexical.relative_to(prefix).as_posix())
    if len(installed) != len(set(installed)) or set(installed) != package_paths:
        raise FrozenAdapterError(
            "project install manifest does not exactly bind the package files"
        )


def make_build_stamp(
    *,
    build_id: str,
    implementation_id: str,
    implementation_commit: str,
    implementation_tree: str,
    frozen_source_dir: Path,
    source_clean_before: bool,
    source_clean_after: bool,
    install_prefix: Path,
    package_version: str,
    package_files: Iterable[Path],
    adapter_sources: Iterable[Path],
    adapter_source_dir: Path,
    adapter_build_dir: Path,
    configure_command: list[str],
    project_build_dir: Path,
    project_configure_command: list[str],
    configure_release_flags: Iterable[str],
    interprocedural_optimization: bool,
    toolchain: dict[str, Any],
    executable: Path,
    description: dict[str, Any],
    materialized_source_dir: Path | None = None,
    source_overlay: dict[str, Any] | None = None,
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
    requested_release_flags = normalize_release_flags(configure_release_flags)
    try:
        executable_path = executable.resolve(strict=True)
        expected_executable_output = executable_path.relative_to(
            adapter_build_dir.resolve(strict=True)
        ).as_posix()
    except (OSError, ValueError) as error:
        raise FrozenAdapterError(
            "adapter executable is outside its build directory"
        ) from error
    if not executable_path.is_file():
        raise FrozenAdapterError(f"adapter executable does not exist: {executable_path}")
    expected_adapter_tu = adapter_source_dir.resolve() / (
        "api_" + identity["api_generation"].replace(".", "_") + ".cpp"
    )
    build_source = materialized_source_dir or frozen_source_dir
    project_build = _build_tree_evidence(
        project_build_dir,
        project_configure_command,
        release_flags=requested_release_flags,
        interprocedural_optimization=interprocedural_optimization,
        openmp=identity["api_generation"] == "0.4",
        expected_cxx=Path(toolchain["cxx_executable"]),
        expected_cmake=Path(toolchain["cmake_executable"]),
        expected_ninja=Path(toolchain["ninja_executable"]),
        attested_dependency_roots=tuple(Path(p) for p in toolchain["dependency_prefixes"]),
        attested_include_roots=(
            build_source,
            project_build_dir,
            *(Path(p) for p in toolchain["dependency_prefixes"]),
        ),
        attested_compile_roots=(build_source, project_build_dir),
        attested_library_roots=(
            project_build_dir,
            *(Path(p) for p in toolchain["dependency_prefixes"]),
        ),
    )
    _validate_install_manifest(
        project_build_dir,
        prefix,
        {record["path"] for record in package_records},
    )
    adapter_build = _build_tree_evidence(
        adapter_build_dir,
        configure_command,
        release_flags=requested_release_flags,
        interprocedural_optimization=interprocedural_optimization,
        openmp=identity["api_generation"] == "0.4",
        expected_cxx=Path(toolchain["cxx_executable"]),
        expected_cmake=Path(toolchain["cmake_executable"]),
        expected_ninja=Path(toolchain["ninja_executable"]),
        attested_dependency_roots=tuple(Path(p) for p in toolchain["dependency_prefixes"]),
        attested_include_roots=(
            adapter_source_dir.parent.parent,
            adapter_build_dir,
            install_prefix,
            *(Path(p) for p in toolchain["dependency_prefixes"]),
        ),
        attested_compile_roots=(adapter_source_dir, adapter_build_dir),
        attested_library_roots=(
            adapter_build_dir,
            install_prefix,
            *(Path(p) for p in toolchain["dependency_prefixes"]),
        ),
        expected_executable_producer=NinjaExecutableProducerPolicy(
            target_output=expected_executable_output,
            translation_unit=expected_adapter_tu,
        ),
    )
    project_build["dependency_usage"] = attest_build_dependency_usage(
        project_build, toolchain, (build_source, project_build_dir),
    )
    adapter_build["dependency_usage"] = attest_build_dependency_usage(
        adapter_build, toolchain, (adapter_source_dir.parent.parent, adapter_build_dir, install_prefix),
    )
    dependency_set_sha256 = toolchain.get("dependency_set_sha256")
    if not isinstance(dependency_set_sha256, str) or _SHA256.fullmatch(
        dependency_set_sha256
    ) is None:
        raise FrozenAdapterError("toolchain dependency set is missing")
    return {
        "stamp_version": 1,
        "schema_version": "0.4.0",
        "build_id": build_id,
        "implementation_id": implementation_id,
        "capabilities_sha256": _canonical_sha256(_FROZEN[implementation_id]),
        "build_contract": {
            "configure_release_flags": requested_release_flags,
            "release_flags": shlex.split(
                project_build["cache"]["cxx_flags_release"], posix=True
            ),
            "interprocedural_optimization": interprocedural_optimization,
            "shared_libraries": False,
            "compiler_cache": "none",
            "dependency_set_sha256": dependency_set_sha256,
            "project": project_build,
            "adapter": adapter_build,
        },
        "frozen_source": {
            "commit": implementation_commit,
            "tree": implementation_tree,
            "source_dir": str(frozen_source_dir.resolve()),
            "materialized_source_dir": str(build_source.resolve()),
            "build_overlay": source_overlay,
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
            "source_dir": str(adapter_source_dir.resolve()),
            "build_dir": str(adapter_build_dir.resolve()),
            "configure_command": configure_command,
        },
        "toolchain": toolchain,
        "executable": {
            "absolute_path": str(executable_path),
            "sha256": _sha256_file(executable_path),
        },
        "measurement_contract": {
            "instrumentation_kind": "none",
            "allocator": system_allocator_descriptor(),
            "allocator_identity_sha256": _canonical_sha256(
                system_allocator_descriptor()
            ),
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


def _validate_dependency_records(value: Any) -> list[dict[str, str]]:
    if not isinstance(value, list) or not value:
        raise FrozenAdapterError("toolchain dependency file inventory is empty")
    result: list[dict[str, str]] = []
    seen: set[str] = set()
    for index, item in enumerate(value):
        if not isinstance(item, dict) or item.get("kind") not in {"file", "symlink"}:
            raise FrozenAdapterError(f"dependency files[{index}] is invalid")
        keys = (
            {"path", "kind", "sha256"}
            if item["kind"] == "file"
            else {"path", "kind", "sha256", "target", "target_sha256"}
        )
        record = _require_exact_keys(item, keys, f"dependency files[{index}]")
        path = record["path"]
        if (
            not isinstance(path, str)
            or not path
            or Path(path).is_absolute()
            or ".." in Path(path).parts
            or path in seen
            or record["kind"] not in {"file", "symlink"}
            or not isinstance(record["sha256"], str)
            or _SHA256.fullmatch(record["sha256"]) is None
        ):
            raise FrozenAdapterError(f"dependency files[{index}] is invalid")
        if record["kind"] == "symlink" and (
            not isinstance(record["target"], str)
            or not record["target"]
            or not isinstance(record["target_sha256"], str)
            or _SHA256.fullmatch(record["target_sha256"]) is None
        ):
            raise FrozenAdapterError(f"dependency files[{index}] target is invalid")
        seen.add(path)
        result.append(record)
    if [record["path"] for record in result] != sorted(seen):
        raise FrozenAdapterError("dependency file inventory is not sorted")
    return result


def _validate_installed_semantics(
    prefix: Path, records: list[dict[str, str]], package_version: str
) -> None:
    by_role: dict[str, list[Path]] = {}
    for record in records:
        by_role.setdefault(record["role"], []).append(prefix / record["path"])
    version_files = by_role.get("version", [])
    backend_headers = [
        path
        for path in by_role.get("generated_backend", [])
        if path.as_posix().endswith("/config/eigen.hpp")
    ]
    try:
        target_text = "\n".join(
            path.read_text(errors="strict") for path in by_role.get("targets", [])
        )
        config_text = "\n".join(
            path.read_text(errors="strict") for path in by_role.get("config", [])
        )
        version_text = (
            version_files[0].read_text(errors="strict")
            if len(version_files) == 1
            else ""
        )
        backend_text = (
            backend_headers[0].read_text(errors="strict")
            if len(backend_headers) == 1
            else ""
        )
    except (OSError, UnicodeError) as error:
        raise FrozenAdapterError("installed package metadata is unreadable") from error
    if (
        len(version_files) != 1
        or f'set(PACKAGE_VERSION "{package_version}")' not in version_text
        or len(backend_headers) != 1
    ):
        raise FrozenAdapterError("installed package version/backend authority is invalid")
    if (
        "EIGEN_POCKETFFT_DEFAULT" not in backend_text
        or "EIGEN_FFTW_DEFAULT" in backend_text
        or "quest_qsvt::qsp_utils" not in target_text
        or "quest_qsvtTargets" not in config_text
        or not any("qsp_utils" in path.name for path in by_role.get("library", []))
    ):
        raise FrozenAdapterError("installed package targets/backend are invalid")


def _expected_adapter_sources(source_dir: Path) -> set[str]:
    neutral_dir = source_dir.parent.parent
    return {
        str((source_dir / name).resolve()) for name in _ADAPTER_SOURCE_NAMES
    } | {str((neutral_dir / name).resolve()) for name in _NEUTRAL_SOURCE_NAMES}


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
    "git_executable",
    "git_version",
    "git_sha256",
    "generator",
    "dependency_prefixes",
    "dependency_provenance",
    "toolchain_provenance",
    "dependency_set_sha256",
}


def compiler_id_from_banner(banner: str) -> str:
    lower = banner.lower()
    if "apple clang" in lower:
        return "AppleClang"
    if "clang" in lower:
        return "Clang"
    if any(marker in lower for marker in ("gcc", "g++", "gnu")):
        return "GNU"
    raise FrozenAdapterError("compiler identity is unsupported")


def compiler_version_option(compiler_id: str) -> str:
    return "-dumpfullversion" if compiler_id == "GNU" else "-dumpversion"


def validated_toolchain_environment(value: dict[str, str] | None) -> dict[str, str]:
    environment = value or {}
    if not isinstance(environment, dict) or any(
        not isinstance(key, str) or re.fullmatch(r"NIX_[A-Za-z0-9_]+", key) is None
        or not isinstance(item, str) or "\0" in item
        for key, item in environment.items()
    ):
        raise FrozenAdapterError("toolchain environment requires explicit NIX_ string controls")
    return dict(environment)


def _command_first_line(command: list[str], where: str) -> str:
    try:
        completed = subprocess.run(
            command,
            check=True,
            capture_output=True,
            text=True,
            env={"LANG": "C", "LC_ALL": "C", "PATH": "/usr/bin:/bin"},
        )
    except (OSError, subprocess.CalledProcessError) as error:
        raise FrozenAdapterError(f"cannot inspect live {where}") from error
    lines = completed.stdout.strip().splitlines()
    if not lines:
        raise FrozenAdapterError(f"live {where} produced no identity")
    return lines[0]


def _git_environment() -> dict[str, str]:
    return {
        "GIT_CONFIG_GLOBAL": os.devnull,
        "GIT_CONFIG_NOSYSTEM": "1",
        "GIT_OPTIONAL_LOCKS": "0",
        "GIT_TERMINAL_PROMPT": "0",
        "LANG": "C",
        "LC_ALL": "C",
        "TZ": "UTC",
    }


def _git_output(repository: Path, git: Path, *arguments: str) -> str:
    try:
        completed = subprocess.run(
            [
                str(git.resolve()),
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
            text=True,
            env=_git_environment(),
        )
    except (OSError, subprocess.CalledProcessError) as error:
        raise FrozenAdapterError("cannot inspect live Git repository") from error
    return completed.stdout.strip()


def _validate_toolchain(value: Any) -> dict[str, Any]:
    toolchain = _require_exact_keys(value, _TOOLCHAIN_KEYS, "toolchain")
    for key in _TOOLCHAIN_KEYS - {"dependency_prefixes", "dependency_provenance", "toolchain_provenance"}:
        if not isinstance(toolchain[key], str) or not toolchain[key]:
            raise FrozenAdapterError(f"toolchain.{key} is invalid")
    for key in (
        "cxx_sha256",
        "cmake_sha256",
        "ninja_sha256",
        "git_sha256",
        "dependency_set_sha256",
    ):
        if _SHA256.fullmatch(toolchain[key]) is None:
            raise FrozenAdapterError(f"toolchain.{key} is invalid")
    if toolchain["generator"] != "Ninja":
        raise FrozenAdapterError("toolchain generator is invalid")
    for path_key, hash_key in (
        ("cxx_executable", "cxx_sha256"),
        ("cmake_executable", "cmake_sha256"),
        ("ninja_executable", "ninja_sha256"),
        ("git_executable", "git_sha256"),
    ):
        path = Path(toolchain[path_key])
        if (
            not path.is_absolute()
            or not path.is_file()
            or _sha256_file(path) != toolchain[hash_key]
        ):
            raise FrozenAdapterError(f"toolchain live identity mismatch: {path_key}")
    cxx = Path(toolchain["cxx_executable"])
    git = Path(toolchain["git_executable"])
    compiler_banner = _command_first_line([str(cxx), "--version"], "compiler")
    compiler_marker = {
        "GNU": ("g++", "gcc", "gnu"),
        "Clang": ("clang",),
        "AppleClang": ("apple clang",),
    }.get(toolchain["compiler_id"])
    if (
        compiler_marker is None
        or not any(marker in compiler_banner.lower() for marker in compiler_marker)
        or
        _command_first_line([str(cxx), compiler_version_option(toolchain["compiler_id"])], "compiler version")
        != toolchain["compiler_version"]
        or _command_first_line([str(cxx), "-dumpmachine"], "compiler target")
        != toolchain["compiler_target"]
        or _command_first_line(
            [toolchain["cmake_executable"], "--version"], "CMake version"
        )
        != toolchain["cmake_version"]
        or _command_first_line(
            [toolchain["ninja_executable"], "--version"], "Ninja version"
        )
        != toolchain["ninja_version"]
        or _command_first_line(
            [str(git.resolve()), "--version"], "Git version"
        )
        != toolchain["git_version"]
    ):
        raise FrozenAdapterError("toolchain recorded identity disagrees with live output")
    try:
        provenance.validate_build_provenance(toolchain)
        provenance.verify_dependency_provenance(toolchain)
        provenance.verify_toolchain_provenance(toolchain)
        if provenance.capture_dependencies([Path(p) for p in toolchain["dependency_prefixes"]])["dependency_provenance"] != toolchain["dependency_provenance"]:
            raise FrozenAdapterError("toolchain live dependency inventory mismatch")
    except (provenance.CampaignRunError, KeyError, TypeError, ValueError) as error:
        raise FrozenAdapterError(f"toolchain live dependency or compiler identity mismatch: {error}") from error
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
            "instrumentation_kind",
            "allocator_identity_sha256",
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
        or description["instrumentation_kind"] != "none"
        or description["allocator_identity_sha256"]
        != _canonical_sha256(system_allocator_descriptor())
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


def _validate_build_contract(
    value: Any,
    toolchain: dict[str, Any],
    identity: dict[str, Any],
    *,
    frozen_source: Path,
    install_prefix: Path,
    installed_paths: set[str],
    adapter_source: Path,
    adapter_executable: Path,
) -> dict[str, Any]:
    build_contract = _require_exact_keys(
        value,
        {
            "configure_release_flags",
            "release_flags",
            "interprocedural_optimization",
            "shared_libraries",
            "compiler_cache",
            "dependency_set_sha256",
            "project",
            "adapter",
        },
        "effective build contract",
    )
    configured = normalize_release_flags(build_contract["configure_release_flags"])
    effective = normalize_release_flags(build_contract["release_flags"])
    ipo = build_contract["interprocedural_optimization"]
    if (
        not isinstance(ipo, bool)
        or build_contract["shared_libraries"] is not False
        or build_contract["compiler_cache"] != "none"
    ):
        raise FrozenAdapterError("effective build policy is invalid")
    if (
        build_contract["dependency_set_sha256"]
        != toolchain["dependency_set_sha256"]
    ):
        raise FrozenAdapterError("effective build dependency set is invalid")
    for label in ("project", "adapter"):
        evidence = _require_exact_keys(
            build_contract[label],
            {
                "build_dir",
                "configure_command",
                "cache",
                "archive_tools",
                "rules",
                "files",
                "bundle_sha256",
            "dependency_usage",
            },
            f"{label} build tree",
        )
        if (
            not isinstance(evidence["build_dir"], str)
            or not Path(evidence["build_dir"]).is_absolute()
            or not isinstance(evidence["configure_command"], list)
            or not evidence["configure_command"]
            or any(
                not isinstance(argument, str) or not argument
                for argument in evidence["configure_command"]
            )
        ):
            raise FrozenAdapterError(f"{label} build tree identity is invalid")
        build_path = Path(evidence["build_dir"])
        if label == "project":
            include_roots = (
                frozen_source,
                build_path,
                *(Path(p) for p in toolchain["dependency_prefixes"]),
            )
            compile_roots = (frozen_source, build_path)
            library_roots = (
                build_path,
                *(Path(p) for p in toolchain["dependency_prefixes"]),
            )
        else:
            include_roots = (
                adapter_source.parent.parent,
                build_path,
                install_prefix,
                *(Path(p) for p in toolchain["dependency_prefixes"]),
            )
            compile_roots = (adapter_source, build_path)
            library_roots = (
                build_path,
                install_prefix,
                *(Path(p) for p in toolchain["dependency_prefixes"]),
            )
        if label == "adapter":
            try:
                expected_executable_output = adapter_executable.resolve(
                    strict=True
                ).relative_to(build_path.resolve(strict=True)).as_posix()
            except (OSError, ValueError) as error:
                raise FrozenAdapterError(
                    "adapter executable is outside its build directory"
                ) from error
            expected_executable_producer = NinjaExecutableProducerPolicy(
                target_output=expected_executable_output,
                translation_unit=adapter_source
                / ("api_" + identity["api_generation"].replace(".", "_") + ".cpp"),
            )
        else:
            expected_executable_output = None
            expected_executable_producer = None
        live = _build_tree_evidence(
            build_path,
            evidence["configure_command"],
            release_flags=configured,
            interprocedural_optimization=ipo,
            openmp=identity["api_generation"] == "0.4",
            expected_cxx=Path(toolchain["cxx_executable"]),
            expected_cmake=Path(toolchain["cmake_executable"]),
            expected_ninja=Path(toolchain["ninja_executable"]),
            attested_dependency_roots=tuple(Path(p) for p in toolchain["dependency_prefixes"]),
            attested_include_roots=include_roots,
            attested_library_roots=library_roots,
            attested_compile_roots=compile_roots,
            expected_executable_producer=expected_executable_producer,
        )
        live["dependency_usage"] = attest_build_dependency_usage(live, toolchain, include_roots[:-len(toolchain["dependency_prefixes"])])
        if live != evidence:
            raise FrozenAdapterError(f"{label} build tree live identity mismatch")
        if label == "project":
            _validate_install_manifest(
                build_path, install_prefix, installed_paths
            )
        try:
            actual = shlex.split(evidence["cache"]["cxx_flags_release"], posix=True)
        except (KeyError, TypeError, ValueError) as error:
            raise FrozenAdapterError(f"{label} build tree release flags are invalid") from error
        if actual != effective:
            raise FrozenAdapterError("effective release flags disagree with build tree")
    return build_contract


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
            "build_contract",
            "frozen_source",
            "install",
            "adapter",
            "toolchain",
            "executable",
            "measurement_contract",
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
    toolchain = _validate_toolchain(stamp["toolchain"])
    git = Path(toolchain["git_executable"])
    frozen = _require_exact_keys(
        stamp["frozen_source"],
        {"commit", "tree", "source_dir", "materialized_source_dir", "build_overlay", "clean_before", "clean_after"},
        "frozen source",
    )
    if (
        not isinstance(frozen["commit"], str)
        or _COMMIT.fullmatch(frozen["commit"]) is None
        or not isinstance(frozen["tree"], str)
        or _COMMIT.fullmatch(frozen["tree"]) is None
        or not isinstance(frozen["source_dir"], str)
        or not Path(frozen["source_dir"]).is_absolute()
        or not Path(frozen["source_dir"]).is_dir()
    ):
        raise FrozenAdapterError("frozen source identity is invalid")
    if frozen["commit"] != identity["commit"] or frozen["tree"] != identity["tree"]:
        raise FrozenAdapterError("frozen source disagrees with implementation ID")
    if frozen["clean_before"] is not True or frozen["clean_after"] is not True:
        raise FrozenAdapterError("frozen source clean checks failed")
    frozen_source = Path(frozen["source_dir"])
    if (
        _git_output(frozen_source, git, "rev-parse", "HEAD") != frozen["commit"]
        or _git_output(frozen_source, git, "rev-parse", "HEAD^{tree}")
        != frozen["tree"]
        or _git_output(
            frozen_source,
            git,
            "status",
            "--porcelain",
            "--untracked-files=all",
        )
        != ""
    ):
        raise FrozenAdapterError("frozen source live Git identity mismatch")
    materialized = Path(frozen["materialized_source_dir"])
    if frozen["build_overlay"] is None:
        if materialized.resolve() != frozen_source.resolve():
            raise FrozenAdapterError("unattested frozen source materialization")
    else:
        overlay = _require_exact_keys(frozen["build_overlay"], {"base_commit", "patch_path", "patch_sha256", "allowed_modified_paths"}, "frozen source overlay")
        if (overlay["base_commit"] != frozen["commit"]
            or overlay["patch_path"] != provenance.BASELINE_OVERLAY.as_posix()
            or overlay["allowed_modified_paths"] != ["cmake/CPM.cmake"]):
            raise FrozenAdapterError("frozen source overlay scope is invalid")
        try:
            provenance.verify_baseline_source_overlay(
                pristine_source=frozen_source,
                materialized_source=materialized,
                overlay=frozen["build_overlay"],
            )
        except (provenance.CampaignRunError, KeyError, TypeError, ValueError) as error:
            raise FrozenAdapterError(f"frozen source overlay identity mismatch: {error}") from error
    frozen_source = materialized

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
    _validate_installed_semantics(prefix, package_files, identity["package_version"])

    adapter = _require_exact_keys(
        stamp["adapter"],
        {
            "files",
            "bundle_sha256",
            "source_dir",
            "build_dir",
            "configure_command",
        },
        "adapter",
    )
    source_files = _validate_records(adapter["files"], "adapter source files")
    if adapter["bundle_sha256"] != _canonical_sha256(source_files):
        raise FrozenAdapterError("adapter source bundle hash mismatch")
    _rehash_records(source_files, "adapter source")
    source_dir = Path(adapter["source_dir"])
    build_dir = Path(adapter["build_dir"])
    if (
        not source_dir.is_absolute()
        or not build_dir.is_absolute()
        or not (source_dir / "CMakeLists.txt").is_file()
        or not isinstance(adapter["configure_command"], list)
    ):
        raise FrozenAdapterError("adapter configure provenance is invalid")
    if {record["path"] for record in source_files} != _expected_adapter_sources(
        source_dir
    ):
        raise FrozenAdapterError("adapter source roster is not the closed bundle")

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
    build_contract = _validate_build_contract(
        stamp["build_contract"],
        toolchain,
        identity,
        frozen_source=frozen_source,
        install_prefix=prefix,
        installed_paths={record["path"] for record in package_files},
        adapter_source=source_dir,
        adapter_executable=executable_path,
    )
    description = _validate_description(stamp["describe"], identity)
    measurement = _require_exact_keys(
        stamp["measurement_contract"],
        {"instrumentation_kind", "allocator", "allocator_identity_sha256"},
        "measurement contract",
    )
    allocator = _require_exact_keys(
        measurement["allocator"],
        {"schema_version", "kind", "provider", "version", "library", "configuration"},
        "allocator descriptor",
    )
    if (
        measurement["instrumentation_kind"] != "none"
        or allocator != system_allocator_descriptor()
        or measurement["allocator_identity_sha256"] != _canonical_sha256(allocator)
        or description["instrumentation_kind"] != measurement["instrumentation_kind"]
        or description["allocator_identity_sha256"]
        != measurement["allocator_identity_sha256"]
    ):
        raise FrozenAdapterError("measurement contract is invalid")
    expected_command = adapter_configure_command(
        generation=identity["api_generation"],
        source=source_dir,
        build=build_dir,
        prefix=prefix,
        cmake=Path(toolchain["cmake_executable"]),
        ninja=Path(toolchain["ninja_executable"]),
        dependency_prefixes=[Path(p) for p in toolchain["dependency_prefixes"]],
        cxx=Path(toolchain["cxx_executable"]),
        cc=Path(toolchain["toolchain_provenance"]["compilers"]["c"]["invoked_path"]),
        identity_sha256=description["build_identity_sha256"],
        release_flags=build_contract["configure_release_flags"],
        interprocedural_optimization=build_contract[
            "interprocedural_optimization"
        ],
    )
    if adapter["configure_command"] != expected_command:
        raise FrozenAdapterError("adapter configure command is not exact")
    if build_contract["adapter"]["configure_command"] != expected_command:
        raise FrozenAdapterError("adapter build tree configure command is not exact")
    if Path(build_contract["adapter"]["build_dir"]).resolve() != build_dir.resolve():
        raise FrozenAdapterError("adapter build tree directory is inconsistent")
    expected_project_command = project_configure_command(
        source=frozen_source,
        build=Path(build_contract["project"]["build_dir"]),
        install=prefix,
        cxx=Path(toolchain["cxx_executable"]),
        cc=Path(toolchain["toolchain_provenance"]["compilers"]["c"]["invoked_path"]),
        cmake=Path(toolchain["cmake_executable"]),
        ninja=Path(toolchain["ninja_executable"]),
        dependency_prefixes=[Path(p) for p in toolchain["dependency_prefixes"]],
        openmp=identity["api_generation"] == "0.4",
        release_flags=build_contract["configure_release_flags"],
        interprocedural_optimization=build_contract[
            "interprocedural_optimization"
        ],
    )
    if build_contract["project"]["configure_command"] != expected_project_command:
        raise FrozenAdapterError("project configure command is not exact")
    if executable_path.parent.resolve() != build_dir.resolve():
        raise FrozenAdapterError("adapter executable is outside its build directory")
    return stamp


def adapter_configure_command(
    *,
    generation: str,
    source: Path,
    build: Path,
    prefix: Path,
    cmake: Path,
    ninja: Path,
    dependency_prefixes: Iterable[Path],
    cxx: Path,
    cc: Path | None = None,
    identity_sha256: str,
    release_flags: Iterable[str],
    interprocedural_optimization: bool,
) -> list[str]:
    """Return the isolated installed-consumer configure command."""

    if generation not in {"0.2", "0.3", "0.4"}:
        raise FrozenAdapterError(f"unsupported API generation: {generation}")
    if _SHA256.fullmatch(identity_sha256) is None:
        raise FrozenAdapterError("invalid build identity SHA-256")
    flags = normalize_release_flags(release_flags)
    if not isinstance(interprocedural_optimization, bool):
        raise FrozenAdapterError("interprocedural optimization must be boolean")
    openmp = "OFF" if generation == "0.4" else "ON"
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
        "-DCMAKE_CXX_FLAGS=",
        f"-DCMAKE_CXX_FLAGS_RELEASE={' '.join(flags)}",
        "-DCMAKE_CXX_COMPILER_LAUNCHER=",
        f"-DCMAKE_INTERPROCEDURAL_OPTIMIZATION={'ON' if interprocedural_optimization else 'OFF'}",
        "-DCMAKE_EXE_LINKER_FLAGS=",
        "-DCMAKE_EXE_LINKER_FLAGS_RELEASE=",
        "-DCMAKE_SHARED_LINKER_FLAGS=",
        "-DCMAKE_SHARED_LINKER_FLAGS_RELEASE=",
        "-DCMAKE_MODULE_LINKER_FLAGS=",
        "-DCMAKE_MODULE_LINKER_FLAGS_RELEASE=",
        f"-DCMAKE_CXX_COMPILER={cxx.resolve()}",
        f"-DCMAKE_C_COMPILER={(cc or cxx).resolve()}",
        "-DCMAKE_PREFIX_PATH=" + ";".join(str(p.resolve()) for p in [prefix, *dependency_prefixes]),
        "-DCMAKE_CXX_SCAN_FOR_MODULES=OFF",
        f"-Dquest_qsvt_DIR={prefix.resolve() / 'lib/cmake/quest_qsvt'}",
        f"-DQUEST_QSVT_ADAPTER_PACKAGE_PREFIX={prefix.resolve()}",
        f"-DQUEST_QSVT_ADAPTER_API={generation}",
        "-DQUEST_QSVT_ADAPTER_FFT_BACKEND=POCKETFFT",
        f"-DQUEST_QSVT_ADAPTER_PACKAGE_VERSION={generation}.0",
        f"-DQUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256={identity_sha256}",
        "-DCMAKE_DISABLE_FIND_PACKAGE_MPI=ON",
        f"-DCMAKE_DISABLE_FIND_PACKAGE_OpenMP={openmp}",
    ]


def project_configure_command(
    *,
    source: Path,
    build: Path,
    install: Path,
    cxx: Path,
    cc: Path | None = None,
    cmake: Path,
    ninja: Path,
    dependency_prefixes: Iterable[Path],
    openmp: bool,
    release_flags: Iterable[str],
    interprocedural_optimization: bool,
) -> list[str]:
    """Return the exact frozen-package configure command."""

    flags = normalize_release_flags(release_flags)
    if not isinstance(interprocedural_optimization, bool):
        raise FrozenAdapterError("interprocedural optimization must be boolean")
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
        "-DBUILD_TESTING=OFF",
        "-DCMAKE_CXX_FLAGS=",
        f"-DCMAKE_CXX_FLAGS_RELEASE={' '.join(flags)}",
        "-DCMAKE_CXX_COMPILER_LAUNCHER=",
        f"-DCMAKE_INTERPROCEDURAL_OPTIMIZATION={'ON' if interprocedural_optimization else 'OFF'}",
        "-DCMAKE_EXE_LINKER_FLAGS=",
        "-DCMAKE_EXE_LINKER_FLAGS_RELEASE=",
        "-DCMAKE_SHARED_LINKER_FLAGS=",
        "-DCMAKE_SHARED_LINKER_FLAGS_RELEASE=",
        "-DCMAKE_MODULE_LINKER_FLAGS=",
        "-DCMAKE_MODULE_LINKER_FLAGS_RELEASE=",
        "-DCMAKE_INSTALL_LIBDIR=lib",
        f"-DCMAKE_INSTALL_PREFIX={install.resolve()}",
        f"-DCMAKE_CXX_COMPILER={cxx.resolve()}",
        f"-DCMAKE_C_COMPILER={(cc or cxx).resolve()}",
        "-DCMAKE_PREFIX_PATH=" + ";".join(str(p.resolve()) for p in dependency_prefixes),
        "-DCMAKE_CXX_SCAN_FOR_MODULES=OFF",
        "-Dquest_qsvt_FETCH_DEPS=OFF",
        "-Dquest_qsvt_ENABLE_QUEST=OFF",
        "-Dquest_qsvt_ENABLE_BENCHMARKS=OFF",
        "-Dquest_qsvt_ENABLE_DOCS=OFF",
        "-Dquest_qsvt_ENABLE_INSTALL=ON",
        "-DCMAKE_DISABLE_FIND_PACKAGE_MPI=ON",
        f"-DCMAKE_DISABLE_FIND_PACKAGE_OpenMP={'OFF' if openmp else 'ON'}",
    ]
