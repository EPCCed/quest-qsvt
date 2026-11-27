"""Source/build association for exploratory campaigns, not a rebuild attestation."""
from pathlib import Path
import json
import shlex
import subprocess
import sys

# Reuse the maintained .19 source, Ninja and compiler-input policies. Its full
# native stamp additionally requires a controlled Release rebuild; this tool
# deliberately does not claim that stronger contract for a Debug smoke build.
sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import input_generator_contract as source_contract
import dependency_provenance as dependencies
import frozen_adapter_contract as frozen


def validate_source_build_association(source, cache, description, source_root, build_root):
    source_root, build_root = str(Path(source_root).resolve()), str(Path(build_root).resolve())
    if (source.get("clean") is not True or source.get("repository_root") != source_root
            or cache.get("CMAKE_HOME_DIRECTORY") != source_root
            or cache.get("CMAKE_CACHEFILE_DIR") != build_root
            or cache.get("CMAKE_GENERATOR") != "Ninja"
            or not cache.get("CMAKE_CXX_COMPILER")
            or description.get("source_directory") != source_root
            or description.get("build_directory") != build_root
            or description.get("source_commit") != source.get("commit")
            or description.get("source_tree") != source.get("tree")
            or description.get("source_clean_at_configure") is not True
            or description.get("identity_scope") != "configure_time_source_identity"
            or any(not description.get(key) for key in ("compiler", "hpx", "fft_backend"))):
        raise ValueError("native compiled identity does not match the clean source/CMake build")
    return {"source_commit": source["commit"], "source_tree": source["tree"],
            "source_directory": source_root, "build_directory": build_root,
            "controlled_rebuild_attested": False,
            "scope": "live_source_build_graph_and_compiled_identity_association",
            "unattested": ["historical_build_environment", "process_library_binding",
                           "closed_dependency_prefix_inventory"]}


def read_cache(path):
    values = {}
    for line in path.read_text().splitlines():
        if not line or line.startswith(("//", "#")) or "=" not in line: continue
        key, value = line.split("=", 1)
        values[key.split(":", 1)[0]] = value
    return values


def checked_command(argv, cwd):
    result = subprocess.run(list(map(str, argv)), cwd=cwd, capture_output=True,
                            text=True, check=False)
    if result.returncode:
        raise ValueError(f"build inspection failed: {argv}: {result.stderr}")
    return result.stdout


def capture_linked_files(tokens, build):
    files, unresolved = set(), set()
    for token in tokens:
        path = Path(token)
        path = path if path.is_absolute() else Path(build)/path
        if not token.startswith("-") and path.is_file():
            files.add(path.resolve())
        else:
            unresolved.add(token)
    return {"files": [{"path": str(path), "sha256": dependencies._sha256_file(path)}
                      for path in sorted(files)], "unresolved_tokens": sorted(unresolved)}


