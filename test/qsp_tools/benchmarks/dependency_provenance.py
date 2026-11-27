"""Dependency-manager-independent campaign build and source attestation."""
from __future__ import annotations
import hashlib
import json
import os
import re
import shlex
import shutil
import stat
import subprocess
import sys
_SHA256_RE = re.compile(r"[0-9a-f]{64}\Z")
from pathlib import Path
from typing import Any, Callable, Sequence

BASELINE_OVERLAY = Path("benchmarks/baseline_overlay/CPM.cmake")

class CampaignRunError(RuntimeError):
    """The executable or source state disagrees with the campaign manifest."""


def inspect_openmp_runtime_identity(
    library: Path, *, platform_name: str | None = None
) -> dict[str, str]:
    resolved = library.resolve()
    if not resolved.is_file():
        raise CampaignRunError(f"OpenMP runtime is missing: {resolved}")
    selected_platform = sys.platform if platform_name is None else platform_name
    if selected_platform == "darwin":
        if resolved.name != "libomp.dylib":
            raise CampaignRunError(f"OpenMP runtime version is invalid: {resolved}")
        name = "libomp"
        version_match = next(
            (
                re.search(r"(?:^|[-_])(?:openmp|libomp)-?([0-9]+(?:\.[0-9]+)+)", part)
                for part in reversed(resolved.parts[:-1])
                if re.search(r"(?:^|[-_])(?:openmp|libomp)-?([0-9]+(?:\.[0-9]+)+)", part)
            ),
            None,
        )
        if version_match is None:
            # Homebrew keeps the bare version as the directory after Cellar/libomp.
            version_match = next(
                (re.fullmatch(r"([0-9]+(?:\.[0-9]+)+(?:_[0-9]+)?)", part) for part in reversed(resolved.parts[:-1]) if re.fullmatch(r"[0-9]+(?:\.[0-9]+)+(?:_[0-9]+)?", part)),
                None,
            )
        if version_match is None:
            raise CampaignRunError(f"OpenMP runtime version cannot be derived from {resolved}")
        version = version_match.group(1).replace("_", ".")
    elif selected_platform.startswith("linux"):
        match = re.fullmatch(
            r"(lib(?:gomp|omp))\.so(?:\.(\d+(?:\.\d+)*))?", resolved.name
        )
        if match is None:
            raise CampaignRunError(
                f"Linux OpenMP runtime identity is invalid: {resolved}"
            )
        name, version = match.groups()
        if version is None:
            version_match = next(
                (re.search(r"(?:^|[-_])(?:openmp|libomp|gcc)-?([0-9]+(?:\.[0-9]+)+)", part) for part in reversed(resolved.parts[:-1]) if re.search(r"(?:^|[-_])(?:openmp|libomp|gcc)-?([0-9]+(?:\.[0-9]+)+)", part)),
                None,
            )
            if version_match is None:
                raise CampaignRunError(f"OpenMP runtime version cannot be derived from {resolved}")
            version = version_match.group(1)
    else:
        raise CampaignRunError(
            f"OpenMP runtime inspection is unsupported on {selected_platform}"
        )
    return {
        "name": name,
        "version": version,
        "absolute_path": str(resolved),
        "sha256": _sha256_file(resolved),
    }


def inspect_dependency_provenance(build: dict[str, Any]) -> dict[str, Any]:
    """Rehash every declared dependency input under its ordered prefix root."""

    expected = build["dependency_provenance"]
    roots = expected["roots"]
    root_map = {record["id"]: Path(record["absolute_path"]) for record in roots}
    if list(root_map) != [record["id"] for record in roots]:
        raise CampaignRunError("dependency root identifiers are not unique")
    files: list[dict[str, str]] = []
    for record in expected["identity_files"]:
        relative = Path(record["path"])
        if relative.is_absolute() or ".." in relative.parts:
            raise CampaignRunError("dependency identity path escapes its root")
        try:
            path = root_map[record["root_id"]] / relative
        except KeyError as error:
            raise CampaignRunError("dependency identity uses an unknown root") from error
        if not path.is_file():
            raise CampaignRunError(f"dependency identity file is missing: {path}")
        files.append({**record, "sha256": _sha256_file(path)})
    payload = {"roots": roots, "identity_files": files}
    return {**payload, "canonical_sha256": _canonical_sha256(payload)}


def verify_dependency_provenance(
    build: dict[str, Any],
    inspector: Callable[[dict[str, Any]], dict[str, Any]] = inspect_dependency_provenance,
) -> dict[str, Any]:
    actual = inspector(build)
    expected = build["dependency_provenance"]
    if actual != expected or actual["canonical_sha256"] != build["dependency_set_sha256"]:
        raise CampaignRunError(
            f"dependency provenance mismatch: expected={expected} actual={actual}"
        )
    return actual


def inspect_toolchain_provenance(build: dict[str, Any]) -> dict[str, Any]:
    """Rehash invoked wrappers, resolved compilers, and wrapper support inputs."""

    expected = build["toolchain_provenance"]
    compilers: dict[str, Any] = {}
    for language, record in expected["compilers"].items():
        invoked = Path(record["invoked_path"])
        resolved, discovered_support = _compiler_wrapper_inputs(invoked)
        if str(resolved) != record["resolved_path"]:
            raise CampaignRunError("compiler wrapper resolved input changed")
        configurations = _compiler_configuration_files(invoked)
        if {str(path.resolve()) for path in configurations} != {
            item["absolute_path"] for item in record["configuration_files"]
        }:
            raise CampaignRunError("compiler configuration input inventory changed")
        if {str(path.resolve()) for path in discovered_support} != {
            item["absolute_path"] for item in record["support_files"]
        }:
            raise CampaignRunError("compiler wrapper support input inventory changed")
        checked = dict(record)
        checked["support_symlinks"] = _support_symlink_records(discovered_support)
        for path_key, hash_key in (
            ("invoked_path", "invoked_sha256"),
            ("resolved_path", "resolved_sha256"),
        ):
            path = Path(record[path_key])
            if not path.is_file():
                raise CampaignRunError(f"{language} compiler input is missing: {path}")
            checked[hash_key] = _sha256_file(path)
        for group in ("configuration_files", "support_files"):
            checked[group] = [
                {"absolute_path": item["absolute_path"], "sha256": _sha256_file(Path(item["absolute_path"]))}
                for item in record[group]
            ]
        compilers[language] = checked
    environment = dict(expected["environment"])
    payload = {"environment": environment, "compilers": compilers}
    return {
        **payload,
        "environment_sha256": _canonical_sha256(environment),
        "canonical_sha256": _canonical_sha256(payload),
    }


def verify_toolchain_provenance(
    build: dict[str, Any],
    inspector: Callable[[dict[str, Any]], dict[str, Any]] = inspect_toolchain_provenance,
) -> dict[str, Any]:
    actual = inspector(build)
    if actual != build["toolchain_provenance"]:
        raise CampaignRunError("toolchain provenance mismatch")
    return actual


