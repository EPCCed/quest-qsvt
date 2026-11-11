"""Live Ninja evidence for the current campaign harness and comparable builds."""
from __future__ import annotations
from pathlib import Path
import shlex
import re
from typing import Any

import dependency_provenance as dependencies
import frozen_adapter_contract as frozen
import input_generator_contract as generator


def allocator_descriptor(
    evidence: dict[str, Any], build: dict[str, Any], *, declared: dict[str, Any] | None = None,
) -> dict[str, Any]:
    """Describe allocator configuration and link inputs, not process malloc binding."""
    selected = set()
    for record in evidence["dependency_usage"]:
        path = Path(record["path"])
        if path.as_posix().endswith("/hpx/config/defines.hpp"):
            selected.update(re.findall(r'^\s*#\s*define\s+HPX_HAVE_MALLOC\s+"([^"\n]+)"', path.read_text(), re.MULTILINE))
    if len(selected) > 1:
        raise dependencies.CampaignRunError("conflicting HPX allocator configuration")
    configured = next(iter(selected), None)
    libraries = {}
    for record in evidence["rules"]["linked_files"]:
        path = Path(record["resolved_path"]).resolve(strict=True)
        match = re.match(r"lib(jemalloc|tcmalloc(?:_minimal)?|mimalloc)(?:\.|-)", path.name)
        if match:
            libraries[path] = match[1].removesuffix("_minimal")
    if len(libraries) > 1:
        raise dependencies.CampaignRunError("multiple allocator libraries are linked")
    library, kind = next(iter(libraries.items()), (None, "system"))
    if configured is not None and configured != kind:
        raise dependencies.CampaignRunError("HPX allocator configuration disagrees with linked allocator")
    configuration = {
        "hpx_malloc": configured or "unavailable",
        "evidence_scope": "build-configuration-and-link-inputs",
        "process_malloc_binding": "unobserved",
    }
    if kind == "system":
        return frozen.system_allocator_descriptor()
    library_identity = {"absolute_path": str(library), "sha256": dependencies._sha256_file(library)}
    if kind != "jemalloc":
        if declared is None:
            raise dependencies.CampaignRunError(f"native {kind} allocator requires an explicit descriptor")
        if (
            declared["kind"] != kind
            or Path(declared["library"]["absolute_path"]).resolve() != library
            or declared["library"]["sha256"] != library_identity["sha256"]
            or any(key in declared["configuration"] and declared["configuration"][key] != value
                   for key, value in configuration.items())
        ):
            raise dependencies.CampaignRunError("native allocator descriptor disagrees with build evidence")
        # Preserve the caller-supplied provider/version: these allocators have
        # no automatic version or process-binding discovery in this tool.
        return declared
    provenance = build["provenance"]["build"]["dependency_provenance"]
    roots = {item["id"]: Path(item["absolute_path"]) for item in provenance["roots"]}
    versions = set()
    for record in provenance["identity_files"]:
        if record["path"].endswith("/jemalloc/jemalloc.h"):
            header = roots[record["root_id"]] / record["path"]
            if dependencies._sha256_file(header) != record["sha256"]:
                raise dependencies.CampaignRunError("allocator version header changed")
            versions.update(re.findall(r'^\s*#\s*define\s+JEMALLOC_VERSION\s+"([^"\n]+)"', header.read_text(), re.MULTILINE))
    if len(versions) != 1:
        raise dependencies.CampaignRunError("jemalloc version evidence is absent or ambiguous")
    return {
        "schema_version": "nlft-allocator-1",
        "kind": kind, "provider": kind, "version": next(iter(versions)),
        "library": library_identity,
        "configuration": configuration,
    }