def capture_build_association(source, build, binary, description):
    source, build, binary = (Path(path).resolve(strict=True) for path in (source, build, binary))
    snapshot = source_contract.inspect_clean_source(source)
    cache = read_cache(build/"CMakeCache.txt")
    association = validate_source_build_association(snapshot, cache, description, source, build)
    target = binary.relative_to(build).as_posix()
    if target != "test/qsp_tools/approximation_bench_harness":
        raise ValueError("native harness is not the selected CMake build output")
    ninja = Path(cache["CMAKE_MAKE_PROGRAM"]).resolve(strict=True)
    compiler = Path(cache["CMAKE_CXX_COMPILER"]).absolute()
    underlying, wrapper_inputs = dependencies._compiler_wrapper_inputs(compiler)
    # Freshness is established by the separately invoked ordinary build and
    # its receipt. Ninja -n can exit after simulated manifest regeneration
    # without inspecting the requested target (notably with CMake glob checks).
    edges = frozen._selected_ninja_edges(frozen._ninja_edges((build/"build.ninja").read_text()), target, build_dir=build)
    compile_edges = [edge for edge in edges if edge.rule.startswith("CXX_COMPILER__")]
    link_edges = [edge for edge in edges if edge.rule.startswith("CXX_EXECUTABLE_LINKER__")]
    if len(link_edges) != 1 or target not in link_edges[0].outputs or not compile_edges:
        raise ValueError("native executable producer is missing or ambiguous")
    commands = json.loads((build/"compile_commands.json").read_text())
    records, files, own_sources = [], set(), set()
    for edge in compile_edges:
        if len(edge.inputs) != 1 or len(edge.outputs) != 1:
            raise ValueError("native compile edge has an unsupported producer shape")
        unit = Path(edge.inputs[0])
        unit = (unit if unit.is_absolute() else build/unit).resolve(strict=True)
        if not unit.is_relative_to(source):
            raise ValueError("native compile unit is outside the current source tree")
        object_path = (build/edge.outputs[0]).resolve(strict=True)
        matches = []
        for item in commands:
            directory = Path(item["directory"]).resolve()
            item_source = Path(item["file"])
            item_source = (item_source if item_source.is_absolute() else directory/item_source).resolve()
            if item_source != unit: continue
            argv = item.get("arguments") or shlex.split(item["command"])
            if "-o" in argv and (directory/argv[argv.index("-o")+1]).resolve() == object_path:
                matches.append({"directory": str(directory), "arguments": argv})
        if len(matches) != 1:
            raise ValueError("native compile commands do not identify each producer exactly once")
        consumed = dependencies.inspect_compilation_dependency_inputs(build, object_path, ninja=ninja)
        files.update([unit, object_path, *consumed])
        records.append({"source": str(unit), "object": str(object_path),
                        "effective_command": matches[0], "edge_variables": edge.variables})
        if unit.parent == Path(__file__).resolve().parent: own_sources.add(unit.name)
    expected_sources = {path.name for path in Path(__file__).resolve().parent.glob("native_*.cpp")}
    if own_sources != expected_sources:
        raise ValueError("native executable does not contain the complete current harness")
    main = next(record for record in records if Path(record["source"]).name == "native_main.cpp")
    definitions = {}
    for token in main["effective_command"]["arguments"]:
        if token.startswith("-D") and "=" in token:
            name, value = token[2:].split("=", 1)
            definitions[name] = value.strip('"')
    for macro, key in (("SOURCE_COMMIT", "source_commit"), ("SOURCE_TREE", "source_tree"),
                       ("SOURCE_DIRECTORY", "source_directory"), ("BUILD_DIRECTORY", "build_directory")):
        if definitions.get("QUEST_QSVT_APPROXIMATION_"+macro) != description[key]:
            raise ValueError("compiled identity disagrees with the effective compiler arguments")
    for macro, key in (("HPX_VERSION", "hpx"), ("FFT_BACKEND", "fft_backend")):
        if definitions.get("QUEST_QSVT_BENCH_"+macro) != description[key]:
            raise ValueError("native dependency description disagrees with the compiler arguments")
    if description["fft_backend"] != cache.get("quest_qsvt_FFT_BACKEND", "").lower():
        raise ValueError("native FFT backend disagrees with CMake")
    compiler_identity = dependencies._compiler_identity(compiler)
    if compiler_identity["version"] not in description["compiler"]:
        raise ValueError("native compiler banner disagrees with the configured compiler")
    # Resolve file operands in the link working directory, including project
    # archives that CMake lists as implicit Ninja inputs.
    # -l resolution and process loader binding remain explicitly unattested.
    linked = capture_linked_files(
        [token for edge in edges for token in shlex.split(edge.variables.get("LINK_LIBRARIES", ""))], build)
    files.update(Path(record["path"]) for record in linked["files"])
    for edge in edges:
        for output in edge.outputs:
            path = build/output
            if path.is_file(): files.add(path.resolve())
    files.update([compiler, underlying, ninja, Path(cache["CMAKE_COMMAND"]),
                  binary, *wrapper_inputs])
    files.update(build/name for name in ("CMakeCache.txt", "compile_commands.json", "build.ninja", "CMakeFiles/rules.ninja"))
    files.update(build/name for name in (".ninja_log", ".ninja_deps", "CMakeFiles/VerifyGlobs.cmake")
                 if (build/name).is_file())
    file_records = [{"path": str(path), "sha256": dependencies._sha256_file(path)} for path in sorted(files)]
    if source_contract.inspect_clean_source(source) != snapshot:
        raise ValueError("source changed during native build inspection")
    return {"association": association, "source_snapshot": snapshot,
            "compiler_identity": compiler_identity,
            "compile_units": records, "linked_file_inputs": linked["files"],
            "unresolved_link_tokens": linked["unresolved_tokens"],
            "link_variables": link_edges[0].variables,
            "files": file_records}


def verify_build_association(value):
    source = Path(value["source_snapshot"]["repository_root"])
    if source_contract.inspect_clean_source(source) != value["source_snapshot"]:
        raise ValueError("campaign source snapshot changed")
    for record in value["files"]:
        if dependencies._sha256_file(Path(record["path"])) != record["sha256"]:
            raise ValueError(f"campaign build input changed: {record['path']}")


