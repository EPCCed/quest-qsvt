from __future__ import annotations

import contextlib
import hashlib
import io
import json
from pathlib import Path
import tempfile
import unittest
from unittest import mock

import materialize_native_build_stamp as materializer
import run_nlft_openmp_campaign as runner
from campaign_test_fixtures import make_fixture
from test_campaign_runner import _expected_description, _write_bound_stamp


class NativeStampMaterializerTests(unittest.TestCase):
    def configure_allocator(self, arguments, build, description, *, configured="jemalloc", linked="jemalloc"):
        provenance = build["provenance"]["build"]
        prefix = Path(provenance["dependency_prefixes"][0])
        header = prefix / "include/hpx/config/defines.hpp"
        header.parent.mkdir(parents=True)
        header.write_text(f'#define HPX_HAVE_MALLOC "{configured}"\n')
        version = prefix / "include/jemalloc/jemalloc.h"
        version.parent.mkdir(parents=True)
        version.write_text('#define JEMALLOC_VERSION "5.4.0-0-g0000000000000000000000000000000000000000"\n')
        library = prefix / f"lib/lib{linked}.so.2"
        library.parent.mkdir(parents=True)
        library.write_bytes(b"allocator library fixture")
        ninja = arguments["ninja"]
        ninja.write_text(ninja.read_text().replace("object: deps\\n", f"object: deps\\n    {header}\\n"))
        graph = arguments["build_directory"] / "build.ninja"
        graph.write_text(graph.read_text().replace("  LINK_LIBRARIES = ", f"  LINK_LIBRARIES = {library} "))
        provenance.update(materializer.dependencies.capture_dependencies([prefix]))
        allocator = {
            "schema_version": "nlft-allocator-1",
            "kind": "jemalloc", "provider": "jemalloc",
            "version": "5.4.0-0-g0000000000000000000000000000000000000000",
            "library": {"absolute_path": str(library), "sha256": hashlib.sha256(library.read_bytes()).hexdigest()},
            "configuration": {
                "hpx_malloc": "jemalloc",
                "evidence_scope": "build-configuration-and-link-inputs",
                "process_malloc_binding": "unobserved",
            },
        }
        build["allocator_identity_sha256"] = materializer.contract.canonical_sha256(allocator)
        implementation = next(item for item in arguments["manifest"]["implementations"]
                              if item["id"] == build["implementation_id"])
        description.clear()
        description.update(_expected_description(arguments["manifest"], implementation, build))
        return allocator

    def fixture(self, root: Path):
        manifest, _ = make_fixture(root, case_count=1)
        build = next(item for item in manifest["builds"]
                     if item["implementation_id"] not in materializer.frozen.implementation_capabilities())
        implementation = next(item for item in manifest["implementations"]
                              if item["id"] == build["implementation_id"])
        binary = root / "native-harness"
        binary.write_bytes(b"native harness fixture")
        build["binary_sha256"] = hashlib.sha256(binary.read_bytes()).hexdigest()
        prior = root / "fixture-stamp.json"
        description = _expected_description(manifest, implementation, build)
        _write_bound_stamp(prior, binary, manifest, implementation, build, description)
        recorded = json.loads(prior.read_text())["build_contract"]
        arguments = {
            "manifest": manifest, "build_id": build["id"],
            "source": Path(recorded["source_dir"]),
            "build_directory": Path(recorded["build"]["build_dir"]),
            "binary": binary,
            "cmake": Path(recorded["cmake"]["absolute_path"]),
            "ninja": Path(recorded["ninja"]["absolute_path"]),
            "configure_command": recorded["build"]["configure_command"],
            "output": root / "published.json",
            "description_runner": lambda *_: description,
            "inherited_environment": {},
        }
        return arguments, build, implementation, description

    def test_published_stamp_is_accepted_by_live_runner(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            arguments, build, implementation, description = self.fixture(Path(temporary).resolve())
            result = materializer.materialize(**arguments)
            output = arguments["output"]
            self.assertEqual(result["build_stamp_sha256"], hashlib.sha256(output.read_bytes()).hexdigest())
            build["build_stamp_sha256"] = result["build_stamp_sha256"]
            runner.attest_build_contract(
                arguments["manifest"], implementation, build, arguments["binary"], output,
                {"LC_ALL": "C"}, description_runner=lambda *_: description,
            )
            self.assertEqual(materializer.materialize(**arguments), result)
            output.write_text('{"existing":"user artifact"}\n')
            before = output.read_bytes()
            with self.assertRaisesRegex(materializer.publication.MaterializationError, "already exists"):
                materializer.materialize(**arguments)
            self.assertEqual(output.read_bytes(), before)

    def test_native_stamp_derives_jemalloc_without_claiming_process_malloc_binding(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            arguments, build, implementation, description = self.fixture(Path(temporary).resolve())
            allocator = self.configure_allocator(arguments, build, description)
            result = materializer.materialize(**arguments)
            stamped = json.loads(arguments["output"].read_text())
            self.assertEqual(stamped["measurement_contract"]["allocator"], allocator)
            build["build_stamp_sha256"] = result["build_stamp_sha256"]
            runner.attest_build_contract(
                arguments["manifest"], implementation, build, arguments["binary"], arguments["output"],
                {"LC_ALL": "C"}, description_runner=lambda *_: description,
            )

    def test_native_stamp_rejects_false_system_descriptor_for_linked_jemalloc(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            arguments, build, implementation, description = self.fixture(Path(temporary).resolve())
            self.configure_allocator(arguments, build, description)
            allocator = materializer.frozen.system_allocator_descriptor()
            build["allocator_identity_sha256"] = materializer.contract.canonical_sha256(allocator)
            description.clear()
            description.update(_expected_description(arguments["manifest"], implementation, build))
            arguments["measurement_contract"] = {
                "instrumentation_kind": build["instrumentation_kind"],
                "allocator": allocator,
                "allocator_identity_sha256": build["allocator_identity_sha256"],
            }
            with self.assertRaisesRegex(runner.CampaignRunError, "allocator.*evidence"):
                materializer.materialize(**arguments)
            self.assertFalse(arguments["output"].exists())

    def test_live_runner_rejects_stamp_relabeling_jemalloc_as_system(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            arguments, build, implementation, description = self.fixture(Path(temporary).resolve())
            self.configure_allocator(arguments, build, description)
            materializer.materialize(**arguments)
            stamped = json.loads(arguments["output"].read_text())
            allocator = materializer.frozen.system_allocator_descriptor()
            build["allocator_identity_sha256"] = materializer.contract.canonical_sha256(allocator)
            description.clear()
            description.update(_expected_description(arguments["manifest"], implementation, build))
            stamped["describe"] = description
            stamped["build_identity_sha256"] = description["build_identity_sha256"]
            stamped["measurement_contract"].update({
                "allocator": allocator,
                "allocator_identity_sha256": build["allocator_identity_sha256"],
            })
            arguments["output"].write_text(json.dumps(stamped))
            build["build_stamp_sha256"] = hashlib.sha256(arguments["output"].read_bytes()).hexdigest()
            with self.assertRaisesRegex(runner.CampaignRunError, "allocator.*evidence"):
                runner.attest_build_contract(
                    arguments["manifest"], implementation, build, arguments["binary"], arguments["output"],
                    {"LC_ALL": "C"}, description_runner=lambda *_: description,
                )

    def test_native_stamp_rejects_conflicting_hpx_and_linked_allocator(self) -> None:
        for configured, linked in (("system", "jemalloc"), ("jemalloc", "mimalloc")):
            with self.subTest(configured=configured, linked=linked), tempfile.TemporaryDirectory() as temporary:
                arguments, build, _, description = self.fixture(Path(temporary).resolve())
                self.configure_allocator(arguments, build, description, configured=configured, linked=linked)
                with self.assertRaisesRegex(materializer.dependencies.CampaignRunError, "configuration disagrees with linked allocator"):
                    materializer.materialize(**arguments)
                self.assertFalse(arguments["output"].exists())

    def test_explicit_other_allocator_descriptors_require_matching_native_evidence(self) -> None:
        for kind in ("tcmalloc", "mimalloc"):
            with self.subTest(kind=kind), tempfile.TemporaryDirectory() as temporary:
                arguments, build, implementation, description = self.fixture(Path(temporary).resolve())
                allocator = self.configure_allocator(arguments, build, description, configured=kind, linked=kind)
                allocator.update({"kind": kind, "provider": kind, "version": "explicit-version", "configuration": {}})
                library_alias = Path(temporary) / ("lib" + kind + ".so")
                library_alias.symlink_to(allocator["library"]["absolute_path"])
                allocator["library"]["absolute_path"] = str(library_alias)
                build["allocator_identity_sha256"] = materializer.contract.canonical_sha256(allocator)
                description.clear()
                description.update(_expected_description(arguments["manifest"], implementation, build))
                arguments["measurement_contract"] = {
                    "instrumentation_kind": build["instrumentation_kind"],
                    "allocator": allocator, "allocator_identity_sha256": build["allocator_identity_sha256"],
                }
                result = materializer.materialize(**arguments)
                self.assertEqual(json.loads(arguments["output"].read_text())["measurement_contract"], arguments["measurement_contract"])
                build["build_stamp_sha256"] = result["build_stamp_sha256"]
                runner.attest_build_contract(
                    arguments["manifest"], implementation, build, arguments["binary"], arguments["output"],
                    {"LC_ALL": "C"}, description_runner=lambda *_: description,
                )
                prior = arguments["output"].read_bytes()
                provenance = build["provenance"]["build"]
                prefix = Path(provenance["dependency_prefixes"][0])
                (prefix / "include/hpx/config/defines.hpp").write_text('#define HPX_HAVE_MALLOC "system"\n')
                provenance.update(materializer.dependencies.capture_dependencies([prefix]))
                description.clear()
                description.update(_expected_description(arguments["manifest"], implementation, build))
                with self.assertRaisesRegex(materializer.dependencies.CampaignRunError, "configuration disagrees with linked allocator"):
                    materializer.materialize(**arguments, overwrite=True)
                self.assertEqual(arguments["output"].read_bytes(), prior)

    def test_explicit_allocator_cannot_claim_configuration_or_binding_without_evidence(self) -> None:
        for configuration in ({"hpx_malloc": "system"}, {"process_malloc_binding": "tcmalloc"}):
            with self.subTest(configuration=configuration), tempfile.TemporaryDirectory() as temporary:
                arguments, build, implementation, description = self.fixture(Path(temporary).resolve())
                allocator = self.configure_allocator(arguments, build, description, configured="tcmalloc", linked="tcmalloc")
                allocator.update({"kind": "tcmalloc", "provider": "gperftools", "version": "explicit-version", "configuration": configuration})
                build["allocator_identity_sha256"] = materializer.contract.canonical_sha256(allocator)
                description.clear()
                description.update(_expected_description(arguments["manifest"], implementation, build))
                arguments["measurement_contract"] = {
                    "instrumentation_kind": build["instrumentation_kind"],
                    "allocator": allocator, "allocator_identity_sha256": build["allocator_identity_sha256"],
                }
                with self.assertRaisesRegex(materializer.dependencies.CampaignRunError, "allocator.*evidence"):
                    materializer.materialize(**arguments)
                self.assertFalse(arguments["output"].exists())

    def test_cli_explains_linux_graph_requirement_before_reading_inputs(self) -> None:
        arguments = [
            "--manifest", "/absent/manifest", "--build-id", "native",
            "--source", "/absent/source", "--build", "/absent/build",
            "--binary", "/absent/binary", "--cmake", "/absent/cmake",
            "--ninja", "/absent/ninja", "--configure-command", "/absent/command",
            "--output", "/absent/output",
        ]
        errors = io.StringIO()
        with mock.patch.object(materializer.sys, "platform", "darwin"), contextlib.redirect_stderr(errors):
            self.assertEqual(materializer.main(arguments), 2)
        self.assertIn("Linux Ninja graphs", errors.getvalue())
        with mock.patch.object(materializer.sys, "platform", "darwin"), contextlib.redirect_stdout(io.StringIO()), self.assertRaises(SystemExit) as raised:
            materializer.main(["--help"])
        self.assertEqual(raised.exception.code, 0)

    def test_rebuild_uses_closed_environment_and_publishes_rebuilt_binary(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            arguments, _, _, _ = self.fixture(Path(temporary).resolve())
            commands = []
            def rebuild(command, *, environment):
                commands.append(command)
                self.assertNotIn("CCC_OVERRIDE_OPTIONS", environment)
                self.assertNotIn("UNRELATED_CALLER_SETTING", environment)
                self.assertEqual(environment["LC_ALL"], "C")
                if "clean" not in command:
                    arguments["binary"].write_bytes(b"fresh controlled binary")
            arguments["subprocess_runner"] = rebuild
            arguments["inherited_environment"] = {"UNRELATED_CALLER_SETTING": "not inherited"}
            result = materializer.materialize(**arguments)
            self.assertEqual(commands, [
                [str(arguments["ninja"]), "-C", str(arguments["build_directory"]), "-t", "clean", "native-harness"],
                [str(arguments["ninja"]), "-C", str(arguments["build_directory"]), "-j", "2", "native-harness"],
            ])
            self.assertEqual(result["binary_sha256"], hashlib.sha256(b"fresh controlled binary").hexdigest())

    def test_hidden_caller_controls_are_rejected_before_probes_or_rebuild(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            arguments, _, _, _ = self.fixture(Path(temporary).resolve())
            arguments["inherited_environment"] = {"CCC_OVERRIDE_OPTIONS": "-ffast-math"}
            rebuild = mock.Mock()
            arguments["subprocess_runner"] = rebuild
            with mock.patch.object(materializer.dependencies, "verify_toolchain_provenance") as probe:
                with self.assertRaisesRegex(runner.CampaignRunError, "not clean"):
                    materializer.materialize(**arguments)
            probe.assert_not_called()
            rebuild.assert_not_called()
            self.assertFalse(arguments["output"].exists())

    def test_rebuild_job_limit_must_be_positive(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            arguments, _, _, _ = self.fixture(Path(temporary).resolve())
            arguments["jobs"] = 0
            rebuild = mock.Mock()
            arguments["subprocess_runner"] = rebuild
            with self.assertRaisesRegex(runner.CampaignRunError, "positive integer"):
                materializer.materialize(**arguments)
            rebuild.assert_not_called()
            self.assertFalse(arguments["output"].exists())

    def test_failed_clean_rebuild_never_publishes(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            arguments, _, _, _ = self.fixture(Path(temporary).resolve())
            arguments["subprocess_runner"] = mock.Mock(side_effect=materializer.publication.MaterializationError("build failed"))
            with self.assertRaisesRegex(materializer.publication.MaterializationError, "build failed"):
                materializer.materialize(**arguments)
            self.assertFalse(arguments["output"].exists())

    def test_changed_implementation_commit_is_rejected_before_publication(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            arguments, _, implementation, _ = self.fixture(Path(temporary).resolve())
            implementation["git_commit"] = "0" * 40
            with self.assertRaisesRegex(materializer.dependencies.CampaignRunError, "source commit"):
                materializer.materialize(**arguments)
            self.assertFalse(arguments["output"].exists())

    def test_source_mutation_during_description_prevents_publication(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            arguments, _, _, description = self.fixture(Path(temporary).resolve())
            def describe(*_):
                source = arguments["source"] / "test/qsp_tools/nlft_bench_harness.cpp"
                source.write_text("int changed_after_capture();\n")
                return description
            arguments["description_runner"] = describe
            with self.assertRaisesRegex(materializer.dependencies.CampaignRunError, "source snapshot"):
                materializer.materialize(**arguments)
            self.assertFalse(arguments["output"].exists())


if __name__ == "__main__":
    unittest.main()