def _canonical_sha256(value: Any) -> str:
    encoded = json.dumps(value, sort_keys=True, separators=(",", ":")).encode()
    return hashlib.sha256(encoded).hexdigest()


def _sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    try:
        with path.open("rb") as source:
            for block in iter(lambda: source.read(1024 * 1024), b""):
                digest.update(block)
    except OSError as error:
        raise CampaignRunError(f"cannot hash {path}: {error}") from error
    return digest.hexdigest()


def compare_compile_contracts(
    stamps: dict[str, dict[str, Any]], *, expected_configuration_ids: list[str]
) -> str:
    """Require one identical normalized compile and link contract for every route."""

    if set(stamps) != set(expected_configuration_ids) or len(stamps) != len(
        expected_configuration_ids
    ):
        raise CampaignRunError("compile-contract configuration set is incomplete")
    reference_id = expected_configuration_ids[0]
    reference = stamps[reference_id]
    if reference.get("configuration_id") != reference_id:
        raise CampaignRunError("compile-contract stamp configuration mismatch")
    try:
        compile_contract = reference["compile"]["normalized_contract"]
        link_contract = reference["link"]["normalized_contract"]
    except (KeyError, TypeError) as error:
        raise CampaignRunError("compile-contract stamp is incomplete") from error
    expected_openmp = {
        configuration_id: available
        for configuration_id, available, _ in CONFIGURATIONS
    }
    enabled_runtime: dict[str, Any] | None = None
    for configuration_id in expected_configuration_ids[1:]:
        stamp = stamps[configuration_id]
        if stamp.get("configuration_id") != configuration_id:
            raise CampaignRunError("compile-contract stamp configuration mismatch")
        if stamp.get("compile", {}).get("normalized_contract") != compile_contract:
            raise CampaignRunError(
                f"compile contract differs for {configuration_id}"
            )
        if stamp.get("link", {}).get("normalized_contract") != link_contract:
            raise CampaignRunError(f"link contract differs for {configuration_id}")
    for configuration_id in expected_configuration_ids:
        runtime = stamps[configuration_id].get("link", {}).get("openmp_runtime")
        if not expected_openmp[configuration_id]:
            if runtime is not None:
                raise CampaignRunError(
                    f"OpenMP runtime is present for disabled {configuration_id}"
                )
            continue
        if not isinstance(runtime, dict):
            raise CampaignRunError(
                f"OpenMP runtime is missing for enabled {configuration_id}"
            )
        if enabled_runtime is None:
            enabled_runtime = runtime
        elif runtime != enabled_runtime:
            raise CampaignRunError(
                f"OpenMP runtime differs for enabled {configuration_id}"
            )
    return _canonical_sha256(
        {
            "compile": compile_contract,
            "link": link_contract,
            "openmp_runtime": enabled_runtime,
        }
    )


def _path_role(value: str, roots: dict[str, Path]) -> tuple[str, str]:
    candidate = Path(value)
    if not candidate.is_absolute():
        candidate = roots["build"] / candidate
    candidate = candidate.resolve()
    ordered_roles = ["harness", "build", "install", "source"] + (
        ["dependencies"] if "dependencies" in roots else []
    ) + sorted(
        role for role in roots if role.startswith("dependency_")
    )
    for role in ordered_roles:
        if role not in roots:
            continue
        root = roots[role].resolve()
        try:
            relative = candidate.relative_to(root)
        except ValueError:
            continue
        return role, relative.as_posix()
    return "external", str(candidate)


def _render_role_path(value: str, roots: dict[str, Path]) -> str:
    role, relative = _path_role(value, roots)
    label = {
        "harness": "<HARNESS>",
        "dependencies": "<DEPENDENCIES>",
        "build": "<BUILD>",
        "install": "<INSTALL>",
        "source": "<SOURCE>",
    }.get(role)
    if role.startswith("dependency_"):
        label = f"<{role.upper()}>"
    if label is None:
        return relative
    return label if relative in ("", ".") else f"{label}/{relative}"


def _dependency_roots(build: dict[str, Any]) -> dict[str, Path]:
    """Return every ordered dependency prefix under its stable placeholder id."""

    records = build["dependency_provenance"]["roots"]
    roots = {record["id"]: Path(record["absolute_path"]) for record in records}
    if list(roots) != [record["id"] for record in records]:
        raise CampaignRunError("dependency root identifiers are not unique")
    return roots


def _external_autodiff_proxy_identity(
    path: str | Path, roots: dict[str, Path]
) -> str | None:
    """Validate the one-entry proxy and return its external dependency role."""

    proxy = Path(path)
    if not proxy.is_absolute():
        proxy = roots["build"] / proxy
    proxy = proxy.parent.resolve() / proxy.name
    if proxy.name != _AUTODIFF_PROXY_DIRECTORY:
        return None
    if proxy.is_symlink() or not proxy.is_dir():
        raise CampaignRunError("compile autodiff compatibility proxy is missing")
    try:
        proxy.relative_to(roots["build"].resolve())
    except ValueError as error:
        raise CampaignRunError(
            "compile autodiff compatibility proxy is outside the build tree"
        ) from error
    entries = list(proxy.iterdir())
    if len(entries) != 1 or entries[0].name != "autodiff" or not entries[0].is_symlink():
        raise CampaignRunError("compile autodiff compatibility proxy inventory is invalid")
    external_autodiff = entries[0].resolve()
    if not (external_autodiff / "forward/dual.hpp").is_file():
        raise CampaignRunError("compile autodiff compatibility target is invalid")
    role, _ = _path_role(str(external_autodiff), roots)
    if role != "dependencies" and not role.startswith("dependency_"):
        raise CampaignRunError("compile autodiff compatibility target is unattested")
    return _render_role_path(str(external_autodiff), roots)


