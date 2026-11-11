#!/usr/bin/env python3
"""Clean-rebuild an attested native NLFT graph and publish its campaign stamp."""
from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import sys
import tempfile
from typing import Any, Callable

import campaign_validation as contract
import dependency_provenance as dependencies
import frozen_adapter_contract as frozen
import materialize_frozen_adapters as publication
import native_build_contract as native
import run_nlft_openmp_campaign as runner


def materialize(
    *,
    manifest: dict[str, Any],
    build_id: str,
    source: Path,
    build_directory: Path,
    binary: Path,
    cmake: Path,
    ninja: Path,
    configure_command: list[str],
    output: Path,
    measurement_contract: dict[str, Any] | None = None,
    overwrite: bool = False,
    jobs: int = 2,
    inherited_environment: dict[str, str] | None = None,
    subprocess_runner: Callable[..., Any] = publication._run,
    description_runner: Callable[[Path, dict[str, str]], dict[str, Any]] = runner.run_build_description,
) -> dict[str, str]:
    """Validate and clean-rebuild an existing graph under its recorded environment."""
    selected = [build for build in manifest["builds"] if build["id"] == build_id]
    if len(selected) != 1:
        raise runner.CampaignRunError("--build-id must select one manifest build")
    build = selected[0]
    implementations = [
        implementation for implementation in manifest["implementations"]
        if implementation["id"] == build["implementation_id"]
    ]
    if len(implementations) != 1:
        raise runner.CampaignRunError("build implementation is absent or ambiguous")
    implementation = implementations[0]
    if implementation["id"] in frozen.implementation_capabilities():
        raise runner.CampaignRunError("use materialize_frozen_adapters.py for historical implementations")
    if not isinstance(configure_command, list) or not configure_command or any(
        not isinstance(argument, str) or not argument for argument in configure_command
    ):
        raise runner.CampaignRunError("configure command JSON must contain a nonempty string array")
    if not isinstance(jobs, int) or isinstance(jobs, bool) or jobs < 1:
        raise runner.CampaignRunError("jobs must be a positive integer")
    provenance = build["provenance"]["build"]
    dependencies.validate_build_provenance(provenance)
    runs = [run for run in manifest["runs"] if run["build_id"] == build_id]
    if not runs:
        raise runner.CampaignRunError("native build has no declared execution environment")
    run = runs[0]
    # Reject hidden caller controls before executing any compiler/tool probes.
    environment = runner.campaign_environment(
        dict(os.environ) if inherited_environment is None else inherited_environment,
        run["executor"], run["environment"],
        provenance["toolchain_provenance"]["environment"],
    )
    dependencies.verify_dependency_provenance(provenance)
    dependencies.verify_toolchain_provenance(provenance)
    binary = binary.resolve(strict=True)
    evidence = native.capture_native_contract(
        source=source, build_directory=build_directory, binary=binary,
        build=build, configure_command=configure_command, cmake=cmake, ninja=ninja,
        expected_implementation_commit=implementation["git_commit"],
    )
    def verify_inputs() -> None:
        dependencies.verify_dependency_provenance(provenance)
        dependencies.verify_toolchain_provenance(provenance)
        if native.generator.inspect_clean_source(source) != evidence["source_snapshot"]:
            raise runner.CampaignRunError("native source changed during controlled rebuild")
        for tool in ("cmake", "ninja"):
            identity = evidence[tool]
            if dependencies._sha256_file(Path(identity["absolute_path"])) != identity["sha256"]:
                raise runner.CampaignRunError(f"native {tool} changed during controlled rebuild")

    # An existing binary does not prove its compiler environment. Rebuild the
    # selected target and its project prerequisites after recursive Ninja clean.
    # The graph has already passed the closed command grammar above.
    build_directory = build_directory.resolve(strict=True)
    target = binary.relative_to(build_directory).as_posix()
    with tempfile.TemporaryDirectory(prefix="quest-native-stamp-") as temporary:
        build_environment = publication._materialization_environment(
            cc=Path(build["provenance"]["compiler"]["c_executable"]),
            cxx=Path(build["provenance"]["compiler"]["cxx_executable"]),
            cmake=cmake, ninja=ninja, temporary=Path(temporary) / "tmp",
        )
        build_environment.update(frozen.validated_toolchain_environment(
            provenance["toolchain_provenance"]["environment"]
        ))
        verify_inputs()
        subprocess_runner(
            [str(ninja), "-C", str(build_directory), "-t", "clean", target],
            environment=build_environment,
        )
        verify_inputs()
        subprocess_runner(
            [str(ninja), "-C", str(build_directory), "-j", str(jobs), target],
            environment=build_environment,
        )
        verify_inputs()
    rebuilt = native.capture_native_contract(
        source=source, build_directory=build_directory, binary=binary,
        build=build, configure_command=configure_command, cmake=cmake, ninja=ninja,
        expected_implementation_commit=implementation["git_commit"],
    )
    if rebuilt["build"]["files"] != evidence["build"]["files"]:
        raise runner.CampaignRunError("native build graph changed during controlled rebuild")
    evidence = rebuilt
    binary_hash = dependencies._sha256_file(binary)
    description = description_runner(binary, environment)
    expected = runner.expected_build_description(manifest, implementation, build)
    if description != expected:
        raise runner.CampaignRunError("native binary description disagrees with manifest")
    native.ordered_harness_contract(
        evidence["build"], translation_unit=source / "test/qsp_tools/nlft_bench_harness.cpp",
        project_roots=(source, build_directory), build=build,
        expected_build_identity=expected["build_identity_sha256"],
    )
    if measurement_contract is not None:
        runner.attest_measurement_contract(measurement_contract, build)
    allocator = native.allocator_descriptor(
        evidence["build"], build,
        declared=measurement_contract["allocator"] if measurement_contract is not None else None,
    )
    measurement = measurement_contract if measurement_contract is not None else {
        "instrumentation_kind": build["instrumentation_kind"],
        "allocator": allocator,
        "allocator_identity_sha256": contract.canonical_sha256(allocator),
    }
    runner.attest_measurement_contract(measurement, build)
    if measurement["allocator"] != allocator:
        raise runner.CampaignRunError("native allocator descriptor disagrees with build evidence")
    stamp = {
        "schema_version": manifest["schema_version"],
        "build_id": build_id,
        "implementation_id": implementation["id"],
        "implementation_commit": implementation["git_commit"],
        "build_identity_sha256": expected["build_identity_sha256"],
        "executable": {"absolute_path": str(binary), "sha256": binary_hash},
        "describe": description,
        "measurement_contract": measurement,
        "build_contract": evidence,
    }
    native.validate_native_contract(
        evidence, build=build, binary=binary,
        expected_implementation_commit=implementation["git_commit"],
    )
    dependencies.verify_dependency_provenance(provenance)
    dependencies.verify_toolchain_provenance(provenance)
    if dependencies._sha256_file(binary) != binary_hash:
        raise runner.CampaignRunError("native binary changed during stamp publication")
    publication._publish_json(output, stamp, overwrite=overwrite)
    return {
        "build_id": build_id,
        "binary_sha256": binary_hash,
        "build_stamp": str(output.resolve()),
        "build_stamp_sha256": dependencies._sha256_file(output),
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--build-id", required=True)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--build", type=Path, required=True)
    parser.add_argument("--binary", type=Path, required=True)
    parser.add_argument("--cmake", type=Path, required=True)
    parser.add_argument("--ninja", type=Path, required=True)
    parser.add_argument("--configure-command", type=Path, required=True,
                        help="JSON array containing the exact configure command")
    parser.add_argument("--measurement-contract", type=Path,
                        help="JSON measurement descriptor; defaults to attested allocator configuration and link inputs")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--overwrite", action="store_true")
    parser.add_argument("--jobs", type=int, default=2, help="maximum parallel rebuild jobs (default: 2)")
    arguments = parser.parse_args(argv)
    if not sys.platform.startswith("linux"):
        print(
            "native campaign build-stamp materialization currently supports Linux Ninja graphs; "
            "run this command on the Linux campaign host with a fresh build. "
            "Ordinary macOS development builds and host inspection remain supported.",
            file=sys.stderr,
        )
        return 2
    try:
        manifest = contract._validate_manifest(
            contract._read_json(arguments.manifest), arguments.manifest.resolve()
        )
        result = materialize(
            manifest=manifest, build_id=arguments.build_id,
            source=arguments.source, build_directory=arguments.build,
            binary=arguments.binary, cmake=arguments.cmake, ninja=arguments.ninja,
            configure_command=contract._read_json(arguments.configure_command),
            output=arguments.output, overwrite=arguments.overwrite, jobs=arguments.jobs,
            measurement_contract=(
                contract._read_json(arguments.measurement_contract)
                if arguments.measurement_contract is not None else None
            ),
        )
        print(json.dumps(result, sort_keys=True))
        return 0
    except (runner.CampaignRunError, dependencies.CampaignRunError,
            frozen.FrozenAdapterError, publication.MaterializationError,
            native.generator.GeneratorStampError,
            contract.ValidationError, OSError, ValueError, KeyError, TypeError) as error:
        print(str(error), file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