def capture_native_contract(
    *, source: Path, build_directory: Path, binary: Path,
    build: dict[str, Any], configure_command: list[str],
    cmake: Path, ninja: Path,
    expected_implementation_commit: str | None = None,
) -> dict[str, Any]:
    source = source.resolve(strict=True)
    try:
        snapshot = generator.inspect_clean_source(source)
    except generator.GeneratorStampError as error:
        raise dependencies.CampaignRunError(f"native source snapshot is invalid: {error}") from error
    if Path(snapshot["repository_root"]) != source:
        raise dependencies.CampaignRunError("native source must be the repository root")
    if expected_implementation_commit is not None and snapshot["commit"] != expected_implementation_commit:
        raise dependencies.CampaignRunError("native source commit disagrees with the implementation")
    build_directory = build_directory.resolve(strict=True)
    provenance = build["provenance"]["build"]
    roots = tuple(Path(p) for p in provenance["dependency_prefixes"])
    evidence = frozen._build_tree_evidence(
        build_directory, configure_command,
        release_flags=provenance["configure_release_flags"],
        interprocedural_optimization=provenance["interprocedural_optimization"],
        openmp=build["task_runtime"] == "openmp",
        expected_cxx=Path(build["provenance"]["compiler"]["cxx_executable"]),
        expected_cmake=cmake, expected_ninja=ninja,
        attested_include_roots=(source, build_directory, *roots),
        attested_dependency_roots=roots,
        attested_library_roots=(build_directory, *roots),
        attested_compile_roots=(source, build_directory),
        expected_executable_producer=frozen.NinjaExecutableProducerPolicy(
            target_output=binary.resolve(strict=True).relative_to(build_directory).as_posix(),
            translation_unit=source / "test/qsp_tools/nlft_bench_harness.cpp",
        ),
    )
    openmp_libraries = [Path(item["resolved_path"]) for item in evidence["rules"]["linked_files"] if Path(item["resolved_path"]).name.startswith(("libomp.", "libgomp."))]
    openmp_flags = any(token == "-fopenmp" or token.startswith("-fopenmp=") for edge in evidence["rules"]["artifact_edges"] for key in ("FLAGS", "LINK_FLAGS", "LANGUAGE_COMPILE_FLAGS") for token in shlex.split(edge["variables"].get(key, "")))
    if build["task_runtime"] != "openmp" and (openmp_libraries or openmp_flags):
        raise dependencies.CampaignRunError(
            "native HPX/sequenced campaign unexpectedly links OpenMP; configure a fresh campaign build with -DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=ON"
        )
    # This exact header/library closure is re-read from the recorded Ninja, not
    # inferred merely from search paths or a dependency lockfile.
    evidence["dependency_usage"] = frozen.attest_build_dependency_usage(
        evidence, {**provenance, "ninja_executable": str(ninja)}, project_roots=(source, build_directory)
    )
    try:
        if generator.inspect_clean_source(source) != snapshot:
            raise dependencies.CampaignRunError("native source changed during build attestation")
    except generator.GeneratorStampError as error:
        raise dependencies.CampaignRunError(f"native source changed during build attestation: {error}") from error
    return {
        "source_dir": str(source),
        "source_snapshot": snapshot,
        "cmake": {"absolute_path": str(cmake.absolute()), "sha256": dependencies._sha256_file(cmake)},
        "ninja": {"absolute_path": str(ninja.absolute()), "sha256": dependencies._sha256_file(ninja)},
        "build": evidence,
    }


def validate_native_contract(
    value: Any, *, build: dict[str, Any], binary: Path,
    expected_implementation_commit: str | None = None,
) -> dict[str, Any]:
    if not isinstance(value, dict) or set(value) != {"source_dir", "source_snapshot", "cmake", "ninja", "build"}:
        raise dependencies.CampaignRunError("native build contract fields are invalid")
    for key in ("cmake", "ninja"):
        record = value[key]
        if not isinstance(record, dict) or set(record) != {"absolute_path", "sha256"}:
            raise dependencies.CampaignRunError(f"native {key} identity is invalid")
        path = Path(record["absolute_path"])
        if not path.is_absolute() or dependencies._sha256_file(path) != record["sha256"]:
            raise dependencies.CampaignRunError(f"native {key} identity changed")
    actual = capture_native_contract(
        source=Path(value["source_dir"]), build_directory=Path(value["build"]["build_dir"]),
        binary=binary, build=build, configure_command=value["build"]["configure_command"],
        cmake=Path(value["cmake"]["absolute_path"]), ninja=Path(value["ninja"]["absolute_path"]),
        expected_implementation_commit=expected_implementation_commit,
    )
    if actual != value:
        raise dependencies.CampaignRunError("native build contract live identity mismatch")
    return actual