def normalize_compile_contract(
    record: dict[str, Any],
    *,
    configuration_id: str,
    expected_build_identity: str,
    roots: dict[str, Path],
) -> dict[str, Any]:
    """Normalize only the declared API/build/path/OpenMP command differences."""

    required_roots = {"harness", "source", "build", "install"}
    dependency_roles = {
        key for key in roots if key.startswith("dependency_") or key == "dependencies"
    }
    if not dependency_roles or set(roots) != required_roots | dependency_roles:
        raise CampaignRunError("compile normalization roots are incomplete")
    identity_prefix = "QUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256="
    identity_values = [
        item[len(identity_prefix) :]
        for item in record["definitions"]
        if item.startswith(identity_prefix)
    ]
    normalized_identity = [item.strip('\\""') for item in identity_values]
    if normalized_identity != [expected_build_identity]:
        raise CampaignRunError("compile build-identity definition mismatch")
    api_definition = "QUEST_QSVT_BENCH_API_0_3=1"
    has_api_definition = api_definition in record["definitions"]
    if has_api_definition != (configuration_id == "baseline"):
        raise CampaignRunError("compile API-generation definition mismatch")
    autodiff_override_definition = (
        "QUEST_QSVT_BENCH_EXTERNAL_AUTODIFF_OVERRIDE=1"
    )
    has_autodiff_override = autodiff_override_definition in record["definitions"]
    if not has_autodiff_override:
        raise CampaignRunError("compile autodiff compatibility override mismatch")
    definitions = [
        item
        for item in record["definitions"]
        if not item.startswith(identity_prefix)
        and item not in {api_definition, autodiff_override_definition}
    ]
    if "H5_BUILT_AS_STATIC_LIB" in definitions:
        raise CampaignRunError(
            "HDF5 compile definition polluted the benchmark harness contract"
        )
    include_search: list[list[str]] = []
    project_include_layout: list[tuple[str, str, str]] = []
    project_placeholder_emitted = False
    autodiff_override_paths: list[str] = []
    for kind, value in record["include_search"]:
        override_identity = (
            _external_autodiff_proxy_identity(value, roots)
            if kind == "-I"
            else None
        )
        if override_identity is not None:
            autodiff_override_paths.append(override_identity)
            include_search.append(["-I_AUTODIFF_PROXY", override_identity])
            continue
        role, relative = _path_role(value, roots)
        if role in {"harness", "source", "build", "install"}:
            project_include_layout.append((kind, role, relative))
            if not project_placeholder_emitted:
                include_search.append(["-I", "<QUEST_QSVT_HEADERS>"])
                project_placeholder_emitted = True
            continue
        if role not in dependency_roles:
            raise CampaignRunError(
                f"compile include is outside declared project/dependency roots: {value}"
            )
        include_search.append([kind, _render_role_path(value, roots)])
    if len(autodiff_override_paths) != 1:
        raise CampaignRunError("compile autodiff compatibility include mismatch")
    expected_layout = (
        _BASELINE_PROJECT_INCLUDE_LAYOUT
        if configuration_id == "baseline"
        else _CANDIDATE_PROJECT_INCLUDE_LAYOUT
    )
    if tuple(project_include_layout) != expected_layout:
        raise CampaignRunError(
            "project include layout disagrees with the API generation: "
            f"expected={expected_layout} actual={tuple(project_include_layout)}"
        )
    forced_inputs = [
        [kind, _render_role_path(value, roots)]
        for kind, value in record["forced_inputs"]
    ]
    input_role = _render_role_path(record["operation"]["input"], roots)
    output_role, _ = _path_role(record["operation"]["output"], roots)
    if not input_role.startswith("<HARNESS>/") or output_role != "build":
        raise CampaignRunError("compile input/output escapes declared roots")
    dependency_options = []
    for option in record["dependency_options"]:
        normalized = list(option)
        if len(normalized) == 2 and normalized[0] == "-MF":
            role, _ = _path_role(normalized[1], roots)
            if role != "build":
                raise CampaignRunError("compile dependency output escapes build root")
            normalized[1] = "<DEPENDENCY_FILE>"
        dependency_options.append(normalized)
    return {
        "contract_version": record["contract_version"],
        "semantic_flags": record["effective_release_flags"],
        "definitions": definitions,
        "include_search": include_search,
        "forced_inputs": forced_inputs,
        "diagnostics": record["diagnostics"],
        "dependency_options": dependency_options,
        "operation": {"input": input_role, "output": "<OBJECT>"},
    }


def normalize_link_contract(
    argv: list[str],
    *,
    expected_compiler: Path,
    roots: dict[str, Path],
    expected_object: Path,
    openmp_runtime: Path | None = None,
) -> dict[str, Any]:
    """Classify every harness link-driver argument and normalize declared roots."""

    if not argv or Path(argv[0]).resolve() != expected_compiler.resolve():
        raise CampaignRunError("link compiler disagrees with compile contract")
    runtime_family: str | None = None
    if openmp_runtime is not None:
        match = re.fullmatch(
            r"(libomp|libgomp)(?:\.so(?:\.\d+(?:\.\d+)*)?|(?:\.\d+)*\.dylib)",
            openmp_runtime.name,
        )
        if match is None:
            raise CampaignRunError("OpenMP link runtime has an unsupported name")
        runtime_family = match.group(1)

    def is_runtime_directory(value: str) -> bool:
        if openmp_runtime is None:
            return False
        candidate = Path(value)
        return (
            candidate.is_absolute()
            and candidate.resolve() == openmp_runtime.resolve().parent
        )

    saw_openmp_identity = False
    semantic_flags: list[str] = []
    object_inputs: list[Path] = []
    libraries: list[str] = []
    output: str | None = None
    index = 1
    while index < len(argv):
        token = argv[index]
        if token in {"-fopenmp", "-fopenmp=libomp", "-fopenmp=libgomp"}:
            if runtime_family is None:
                raise CampaignRunError("OpenMP link flag is present without a runtime")
            explicit_family = (
                token.removeprefix("-fopenmp=") if "=" in token else None
            )
            if explicit_family is not None and explicit_family != runtime_family:
                raise CampaignRunError("OpenMP link flag disagrees with the runtime")
            saw_openmp_identity = True
            index += 1
            continue
        if token == "-pthread" and runtime_family is not None:
            index += 1
            continue
        if token == "-L":
            if index + 1 >= len(argv):
                raise CampaignRunError("link option -L has no value")
            directory = argv[index + 1]
            if is_runtime_directory(directory):
                index += 2
                continue
            semantic_flags.extend(["-L", _render_role_path(directory, roots)])
            index += 2
            continue
        if token.startswith("-L") and len(token) > 2:
            directory = token[2:]
            if is_runtime_directory(directory):
                index += 1
                continue
            semantic_flags.append(f"-L{_render_role_path(directory, roots)}")
            index += 1
            continue
        if token.startswith("-Wl,-rpath,"):
            directory = token.removeprefix("-Wl,-rpath,")
            if is_runtime_directory(directory):
                index += 1
                continue
        if (
            token == "-Xlinker"
            and index + 3 < len(argv)
            and argv[index + 1] == "-rpath"
            and argv[index + 2] == "-Xlinker"
            and is_runtime_directory(argv[index + 3])
        ):
            index += 4
            continue
        if token in {"-lomp", "-lgomp"}:
            expected_library = f"-l{runtime_family.removeprefix('lib')}" if runtime_family else None
            if token != expected_library:
                raise CampaignRunError("OpenMP link library disagrees with the runtime")
            saw_openmp_identity = True
            index += 1
            continue
        if token == "-o":
            if output is not None or index + 1 >= len(argv):
                raise CampaignRunError("link command has invalid -o")
            role, _ = _path_role(argv[index + 1], roots)
            if role != "build":
                raise CampaignRunError("link output escapes build root")
            output = "<EXECUTABLE>"
            index += 2
            continue
        if token in {
            "-arch",
            "-target",
            "--target",
            "-isysroot",
            "--sysroot",
            "-syslibroot",
            "-Xlinker",
        }:
            if index + 1 >= len(argv):
                raise CampaignRunError(f"link option {token} has no value")
            semantic_flags.extend([token, argv[index + 1]])
            index += 2
            continue
        if token in {"-framework", "-weak_framework"}:
            if index + 1 >= len(argv):
                raise CampaignRunError(f"link option {token} has no value")
            libraries.extend([token, argv[index + 1]])
            index += 2
            continue
        if token in {"-DNDEBUG", "-UNDEBUG"}:
            semantic_flags.append(token)
            index += 1
            continue
        if token in {"-D", "-U"}:
            if index + 1 >= len(argv) or argv[index + 1] != "NDEBUG":
                raise CampaignRunError(f"unclassified link definition: {token}")
            semantic_flags.extend([token, "NDEBUG"])
            index += 2
            continue
        if token.startswith(("-Wl,", "-O", "-g", "-f", "-m", "-stdlib=", "-pthread")):
            semantic_flags.append(token)
            index += 1
            continue
        if token.startswith("-F") and len(token) > 2:
            semantic_flags.append(f"{token[:2]}{_render_role_path(token[2:], roots)}")
            index += 1
            continue
        if token.startswith("-l") and len(token) > 2:
            libraries.append(token)
            index += 1
            continue
        if token.startswith("-") or token.startswith("@"):
            raise CampaignRunError(f"unclassified link option: {token}")
        role, relative = _path_role(token, roots)
        if (
            openmp_runtime is not None
            and Path(token).resolve() == openmp_runtime.resolve()
        ):
            saw_openmp_identity = True
            index += 1
            continue
        suffix = Path(token).suffix
        if suffix == ".o":
            if role != "build":
                raise CampaignRunError("link object escapes build root")
            candidate = Path(token)
            object_inputs.append(
                candidate.resolve()
                if candidate.is_absolute()
                else (roots["build"] / candidate).resolve()
            )
        elif suffix in {".a", ".dylib", ".so", ".tbd"}:
            if Path(token).name == "libqsp_tools.a":
                raise CampaignRunError(
                    "aggregate qsp_tools archive polluted the benchmark link contract"
                )
            if role in {"source", "build", "install"}:
                libraries.append(f"<QUEST_QSVT_LIBRARY>/{Path(relative).name}")
            elif role == "dependencies":
                libraries.append(f"<DEPENDENCY_LIBRARY>/{relative}")
            elif role.startswith("dependency_"):
                libraries.append(f"<{role.upper()}_LIBRARY>/{relative}")
            else:
                libraries.append(relative)
        else:
            raise CampaignRunError(f"unclassified link input: {token}")
        index += 1
    harness_object = expected_object
    if not harness_object.is_absolute():
        harness_object = roots["build"] / harness_object
    if object_inputs != [harness_object.resolve()]:
        raise CampaignRunError(
            "link command must contain exactly the validated harness object"
        )
    if output is None:
        raise CampaignRunError("link command must contain an output")
    if runtime_family is not None and not saw_openmp_identity:
        raise CampaignRunError("OpenMP link command does not name its runtime")
    return {
        "contract_version": "0.1.0",
        "driver": "c++",
        "semantic_flags": semantic_flags,
        "objects": ["<HARNESS_OBJECT>"],
        "libraries": libraries,
        "output": output,
    }


