from __future__ import annotations

import copy
import hashlib
import json
import math
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from campaign_test_fixtures import (
    BASELINE_COMMIT,
    CANDIDATE_COMMIT,
    OPENMP_RUNTIME,
    fixture_corpus_contract,
    load_fixture_campaign,
    make_fixture,
    make_row,
    provenance_hash,
    write_campaign,
    write_compile_contract_index,
)
from campaign_validation import ValidationError
import campaign_validation as contract
import validate_nlft_openmp_campaign as validator


load_campaign = load_fixture_campaign


class CampaignValidationTests(unittest.TestCase):
    def test_validator_cli_requires_the_preflight_compile_contract_index(self) -> None:
        arguments = [
            "--manifest",
            "/evidence/manifest.json",
            "--input",
            "/evidence/raw_samples.jsonl",
        ]
        with self.assertRaises(SystemExit):
            validator._parser().parse_args(arguments)
        parsed = validator._parser().parse_args(
            [
                *arguments,
                "--compile-contract-index",
                "/evidence/compile-contract-index.json",
            ]
        )
        self.assertEqual(
            parsed.compile_contract_index,
            Path("/evidence/compile-contract-index.json"),
        )
        campaign = contract.Campaign(
            manifest={
                "schema_version": contract.SCHEMA_VERSION,
                "campaign_id": "fixture",
                "cases": [],
                "scopes": [],
                "configurations": [],
            },
            rows=(),
        )
        with mock.patch.object(
            validator, "load_campaign", return_value=campaign
        ) as loader, mock.patch("builtins.print"):
            self.assertEqual(
                validator.main(
                    [
                        *arguments,
                        "--compile-contract-index",
                        "/evidence/compile-contract-index.json",
                    ]
                ),
                0,
            )
        loader.assert_called_once_with(
            Path("/evidence/manifest.json"),
            Path("/evidence/raw_samples.jsonl"),
            allow_partial=False,
            compile_contract_index_path=Path(
                "/evidence/compile-contract-index.json"
            ),
        )

    def test_campaign_schema_version_is_0_4_0(self) -> None:
        """Pins the generic dependency and compiler-input provenance contract."""
        self.assertEqual(contract.SCHEMA_VERSION, "0.4.0")
        schema = json.loads(
            (Path(__file__).parent / "nlft_openmp_campaign.schema.json").read_text()
        )
        self.assertTrue(schema["$id"].endswith(":0.4.0"))
        definitions = schema["$defs"]
        self.assertEqual(
            definitions["manifest"]["properties"]["schema_version"],
            {"const": "0.4.0"},
        )
        self.assertEqual(
            definitions["resultRow"]["properties"]["schema_version"],
            {"const": "0.4.0"},
        )
        self.assertEqual(
            definitions["build"]["properties"]["cmake_generator"],
            {"const": "Ninja"},
        )

    def test_campaign_uses_generic_dependency_and_toolchain_provenance(self) -> None:
        schema = json.loads(
            (Path(__file__).parent / "nlft_openmp_campaign.schema.json").read_text()
        )
        build = schema["$defs"]["build"]
        self.assertIn("dependency_prefixes", build["required"])
        self.assertIn("dependency_provenance", build["required"])
        self.assertIn("toolchain_provenance", build["required"])
        self.assertEqual(
            set(build["properties"]), contract._BUILD_KEYS
        )
        self.assertEqual(
            schema["$defs"]["toolchainProvenance"]["properties"][
                "environment"
            ]["propertyNames"],
            {"pattern": "^NIX_"},
        )

    def test_campaign_rejects_non_nix_toolchain_environment_variables(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            for configuration in manifest["configurations"]:
                provenance = configuration["provenance"]
                toolchain = provenance["build"]["toolchain_provenance"]
                toolchain["environment"] = {"CFLAGS": "-ffast-math"}
                toolchain["environment_sha256"] = provenance_hash(
                    toolchain["environment"]
                )
                toolchain["canonical_sha256"] = provenance_hash(
                    {
                        "environment": toolchain["environment"],
                        "compilers": toolchain["compilers"],
                    }
                )
                configuration["provenance_sha256"] = provenance_hash(provenance)

            with self.assertRaisesRegex(ValidationError, "environment is invalid"):
                contract._validate_manifest(
                    manifest,
                    root / "manifest.json",
                    expected_corpus=fixture_corpus_contract(manifest),
                    expected_snapshot=manifest["corpus"]["snapshot"],
                )

    def test_campaign_requires_ninja_for_attested_link_commands(self) -> None:
        """Catches accepting a generator the runner cannot independently inspect."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            for configuration in manifest["configurations"]:
                configuration["provenance"]["build"]["cmake_generator"] = (
                    "Unix Makefiles"
                )
                configuration["provenance_sha256"] = provenance_hash(
                    configuration["provenance"]
                )
            manifest_path, _ = write_campaign(root, manifest, rows[:1])

            with self.assertRaisesRegex(ValidationError, "Ninja"):
                contract._validate_manifest(
                    manifest,
                    manifest_path,
                    expected_corpus=fixture_corpus_contract(manifest),
                    expected_snapshot=manifest["corpus"]["snapshot"],
                )

    def test_campaign_requires_nonempty_exact_dependency_identities(self) -> None:
        """Catches accepting missing, duplicate, or unbound dependency inputs."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            for label, mutate in {
                "empty": lambda dependency: dependency.__setitem__("identity_files", []),
                "unknown root": lambda dependency: dependency["identity_files"][0].__setitem__("root_id", "missing"),
                "escaping path": lambda dependency: dependency["identity_files"][0].__setitem__("path", "../outside"),
            }.items():
                changed = copy.deepcopy(manifest)
                for configuration in changed["configurations"]:
                    dependency = configuration["provenance"]["build"]["dependency_provenance"]
                    mutate(dependency)
                    dependency["canonical_sha256"] = provenance_hash(
                        {"roots": dependency["roots"], "identity_files": dependency["identity_files"]}
                    )
                    configuration["provenance"]["build"]["dependency_set_sha256"] = dependency["canonical_sha256"]
                    configuration["provenance_sha256"] = provenance_hash(
                        configuration["provenance"]
                    )
                manifest_path, _ = write_campaign(root, changed, rows[:1])

                with self.subTest(label=label), self.assertRaisesRegex(
                    ValidationError, "identity_files"
                ):
                    contract._validate_manifest(
                        changed,
                        manifest_path,
                        expected_corpus=fixture_corpus_contract(changed),
                        expected_snapshot=changed["corpus"]["snapshot"],
                    )

    def test_campaign_requires_eleven_allocation_visible_cores(self) -> None:
        """Catches materializing the fixed 11-thread route on a smaller allocation."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            for configuration in manifest["configurations"]:
                configuration["provenance"]["host"]["logical_cores"] = 10
                configuration["provenance_sha256"] = provenance_hash(
                    configuration["provenance"]
                )
            manifest_path, _ = write_campaign(root, manifest, rows[:1])

            with self.assertRaisesRegex(ValidationError, "logical_cores"):
                contract._validate_manifest(
                    manifest,
                    manifest_path,
                    expected_corpus=fixture_corpus_contract(manifest),
                    expected_snapshot=manifest["corpus"]["snapshot"],
                )

    def test_one_configuration_cannot_mix_build_stamps(self) -> None:
        """Catches resumptions that append rows from a different executable."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            rows[1]["build_stamp_sha256"] = "c" * 64
            manifest_path, results_path = write_campaign(
                root, manifest, rows[:2]
            )

            with self.assertRaisesRegex(
                contract.ValidationError, "multiple build stamps"
            ):
                load_campaign(
                    manifest_path, results_path, allow_partial=True
                )

    def test_different_configurations_may_use_different_build_stamps(self) -> None:
        """Catches accidental campaign-wide stamp equality requirements."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            candidate_row = rows[len(manifest["scopes"])]
            candidate_row["build_stamp_sha256"] = "c" * 64
            manifest_path, results_path = write_campaign(
                root, manifest, [rows[0], candidate_row]
            )
            index_path = write_compile_contract_index(
                root,
                manifest_path,
                {"candidate_openmp_off": "c" * 64},
            )

            campaign = load_campaign(
                manifest_path,
                results_path,
                allow_partial=True,
                compile_contract_index_path=index_path,
            )

            self.assertEqual(
                [row["build_stamp_sha256"] for row in campaign.rows],
                ["b" * 64, "c" * 64],
            )

    def test_rows_must_match_the_preflight_indexed_build_stamps(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            candidate_row = rows[len(manifest["scopes"])]
            candidate_row["build_stamp_sha256"] = "c" * 64
            manifest_path, results_path = write_campaign(
                root, manifest, [rows[0], candidate_row]
            )
            index_path = write_compile_contract_index(
                root,
                manifest_path,
                {"candidate_openmp_off": "c" * 64},
            )

            campaign = load_fixture_campaign(
                manifest_path,
                results_path,
                allow_partial=True,
                compile_contract_index_path=index_path,
            )
            self.assertEqual(len(campaign.rows), 2)

            candidate_row["build_stamp_sha256"] = "d" * 64
            _, results_path = write_campaign(
                root, manifest, [rows[0], candidate_row]
            )
            with self.assertRaisesRegex(ValidationError, "indexed build stamp"):
                load_fixture_campaign(
                    manifest_path,
                    results_path,
                    allow_partial=True,
                    compile_contract_index_path=index_path,
                )

    def test_production_campaign_loading_requires_a_complete_matching_index(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])
            loader_arguments = {
                "allow_partial": True,
                "_expected_corpus": fixture_corpus_contract(manifest),
                "_expected_snapshot": manifest["corpus"]["snapshot"],
            }

            with self.assertRaisesRegex(ValidationError, "index is required"):
                contract.load_campaign(
                    manifest_path,
                    results_path,
                    **loader_arguments,
                )

            index_path = write_compile_contract_index(root, manifest_path)
            index = json.loads(index_path.read_text())
            del index["build_stamps"]["candidate_openmp_11"]
            index_path.write_text(json.dumps(index) + "\n")
            with self.assertRaisesRegex(ValidationError, "missing keys"):
                contract.load_campaign(
                    manifest_path,
                    results_path,
                    compile_contract_index_path=index_path,
                    **loader_arguments,
                )

            index_path = write_compile_contract_index(root, manifest_path)
            manifest_path.write_text(json.dumps(manifest, sort_keys=True) + "\n")
            with self.assertRaisesRegex(ValidationError, "disagrees with manifest"):
                contract.load_campaign(
                    manifest_path,
                    results_path,
                    compile_contract_index_path=index_path,
                    **loader_arguments,
                )

    def test_result_row_is_bound_to_one_verified_build_stamp(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            for row in rows:
                row["build_stamp_sha256"] = "b" * 64
            manifest_path, results_path = write_campaign(root, manifest, rows)

            campaign = load_campaign(
                manifest_path, results_path, allow_partial=True
            )
            self.assertEqual(campaign.rows[0]["build_stamp_sha256"], "b" * 64)

            rows[0]["build_stamp_sha256"] = "not-a-hash"
            _, results_path = write_campaign(root, manifest, rows)
            with self.assertRaisesRegex(contract.ValidationError, "build_stamp"):
                load_campaign(
                    manifest_path, results_path, allow_partial=True
                )

    def test_method_pins_shared_harness_and_baseline_adapter_sources(self) -> None:
        """Catches baseline/candidate timings from unrecorded harness code."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            campaign = load_campaign(manifest_path, results_path, allow_partial=True)

            method = campaign.manifest["configurations"][0]["provenance"]["method"]
            self.assertEqual(method["harness_source_sha256"], "d" * 64)
            self.assertEqual(method["baseline_adapter_cmake_sha256"], "e" * 64)

    def test_changed_harness_hash_breaks_same_method_comparability(self) -> None:
        """Catches a candidate measured with a different timing implementation."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            candidate = manifest["configurations"][1]
            candidate["provenance"]["method"]["harness_source_sha256"] = "f" * 64
            candidate["provenance_sha256"] = provenance_hash(
                candidate["provenance"]
            )
            rows[0]["provenance_sha256"] = manifest["configurations"][0][
                "provenance_sha256"
            ]
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            with self.assertRaisesRegex(ValidationError, "not comparable"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_manifest_pins_clean_source_commits_and_openmp_runtime(self) -> None:
        """Catches contracts that cannot reproduce the exact compared sources."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            campaign = load_campaign(
                manifest_path, results_path, allow_partial=True
            )

            self.assertEqual(
                campaign.manifest["source_commits"]["baseline"], BASELINE_COMMIT
            )
            self.assertEqual(
                campaign.manifest["source_commits"]["candidate"], CANDIDATE_COMMIT
            )
            self.assertEqual(
                campaign.manifest["openmp_runtime"], OPENMP_RUNTIME
            )

    def test_dirty_source_is_rejected_for_every_configuration(self) -> None:
        """Catches campaign rows collected from an uncommitted source tree."""
        for config_index in range(7):
            with self.subTest(
                config_index=config_index
            ), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                manifest, rows = make_fixture(root, case_count=1)
                config = manifest["configurations"][config_index]
                config["implementation"]["git_dirty"] = True
                manifest_path, results_path = write_campaign(root, manifest, rows[:1])

                with self.assertRaisesRegex(ValidationError, "must be clean"):
                    load_campaign(
                        manifest_path, results_path, allow_partial=True
                    )

    def test_baseline_commit_is_fixed_by_the_campaign_protocol(self) -> None:
        """Catches comparisons against a different historical implementation."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest["source_commits"]["baseline"] = "1" * 40
            baseline = manifest["configurations"][0]
            baseline["implementation"]["git_commit"] = "1" * 40
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            with self.assertRaisesRegex(ValidationError, BASELINE_COMMIT):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_candidate_commit_is_pinned_and_shared_by_all_routes(self) -> None:
        """Catches serial and threaded measurements from different candidates."""
        for config_index in range(1, 7):
            with self.subTest(
                config_index=config_index
            ), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                manifest, rows = make_fixture(root, case_count=1)
                changed = manifest["configurations"][config_index]
                changed["implementation"]["git_commit"] = "3" * 40
                manifest_path, results_path = write_campaign(
                    root, manifest, rows[:1]
                )

                with self.assertRaisesRegex(
                    ValidationError, "declared candidate"
                ):
                    load_campaign(
                        manifest_path, results_path, allow_partial=True
                    )

    def test_candidate_commit_must_differ_from_the_baseline(self) -> None:
        """Catches a campaign that labels the historical source as candidate."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest["source_commits"]["candidate"] = BASELINE_COMMIT
            for config in manifest["configurations"][1:]:
                config["implementation"]["git_commit"] = BASELINE_COMMIT
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            with self.assertRaisesRegex(ValidationError, "must differ"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_enabled_routes_use_the_manifest_openmp_runtime(self) -> None:
        """Catches scaling evidence gathered with a different runtime version."""
        mutations = {
            "name": "libgomp",
            "version": "20.2.0",
            "absolute_path": "/different/lib/libomp.so.5",
            "sha256": "b" * 64,
        }
        for config_index in range(2, 7):
            for field, replacement in mutations.items():
                with self.subTest(
                    config_index=config_index, field=field
                ), tempfile.TemporaryDirectory() as tmp:
                    root = Path(tmp)
                    manifest, rows = make_fixture(root, case_count=1)
                    changed = manifest["configurations"][config_index]
                    changed["provenance"]["runtime"]["openmp_runtime"][field] = (
                        replacement
                    )
                    changed["provenance_sha256"] = provenance_hash(
                        changed["provenance"]
                    )
                    manifest_path, results_path = write_campaign(
                        root, manifest, rows[:1]
                    )

                    with self.assertRaisesRegex(
                        ValidationError, "manifest OpenMP runtime"
                    ):
                        load_campaign(
                            manifest_path, results_path, allow_partial=True
                        )

    def test_openmp_runtime_identity_includes_the_exact_linked_file(self) -> None:
        """Catches accepting a same-version runtime from different bytes or a path."""
        runtime = {
            "name": "libgomp",
            "version": "1.0.0",
            "absolute_path": "/opt/openmp/lib/libgomp.so.1.0.0",
            "sha256": "a" * 64,
        }
        self.assertEqual(
            contract._validate_openmp_runtime(runtime, "runtime"), runtime
        )
        for field, replacement in (
            ("absolute_path", "relative/libgomp.so.1"),
            ("sha256", "not-a-hash"),
        ):
            changed = {**runtime, field: replacement}
            with self.subTest(field=field), self.assertRaises(ValidationError):
                contract._validate_openmp_runtime(changed, "runtime")

    def test_disabled_routes_record_no_openmp_runtime(self) -> None:
        """Catches disabled builds that retain an active OpenMP runtime."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            candidate_off = manifest["configurations"][1]
            candidate_off["provenance"]["runtime"]["openmp_runtime"] = (
                OPENMP_RUNTIME.copy()
            )
            candidate_off["provenance_sha256"] = provenance_hash(
                candidate_off["provenance"]
            )
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            with self.assertRaisesRegex(ValidationError, "must be null"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_complete_62_case_campaign_has_expected_cardinality(self) -> None:
        """Catches validators that silently accept a truncated full campaign."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=62)
            manifest_path, results_path = write_campaign(root, manifest, rows)

            campaign = load_campaign(manifest_path, results_path)

            self.assertEqual(len(campaign.rows), 62 * 4 * 7)
            self.assertEqual(len(campaign.rows), 1_736)

    def test_default_campaign_requires_the_full_62_case_corpus(self) -> None:
        """Catches complete-looking manifests that truncate the fixed corpus."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path, results_path = write_campaign(root, manifest, rows)

            with self.assertRaisesRegex(ValidationError, "exactly 62 cases"):
                load_campaign(manifest_path, results_path)

    def test_unknown_row_key_is_rejected(self) -> None:
        """Catches schema drift that an open-ended object validator would miss."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            rows[0]["unreviewed_measurement"] = 17
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            with self.assertRaisesRegex(ValidationError, "unknown keys"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_duplicate_measurement_key_is_rejected(self) -> None:
        """Catches duplicate rows that would otherwise bias paired aggregates."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path, results_path = write_campaign(root, manifest, [rows[0], rows[0]])

            with self.assertRaisesRegex(ValidationError, "duplicate row"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_missing_measurement_is_rejected_by_default(self) -> None:
        """Catches accidental analysis of an incomplete campaign."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=62)
            manifest_path, results_path = write_campaign(root, manifest, rows[:-1])

            with self.assertRaisesRegex(ValidationError, "missing 1 expected rows"):
                load_campaign(manifest_path, results_path)

    def test_allow_partial_must_be_explicit(self) -> None:
        """Catches an allow-partial path that still demands full cardinality."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            campaign = load_campaign(manifest_path, results_path, allow_partial=True)

            self.assertEqual(len(campaign.rows), 1)

    def test_corpus_hash_mismatch_is_rejected(self) -> None:
        """Catches provenance checks that validate only hash syntax."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest["corpus"]["sha256"] = "0" * 64
            for config in manifest["configurations"]:
                config["provenance"]["method"]["corpus_sha256"] = "0" * 64
                config["provenance_sha256"] = provenance_hash(config["provenance"])
            for row in rows:
                row["corpus"]["sha256"] = "0" * 64
                config = next(
                    item
                    for item in manifest["configurations"]
                    if item["id"] == row["implementation"]["label"]
                )
                row["provenance_sha256"] = config["provenance_sha256"]
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            with self.assertRaisesRegex(ValidationError, "corpus sha256"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_manifest_requires_the_canonical_corpus_and_qsvt_paper_snapshot(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            schema = json.loads(
                Path(__file__).with_name("nlft_openmp_campaign.schema.json").read_text()
            )

            def matches_schema_constants(value: object, rule: dict[str, object]) -> bool:
                if "$ref" in rule:
                    name = str(rule["$ref"]).rsplit("/", 1)[-1]
                    return matches_schema_constants(value, schema["$defs"][name])
                if "const" in rule and value != rule["const"]:
                    return False
                if isinstance(value, dict):
                    properties = rule.get("properties", {})
                    return all(
                        key not in properties
                        or matches_schema_constants(item, properties[key])
                        for key, item in value.items()
                    )
                if isinstance(value, list) and "prefixItems" in rule:
                    prefix = rule["prefixItems"]
                    return len(value) == len(prefix) and all(
                        matches_schema_constants(item, item_rule)
                        for item, item_rule in zip(value, prefix)
                    )
                return True

            corpus = {
                key: value
                for key, value in contract.CANONICAL_CORPUS.items()
                if key != "case_count"
            }
            corpus["snapshot"] = {
                "repository_root": str(root.resolve()),
                "git_commit": contract.QSVT_PAPER_COMMIT,
                "repository_dirty": True,
                "repository_status": [
                    copy.deepcopy(item)
                    for item in contract.QSVT_PAPER_REPOSITORY_STATUS
                ],
                "input_files_dirty": False,
                "access_mode": "read_only",
                "tracked_reference_files": [
                    copy.deepcopy(item)
                    for item in contract.QSVT_PAPER_TRACKED_REFERENCES
                ],
                "untracked_corpus": copy.deepcopy(
                    contract.QSVT_PAPER_UNTRACKED_CORPUS
                ),
            }
            contract._validate_corpus(corpus, "manifest.corpus")
            self.assertTrue(
                matches_schema_constants(corpus, schema["$defs"]["corpus"])
            )
            mutations = {
                "corpus path": ("corpus", "path", "substitute.json"),
                "corpus sha": ("corpus", "sha256", "0" * 64),
                "corpus bytes": ("corpus", "bytes", 1),
                "corpus schema": ("corpus", "schema_version", "9.0.0"),
                "corpus profile": ("corpus", "profile", "smoke"),
                "corpus seed": ("corpus", "seed", 42),
                "ordered cases": (
                    "corpus",
                    "ordered_case_ids_sha256",
                    "1" * 64,
                ),
                "snapshot commit": (
                    "snapshot",
                    "git_commit",
                    "2" * 40,
                ),
            }
            for label, (section, key, value) in mutations.items():
                with self.subTest(label=label):
                    changed = copy.deepcopy(corpus)
                    target = (
                        changed
                        if section == "corpus"
                        else changed["snapshot"]
                    )
                    target[key] = value
                    with self.assertRaisesRegex(ValidationError, "canonical"):
                        contract._validate_corpus(changed, "manifest.corpus")
                    self.assertFalse(
                        matches_schema_constants(changed, schema["$defs"]["corpus"])
                    )

            for collection, index, field, value in (
                ("tracked_reference_files", 0, "path", "substitute.jsonl"),
                ("tracked_reference_files", 1, "sha256", "3" * 64),
                ("untracked_corpus", None, "path", "substitute.json"),
            ):
                with self.subTest(collection=collection, field=field):
                    changed = copy.deepcopy(corpus)
                    target = changed["snapshot"][collection]
                    if index is not None:
                        target = target[index]
                    target[field] = value
                    with self.assertRaisesRegex(ValidationError, "canonical"):
                        contract._validate_corpus(changed, "manifest.corpus")
                    self.assertFalse(
                        matches_schema_constants(changed, schema["$defs"]["corpus"])
                    )

    def test_result_rows_carry_only_compact_corpus_identity(self) -> None:
        """Keeps repository snapshot evidence in the manifest, not every row."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)

            self.assertEqual(set(rows[0]["corpus"]), contract._ROW_CORPUS_KEYS)
            self.assertNotIn("snapshot", rows[0]["corpus"])
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])
            load_campaign(manifest_path, results_path, allow_partial=True)

    def test_manifest_case_metadata_must_match_the_hashed_corpus(self) -> None:
        """Catches manifests that relabel a case without changing corpus bytes."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest["cases"][0]["degree"] += 1
            rows[0]["degree"] = manifest["cases"][0]["degree"]
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            with self.assertRaisesRegex(ValidationError, "case metadata"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_raw_corpus_omits_the_derived_manifest_solver_route(self) -> None:
        """Catches treating derived route evidence as immutable corpus input."""

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            corpus_path = root / "corpus.json"
            corpus = json.loads(corpus_path.read_text())
            corpus["cases"][0].pop("solver_route")
            encoded = (
                json.dumps(corpus, sort_keys=True, separators=(",", ":")) + "\n"
            ).encode()
            corpus_path.write_bytes(encoded)
            corpus_sha = hashlib.sha256(encoded).hexdigest()
            manifest["corpus"]["sha256"] = corpus_sha
            manifest["corpus"]["bytes"] = len(encoded)
            snapshot = manifest["corpus"]["snapshot"]
            snapshot["untracked_corpus"]["sha256"] = corpus_sha
            snapshot["untracked_corpus"]["bytes"] = len(encoded)
            corpus_status = next(
                item
                for item in snapshot["repository_status"]
                if item["path"] == "corpus.json"
            )
            corpus_status["sha256"] = corpus_sha
            corpus_status["bytes"] = len(encoded)
            for configuration in manifest["configurations"]:
                configuration["provenance"]["method"]["corpus_sha256"] = corpus_sha
                configuration["provenance_sha256"] = provenance_hash(
                    configuration["provenance"]
                )
            for row in rows:
                row["corpus"]["sha256"] = corpus_sha
                row["corpus"]["bytes"] = len(encoded)
                configuration = next(
                    item
                    for item in manifest["configurations"]
                    if item["id"] == row["implementation"]["label"]
                )
                row["provenance_sha256"] = configuration["provenance_sha256"]

            manifest_path, results_path = write_campaign(
                root, manifest, rows[:1]
            )
            campaign = load_campaign(
                manifest_path, results_path, allow_partial=True
            )
            self.assertEqual(campaign.manifest["cases"][0]["solver_route"], "phases")

            manifest["cases"][0]["solver_route"] = "controls"
            manifest_path, results_path = write_campaign(
                root, manifest, rows[:1]
            )
            with self.assertRaisesRegex(ValidationError, "solver_route"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_expected_invalid_set_is_derived_from_the_corpus(self) -> None:
        """Catches arbitrary exclusion of a contractive case from timings."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=3)
            manifest["expected_invalid"] = {
                manifest["cases"][0]["case_id"]: "analytic_noncontractive"
            }
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            with self.assertRaisesRegex(ValidationError, "expected_invalid"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_analytic_invalid_case_must_fail_only_at_analytic_endpoints(self) -> None:
        """Catches applying unit-circle evidence to the classic phase endpoint."""
        for scope in (
            "inverse_only",
            "completion_inverse",
            "validated_roundtrip",
        ):
            with self.subTest(scope=scope), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                manifest, _ = make_fixture(root, case_count=3)
                invalid = manifest["cases"][-1]
                baseline = manifest["configurations"][0]
                row = make_row(manifest, baseline, invalid, scope, status="ok")
                manifest_path, results_path = write_campaign(root, manifest, [row])

                with self.assertRaisesRegex(
                    ValidationError, "analytic-invalid endpoint must fail admission"
                ):
                    load_campaign(
                        manifest_path, results_path, allow_partial=True
                    )

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=3)
            invalid_phase_case = manifest["cases"][-1]
            self.assertEqual(invalid_phase_case["solver_route"], "phases")
            baseline = manifest["configurations"][0]
            row = make_row(
                manifest, baseline, invalid_phase_case, "solver", status="ok"
            )
            manifest_path, results_path = write_campaign(root, manifest, [row])

            campaign = load_campaign(
                manifest_path, results_path, allow_partial=True
            )
            self.assertEqual(campaign.rows[0]["status"], "ok")

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=4)
            invalid_control_case = manifest["cases"][-1]
            self.assertEqual(invalid_control_case["solver_route"], "controls")
            baseline = manifest["configurations"][0]
            row = make_row(
                manifest, baseline, invalid_control_case, "solver", status="ok"
            )
            manifest_path, results_path = write_campaign(root, manifest, [row])

            with self.assertRaisesRegex(
                ValidationError, "analytic-invalid endpoint must fail admission"
            ):
                load_campaign(
                    manifest_path, results_path, allow_partial=True
                )

    def test_expected_invalid_row_rejects_a_non_admission_failure_stage(self) -> None:
        """Catches hand-written rows that bypass the admission contract."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=3)
            invalid = manifest["cases"][-1]
            baseline = manifest["configurations"][0]
            row = make_row(
                manifest,
                baseline,
                invalid,
                "inverse_only",
                status="error",
                error_stage="inverse",
            )
            manifest_path, results_path = write_campaign(root, manifest, [row])

            with self.assertRaisesRegex(
                ValidationError, "analytic-invalid endpoint must fail admission"
            ):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_provenance_hash_must_match_the_manifest_configuration(self) -> None:
        """Catches rows detached from the recorded build provenance."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            rows[0]["provenance_sha256"] = "f" * 64
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            with self.assertRaisesRegex(ValidationError, "provenance_sha256"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_provenance_hash_covers_the_normalized_record(self) -> None:
        """Catches opaque provenance hashes with no verified preimage."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest["configurations"][0]["provenance"]["host"]["cpu_model"] = (
                "Different CPU"
            )
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            with self.assertRaisesRegex(ValidationError, "provenance_sha256"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_comparison_environment_must_match_across_configurations(self) -> None:
        """Catches same-host ratios computed across unlike build environments."""
        mutations = (
            (
                "compiler",
                lambda provenance: provenance["compiler"].__setitem__(
                    "version", "19.0.0"
                ),
            ),
            (
                "release flags",
                lambda provenance: provenance["build"].__setitem__(
                    "release_flags", ["-O2", "-DNDEBUG"]
                ),
            ),
            (
                "dependencies",
                lambda provenance: (
                    provenance["build"]["dependency_provenance"]["identity_files"][0].__setitem__("sha256", "b" * 64),
                    provenance["build"]["dependency_provenance"].__setitem__(
                        "canonical_sha256",
                        provenance_hash({
                            "roots": provenance["build"]["dependency_provenance"]["roots"],
                            "identity_files": provenance["build"]["dependency_provenance"]["identity_files"],
                        }),
                    ),
                    provenance["build"].__setitem__(
                        "dependency_set_sha256",
                        provenance["build"]["dependency_provenance"]["canonical_sha256"],
                    ),
                ),
            ),
            (
                "generator",
                lambda provenance: provenance["build"].__setitem__(
                    "cmake_generator", "Unix Makefiles"
                ),
            ),
        )
        for name, mutate in mutations:
            with self.subTest(name=name), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                manifest, rows = make_fixture(root, case_count=1)
                candidate_off = manifest["configurations"][1]
                mutate(candidate_off["provenance"])
                candidate_off["provenance_sha256"] = provenance_hash(
                    candidate_off["provenance"]
                )
                manifest_path, results_path = write_campaign(
                    root, manifest, rows[:1]
                )

                expected_error = "Ninja" if name == "generator" else "not comparable"
                with self.assertRaisesRegex(ValidationError, expected_error):
                    load_campaign(
                        manifest_path, results_path, allow_partial=True
                    )

    def test_method_hashes_cover_scope_definitions_and_tolerances(self) -> None:
        """Catches method hashes with no validated normalized preimage."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            config = manifest["configurations"][0]
            config["provenance"]["method"]["timing_scopes"]["solver"] = (
                "different timer boundary"
            )
            config["provenance_sha256"] = provenance_hash(config["provenance"])
            rows[0]["provenance_sha256"] = config["provenance_sha256"]
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            with self.assertRaisesRegex(ValidationError, "timing_scopes_sha256"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_release_flags_must_be_recorded(self) -> None:
        """Catches nominal Release provenance that omits the effective flags."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            config = manifest["configurations"][0]
            config["provenance"]["build"]["release_flags"] = []
            config["provenance_sha256"] = provenance_hash(config["provenance"])
            rows[0]["provenance_sha256"] = config["provenance_sha256"]
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            with self.assertRaisesRegex(ValidationError, "release_flags"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_openmp_cmake_flag_must_match_the_build_route(self) -> None:
        """Catches OpenMP-off evidence without the disabling CMake flag."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            config = manifest["configurations"][0]
            config["provenance"]["build"]["openmp_cmake_flag"] = (
                "CMAKE_DISABLE_FIND_PACKAGE_OpenMP=OFF"
            )
            config["provenance_sha256"] = provenance_hash(config["provenance"])
            rows[0]["provenance_sha256"] = config["provenance_sha256"]
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            with self.assertRaisesRegex(ValidationError, "openmp_cmake_flag"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_openmp_cmake_flag_is_part_of_valid_provenance(self) -> None:
        """Catches a contract that omits how OpenMP discovery was disabled."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            campaign = load_campaign(
                manifest_path, results_path, allow_partial=True
            )

            self.assertEqual(len(campaign.rows), 1)

    def test_success_row_requires_timing_metrics_and_null_error(self) -> None:
        """Catches success rows whose status disagrees with their payload."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            rows[0]["error_stage"] = "inverse"
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            with self.assertRaisesRegex(ValidationError, "error_stage must be null"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_solver_scope_accepts_a_quantitative_response_residual(self) -> None:
        """Catches contracts that discard the solver response validation."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            solver_row = rows[manifest["scopes"].index("solver")]
            manifest_path, results_path = write_campaign(
                root, manifest, [solver_row]
            )

            campaign = load_campaign(
                manifest_path, results_path, allow_partial=True
            )

            self.assertEqual(
                campaign.rows[0]["metrics"]["solver_response_linf"],
                4.0e-12,
            )

    def test_execution_phases_are_exact_for_scope_and_corpus_solver_route(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=2)
            inverse = rows[0]
            inverse["execution_route"]["phases"] = [
                "weiss_setup",
                "forward_nlft",
            ]
            manifest_path, results_path = write_campaign(root, manifest, [inverse])
            with self.assertRaisesRegex(ValidationError, "phases.*inverse_only"):
                load_campaign(manifest_path, results_path, allow_partial=True)

            _, rows = make_fixture(root, case_count=2)
            completion = rows[1]
            completion["execution_route"]["phases"] = [
                "weiss_setup",
                "inverse_nlft",
            ]
            manifest_path, results_path = write_campaign(
                root, manifest, [completion]
            )
            with self.assertRaisesRegex(
                ValidationError, "phases.*completion_inverse"
            ):
                load_campaign(manifest_path, results_path, allow_partial=True)

            _, rows = make_fixture(root, case_count=2)
            controls_solver = rows[7]
            self.assertEqual(
                manifest["cases"][1]["solver_route"], "controls"
            )
            controls_solver["execution_route"]["phases"][-1] = "phase_synthesis"
            manifest_path, results_path = write_campaign(
                root, manifest, [controls_solver]
            )
            with self.assertRaisesRegex(ValidationError, "phases.*solver"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_non_solver_scope_requires_a_null_solver_response_residual(self) -> None:
        """Catches response evidence copied into a scope that did not run it."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            rows[0]["metrics"]["solver_response_linf"] = 4.0e-12
            manifest_path, results_path = write_campaign(
                root, manifest, rows[:1]
            )

            with self.assertRaisesRegex(
                ValidationError, "solver_response_linf must be null"
            ):
                load_campaign(
                    manifest_path, results_path, allow_partial=True
                )

    def test_solver_response_residual_must_be_finite_and_nonnegative(self) -> None:
        """Catches absent or non-quantitative solver validation evidence."""
        invalid_values = (None, -1.0, math.inf, math.nan, True)
        for value in invalid_values:
            with self.subTest(value=value), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                manifest, rows = make_fixture(root, case_count=1)
                solver_row = rows[manifest["scopes"].index("solver")]
                solver_row["metrics"]["solver_response_linf"] = value
                manifest_path, results_path = write_campaign(
                    root, manifest, [solver_row]
                )

                with self.assertRaisesRegex(
                    ValidationError, "solver_response_linf"
                ):
                    load_campaign(
                        manifest_path, results_path, allow_partial=True
                    )

    def test_error_row_requires_null_timing_and_metrics(self) -> None:
        """Catches failed runs leaking partial timings into aggregates."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            rows[0]["status"] = "error"
            rows[0]["error_stage"] = "inverse"
            rows[0]["duration_samples_ns"] = []
            rows[0]["metrics"] = None
            rows[0]["median_ns"] = None
            rows[0]["mad_ns"] = None
            # Deliberately retain the legacy duration alias.
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            with self.assertRaisesRegex(ValidationError, "duration_ns must be null"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_recorded_median_and_mad_must_match_raw_samples(self) -> None:
        """Catches stale summaries after raw timing samples are replaced."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            rows[0]["mad_ns"] = 19
            manifest_path, results_path = write_campaign(root, manifest, rows[:1])

            with self.assertRaisesRegex(ValidationError, "mad_ns"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_json_booleans_are_rejected_for_integer_fields(self) -> None:
        """Catches Python bool/int equality weakening the JSON contract."""
        mutations = (
            ("manifest warmup", lambda manifest, row: manifest.__setitem__("warmup_count", True)),
            ("row warmup", lambda manifest, row: row.__setitem__("warmup_count", True)),
            (
                "route threads",
                lambda manifest, row: row["execution_route"].__setitem__(
                    "requested_threads", True
                ),
            ),
            (
                "timing summaries",
                lambda manifest, row: (
                    row.__setitem__("duration_samples_ns", [1] * 5),
                    row.__setitem__("duration_ns", True),
                    row.__setitem__("median_ns", True),
                    row.__setitem__("mad_ns", False),
                ),
            ),
        )
        for name, mutate in mutations:
            with self.subTest(name=name), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                manifest, rows = make_fixture(root, case_count=1)
                mutate(manifest, rows[0])
                manifest_path, results_path = write_campaign(root, manifest, rows[:1])

                with self.assertRaises(ValidationError):
                    load_campaign(manifest_path, results_path, allow_partial=True)

    def test_dependency_prefixes_are_exact_comparison_invariants(self) -> None:
        """Catches baseline/candidate builds using different dependency roots."""
        for field, value in {
            "prefix": "/different/eigen",
            "root_id": "different_root",
        }.items():
            with self.subTest(field=field), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                manifest, rows = make_fixture(root, case_count=1)
                candidate = manifest["configurations"][1]
                build = candidate["provenance"]["build"]
                if field == "prefix":
                    build["dependency_prefixes"][0] = value
                    build["dependency_provenance"]["roots"][0]["absolute_path"] = value
                else:
                    build["dependency_provenance"]["roots"][0]["id"] = value
                    build["dependency_provenance"]["identity_files"][0]["root_id"] = value
                payload = {
                    "roots": build["dependency_provenance"]["roots"],
                    "identity_files": build["dependency_provenance"]["identity_files"],
                }
                build["dependency_provenance"]["canonical_sha256"] = provenance_hash(payload)
                build["dependency_set_sha256"] = provenance_hash(payload)
                candidate["provenance_sha256"] = provenance_hash(
                    candidate["provenance"]
                )
                manifest_path, results_path = write_campaign(
                    root, manifest, rows[:1]
                )

                with self.assertRaisesRegex(ValidationError, "not comparable"):
                    load_campaign(manifest_path, results_path, allow_partial=True)

    def test_json_schema_and_manual_validator_have_exact_key_parity(self) -> None:
        """Catches additions accepted by one contract but rejected by the other."""
        schema_path = Path(__file__).with_name("nlft_openmp_campaign.schema.json")
        schema = json.loads(schema_path.read_text())
        definitions = schema["$defs"]
        pairs = (
            ("manifest", contract._MANIFEST_KEYS),
            ("corpus", contract._CORPUS_KEYS),
            ("rowCorpus", contract._ROW_CORPUS_KEYS),
            ("sourceCommits", contract._SOURCE_COMMIT_KEYS),
            ("openmpRuntime", contract._OPENMP_RUNTIME_KEYS),
            ("implementation", contract._IMPLEMENTATION_KEYS),
            ("case", contract._CASE_KEYS),
            ("configuration", contract._CONFIGURATION_KEYS),
            ("provenance", contract._PROVENANCE_KEYS),
            ("host", contract._HOST_KEYS),
            ("compiler", contract._COMPILER_KEYS),
            ("build", contract._BUILD_KEYS),
            ("runtime", contract._RUNTIME_KEYS),
            ("timingScopes", contract._TIMING_SCOPE_KEYS),
            ("tolerances", contract._TOLERANCE_KEYS),
            ("method", contract._METHOD_KEYS),
            ("route", contract._ROUTE_KEYS),
            ("metrics", contract._METRIC_KEYS),
            ("resultRow", contract._ROW_KEYS),
        )
        for definition, expected in pairs:
            with self.subTest(definition=definition):
                actual = definitions[definition]
                self.assertFalse(actual["additionalProperties"])
                self.assertEqual(set(actual["properties"]), expected)
                self.assertEqual(set(actual["required"]), expected)
        labels = [item[0] for item in contract.CONFIGURATIONS]
        self.assertEqual(
            definitions["configuration"]["properties"]["id"]["enum"], labels
        )
        self.assertEqual(
            definitions["implementation"]["properties"]["label"]["enum"],
            labels,
        )
        self.assertEqual(
            definitions["manifest"]["properties"]["scopes"]["const"],
            list(contract.SCOPES),
        )
        self.assertEqual(
            definitions["manifest"]["properties"]["expected_invalid"][
                "additionalProperties"
            ],
            {"const": "analytic_noncontractive"},
        )
        dependency = definitions["dependencyProvenance"]
        self.assertEqual(
            set(dependency["required"]),
            contract._DEPENDENCY_PROVENANCE_KEYS,
        )
        toolchain = definitions["toolchainProvenance"]
        self.assertEqual(
            set(toolchain["required"]),
            contract._TOOLCHAIN_PROVENANCE_KEYS,
        )
        self.assertEqual(
            definitions["host"]["properties"]["logical_cores"]["minimum"], 11
        )
        self.assertEqual(
            dependency["properties"]["identity_files"]["minItems"], 1
        )
        self.assertEqual(
            definitions["manifest"]["properties"]["corpus"]["$ref"],
            "#/$defs/corpus",
        )
        self.assertEqual(
            definitions["manifest"]["properties"]["cases"]["minItems"],
            contract.CANONICAL_CORPUS["case_count"],
        )
        self.assertEqual(
            definitions["manifest"]["properties"]["cases"]["maxItems"],
            contract.CANONICAL_CORPUS["case_count"],
        )
        self.assertEqual(
            definitions["resultRow"]["properties"]["corpus"]["$ref"],
            "#/$defs/rowCorpus",
        )
        canonical = contract.CANONICAL_CORPUS
        corpus_properties = definitions["corpus"]["properties"]
        for field in (
            "path",
            "sha256",
            "bytes",
            "schema_version",
            "profile",
            "seed",
            "ordered_case_ids_sha256",
        ):
            self.assertEqual(corpus_properties[field]["const"], canonical[field])
        snapshot_properties = definitions["corpusSnapshot"]["properties"]
        self.assertEqual(
            snapshot_properties["git_commit"]["const"],
            contract.QSVT_PAPER_COMMIT,
        )
        self.assertEqual(
            snapshot_properties["tracked_reference_files"]["prefixItems"],
            [
                {"const": item}
                for item in contract.QSVT_PAPER_TRACKED_REFERENCES
            ],
        )
        self.assertEqual(
            definitions["sourceCommits"]["properties"]["baseline"]["const"],
            contract.BASELINE_COMMIT,
        )
        self.assertFalse(
            definitions["implementation"]["properties"]["git_dirty"]["const"]
        )
        self.assertEqual(
            set(definitions["resultRow"]["properties"]["status"]["enum"]),
            {"ok", "error", "unsupported"},
        )

    def test_unavailable_thread_count_can_be_recorded_as_unsupported(self) -> None:
        """Catches validators that reinterpret a host cap as a successful run."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            row = rows[6 * 4]
            row["status"] = "unsupported"
            row["error_stage"] = "environment"
            row["duration_ns"] = None
            row["median_ns"] = None
            row["mad_ns"] = None
            row["duration_samples_ns"] = []
            row["metrics"] = None
            row["execution_route"]["effective_max_threads"] = 8
            manifest_path, results_path = write_campaign(root, manifest, [row])

            campaign = load_campaign(manifest_path, results_path, allow_partial=True)

            self.assertEqual(campaign.rows[0]["status"], "unsupported")

    def test_all_automatic_task_cutoffs_are_fixed_by_the_protocol(self) -> None:
        """Catches rows that conceal a different NLFT or Weiss task policy."""
        mutations = (
            ("task_cutoff_coefficients", 2049),
            ("weiss_pointwise_cutoff", 16385),
            ("weiss_residual_pair_cutoff", 65537),
        )
        for field, value in mutations:
            with self.subTest(field=field), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                manifest, rows = make_fixture(root, case_count=1)
                candidate = rows[4]
                candidate["execution_route"][field] = value
                manifest_path, results_path = write_campaign(
                    root, manifest, [candidate]
                )

                with self.assertRaisesRegex(ValidationError, field):
                    load_campaign(manifest_path, results_path, allow_partial=True)

    def test_baseline_rows_have_no_candidate_task_cutoffs(self) -> None:
        """Catches legacy serial rows that claim the 0.4 task runtime."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            baseline = rows[0]
            self.assertIsNone(
                baseline["execution_route"]["task_cutoff_coefficients"]
            )
            manifest_path, results_path = write_campaign(
                root, manifest, [baseline]
            )
            load_campaign(manifest_path, results_path, allow_partial=True)

            candidate = rows[4]
            candidate["execution_route"]["task_cutoff_coefficients"] = None
            manifest_path, results_path = write_campaign(
                root, manifest, [candidate]
            )
            with self.assertRaisesRegex(ValidationError, "task_cutoff"):
                load_campaign(manifest_path, results_path, allow_partial=True)

    def test_unsupported_status_is_reserved_for_environment_limits(self) -> None:
        """Catches unsupported rows that conceal a numerical failure stage."""
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, rows = make_fixture(root, case_count=1)
            row = rows[6 * 4]
            row["status"] = "unsupported"
            row["error_stage"] = "inverse"
            row["duration_ns"] = None
            row["median_ns"] = None
            row["mad_ns"] = None
            row["duration_samples_ns"] = []
            row["metrics"] = None
            row["execution_route"]["effective_max_threads"] = 8
            manifest_path, results_path = write_campaign(root, manifest, [row])

            with self.assertRaisesRegex(ValidationError, "must fail environment"):
                load_campaign(manifest_path, results_path, allow_partial=True)


if __name__ == "__main__":
    unittest.main()
