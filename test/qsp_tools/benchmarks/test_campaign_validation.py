from __future__ import annotations

import copy
import json
import re
import tempfile
import unittest
from pathlib import Path

import campaign_validation as contract
import dependency_provenance as dependencies
import campaign_sidecars as sidecars
from campaign_test_fixtures import make_fixture, make_row, write_campaign


class CampaignValidationTests(unittest.TestCase):
    def test_numerical_pipeline_scope_cannot_pool_old_certified_pipeline(self) -> None:
        scope = "full_pipeline_numerical"
        self.assertIn(scope, contract.SCOPES)
        self.assertNotIn("full_pipeline", contract.SCOPES)
        self.assertEqual(
            contract.SCOPE_CONTRACTS[scope]["timed_stages"],
            ["numerical_qsp_graph"],
        )
        self.assertEqual(
            contract.SCOPE_CONTRACTS[scope]["post_validation_stages"],
            ["sampled_phase_or_control_action"],
        )
        self.assertEqual(
            contract.SCOPE_CONTRACTS["completion_inverse"]["timed_stages"],
            ["weiss_completion", "inverse_nlft"],
        )
        schema = json.loads(
            Path(__file__).with_name("nlft_openmp_campaign.schema.json").read_text()
        )
        self.assertIn(scope, schema["$defs"]["scopeId"]["enum"])
        self.assertNotIn("full_pipeline", schema["$defs"]["scopeId"]["enum"])

    def test_affinity_is_bounded_in_schema_and_authoritative_validation(self) -> None:
        schema = json.loads(
            Path(__file__).with_name("nlft_openmp_campaign.schema.json").read_text()
        )
        pattern = schema["$defs"]["cpuAffinity"]["pattern"]
        self.assertIsNotNone(re.fullmatch(pattern, "cpu-set:0-1023"))
        self.assertIsNone(re.fullmatch(pattern, "cpu-set:1024"))

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            manifest["runs"][0]["affinity"] = "cpu-set:1024"
            with self.assertRaisesRegex(contract.ValidationError, "affinity.*range"):
                contract._validate_manifest(manifest, root / "manifest.json")

    def _load(
        self,
        root: Path,
        manifest: dict[str, object],
        rows: list[dict[str, object]],
        *,
        allow_partial: bool = True,
    ) -> contract.Campaign:
        manifest_path, results_path = write_campaign(root, manifest, rows)
        return contract.load_campaign(
            manifest_path, results_path, allow_partial=allow_partial
        )

    def test_complete_fixture_validates_with_raw_median_and_unscaled_mad(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=2)
            campaign = self._load(root, manifest, rows, allow_partial=False)

        self.assertEqual(campaign.manifest["schema_version"], "0.4.0")
        self.assertEqual(len(campaign.rows), len(rows))
        self.assertEqual(campaign.rows[0]["median_ns"], 100)
        self.assertEqual(campaign.rows[0]["mad_ns"], 20)

    def test_manifest_closes_the_independent_input_generator_identity(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest["input_generator"] = {
                "implementation_id": "native-input-generator",
                "commit": "a" * 40,
                "tree": "b" * 40,
                "source_inventory_sha256": "c" * 64,
                "build_identity_sha256": "d" * 64,
                "dependency_identity_sha256": "e" * 64,
                "binary_sha256": "f" * 64,
                "stamp_sha256": "0" * 64,
            }
            campaign = self._load(root, manifest, rows, allow_partial=False)
            self.assertEqual(
                campaign.manifest["input_generator"]["implementation_id"],
                "native-input-generator",
            )

            crossed = copy.deepcopy(manifest)
            crossed["input_generator"]["implementation_id"] = "native-current"
            with self.assertRaisesRegex(
                contract.ValidationError, "input generator implementation"
            ):
                self._load(root, crossed, rows, allow_partial=False)

            unknown = copy.deepcopy(manifest)
            unknown["input_generator"]["unexpected"] = "x"
            with self.assertRaisesRegex(contract.ValidationError, "unexpected"):
                self._load(root, unknown, rows, allow_partial=False)

    def test_scope_contracts_have_fixed_setup_timed_and_post_stages(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path, _ = write_campaign(root, manifest, rows[:1])
            checked = contract._validate_manifest(manifest, manifest_path)

        contracts = {item["id"]: item for item in checked["scope_contracts"]}
        self.assertEqual(tuple(contracts), contract.SCOPES)
        self.assertEqual(
            contracts["validated_roundtrip"]["timed_stages"],
            ["weiss_completion", "inverse_nlft", "forward_nlft"],
        )
        self.assertEqual(
            contracts["validated_roundtrip"]["post_validation_stages"],
            ["validate_completion_certificate", "check_residual"],
        )
        self.assertNotIn(
            "validation", contracts["validated_roundtrip"]["timed_stages"]
        )
        self.assertTrue(contracts["full_pipeline_numerical"]["candidate_only"])

    def test_build_identity_is_reused_by_multiple_worker_runs(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            self._load(root, manifest, rows, allow_partial=False)

        builds = {build["id"]: build for build in manifest["builds"]}
        run_one = next(run for run in manifest["runs"] if run["id"] == "candidate-1")
        run_four = next(run for run in manifest["runs"] if run["id"] == "candidate-4")
        self.assertEqual(run_one["build_id"], run_four["build_id"])
        self.assertIn(run_one["build_id"], builds)
        self.assertNotIn("requested_workers", builds[run_one["build_id"]])
        self.assertEqual(run_four["executor"]["effective_workers"], 4)

    def test_raw_comparison_requires_equal_non_null_timed_input_identity(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            case = manifest["cases"][0]
            serial, candidate = manifest["runs"][:2]
            reference = make_row(manifest, serial, case, "inverse_only")
            target = make_row(manifest, candidate, case, "inverse_only")
            target["timed_input_sha256"] = "e" * 64
            target["unavailable_evidence"] = contract.missing_evidence_paths(target)

            with self.assertRaisesRegex(contract.ValidationError, "timed_input_sha256"):
                self._load(root, manifest, [reference, target])

            target["timed_input_sha256"] = None
            target["unavailable_evidence"] = contract.missing_evidence_paths(target)
            with self.assertRaisesRegex(contract.ValidationError, "timed_input_sha256"):
                self._load(root, manifest, [reference, target])

    def test_mathematical_non_gating_comparison_accepts_distinct_inputs(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            manifest["comparisons"] = [
                comparison
                for comparison in manifest["comparisons"]
                if comparison["id"] == "mathematical-only"
            ]
            case = manifest["cases"][0]
            serial, _, candidate_four = manifest["runs"]
            reference = make_row(manifest, serial, case, "completion_inverse")
            target = make_row(manifest, candidate_four, case, "completion_inverse")
            target["timed_input_sha256"] = "e" * 64
            target["unavailable_evidence"] = contract.missing_evidence_paths(target)

            campaign = self._load(root, manifest, [reference, target])

        self.assertEqual(len(campaign.rows), 2)

    def test_nullable_evidence_must_be_named_exactly_and_only_when_absent(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            case = manifest["cases"][0]
            row = make_row(manifest, manifest["runs"][0], case, "inverse_only")
            self.assertIn("task_policy.coefficient_cutoff", row["unavailable_evidence"])

            missing_name = copy.deepcopy(row)
            missing_name["unavailable_evidence"].remove(
                "task_policy.coefficient_cutoff"
            )
            with self.assertRaisesRegex(contract.ValidationError, "exactly name"):
                self._load(root, manifest, [missing_name])

            false_name = copy.deepcopy(row)
            false_name["unavailable_evidence"].append("correctness.gamma_count")
            false_name["unavailable_evidence"].sort()
            with self.assertRaisesRegex(contract.ValidationError, "exactly name"):
                self._load(root, manifest, [false_name])

    def test_timing_loader_rejects_rss_and_profile_record_discriminants(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            case = manifest["cases"][0]
            row = make_row(manifest, manifest["runs"][0], case, "inverse_only")
            for record_kind in ("rss", "profile"):
                changed = copy.deepcopy(row)
                changed["record_kind"] = record_kind
                with self.subTest(record_kind=record_kind), self.assertRaisesRegex(
                    contract.ValidationError, "record_kind must be timing"
                ):
                    self._load(root, manifest, [changed])

    def test_unknown_missing_and_duplicate_ids_fail_closed(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            unknown = copy.deepcopy(manifest)
            unknown["runs"][0]["unknown"] = True
            manifest_path, _ = write_campaign(root, unknown, rows[:1])
            with self.assertRaisesRegex(contract.ValidationError, "unknown keys"):
                contract._validate_manifest(unknown, manifest_path)

            missing = copy.deepcopy(manifest)
            del missing["builds"][0]["binary_sha256"]
            manifest_path, _ = write_campaign(root, missing, rows[:1])
            with self.assertRaisesRegex(contract.ValidationError, "missing keys"):
                contract._validate_manifest(missing, manifest_path)

            duplicate = copy.deepcopy(manifest)
            duplicate["runs"].append(copy.deepcopy(duplicate["runs"][0]))
            manifest_path, _ = write_campaign(root, duplicate, rows[:1])
            with self.assertRaisesRegex(contract.ValidationError, "duplicate"):
                contract._validate_manifest(duplicate, manifest_path)

    def test_measurement_discriminants_and_environment_fail_closed(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)

            profiling_timing = copy.deepcopy(manifest)
            profiling_timing["builds"][0]["instrumentation_kind"] = "profiling"
            with self.assertRaisesRegex(contract.ValidationError, "profiling"):
                manifest_path, _ = write_campaign(root, profiling_timing, rows[:1])
                contract._validate_manifest(profiling_timing, manifest_path)

            noncanonical_kinds = copy.deepcopy(manifest)
            noncanonical_kinds["runs"][0]["record_kinds"] = ["rss", "timing"]
            with self.assertRaisesRegex(contract.ValidationError, "record_kinds"):
                manifest_path, _ = write_campaign(root, noncanonical_kinds, rows[:1])
                contract._validate_manifest(noncanonical_kinds, manifest_path)

            changed_environment = copy.deepcopy(manifest)
            changed_environment["runs"][0]["environment"]["variables"][
                "LD_PRELOAD"
            ] = "/tmp/injected.so"
            changed_environment["runs"][0]["environment"]["sha256"] = (
                contract.canonical_sha256(
                    {
                        "policy_id": changed_environment["runs"][0]["environment"][
                            "policy_id"
                        ],
                        "variables": changed_environment["runs"][0]["environment"][
                            "variables"
                        ],
                    }
                )
            )
            with self.assertRaisesRegex(contract.ValidationError, "environment"):
                manifest_path, _ = write_campaign(root, changed_environment, rows[:1])
                contract._validate_manifest(changed_environment, manifest_path)

            stale_hash = copy.deepcopy(manifest)
            stale_hash["runs"][0]["environment"]["variables"]["LC_ALL"] = "POSIX"
            with self.assertRaisesRegex(contract.ValidationError, "environment.*SHA-256"):
                manifest_path, _ = write_campaign(root, stale_hash, rows[:1])
                contract._validate_manifest(stale_hash, manifest_path)

    def test_rss_tools_plans_and_no_work_control_are_closed(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=3)
            run = manifest["runs"][1]
            run["record_kinds"] = ["timing", "rss"]
            manifest["measurement_tools"] = [
                {
                    "id": "gnu-time",
                    "adapter_kind": "gnu-time-v1",
                    "invocation": ["-v", "-o", "{report}", "--"],
                    "absolute_path": "/usr/bin/time",
                    "resolved_path": "/usr/bin/time",
                    "version": "GNU Time 1.9",
                    "version_output_sha256": "1" * 64,
                    "binary_sha256": "2" * 64,
                    "native_unit": "KiB",
                }
            ]
            manifest["rss_plans"] = [
                {
                    "id": "rss-candidate",
                    "run_id": run["id"],
                    "case_id": manifest["cases"][0]["case_id"],
                    "scope_contract_id": "inverse_only",
                    "pair_count": 3,
                    "measurement_tool_id": "gnu-time",
                    "launch_order": "alternating-control-case-v1",
                    "control_contract": {
                        "schema_version": "nlft-rss-control-1",
                        "input_admission": True,
                        "runtime_initialization": True,
                        "execution_count": 0,
                        "validation_count": 0,
                    },
                }
            ]
            manifest_path, _ = write_campaign(root, manifest, rows[:1])
            checked = contract._validate_manifest(manifest, manifest_path)
            self.assertEqual(checked["rss_plans"][0]["pair_count"], 3)

            mutations = {
                "GNU Time": lambda changed: changed["measurement_tools"][0].__setitem__(
                    "invocation", ["-v"]
                ),
                "pair_count": lambda changed: changed["rss_plans"][0].__setitem__(
                    "pair_count", 0
                ),
                "no-work control": lambda changed: changed["rss_plans"][0][
                    "control_contract"
                ].__setitem__("execution_count", 1),
                "expected-invalid": lambda changed: changed["rss_plans"][0].__setitem__(
                    "case_id", changed["cases"][-1]["case_id"]
                ),
            }
            for message, mutate in mutations.items():
                changed = copy.deepcopy(manifest)
                mutate(changed)
                with self.subTest(message=message), self.assertRaisesRegex(
                    contract.ValidationError, message
                ):
                    manifest_path, _ = write_campaign(root, changed, rows[:1])
                    contract._validate_manifest(changed, manifest_path)

            missing_plan = copy.deepcopy(manifest)
            missing_plan["rss_plans"] = []
            with self.assertRaisesRegex(contract.ValidationError, "RSS capability"):
                manifest_path, _ = write_campaign(root, missing_plan, rows[:1])
                contract._validate_manifest(missing_plan, manifest_path)

    def test_profile_plan_requires_profile_build_and_exact_process_shard(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            profile_run = manifest["runs"][0]
            manifest["builds"][0]["instrumentation_kind"] = "profiling"
            profile_run["record_kinds"] = ["profile"]
            manifest["comparisons"] = [
                comparison
                for comparison in manifest["comparisons"]
                if comparison["id"] == "raw-hpx-scaling"
            ]
            manifest["profile_plans"] = [
                {
                    "id": "profile-serial",
                    "run_id": profile_run["id"],
                    "case_id": manifest["cases"][0]["case_id"],
                    "scope_contract_id": "inverse_only",
                    "profiler": {
                        "name": "caliper",
                        "sidecar_schema_version": 1,
                        "format": "cali",
                        "configuration_sha256": "3" * 64,
                    },
                    "process_shard": {
                        "mpi_enabled": False,
                        "rank": 0,
                        "size": 1,
                    },
                }
            ]
            manifest_path, _ = write_campaign(root, manifest, rows[:1])
            contract._validate_manifest(manifest, manifest_path)

            wrong_shard = copy.deepcopy(manifest)
            wrong_shard["profile_plans"][0]["process_shard"].update(rank=1, size=2)
            with self.assertRaisesRegex(contract.ValidationError, "process_shard"):
                manifest_path, _ = write_campaign(root, wrong_shard, rows[:1])
                contract._validate_manifest(wrong_shard, manifest_path)

            uninstrumented = copy.deepcopy(manifest)
            uninstrumented["builds"][0]["instrumentation_kind"] = "none"
            with self.assertRaisesRegex(contract.ValidationError, "uninstrumented"):
                manifest_path, _ = write_campaign(root, uninstrumented, rows[:1])
                contract._validate_manifest(uninstrumented, manifest_path)

            mpi = copy.deepcopy(manifest)
            mpi["profile_plans"] = []
            for rank in range(2):
                shard = copy.deepcopy(manifest["profile_plans"][0])
                shard["id"] = f"profile-serial-rank-{rank}"
                shard["process_shard"] = {
                    "mpi_enabled": True,
                    "rank": rank,
                    "size": 2,
                }
                mpi["profile_plans"].append(shard)
            manifest_path, _ = write_campaign(root, mpi, rows[:1])
            contract._validate_manifest(mpi, manifest_path)

            missing_rank = copy.deepcopy(mpi)
            missing_rank["profile_plans"].pop()
            with self.assertRaisesRegex(contract.ValidationError, "complete ranks"):
                manifest_path, _ = write_campaign(root, missing_rank, rows[:1])
                contract._validate_manifest(missing_rank, manifest_path)

            duplicate_rank = copy.deepcopy(mpi)
            duplicate_rank["profile_plans"][1]["process_shard"]["rank"] = 0
            with self.assertRaisesRegex(contract.ValidationError, "complete ranks"):
                manifest_path, _ = write_campaign(root, duplicate_rank, rows[:1])
                contract._validate_manifest(duplicate_rank, manifest_path)

    def test_new_manifest_build_and_run_fields_are_required(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            removals = (
                (manifest, "measurement_tools"),
                (manifest["builds"][0], "allocator_identity_sha256"),
                (manifest["runs"][0], "environment"),
            )
            for container, key in removals:
                changed = copy.deepcopy(manifest)
                if container is manifest:
                    del changed[key]
                elif container is manifest["builds"][0]:
                    del changed["builds"][0][key]
                else:
                    del changed["runs"][0][key]
                with self.subTest(key=key), self.assertRaisesRegex(
                    contract.ValidationError, "missing keys"
                ):
                    manifest_path, _ = write_campaign(root, changed, rows[:1])
                    contract._validate_manifest(changed, manifest_path)

    def test_comparisons_and_timing_completeness_ignore_profile_only_runs(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            profile_only = copy.deepcopy(manifest)
            profile_only["builds"][0]["instrumentation_kind"] = "profiling"
            profile_only["runs"][0]["record_kinds"] = ["profile"]
            profile_only["profile_plans"] = [
                {
                    "id": "serial-profile",
                    "run_id": profile_only["runs"][0]["id"],
                    "case_id": profile_only["cases"][0]["case_id"],
                    "scope_contract_id": "inverse_only",
                    "profiler": {
                        "name": "caliper",
                        "sidecar_schema_version": 1,
                        "format": "cali",
                        "configuration_sha256": "7" * 64,
                    },
                    "process_shard": {
                        "mpi_enabled": False,
                        "rank": 0,
                        "size": 1,
                    },
                }
            ]
            with self.assertRaisesRegex(contract.ValidationError, "timing-capable"):
                manifest_path, _ = write_campaign(root, profile_only, rows)
                contract._validate_manifest(profile_only, manifest_path)

            profile_only["comparisons"] = [
                comparison
                for comparison in profile_only["comparisons"]
                if comparison["reference_run_id"] != profile_only["runs"][0]["id"]
                and comparison["target_run_id"] != profile_only["runs"][0]["id"]
            ]
            timing_rows = [
                row for row in rows if row["run_id"] != profile_only["runs"][0]["id"]
            ]
            manifest_path, results_path = write_campaign(
                root, profile_only, timing_rows
            )
            campaign = contract.load_campaign(
                manifest_path, results_path, allow_partial=False
            )
            self.assertTrue(
                all(row["run_id"] != profile_only["runs"][0]["id"] for row in campaign.rows)
            )

    def test_duplicate_json_keys_and_duplicate_result_identities_fail_closed(self) -> None:
        with self.assertRaisesRegex(contract.ValidationError, "duplicate JSON key"):
            contract._strict_object([("id", 1), ("id", 2)])

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            row = make_row(
                manifest, manifest["runs"][0], manifest["cases"][0], "inverse_only"
            )
            with self.assertRaisesRegex(contract.ValidationError, "duplicate row"):
                self._load(root, manifest, [row, copy.deepcopy(row)])

    def test_build_provenance_keeps_ninja_release_toolchain_and_runtime_gates(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            mutations = {
                "Ninja": ("cmake_generator", "Unix Makefiles"),
                "Release": ("build_type", "Debug"),
                "shared_libraries": ("shared_libraries", True),
                "compiler_cache": ("compiler_cache", "ccache"),
                "interprocedural_optimization": (
                    "interprocedural_optimization",
                    "false",
                ),
            }
            for message, (field, value) in mutations.items():
                changed = copy.deepcopy(manifest)
                changed["builds"][1]["provenance"]["build"][field] = value
                manifest_path, _ = write_campaign(root, changed, rows[:1])
                with self.subTest(field=field), self.assertRaisesRegex(
                    contract.ValidationError, message
                ):
                    contract._validate_manifest(changed, manifest_path)

            for message, field, value in (
                ("fft_backend", "fft_backend", "invalid"),
                ("instrumentation_kind", "instrumentation_kind", "invalid"),
                (
                    "instrumentation_identity_sha256",
                    "instrumentation_identity_sha256",
                    "bad",
                ),
                ("allocator_identity_sha256", "allocator_identity_sha256", "bad"),
            ):
                changed = copy.deepcopy(manifest)
                changed["builds"][1][field] = value
                manifest_path, _ = write_campaign(root, changed, rows[:1])
                with self.subTest(field=field), self.assertRaisesRegex(
                    contract.ValidationError, message
                ):
                    contract._validate_manifest(changed, manifest_path)

            changed = copy.deepcopy(manifest)
            changed["builds"][1]["provenance"]["runtime"]["sha256"] = "bad"
            manifest_path, _ = write_campaign(root, changed, rows[:1])
            with self.assertRaisesRegex(contract.ValidationError, "SHA-256"):
                contract._validate_manifest(changed, manifest_path)

    def test_comparable_builds_must_share_host_compiler_flags_and_toolchain(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            changed = copy.deepcopy(manifest)
            changed["builds"][1]["provenance"]["host"]["cpu_model"] = "Other CPU"
            manifest_path, _ = write_campaign(root, changed, rows[:1])
            with self.assertRaisesRegex(contract.ValidationError, "incompatible"):
                contract._validate_manifest(changed, manifest_path)

    def test_corpus_hash_size_order_metadata_and_invalid_set_fail_closed(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=3)
            mutations = {
                "sha256": lambda changed: changed["corpus"].__setitem__(
                    "sha256", "f" * 64
                ),
                "bytes": lambda changed: changed["corpus"].__setitem__(
                    "bytes", changed["corpus"]["bytes"] + 1
                ),
                "ordered case": lambda changed: changed["corpus"].__setitem__(
                    "ordered_case_ids_sha256", "f" * 64
                ),
                "hashed corpus": lambda changed: changed["cases"][0].__setitem__(
                    "degree", 999
                ),
                "expected_invalid": lambda changed: changed.__setitem__(
                    "expected_invalid", {}
                ),
            }
            for message, mutate in mutations.items():
                changed = copy.deepcopy(manifest)
                mutate(changed)
                manifest_path, _ = write_campaign(root, changed, rows[:1])
                with self.subTest(mutation=message), self.assertRaisesRegex(
                    contract.ValidationError, message
                ):
                    contract._validate_manifest(changed, manifest_path)

    def test_corpus_solver_route_is_derived_from_canonical_coefficients(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=2)
            self.assertEqual(
                [case["solver_route"] for case in manifest["cases"]],
                ["phases", "controls"],
            )
            self._load(root, manifest, rows, allow_partial=False)

    def test_dependency_and_toolchain_evidence_fail_closed(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            mutations = {
                "absolute": lambda p: p["dependency_prefixes"].__setitem__(0, "relative"),
                "disagree": lambda p: p["dependency_prefixes"].reverse(),
                "invalid identity": lambda p: p["dependency_provenance"]["identity_files"].append(
                    copy.deepcopy(p["dependency_provenance"]["identity_files"][0])),
                "invalid path": lambda p: p["dependency_provenance"]["identity_files"][0].__setitem__("path", "../escape"),
                "SHA-256": lambda p: p["dependency_provenance"]["identity_files"][0].__setitem__("sha256", "bad"),
                "canonical hash": lambda p: p["dependency_provenance"].__setitem__("canonical_sha256", "f" * 64),
                "identity_files is empty": lambda p: p["dependency_provenance"].__setitem__("identity_files", []),
                "environment is invalid": lambda p: p["toolchain_provenance"]["environment"].__setitem__("CXXFLAGS", "-O0"),
                "compiler path must be absolute": lambda p: p["toolchain_provenance"]["compilers"]["cxx"].__setitem__("invoked_path", "relative"),
            }
            for message, mutate in mutations.items():
                changed = copy.deepcopy(manifest)
                mutate(changed["builds"][0]["provenance"]["build"])
                manifest_path, _ = write_campaign(root, changed, rows[:1])
                with self.subTest(mutation=message), self.assertRaisesRegex(contract.ValidationError, message):
                    contract._validate_manifest(changed, manifest_path)

    def test_removed_dependency_manager_fields_are_rejected(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            for key in ("vcpkg_provenance", "vcpkg_installed_dir", "vcpkg_toolchain_file", "vcpkg_target_triplet"):
                changed = copy.deepcopy(manifest)
                changed["builds"][0]["provenance"]["build"][key] = "obsolete"
                manifest_path, _ = write_campaign(root, changed, rows[:1])
                with self.subTest(key=key), self.assertRaisesRegex(contract.ValidationError, "unknown keys"):
                    contract._validate_manifest(changed, manifest_path)

    def test_compiler_paths_must_be_absolute(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            for key in ("c_executable", "cxx_executable"):
                changed = copy.deepcopy(manifest)
                changed["builds"][0]["provenance"]["compiler"][key] = "relative"
                manifest_path, _ = write_campaign(root, changed, rows[:1])
                with self.subTest(key=key), self.assertRaisesRegex(contract.ValidationError, "absolute path"):
                    contract._validate_manifest(changed, manifest_path)

    def test_build_runtime_identity_and_executor_kind_must_agree(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            changed = copy.deepcopy(manifest)
            changed["builds"][1]["provenance"]["runtime"]["kind"] = "openmp"
            manifest_path, _ = write_campaign(root, changed, rows[:1])
            with self.assertRaisesRegex(contract.ValidationError, "task_runtime"):
                contract._validate_manifest(changed, manifest_path)

            changed = copy.deepcopy(manifest)
            changed["runs"][0]["executor"]["kind"] = "hpx"
            changed["runs"][0]["executor"].update(
                hpx_version="1.11.0",
                requested_workers=2,
                effective_workers=2,
                scheduler="local-priority-fifo",
                pool="default",
            )
            changed["runs"][0]["environment"] = contract.canonical_run_environment(
                changed["runs"][0]["executor"]
            )
            manifest_path, _ = write_campaign(root, changed, rows[:1])
            with self.assertRaisesRegex(contract.ValidationError, "not implemented"):
                contract._validate_manifest(changed, manifest_path)

    def test_executor_worker_evidence_is_consistent_and_bounded(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            changed = copy.deepcopy(manifest)
            changed["runs"][2]["executor"]["requested_workers"] = None
            manifest_path, _ = write_campaign(root, changed, rows[:1])
            with self.assertRaisesRegex(contract.ValidationError, "inconsistent"):
                contract._validate_manifest(changed, manifest_path)

            changed = copy.deepcopy(manifest)
            changed["runs"][2]["executor"]["effective_workers"] = 2
            manifest_path, _ = write_campaign(root, changed, rows[:1])
            with self.assertRaisesRegex(contract.ValidationError, "inconsistent"):
                contract._validate_manifest(changed, manifest_path)

    def test_native_hpx_executor_uses_exact_workers_and_closed_policy(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(
                root, case_count=1, include_generation_matrix=True
            )
            native = next(
                run for run in manifest["runs"] if run["id"] == "native-current-1"
            )
            native["executor"] = {
                "kind": "hpx",
                "hpx_version": "1.11.0",
                "requested_workers": 2,
                "effective_workers": 2,
                "scheduler": "local-priority-fifo",
                "pool": "default",
            }
            native["environment"] = contract.canonical_run_environment(
                native["executor"]
            )
            manifest_path, _ = write_campaign(root, manifest, rows[:1])
            contract._validate_manifest(manifest, manifest_path)

            for field, value in (
                ("effective_workers", 1),
                ("scheduler", "local"),
                ("pool", "other"),
            ):
                changed = copy.deepcopy(manifest)
                changed_native = next(
                    run
                    for run in changed["runs"]
                    if run["id"] == "native-current-1"
                )
                changed_native["executor"][field] = value
                changed_native["environment"] = contract.canonical_run_environment(
                    changed_native["executor"]
                )
                with self.subTest(field=field), self.assertRaisesRegex(
                    contract.ValidationError, "HPX"
                ):
                    contract._validate_manifest(changed, manifest_path)

    def test_dirty_implementation_and_unknown_cross_references_fail_closed(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            mutations = {
                "git_dirty": lambda changed: changed["implementations"][0].__setitem__(
                    "git_dirty", True
                ),
                "implementation_id": lambda changed: changed["builds"][0].__setitem__(
                    "implementation_id", "missing"
                ),
                "build_id": lambda changed: changed["runs"][0].__setitem__(
                    "build_id", "missing"
                ),
                "target_run_id": lambda changed: changed["comparisons"][0].__setitem__(
                    "target_run_id", "missing"
                ),
            }
            for message, mutate in mutations.items():
                changed = copy.deepcopy(manifest)
                mutate(changed)
                manifest_path, _ = write_campaign(root, changed, rows[:1])
                with self.subTest(mutation=message), self.assertRaisesRegex(
                    contract.ValidationError, message
                ):
                    contract._validate_manifest(changed, manifest_path)

    def test_row_is_bound_to_build_stamp_provenance_and_compact_corpus(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            row = make_row(
                manifest, manifest["runs"][0], manifest["cases"][0], "inverse_only"
            )
            mutations = {
                "build_stamp_sha256": lambda changed: changed.__setitem__(
                    "build_stamp_sha256", "f" * 64
                ),
                "provenance_sha256": lambda changed: changed.__setitem__(
                    "provenance_sha256", "f" * 64
                ),
                "corpus": lambda changed: changed["corpus"].__setitem__(
                    "bytes", changed["corpus"]["bytes"] + 1
                ),
                "executor": lambda changed: changed["executor"].__setitem__(
                    "effective_workers", 2
                ),
            }
            for message, mutate in mutations.items():
                changed = copy.deepcopy(row)
                mutate(changed)
                if message == "executor":
                    changed["unavailable_evidence"] = contract.missing_evidence_paths(changed)
                with self.subTest(mutation=message), self.assertRaisesRegex(
                    contract.ValidationError, message
                ):
                    self._load(root, manifest, [changed])

    def test_result_statistics_are_odd_exact_and_reject_json_booleans(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            even = copy.deepcopy(manifest)
            even["sample_count"] = 4
            manifest_path, _ = write_campaign(root, even, [])
            with self.assertRaisesRegex(contract.ValidationError, "odd"):
                contract._validate_manifest(even, manifest_path)

            row = make_row(
                manifest, manifest["runs"][0], manifest["cases"][0], "inverse_only"
            )
            changed = copy.deepcopy(row)
            changed["mad_ns"] += 1
            with self.assertRaisesRegex(contract.ValidationError, "unscaled MAD"):
                self._load(root, manifest, [changed])

            changed = copy.deepcopy(row)
            changed["duration_samples_ns"][0] = True
            with self.assertRaisesRegex(contract.ValidationError, "integer"):
                self._load(root, manifest, [changed])

    def test_error_and_unsupported_rows_have_no_timing_or_correctness(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            case = manifest["cases"][0]
            run = manifest["runs"][0]
            error = make_row(
                manifest,
                run,
                case,
                "inverse_only",
                status="error",
                error_stage="execution",
                error_code="ResourceLimit",
            )
            self._load(root, manifest, [error])
            self.assertEqual(error["error_code"], "ResourceLimit")

            changed = copy.deepcopy(error)
            changed["error_code"] = None
            with self.assertRaisesRegex(contract.ValidationError, "error_code"):
                self._load(root, manifest, [changed])

            changed = copy.deepcopy(error)
            changed["duration_ns"] = 1
            with self.assertRaisesRegex(contract.ValidationError, "must be null"):
                self._load(root, manifest, [changed])

            unsupported = copy.deepcopy(error)
            unsupported["status"] = "unsupported"
            unsupported["error_stage"] = "execution"
            with self.assertRaisesRegex(contract.ValidationError, "environment"):
                self._load(root, manifest, [unsupported])

    def test_implementation_cannot_report_evidence_it_does_not_support(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            row = make_row(
                manifest, manifest["runs"][0], manifest["cases"][0], "inverse_only"
            )
            row["task_policy"]["coefficient_cutoff"] = 2048
            row["unavailable_evidence"] = contract.missing_evidence_paths(row)
            with self.assertRaisesRegex(contract.ValidationError, "not supported"):
                self._load(root, manifest, [row])

    def test_comparison_classes_enforce_reference_and_gating_semantics(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(
                root, case_count=1, include_generation_matrix=True
            )
            mutations = {
                "reference_run_id": lambda changed: changed["comparisons"][0].__setitem__(
                    "reference_run_id", None
                ),
                "timed-input identity": lambda changed: changed["comparisons"][0].__setitem__(
                    "require_timed_input_identity", False
                ),
                "common admission": lambda changed: changed["comparisons"][1].__setitem__(
                    "require_common_resource_admission", False
                ),
                "non-gating": lambda changed: changed["comparisons"][4].__setitem__(
                    "require_timed_input_identity", True
                ),
                "full_pipeline_numerical": lambda changed: (
                    changed["comparisons"][3].__setitem__(
                        "comparison_class", "mathematical_non_gating"
                    ),
                    changed["comparisons"][3].__setitem__(
                        "reference_run_id", "serial"
                    ),
                ),
            }
            for message, mutate in mutations.items():
                changed = copy.deepcopy(manifest)
                mutate(changed)
                manifest_path, _ = write_campaign(root, changed, rows[:1])
                with self.subTest(mutation=message), self.assertRaisesRegex(
                    contract.ValidationError, message
                ):
                    contract._validate_manifest(changed, manifest_path)

    def test_historical_classes_are_artifacts_not_run_comparisons(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            crossed = copy.deepcopy(manifest)
            crossed["comparisons"][-1]["comparison_class"] = (
                "historical_non_comparable"
            )
            manifest_path, _ = write_campaign(root, crossed, rows[:1])
            with self.assertRaisesRegex(
                contract.ValidationError, "ordinary run comparison"
            ):
                contract._validate_manifest(crossed, manifest_path)

            artifact_path = root / "result.gcc.xml"
            artifact_path.write_bytes(b"<Catch2TestRun/>\n")
            artifact = {
                "id": "historical-inverse-trend",
                "record_kind": "historical_input",
                "path": artifact_path.name,
                "bytes": artifact_path.stat().st_size,
                "sha256": contract._sha256_file(artifact_path, "fixture artifact"),
                "source_kind": "catch2_xml",
                "parser_version": "nlft-reference-normalizer-1",
                "comparison_class": "trend_only_non_comparable",
            }
            manifest["artifacts"] = [artifact]
            manifest_path, _ = write_campaign(root, manifest, rows[:1])
            checked = contract._validate_manifest(manifest, manifest_path)
            self.assertEqual(checked["artifacts"], [artifact])

            mutations = {
                "bytes": lambda value: value.__setitem__("bytes", 1),
                "hash": lambda value: value.__setitem__("sha256", "0" * 64),
                "source_kind": lambda value: value.__setitem__(
                    "source_kind", "unknown"
                ),
                "parser_version": lambda value: value.__setitem__(
                    "parser_version", "future-parser"
                ),
                "classification": lambda value: value.__setitem__(
                    "comparison_class", "historical_non_comparable"
                ),
            }
            for label, mutate in mutations.items():
                changed = copy.deepcopy(manifest)
                mutate(changed["artifacts"][0])
                manifest_path, _ = write_campaign(root, changed, rows[:1])
                with self.subTest(label=label), self.assertRaisesRegex(
                    contract.ValidationError, label
                ):
                    contract._validate_manifest(changed, manifest_path)

    def test_schema_and_manual_validator_have_exact_key_parity(self) -> None:
        schema = json.loads(
            Path(__file__).with_name("nlft_openmp_campaign.schema.json").read_text()
        )
        definitions = schema["$defs"]
        parity = {
            "manifest": contract._MANIFEST_KEYS,
            "corpus": contract._CORPUS_KEYS,
            "implementation": contract._IMPLEMENTATION_KEYS,
            "capabilities": contract._CAPABILITY_KEYS,
            "evidenceCapabilities": contract._EVIDENCE_CAPABILITY_KEYS,
            "build": contract._BUILD_KEYS,
            "provenance": contract._PROVENANCE_KEYS,
            "host": contract._HOST_KEYS,
            "compiler": contract._COMPILER_KEYS,
            "buildProvenance": contract._BUILD_PROVENANCE_KEYS,
            "dependencyProvenance": dependencies._DEPENDENCY_PROVENANCE_KEYS,
            "dependencyRoot": dependencies._DEPENDENCY_ROOT_KEYS,
            "dependencyIdentityFile": dependencies._DEPENDENCY_FILE_KEYS,
            "toolchainProvenance": dependencies._TOOLCHAIN_PROVENANCE_KEYS,
            "compilerInput": dependencies._COMPILER_INPUT_KEYS,
            "compilerSupportSymlink": dependencies._SUPPORT_SYMLINK_KEYS,
            "runtimeIdentity": contract._RUNTIME_IDENTITY_KEYS,
            "run": contract._RUN_KEYS,
            "environment": contract._ENVIRONMENT_KEYS,
            "measurementTool": contract._MEASUREMENT_TOOL_KEYS,
            "rssControl": contract._RSS_CONTROL_KEYS,
            "rssPlan": contract._RSS_PLAN_KEYS,
            "profiler": contract._PROFILER_KEYS,
            "processShard": contract._PROCESS_SHARD_KEYS,
            "profilePlan": contract._PROFILE_PLAN_KEYS,
            "executor": contract._EXECUTOR_KEYS,
            "scopeContract": contract._SCOPE_CONTRACT_KEYS,
            "comparison": contract._COMPARISON_KEYS,
            "artifact": contract._ARTIFACT_KEYS,
            "resultRow": contract._ROW_KEYS,
            "rawChannel": sidecars.RAW_CHANNEL_KEYS,
            "rawChannels": sidecars.CHANNEL_SET_KEYS,
            "processStatus": sidecars.PROCESS_STATUS_KEYS,
            "childExecutor": sidecars.CHILD_EXECUTOR_KEYS,
            "affinityEvidence": sidecars.AFFINITY_EVIDENCE_KEYS,
            "correctnessEvidence": sidecars.CORRECTNESS_EVIDENCE_KEY_SET,
            "childCorrectness": sidecars.CORRECTNESS_KEYS,
            "childEvidence": sidecars.CHILD_EVIDENCE_KEYS,
            "allocationTelemetry": sidecars.ALLOCATION_TELEMETRY_KEYS,
            "rssObservation": sidecars.RSS_RECORD_KEYS,
            "profileArtifactMetadata": sidecars.PROFILE_ARTIFACT_KEYS,
            "hpxCounterDeltas": sidecars.HPX_COUNTER_KEY_SET,
            "profileArtifact": sidecars.PROFILE_RECORD_KEYS,
        }
        for definition, expected in parity.items():
            with self.subTest(definition=definition):
                record = definitions[definition]
                self.assertFalse(record["additionalProperties"])
                self.assertEqual(set(record["required"]), expected)
                self.assertEqual(set(record["properties"]), expected)

    def test_schema_enums_are_closed_and_version_is_exact(self) -> None:
        schema = json.loads(
            Path(__file__).with_name("nlft_openmp_campaign.schema.json").read_text()
        )
        self.assertTrue(schema["$id"].endswith(":0.4.0"))
        definitions = schema["$defs"]
        self.assertEqual(
            definitions["comparisonClass"]["enum"],
            list(contract.COMPARISON_CLASSES),
        )
        self.assertEqual(
            definitions["historicalComparisonClass"]["enum"],
            list(contract.HISTORICAL_COMPARISON_CLASSES),
        )
        self.assertEqual(
            definitions["historicalSourceKind"]["enum"],
            list(contract.HISTORICAL_SOURCE_KINDS),
        )
        self.assertEqual(definitions["scopeId"]["enum"], list(contract.SCOPES))
        self.assertEqual(
            definitions["executorKind"]["enum"], list(contract.EXECUTOR_KINDS)
        )
        self.assertEqual(
            definitions["build"]["properties"]["instrumentation_kind"]["enum"],
            list(contract.INSTRUMENTATION_KINDS),
        )
        self.assertEqual(
            definitions["resultRow"]["properties"]["record_kind"],
            {"const": "timing"},
        )
        self.assertEqual(
            schema["oneOf"],
            [
                {"$ref": "#/$defs/manifest"},
                {"$ref": "#/$defs/resultRow"},
                {"$ref": "#/$defs/rssObservation"},
                {"$ref": "#/$defs/profileArtifact"},
            ],
        )
        self.assertEqual(
            definitions["rssObservation"]["properties"]["record_kind"],
            {"const": "rss"},
        )
        self.assertEqual(
            definitions["profileArtifact"]["properties"]["record_kind"],
            {"const": "profile"},
        )


if __name__ == "__main__":
    unittest.main()