def inspect_linked_library_inputs(
    executable: Path, *, platform_name: str | None = None
) -> list[Path]:
    """Return every existing non-virtual dynamic library loaded by the harness."""

    selected_platform = sys.platform if platform_name is None else platform_name
    command = (
        ["otool", "-L", str(executable)]
        if selected_platform == "darwin"
        else ["ldd", str(executable)]
        if selected_platform.startswith("linux")
        else None
    )
    if command is None:
        raise CampaignRunError(
            f"dynamic linkage inspection is unsupported on {selected_platform}"
        )
    try:
        output = subprocess.run(
            command, check=True, capture_output=True, text=True
        ).stdout
    except (OSError, subprocess.CalledProcessError) as error:
        raise CampaignRunError(f"cannot inspect dynamic linkage: {error}") from error
    libraries: set[Path] = set()
    lines = output.splitlines()[1:] if selected_platform == "darwin" else output.splitlines()
    for line in lines:
        stripped = line.strip()
        if not stripped:
            continue
        if selected_platform == "darwin":
            value = stripped.split(" ", maxsplit=1)[0]
            if value.startswith("@"):
                raise CampaignRunError(f"dynamic linkage is unresolved: {value}")
        else:
            soname, separator, resolution = stripped.partition("=>")
            if separator:
                value = resolution.strip().split(maxsplit=1)[0]
                if value == "not":
                    raise CampaignRunError(f"dynamic linkage is unresolved: {soname.strip()}")
            else:
                value = stripped.split(maxsplit=1)[0]
        path = Path(value)
        if path.is_absolute() and path.is_file():
            libraries.add(path.resolve())
    return sorted(libraries)


def _file_records(paths: list[Path], label: str) -> list[dict[str, str]]:
    records = []
    for path in paths:
        resolved = path.resolve()
        if not resolved.is_file():
            raise CampaignRunError(f"{label} file is missing: {resolved}")
        records.append({"absolute_path": str(resolved), "sha256": _sha256_file(resolved)})
    return records


def _support_symlink_records(paths: list[Path]) -> list[dict[str, str]]:
    """Bind lexical include paths to every link target along their resolution."""
    records: dict[str, dict[str, str]] = {}

    def visit(path: Path) -> None:
        for component in (*reversed(path.parents), path):
            if not component.is_symlink() or str(component) in records:
                continue
            try:
                target = os.readlink(component)
                resolved = component.resolve(strict=True)
            except (OSError, RuntimeError) as error:
                raise CampaignRunError(f"compiler support symlink is invalid: {component}") from error
            records[str(component)] = {
                "absolute_path": str(component),
                "target": target,
                "resolved_path": str(resolved),
            }
            target_path = Path(target)
            visit(target_path if target_path.is_absolute() else component.parent / target_path)

    for path in paths:
        visit(path.absolute())
    return [records[key] for key in sorted(records)]


def _tracked_source_paths(root: Path) -> list[str]:
    try:
        raw = subprocess.run(
            ["git", "ls-files", "-z"], cwd=root, check=True, capture_output=True
        ).stdout
    except (OSError, subprocess.CalledProcessError) as error:
        raise CampaignRunError(f"cannot enumerate baseline tracked files: {error}") from error
    paths = [item.decode() for item in raw.split(b"\0") if item]
    if not paths or len(paths) != len(set(paths)):
        raise CampaignRunError("baseline tracked file inventory is invalid")
    return paths