def ordered_harness_contract(
    evidence: dict[str, Any], *, translation_unit: Path,
    project_roots: tuple[Path, ...], build: dict[str, Any],
    expected_build_identity: str | None = None,
) -> dict[str, Any]:
    """Keep ordered effective arguments while abstracting declared project roots."""
    build_directory = Path(evidence["build_dir"])
    prefixes = [Path(path).resolve() for path in build["provenance"]["build"]["dependency_prefixes"]]
    runtime = build["provenance"]["runtime"]
    runtime_path = Path(runtime["absolute_path"]).resolve() if runtime is not None else None
    roots = tuple(path.resolve() for path in project_roots)
    def normalized_path(value: str) -> str:
        path = Path(value)
        path = (path if path.is_absolute() else build_directory / path).resolve()
        if runtime_path is not None and path == runtime_path:
            return "<EXECUTOR_RUNTIME>"
        for index, root in enumerate(prefixes):
            if path.is_relative_to(root):
                return f"<DEPENDENCY_{index}>/{path.relative_to(root)}"
        if any(path.is_relative_to(root) for root in roots):
            return "<PROJECT>"
        raise dependencies.CampaignRunError(f"effective harness input is outside attested roots: {path}")
    edges = frozen._ninja_edges((build_directory / "build.ninja").read_text())
    inputs = evidence["rules"]["compile_inputs"]
    wanted = [item["object_output"] for item in inputs if Path(item["resolved_path"]).resolve() == translation_unit.resolve()]
    if len(wanted) != 1:
        raise dependencies.CampaignRunError("effective harness translation unit is ambiguous")
    compile_edges = [edge for edge in edges if wanted[0] in edge.outputs]
    if len(compile_edges) != 1:
        raise dependencies.CampaignRunError("effective harness compiler edge is ambiguous")
    executable_outputs = [output for item in evidence["rules"]["artifact_edges"] if item["rule"].startswith("CXX_EXECUTABLE_LINKER") for output in item["outputs"]]
    link_edges = [edge for edge in edges if any(output in edge.outputs for output in executable_outputs)]
    if len(link_edges) != 1:
        raise dependencies.CampaignRunError("effective harness link edge is ambiguous")
    compile_edge, link_edge = compile_edges[0], link_edges[0]
    used_proxy = False
    def path_argument(value: str) -> str:
        nonlocal used_proxy
        proxy = dependencies._external_autodiff_proxy_identity(value, {"build": build_directory, **{f"dependency_{index}": prefix for index, prefix in enumerate(prefixes)}})
        if proxy is not None:
            used_proxy = True
            return f"<AUTODIFF_PROXY>/{proxy}"
        return normalized_path(value)
    def flags(value: str) -> list[str]:
        runtime_flags = {"-pthread"} if runtime is not None else set()
        if runtime is not None and runtime["kind"] == "openmp":
            runtime_flags.update({"-fopenmp", "-fopenmp=libomp", "-fopenmp=libgomp"})
        tokens = shlex.split(value)
        result = []
        index = 0
        while index < len(tokens):
            token = tokens[index]
            if token in runtime_flags:
                index += 1
                continue
            if token in {"-I", "-isystem", "-iquote", "-include", "-imacros", "-isysroot", "--sysroot", "-L"}:
                index += 1
                if index >= len(tokens):
                    raise dependencies.CampaignRunError("effective path option is missing its input")
                result.extend((token, path_argument(tokens[index])))
            elif token.startswith(("-I", "-L")) and len(token) > 2:
                result.append(token[:2] + path_argument(token[2:]))
            elif token.startswith("--sysroot="):
                result.append("--sysroot=" + path_argument(token.partition("=")[2]))
            elif token.startswith("-Wl,-rpath,"):
                result.append("-Wl,-rpath," + ":".join(path_argument(path) for path in token[len("-Wl,-rpath,"):].split(":")))
            else:
                result.append(token)
            index += 1
        return result
    identity_values = {
        "QUEST_QSVT_BENCH_BUILD_IDENTITY_SHA256": expected_build_identity,
        "QUEST_QSVT_BENCH_FFT_BACKEND": build["fft_backend"],
        "QUEST_QSVT_BENCH_HPX_VERSION": runtime["version"] if runtime is not None and runtime["kind"] == "hpx" else "",
        "QUEST_QSVT_BENCH_EXTERNAL_AUTODIFF_OVERRIDE": "1",
        "QUEST_QSVT_BENCH_INSTRUMENTATION_KIND": build["instrumentation_kind"],
        "QUEST_QSVT_BENCH_INSTRUMENTATION_IDENTITY_SHA256": build["instrumentation_identity_sha256"],
        "QUEST_QSVT_BENCH_ALLOCATOR_IDENTITY_SHA256": build["allocator_identity_sha256"],
    }
    if build["implementation_id"] in frozen.implementation_capabilities():
        generation = frozen.frozen_identity(build["implementation_id"])["api_generation"]
        identity_values["QUEST_QSVT_BENCH_API_" + generation.replace(".", "_")] = "1"
    definitions = []
    proxy_marker = False
    for token in shlex.split(compile_edge.variables.get("DEFINES", "")):
        name, separator, value = token.removeprefix("-D").partition("=")
        if name not in identity_values:
            definitions.append(token)
            continue
        literal = value.strip('"')
        expected = identity_values[name]
        if not separator or (re.fullmatch(r"[0-9a-f]{64}", literal) is None if expected is None else literal != expected):
            raise dependencies.CampaignRunError(f"effective identity definition is invalid: {name}")
        proxy_marker = proxy_marker or name == "QUEST_QSVT_BENCH_EXTERNAL_AUTODIFF_OVERRIDE"
    def project_path(value: str) -> str:
        path = Path(value)
        path = (path if path.is_absolute() else build_directory / path).resolve()
        for index, root in sorted(enumerate(roots), key=lambda item: len(item[1].parts), reverse=True):
            if path.is_relative_to(root):
                return f"<PROJECT_{index}>/{path.relative_to(root)}"
        raise dependencies.CampaignRunError(f"project input is outside project roots: {path}")
    project_includes = []
    project_libraries = []
    include_tokens = shlex.split(compile_edge.variables.get("INCLUDES", ""))
    includes = []
    index = 0
    while index < len(include_tokens):
        token = include_tokens[index]
        if token in {"-I", "-isystem", "-iquote", "-include", "-imacros"}:
            index += 1
            if index >= len(include_tokens):
                raise dependencies.CampaignRunError("effective include option is missing a path")
            kind, path = token, include_tokens[index]
        elif token.startswith("-I"):
            kind, path = "-I", token[2:]
        elif token.startswith("-isystem"):
            kind, path = "-isystem", token[len("-isystem"):]
        else:
            raise dependencies.CampaignRunError(f"unclassified include token: {token}")
        proxy_identity = dependencies._external_autodiff_proxy_identity(path, {"build": build_directory, **{f"dependency_{index}": prefix for index, prefix in enumerate(prefixes)}})
        normalized = normalized_path(path) if proxy_identity is None else proxy_identity
        used_proxy = used_proxy or proxy_identity is not None
        item = [kind, normalized] if proxy_identity is None else ["-I_AUTODIFF_PROXY", proxy_identity]
        if normalized == "<PROJECT>":
            project_includes.append([kind, project_path(path)])
            item = ["project", normalized]
        if not includes or item != ["project", "<PROJECT>"] or includes[-1] != item:
            includes.append(item)
        index += 1
    libraries = []
    for token in shlex.split(link_edge.variables.get("LINK_LIBRARIES", "")):
        if token.startswith("-"):
            declared_runtime_tokens = {"-pthread"} if runtime is not None else set()
            if runtime is not None and runtime["kind"] == "openmp":
                declared_runtime_tokens.update({"-lomp", "-lgomp"})
            if token not in declared_runtime_tokens:
                libraries.append(token)
        else:
            path = normalized_path(token)
            if path == "<EXECUTOR_RUNTIME>":
                continue
            if path == "<PROJECT>":
                project_libraries.append(project_path(token))
            if not libraries or path != "<PROJECT>" or libraries[-1] != path:
                libraries.append(path)
    compile_flags = flags(compile_edge.variables.get("FLAGS", ""))
    if proxy_marker != used_proxy:
        raise dependencies.CampaignRunError("external autodiff proxy and definition disagree")
    return {"compile_flags": compile_flags, "definitions": definitions, "includes": includes, "link_flags": flags(link_edge.variables.get("FLAGS", "") + " " + link_edge.variables.get("LINK_FLAGS", "")), "link_paths": flags(link_edge.variables.get("LINK_PATH", "")), "libraries": libraries,
        "project_include_order": project_includes,
        "project_library_order": project_libraries,
        "project_input_identities": sorted(({"path": project_path(item["path"]), "sha256": item["sha256"]} for item in evidence["dependency_usage"] if any(Path(item["path"]).resolve().is_relative_to(root) for root in roots)), key=lambda item: item["path"]),
    }