def preflight_implementation():
    paths = [Path(__file__), Path(__file__).with_name("prepare_build.py"),
             Path(source_contract.__file__), Path(dependencies.__file__), Path(frozen.__file__)]
    return [{"path": str(path.resolve()), "sha256": dependencies._sha256_file(path)} for path in paths]


def prepare_build_receipt(source, build, binary, output, *, jobs=1):
    """Run an ordinary incremental target build explicitly, then bind its inputs."""
    source, build = (Path(path).resolve(strict=True) for path in (source, build))
    binary, output = Path(binary).resolve(), Path(output).resolve()
    if output.exists(): raise ValueError("build receipt already exists")
    if type(jobs) is not int or jobs < 1: raise ValueError("jobs must be a positive integer")
    if binary != build/"test/qsp_tools/approximation_bench_harness":
        raise ValueError("preflight requires the exact approximation target output")
    snapshot = source_contract.inspect_clean_source(source)
    implementation = preflight_implementation()
    cache = read_cache(build/"CMakeCache.txt")
    if cache.get("CMAKE_HOME_DIRECTORY") != str(source) or cache.get("CMAKE_CACHEFILE_DIR") != str(build):
        raise ValueError("preflight source/build disagree with CMake")
    cmake = Path(cache["CMAKE_COMMAND"]).resolve(strict=True)
    argv = [str(cmake), "--build", str(build), "--target", "approximation_bench_harness", "--parallel", str(jobs)]
    result = subprocess.run(argv, cwd=source, capture_output=True, text=True, check=False)
    invocation = {"argv": argv, "cwd": str(source), "exit_code": result.returncode,
                  "stdout": result.stdout, "stderr": result.stderr}
    if result.returncode:
        output.parent.mkdir(parents=True, exist_ok=True)
        failure_path = output.with_name(output.name+".failed-build.json")
        with failure_path.open("x") as stream:
            json.dump(invocation, stream, indent=2)
            stream.write("\n")
        raise ValueError(f"build failed with exit {result.returncode}; raw invocation: {failure_path}")
    description = json.loads(checked_command([binary, "--describe-build"], source))
    association = capture_build_association(source, build, binary, description)
    if source_contract.inspect_clean_source(source) != snapshot or association["source_snapshot"] != snapshot:
        raise ValueError("source changed during explicit build preflight")
    if preflight_implementation() != implementation:
        raise ValueError("preflight implementation changed")
    verify_build_association(association)
    value = {"schema_version": "approximation-build-receipt-1", "jobs": jobs,
             "freshness_scope": "successful_explicit_incremental_target_build",
             "build_invocation": invocation, "build_association": association,
             "native_build": description, "preflight_implementation": implementation,
             "harness_path": str(binary), "harness_sha256": dependencies._sha256_file(binary)}
    value["sha256"] = dependencies._canonical_sha256(value)
    output.parent.mkdir(parents=True, exist_ok=True)
    with output.open("x") as stream:
        json.dump(value, stream, indent=2)
        stream.write("\n")
    return value


def load_build_receipt(path, source, build, binary):
    """Require the recorded successful build and unchanged current bound bytes."""
    source, build, binary = (Path(value).resolve(strict=True) for value in (source, build, binary))
    value = json.loads(Path(path).read_text())
    if (value.get("schema_version") != "approximation-build-receipt-1"
            or value.get("sha256") != dependencies._canonical_sha256({k: v for k, v in value.items() if k != "sha256"})
            or value.get("freshness_scope") != "successful_explicit_incremental_target_build"):
        raise ValueError("invalid approximation build receipt")
    invocation = value.get("build_invocation", {})
    jobs = value.get("jobs")
    cache = read_cache(build/"CMakeCache.txt")
    expected = [str(Path(cache["CMAKE_COMMAND"]).resolve(strict=True)), "--build", str(build),
                "--target", "approximation_bench_harness", "--parallel", str(jobs)]
    if (type(jobs) is not int or jobs < 1 or type(invocation.get("exit_code")) is not int
            or invocation["exit_code"] != 0 or invocation.get("argv") != expected
            or invocation.get("cwd") != str(source)):
        raise ValueError("receipt does not identify a successful build of the requested target")
    association = value["build_association"]
    validate_source_build_association(association["source_snapshot"], cache,
                                      value["native_build"], source, build)
    if (association["source_snapshot"]["repository_root"] != str(source)
            or association["association"]["build_directory"] != str(build)
            or value["harness_path"] != str(binary)
            or value["harness_sha256"] != dependencies._sha256_file(binary)):
        raise ValueError("receipt does not match the current source/build/binary")
    if value["preflight_implementation"] != preflight_implementation():
        raise ValueError("preflight implementation changed")
    verify_build_association(association)
    return value
