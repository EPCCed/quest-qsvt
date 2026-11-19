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
    # -n is inspection only: no compiler, linker, generator or numerical call.
    dry_run = checked_command([ninja, "-C", build, "-n", target], build)
    if not dry_run.rstrip().endswith("ninja: no work to do."):
        raise ValueError("native target is stale; reconfigure and build before the campaign")
    edges = frozen._selected_ninja_edges(frozen._ninja_edges((build/"build.ninja").read_text()), target)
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
    file_records = [{"path": str(path), "sha256": dependencies._sha256_file(path)} for path in sorted(files)]
    if source_contract.inspect_clean_source(source) != snapshot:
        raise ValueError("source changed during native build inspection")
    return {"association": association, "source_snapshot": snapshot,
            "compiler_identity": compiler_identity,
            "compile_units": records, "linked_file_inputs": linked["files"],
            "unresolved_link_tokens": linked["unresolved_tokens"],
            "link_variables": link_edges[0].variables, "read_only_ninja_status": dry_run,
            "files": file_records}


def verify_build_association(value):
    source = Path(value["source_snapshot"]["repository_root"])
    if source_contract.inspect_clean_source(source) != value["source_snapshot"]:
        raise ValueError("campaign source snapshot changed")
    for record in value["files"]:
        if dependencies._sha256_file(Path(record["path"])) != record["sha256"]:
            raise ValueError(f"campaign build input changed: {record['path']}")