def _source_file_map(root: Path, paths: list[str] | None = None) -> dict[str, str]:
    records: dict[str, str] = {}
    selected = _tracked_source_paths(root) if paths is None else paths
    for relative in selected:
        path = root / relative
        if not path.is_file() and not path.is_symlink():
            raise CampaignRunError(f"baseline tracked file is missing: {relative}")
        mode = stat.S_IMODE(path.lstat().st_mode)
        content_identity = (
            f"symlink:{os.readlink(path)}"
            if path.is_symlink()
            else f"file:{_sha256_file(path)}"
        )
        records[relative] = f"{mode:o}:{content_identity}"
    return records


def verify_baseline_source_overlay(
    *, pristine_source: Path, materialized_source: Path, overlay: dict[str, Any]
) -> None:
    """Prove that the materialized baseline differs only by the hashed overlay."""

    if overlay.get("allowed_modified_paths") != ["cmake/CPM.cmake"] or overlay.get("patch_path") != BASELINE_OVERLAY.as_posix():
        raise CampaignRunError("baseline overlay may replace only the campaign-owned CPM bootstrap")
    _require_clean_commit(pristine_source, overlay["base_commit"], "baseline")
    patch = materialized_source / "cmake" / "CPM.cmake"
    expected_patch = overlay["patch_sha256"]
    if _sha256_file(patch) != expected_patch:
        raise CampaignRunError("baseline overlay patch hash mismatch")
    tracked = _tracked_source_paths(pristine_source)
    pristine = _source_file_map(pristine_source, tracked)
    actual_paths = sorted(
        path.relative_to(materialized_source).as_posix()
        for path in materialized_source.rglob("*") if path.is_file() or path.is_symlink()
    )
    if actual_paths != sorted(tracked):
        raise CampaignRunError("baseline overlay changed the source file inventory")
    materialized = _source_file_map(materialized_source, tracked)
    if set(pristine) != set(materialized):
        raise CampaignRunError("baseline overlay changed the source file inventory")
    changed = sorted(
        path for path in pristine if pristine[path] != materialized[path]
    )
    if changed != overlay["allowed_modified_paths"]:
        raise CampaignRunError(
            f"baseline overlay changed forbidden paths: {changed}"
        )


def materialize_baseline_source_overlay(
    *, pristine_source: Path, method_source: Path, destination: Path,
    overlay: dict[str, Any]
) -> Path:
    """Copy a clean historical checkout and apply the one attested CMake stub."""

    pristine = pristine_source.resolve()
    output = destination.resolve()
    _require_clean_commit(pristine, overlay["base_commit"], "baseline")
    patch_source = (method_source.resolve() / overlay["patch_path"]).resolve()
    if patch_source != (method_source.resolve() / BASELINE_OVERLAY).resolve():
        raise CampaignRunError("baseline overlay path is not the campaign-owned stub")
    if _sha256_file(patch_source) != overlay["patch_sha256"]:
        raise CampaignRunError("baseline overlay source hash mismatch")
    try:
        output.mkdir(parents=True, exist_ok=False)
        for relative in _tracked_source_paths(pristine):
            source_path = pristine / relative
            destination_path = output / relative
            destination_path.parent.mkdir(parents=True, exist_ok=True)
            if source_path.is_symlink():
                destination_path.symlink_to(os.readlink(source_path))
            else:
                shutil.copy2(source_path, destination_path)
        (output / "cmake" / "CPM.cmake").write_bytes(patch_source.read_bytes())
    except OSError as error:
        raise CampaignRunError(f"cannot materialize baseline overlay: {error}") from error
    verify_baseline_source_overlay(
        pristine_source=pristine,
        materialized_source=output,
        overlay=overlay,
    )
    return output


def _git(source: Path, *arguments: str) -> str:
    try:
        completed = subprocess.run(
            ["git", "-C", str(source), *arguments],
            check=True,
            capture_output=True,
            text=True,
        )
    except (OSError, subprocess.CalledProcessError) as error:
        detail = getattr(error, "stderr", "") or str(error)
        raise CampaignRunError(f"cannot inspect Git source {source}: {detail.strip()}") from error
    return completed.stdout.strip()


def _require_clean_commit(source: Path, expected_commit: str, label: str) -> None:
    actual = _git(source, "rev-parse", "HEAD")
    if actual != expected_commit:
        raise CampaignRunError(
            f"{label} commit mismatch: manifest={expected_commit} actual={actual}"
        )
    if _git(source, "status", "--porcelain", "--untracked-files=all"):
        raise CampaignRunError(f"{label} source is dirty: {source}")


def _compiler_configuration_files(compiler: Path) -> list[Path]:
    try:
        completed = subprocess.run(
            [str(compiler), "-###", "-x", "c++", "-c", "/dev/null"],
            check=True,
            capture_output=True,
            text=True,
        )
    except (OSError, subprocess.CalledProcessError) as error:
        raise CampaignRunError(f"cannot inspect compiler configuration: {error}") from error
    prefix = "Configuration file: "
    files = [
        Path(line[len(prefix) :]).resolve()
        for line in completed.stderr.splitlines()
        if line.startswith(prefix)
    ]
    return [Path(item["absolute_path"]) for item in _file_records(files, "compiler configuration")]


def _compiler_identity(compiler: Path) -> dict[str, str]:
    try:
        version = subprocess.run(
            [str(compiler), "--version"],
            check=True,
            capture_output=True,
            text=True,
        ).stdout.splitlines()[0]
        target = subprocess.run(
            [str(compiler), "-dumpmachine"],
            check=True,
            capture_output=True,
            text=True,
        ).stdout.strip()
    except (OSError, subprocess.CalledProcessError, IndexError) as error:
        raise CampaignRunError(f"cannot inspect compiler identity: {error}") from error
    lowered = version.lower()
    compiler_id = (
        "AppleClang"
        if "apple clang" in lowered
        else "Clang"
        if "clang" in lowered
        else "GNU"
        if "gcc" in lowered or "g++" in lowered
        else ""
    )
    match = re.search(r"(?:version\s+|\)\s+)(\d+\.\d+(?:\.\d+)?)", version)
    if not compiler_id or match is None or not target:
        raise CampaignRunError(f"unrecognized compiler identity: {version}")
    return {"id": compiler_id, "version": match.group(1), "target": target}


