from __future__ import annotations

import copy
import json
import tempfile
import unittest
from pathlib import Path

import campaign_validation as contract
from campaign_test_fixtures import make_fixture, make_row, write_campaign


class CampaignValidationTests(unittest.TestCase):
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
        self.assertTrue(contracts["full_pipeline"]["candidate_only"])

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
                "openmp_cmake_flag": (
                    "openmp_cmake_flag",
                    "CMAKE_DISABLE_FIND_PACKAGE_OpenMP=ON",
                ),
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

    def test_vcpkg_platform_triplet_paths_and_dirty_evidence_fail_closed(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            mutations = {
                "platform": lambda provenance: provenance[
                    "platform_toolchain_files"
                ][0].__setitem__("path", "scripts/toolchains/linux.cmake"),
                "invalid or duplicate path": lambda provenance: provenance[
                    "triplet_files"
                ].append(copy.deepcopy(provenance["triplet_files"][0])),
                "SHA-256": lambda provenance: provenance.__setitem__(
                    "git_diff_sha256", None
                ),
                "absolute path": lambda provenance: provenance.__setitem__(
                    "repository_root", "relative/vcpkg"
                ),
                "invalid or duplicate path": lambda provenance: provenance[
                    "dependency_manifest_files"
                ].append(copy.deepcopy(provenance["dependency_manifest_files"][0])),
            }
            for message, mutate in mutations.items():
                changed = copy.deepcopy(manifest)
                provenance = changed["builds"][0]["provenance"]["build"][
                    "vcpkg_provenance"
                ]
                mutate(provenance)
                manifest_path, _ = write_campaign(root, changed, rows[:1])
                with self.subTest(mutation=message), self.assertRaisesRegex(
                    contract.ValidationError, message
                ):
                    contract._validate_manifest(changed, manifest_path)

    def test_clean_vcpkg_source_cannot_carry_dirty_evidence(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            changed = copy.deepcopy(manifest)
            provenance = changed["builds"][0]["provenance"]["build"][
                "vcpkg_provenance"
            ]
            provenance["git_dirty"] = False
            with self.assertRaisesRegex(contract.ValidationError, "clean source"):
                manifest_path, _ = write_campaign(root, changed, rows[:1])
                contract._validate_manifest(changed, manifest_path)

    def test_compiler_and_build_dependency_paths_must_be_absolute(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            for path in (
                ("compiler", "cxx_executable"),
                ("build", "vcpkg_toolchain_file"),
                ("build", "vcpkg_installed_dir"),
                ("build", "dependency_manifest_dir"),
            ):
                changed = copy.deepcopy(manifest)
                changed["builds"][0]["provenance"][path[0]][path[1]] = "relative"
                manifest_path, _ = write_campaign(root, changed, rows[:1])
                with self.subTest(path=path), self.assertRaisesRegex(
                    contract.ValidationError, "absolute path"
                ):
                    contract._validate_manifest(changed, manifest_path)

    def test_build_runtime_identity_and_executor_kind_must_agree(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            changed = copy.deepcopy(manifest)
            changed["builds"][1]["provenance"]["runtime"]["kind"] = "hpx"
            manifest_path, _ = write_campaign(root, changed, rows[:1])
            with self.assertRaisesRegex(contract.ValidationError, "task_runtime"):
                contract._validate_manifest(changed, manifest_path)

            changed = copy.deepcopy(manifest)
            changed["runs"][1]["executor"]["kind"] = "sequenced"
            changed["runs"][1]["executor"].update(
                requested_workers=None, effective_workers=1, scheduler=None, pool=None
            )
            manifest_path, _ = write_campaign(root, changed, rows[:1])
            with self.assertRaisesRegex(contract.ValidationError, "not implemented"):
                contract._validate_manifest(changed, manifest_path)

    def test_executor_worker_evidence_is_consistent_and_bounded(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            changed = copy.deepcopy(manifest)
            changed["runs"][1]["executor"]["requested_workers"] = None
            manifest_path, _ = write_campaign(root, changed, rows[:1])
            with self.assertRaisesRegex(contract.ValidationError, "inconsistent"):
                contract._validate_manifest(changed, manifest_path)

            changed = copy.deepcopy(manifest)
            changed["runs"][1]["executor"]["effective_workers"] = 2
            manifest_path, _ = write_campaign(root, changed, rows[:1])
            with self.assertRaisesRegex(contract.ValidationError, "inconsistent"):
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
                "full_pipeline": lambda changed: (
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
            "vcpkgProvenance": contract._VCPKG_PROVENANCE_KEYS,
            "runtimeIdentity": contract._RUNTIME_IDENTITY_KEYS,
            "run": contract._RUN_KEYS,
            "executor": contract._EXECUTOR_KEYS,
            "scopeContract": contract._SCOPE_CONTRACT_KEYS,
            "comparison": contract._COMPARISON_KEYS,
            "artifact": contract._ARTIFACT_KEYS,
            "resultRow": contract._ROW_KEYS,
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
        self.assertEqual(definitions["scopeId"]["enum"], list(contract.SCOPES))
        self.assertEqual(
            definitions["executorKind"]["enum"], list(contract.EXECUTOR_KINDS)
        )
        self.assertEqual(
            definitions["resultRow"]["properties"]["record_kind"],
            {"const": "timing"},
        )


if __name__ == "__main__":
    unittest.main()