def _nix_gnu_header_inputs(invoked: Path, underlying: Path, support_root: Path) -> list[Path]:
    """Inventory the pinned GNU provider's headers, including libc's symlinks.

    Wrapper metadata identifies libc; driver queries identify intrinsic header
    directories. Lexical paths retain symlink mappings as well as terminal
    identities before compilation and during rediscovery. No consumed path
    receives a root-wide exemption from the exact input inventory.
    """
    prefix = underlying.resolve().parent.parent
    if not (prefix / "lib/gcc").is_dir():
        return []
    identity = _compiler_identity(invoked)
    if identity["id"] != "GNU" or "linux" not in identity["target"]:
        return []
    roots = [prefix / "include"] if (prefix / "include").is_dir() else []
    for name in ("include", "include-fixed"):
        try:
            value = subprocess.run(
                [str(invoked), "-print-file-name=" + name], check=True,
                capture_output=True, text=True,
                env={"LANG": "C", "LC_ALL": "C", "PATH": "/usr/bin:/bin"},
            ).stdout.strip()
        except (OSError, subprocess.CalledProcessError) as error:
            raise CampaignRunError("cannot inspect GNU compiler header directory") from error
        if value == name:
            continue
        path = Path(value)
        if not path.is_absolute() or not path.is_dir() or not path.resolve().is_relative_to(prefix):
            raise CampaignRunError("GNU intrinsic headers escape the pinned compiler provider")
        roots.append(path)
    libc_record = support_root / "orig-libc-dev"
    if libc_record.is_file():
        libc = Path(libc_record.read_text().strip())
        if not libc.is_absolute() or not (libc / "include").is_dir():
            raise CampaignRunError("pinned compiler libc header provider is invalid")
        roots.append(libc / "include")
    # Preserve the lexical path through glibc's linux/asm directory links;
    # resolving here would discard retargets to already inventoried headers.
    return sorted({path.absolute() for root in roots for path in _dependency_files(root)})


def _compiler_wrapper_inputs(invoked: Path) -> tuple[Path, list[Path]]:
    """Resolve a Nix cc-wrapper to its real compiler and complete support tree."""

    resolved_invoked = invoked.resolve()
    wrapper_root = resolved_invoked.parent.parent
    support_root = wrapper_root / "nix-support"
    original_record = support_root / "orig-cc"
    if not original_record.is_file():
        return invoked.resolve(), []
    try:
        original = Path(original_record.read_text().strip())
    except OSError as error:
        raise CampaignRunError(f"cannot read Nix compiler wrapper metadata: {error}") from error
    if original.is_dir():
        underlying = original / "bin" / resolved_invoked.name
    else:
        underlying = original
    if not underlying.is_file():
        raise CampaignRunError("Nix compiler wrapper underlying compiler is missing")
    support = sorted(path for path in support_root.rglob("*") if path.is_file())
    if original_record not in support:
        raise CampaignRunError("Nix compiler wrapper support inventory is incomplete")
    support.extend(_nix_gnu_header_inputs(invoked, underlying, support_root))
    return underlying.resolve(), sorted({path.absolute() for path in support})


def inspect_compilation_dependency_inputs(
    build_directory: Path, object_path: Path, *, ninja: Path | None = None
) -> list[Path]:
    """Read Ninja's retained dependency database for the harness object."""
    build_root = build_directory.resolve()
    resolved_object = (
        object_path.resolve()
        if object_path.is_absolute()
        else (build_root / object_path).resolve()
    )
    try:
        ninja_object = resolved_object.relative_to(build_root).as_posix()
    except ValueError as error:
        raise CampaignRunError("compilation object is outside the Ninja build root") from error
    try:
        output = subprocess.run(
            [str(ninja) if ninja is not None else "ninja", "-C", str(build_root), "-t", "deps", ninja_object],
            check=True, capture_output=True, text=True,
        ).stdout
    except (OSError, subprocess.CalledProcessError) as error:
        raise CampaignRunError(f"cannot inspect compilation dependency inputs: {error}") from error
    paths = []
    for line in output.splitlines()[1:]:
        if not line.startswith("    "):
            continue
        path = Path(line.strip())
        paths.append(path.resolve() if path.is_absolute() else (build_root / path).resolve())
    if not paths:
        raise CampaignRunError("compilation dependency input set is empty")
    return paths


def verify_dependency_usage_attested(
    *,
    build: dict[str, Any],
    compilation_inputs: list[Path],
    link_argv: list[str],
    linked_libraries: Sequence[Path] = (),
    project_roots: Sequence[Path] = (),
    link_working_directory: Path | None = None,
) -> list[str]:
    """Reject every consumed non-project input absent from exact provenance."""
    roots = _dependency_roots(build)
    dependency_inputs = {
        (roots[item["root_id"]] / item["path"]).resolve()
        for item in build["dependency_provenance"]["identity_files"]
        if item["kind"] in {"header", "library"}
    }
    toolchain_inputs: set[Path] = set()
    for compiler in build["toolchain_provenance"]["compilers"].values():
        toolchain_inputs.update(
            Path(compiler[key]).resolve()
            for key in ("invoked_path", "resolved_path")
        )
        for group in ("configuration_files", "support_files"):
            toolchain_inputs.update(
                Path(item["absolute_path"]).resolve() for item in compiler[group]
            )
    attested = dependency_inputs | toolchain_inputs
    project = [path.resolve() for path in project_roots]
    consumed: set[Path] = set()

    def record(path: Path) -> None:
        resolved = path.resolve()
        if any(resolved.is_relative_to(root) for root in project):
            return
        if resolved not in attested:
            raise CampaignRunError(
                f"unattested dependency/toolchain input was consumed: {resolved}"
            )
        consumed.add(resolved)

    for path in compilation_inputs:
        record(path)

    working_directory = (
        Path.cwd().resolve()
        if link_working_directory is None
        else link_working_directory.resolve()
    )

    def link_directory(value: str) -> Path:
        path = Path(value)
        return path.resolve() if path.is_absolute() else (working_directory / path).resolve()

    search_directories: list[Path] = []
    link_tokens = list(link_argv[1:])
    toolchain_environment = build["toolchain_provenance"]["environment"]
    for name, value in toolchain_environment.items():
        if name.startswith("NIX_LDFLAGS"):
            link_tokens.extend(shlex.split(value))
    index = 0
    while index < len(link_tokens):
        token = link_tokens[index]
        if token == "-L" and index + 1 < len(link_tokens):
            search_directories.append(link_directory(link_tokens[index + 1]))
            index += 2
            continue
        if token.startswith("-L") and len(token) > 2:
            search_directories.append(link_directory(token[2:]))
        index += 1

    for token in link_argv:
        if token.startswith("-"):
            continue
        path = Path(token)
        candidate = path if path.is_absolute() else working_directory / path
        if candidate.is_file() and (
            candidate.suffix in {".a", ".so", ".dylib", ".tbd"}
            or ".so." in candidate.name
        ):
            record(candidate)

    system_libraries = {"c", "c++", "dl", "gcc_s", "m", "pthread", "rt", "stdc++", "System"}
    for token in link_tokens:
        if not token.startswith("-l") or len(token) <= 2:
            continue
        name = token[2:]
        if name in {"omp", "gomp"}:
            continue
        resolved_library = next(
            (
                candidate
                for directory in search_directories
                for candidate in (
                    directory / f"lib{name}.dylib",
                    directory / f"lib{name}.so",
                    directory / f"lib{name}.a",
                )
                if candidate.is_file()
            ),
            None,
        )
        if resolved_library is None:
            if name in system_libraries:
                continue
            raise CampaignRunError(f"cannot resolve linked library input: {token}")
        record(resolved_library)
    for library in linked_libraries:
        resolved = library.resolve()
        if resolved.is_relative_to(Path("/usr/lib")) or resolved.is_relative_to(
            Path("/System/Library")
        ) or resolved.is_relative_to(Path("/lib")):
            continue
        record(resolved)
    return sorted(str(path) for path in consumed)



_DEPENDENCY_PROVENANCE_KEYS = {"roots", "identity_files", "canonical_sha256"}


_DEPENDENCY_ROOT_KEYS = {"id", "absolute_path"}


_DEPENDENCY_FILE_KEYS = {"root_id", "path", "kind", "sha256"}


_TOOLCHAIN_PROVENANCE_KEYS = {
    "environment",
    "environment_sha256",
    "compilers",
    "canonical_sha256",
}


_COMPILER_INPUT_KEYS = {
    "invoked_path",
    "invoked_sha256",
    "resolved_path",
    "resolved_sha256",
    "configuration_files",
    "support_files",
    "support_symlinks",
}


_FILE_IDENTITY_KEYS = {"absolute_path", "sha256"}
_SUPPORT_SYMLINK_KEYS = {"absolute_path", "target", "resolved_path"}


def _exact_keys(value: Any, expected: set[str], where: str) -> dict[str, Any]:
    if not isinstance(value, dict):
        raise CampaignRunError(f"{where} must be an object")
    actual = set(value)
    unknown = sorted(actual - expected)
    missing = sorted(expected - actual)
    if unknown:
        raise CampaignRunError(f"{where} has unknown keys: {', '.join(unknown)}")
    if missing:
        raise CampaignRunError(f"{where} is missing keys: {', '.join(missing)}")
    return value


def _string(value: Any, where: str) -> str:
    if not isinstance(value, str) or not value:
        raise CampaignRunError(f"{where} must be a non-empty string")
    return value


def _hash(value: Any, where: str) -> str:
    if not isinstance(value, str) or _SHA256_RE.fullmatch(value) is None:
        raise CampaignRunError(f"{where} must be a lowercase SHA-256")
    return value


def validate_build_provenance(build: dict[str, Any], where: str = "provenance") -> None:
    prefixes = build["dependency_prefixes"]
    if not isinstance(prefixes, list) or not prefixes:
        raise CampaignRunError(f"{where}.build.dependency_prefixes must be non-empty")
    if len(prefixes) != len(set(prefixes)):
        raise CampaignRunError(f"{where}.build.dependency_prefixes contains duplicates")
    for index, prefix in enumerate(prefixes):
        path = _string(prefix, f"{where}.build.dependency_prefixes[{index}]")
        if not Path(path).is_absolute():
            raise CampaignRunError(
                f"{where}.build.dependency_prefixes[{index}] must be absolute"
            )

    dependency = _exact_keys(
        build["dependency_provenance"],
        _DEPENDENCY_PROVENANCE_KEYS,
        f"{where}.build.dependency_provenance",
    )
    roots = dependency["roots"]
    files = dependency["identity_files"]
    if not isinstance(roots, list) or not roots:
        raise CampaignRunError(f"{where}.build.dependency_provenance.roots is empty")
    root_ids: set[str] = set()
    root_paths: list[str] = []
    for index, record in enumerate(roots):
        item = _exact_keys(
            record, _DEPENDENCY_ROOT_KEYS,
            f"{where}.build.dependency_provenance.roots[{index}]",
        )
        root_id = _string(item["id"], f"{where}.build.dependency_provenance.roots[{index}].id")
        root_path = _string(item["absolute_path"], f"{where}.build.dependency_provenance.roots[{index}].absolute_path")
        if not re.fullmatch(r"[a-z][a-z0-9_]*", root_id) or root_id in root_ids:
            raise CampaignRunError(f"{where}.build.dependency_provenance.roots has invalid id")
        if not Path(root_path).is_absolute() or root_path in root_paths:
            raise CampaignRunError(f"{where}.build.dependency_provenance.roots has invalid path")
        root_ids.add(root_id)
        root_paths.append(root_path)
    if root_paths != prefixes:
        raise CampaignRunError(f"{where}.build dependency roots disagree with prefixes")
    if not isinstance(files, list) or not files:
        raise CampaignRunError(f"{where}.build.dependency_provenance.identity_files is empty")
    identities: set[tuple[str, str]] = set()
    for index, record in enumerate(files):
        item = _exact_keys(
            record, _DEPENDENCY_FILE_KEYS,
            f"{where}.build.dependency_provenance.identity_files[{index}]",
        )
        root_id = _string(item["root_id"], f"{where}.build.dependency_provenance.identity_files[{index}].root_id")
        path = _string(item["path"], f"{where}.build.dependency_provenance.identity_files[{index}].path")
        kind = _string(item["kind"], f"{where}.build.dependency_provenance.identity_files[{index}].kind")
        if root_id not in root_ids or Path(path).is_absolute() or ".." in Path(path).parts:
            raise CampaignRunError(f"{where}.build.dependency_provenance.identity_files has invalid path")
        if kind not in {"header", "library", "metadata"} or (root_id, path) in identities:
            raise CampaignRunError(f"{where}.build.dependency_provenance.identity_files has invalid identity")
        identities.add((root_id, path))
        _hash(item["sha256"], f"{where}.build.dependency_provenance.identity_files[{index}].sha256")
    dependency_payload = {"roots": roots, "identity_files": files}
    if dependency["canonical_sha256"] != _canonical_sha256(dependency_payload):
        raise CampaignRunError(f"{where}.build.dependency_provenance canonical hash mismatch")
    if build["dependency_set_sha256"] != dependency["canonical_sha256"]:
        raise CampaignRunError(f"{where}.build.dependency_set_sha256 disagrees with dependency provenance")

    toolchain = _exact_keys(
        build["toolchain_provenance"], _TOOLCHAIN_PROVENANCE_KEYS,
        f"{where}.build.toolchain_provenance",
    )
    environment = toolchain["environment"]
    if not isinstance(environment, dict) or any(
        not isinstance(key, str)
        or not key.startswith("NIX_")
        or not isinstance(value, str)
        for key, value in environment.items()
    ):
        raise CampaignRunError(f"{where}.build.toolchain_provenance.environment is invalid")
    if toolchain["environment_sha256"] != _canonical_sha256(environment):
        raise CampaignRunError(f"{where}.build.toolchain_provenance environment hash mismatch")
    compilers = toolchain["compilers"]
    if not isinstance(compilers, dict) or set(compilers) != {"c", "cxx"}:
        raise CampaignRunError(f"{where}.build.toolchain_provenance.compilers must contain c and cxx")
    for language, record in compilers.items():
        item = _exact_keys(record, _COMPILER_INPUT_KEYS, f"{where}.build.toolchain_provenance.compilers.{language}")
        for key in ("invoked_path", "resolved_path"):
            path = _string(item[key], f"{where}.build.toolchain_provenance.compilers.{language}.{key}")
            if not Path(path).is_absolute():
                raise CampaignRunError(f"{where}.build.toolchain_provenance compiler path must be absolute")
        for key in ("invoked_sha256", "resolved_sha256"):
            _hash(item[key], f"{where}.build.toolchain_provenance.compilers.{language}.{key}")
        for key in ("configuration_files", "support_files"):
            records = item[key]
            if not isinstance(records, list):
                raise CampaignRunError(f"{where}.build.toolchain_provenance.{key} must be an array")
            for file_index, file_record in enumerate(records):
                checked = _exact_keys(file_record, _FILE_IDENTITY_KEYS, f"{where}.build.toolchain_provenance.compilers.{language}.{key}[{file_index}]")
                if not Path(_string(checked["absolute_path"], f"{where}.toolchain file")).is_absolute():
                    raise CampaignRunError(f"{where}.build.toolchain_provenance file path must be absolute")
                _hash(checked["sha256"], f"{where}.build.toolchain_provenance file hash")
        symlinks = item["support_symlinks"]
        if not isinstance(symlinks, list):
            raise CampaignRunError(f"{where}.build.toolchain_provenance.support_symlinks must be an array")
        symlink_paths: set[str] = set()
        for link_index, link_record in enumerate(symlinks):
            checked = _exact_keys(link_record, _SUPPORT_SYMLINK_KEYS, f"{where}.build.toolchain_provenance.compilers.{language}.support_symlinks[{link_index}]")
            for key in ("absolute_path", "resolved_path"):
                if not Path(_string(checked[key], f"{where}.toolchain symlink {key}")).is_absolute():
                    raise CampaignRunError(f"{where}.build.toolchain_provenance symlink paths must be absolute")
            _string(checked["target"], f"{where}.toolchain symlink target")
            if checked["absolute_path"] in symlink_paths:
                raise CampaignRunError(f"{where}.build.toolchain_provenance symlink path is duplicated")
            symlink_paths.add(checked["absolute_path"])
    toolchain_payload = {"environment": environment, "compilers": compilers}
    if toolchain["canonical_sha256"] != _canonical_sha256(toolchain_payload):
        raise CampaignRunError(f"{where}.build.toolchain_provenance canonical hash mismatch")


def _dependency_files(root: Path) -> list[Path]:
    """Follow split-output include/library directories without accepting cycles."""
    files: list[Path] = []
    def visit(directory: Path, ancestors: frozenset[Path]) -> None:
        resolved = directory.resolve(strict=True)
        if resolved in ancestors:
            raise CampaignRunError(f"dependency directory symlink cycle: {directory}")
        for path in sorted(directory.iterdir()):
            if path.is_dir():
                visit(path, ancestors | {resolved})
            elif path.is_file():
                files.append(path)
            else:
                raise CampaignRunError(f"unsupported or missing dependency input: {path}")
    visit(root, frozenset())
    return files


def capture_dependencies(prefixes: Sequence[Path]) -> dict[str, Any]:
    """Capture the ordered prefixes and every available dependency input."""
    roots = []
    records = []
    seen = set()
    for index, raw in enumerate(prefixes):
        root = Path(raw).resolve(strict=True)
        if not root.is_dir() or root in seen:
            raise CampaignRunError("dependency prefixes must be unique directories")
        seen.add(root)
        root_id = f"prefix_{index}"
        roots.append({"id": root_id, "absolute_path": str(root)})
        for path in _dependency_files(root):
            relative = path.relative_to(root)
            kind = (
                "header" if "include" in relative.parts or path.suffix in {".h", ".hpp", ".hxx", ".ipp", ".tpp"}
                else "library" if path.suffix in {".a", ".so", ".dylib", ".tbd"} or ".so." in path.name
                else "metadata"
            )
            records.append({"root_id": root_id, "path": relative.as_posix(), "kind": kind, "sha256": _sha256_file(path)})
    if not roots or not records:
        raise CampaignRunError("dependency prefixes must contain identity files")
    payload = {"roots": roots, "identity_files": records}
    digest = _canonical_sha256(payload)
    return {"dependency_prefixes": [root["absolute_path"] for root in roots], "dependency_provenance": {**payload, "canonical_sha256": digest}, "dependency_set_sha256": digest}


def capture_toolchain(c: Path, cxx: Path, environment: dict[str, str]) -> dict[str, Any]:
    """Capture invoked compilers, real wrapper inputs and explicit Nix controls."""
    recorded = {key: value for key, value in environment.items() if key.startswith("NIX_")}
    compilers = {}
    for language, value in (("c", c), ("cxx", cxx)):
        invoked = Path(value).absolute()
        resolved, support = _compiler_wrapper_inputs(invoked)
        compilers[language] = {
            "invoked_path": str(invoked), "invoked_sha256": _sha256_file(invoked),
            "resolved_path": str(resolved), "resolved_sha256": _sha256_file(resolved),
            "configuration_files": _file_records(_compiler_configuration_files(invoked), "compiler configuration"),
            "support_files": _file_records(sorted({path.resolve() for path in support}), "compiler support"),
            "support_symlinks": _support_symlink_records(support),
        }
    payload = {"environment": recorded, "compilers": compilers}
    return {**payload, "environment_sha256": _canonical_sha256(recorded), "canonical_sha256": _canonical_sha256(payload)}

_BASELINE_PROJECT_INCLUDE_LAYOUT = (
    ("-I", "harness", "."),
    ("-isystem", "install", "include/quest_qsvt"),
    ("-isystem", "install", "include/quest_qsvt/third_party"),
    ("-isystem", "install", "include/quest_qsvt/utilities"),
    ("-isystem", "install", "include/quest_qsvt/qsp_tools"),
    ("-isystem", "install", "include/quest_qsvt/intervals"),
    ("-isystem", "install", "include/quest_qsvt/qsvt_tools"),
    ("-isystem", "install", "include"),
)

_CANDIDATE_PROJECT_INCLUDE_LAYOUT = (
    ("-I", "harness", "."),
    ("-I", "build", "configured_files/include"),
    ("-I", "source", "src/utils/include"),
    ("-I", "source", "src/qsp_tools/solvers/include"),
    ("-I", "source", "src/qsp_tools/utils/include"),
    ("-I", "build", "src/qsp_tools/utils/include"),
    ("-I", "source", "src/intervals/include"),
    ("-I", "source", "src/qsp_tools/conventions/include"),
    ("-I", "source", "src/qsvt_tools/include"),
)

_AUTODIFF_PROXY_DIRECTORY = "nlft_bench_external_autodiff_include"

CONFIGURATIONS = (
    ("baseline", False, None),
    ("candidate_openmp_off", False, None),
    ("candidate_openmp_1", True, 1),
    ("candidate_openmp_2", True, 2),
    ("candidate_openmp_4", True, 4),
    ("candidate_openmp_8", True, 8),
    ("candidate_openmp_11", True, 11),
)
