from __future__ import annotations

import copy
import hashlib
import os
import tempfile
import unittest
from pathlib import Path
from unittest import mock

import campaign_sidecars as sidecars
import run_nlft_openmp_campaign as runner
from analyze_nlft_rss import analyze_rss_pairs

from test_campaign_sidecars import _manifest
from campaign_test_fixtures import make_fixture, write_campaign


def _profile_manifest(*, size: int = 1) -> dict[str, object]:
    manifest = _manifest()
    manifest["builds"][0]["instrumentation_kind"] = "profiling"
    manifest["runs"][0]["record_kinds"] = ["profile"]
    manifest["rss_plans"] = []
    plans = []
    for rank in range(size):
        plans.append(
            {
                "id": f"profile-serial-rank-{rank}",
                "run_id": "serial",
                "case_id": "chebyshev-d3",
                "scope_contract_id": "inverse_only",
                "profiler": {
                    "name": "caliper",
                    "sidecar_schema_version": 1,
                    "format": "cali",
                    "configuration_sha256": "9" * 64,
                },
                "process_shard": {
                    "mpi_enabled": size > 1,
                    "rank": rank,
                    "size": size,
                },
            }
        )
    manifest["profile_plans"] = plans
    return manifest


def _profile_record(
    manifest: dict[str, object],
    root: Path,
    rank: int,
    *,
    executor_kind: str = "sequenced",
) -> dict[str, object]:
    plan = manifest["profile_plans"][rank]
    build = manifest["builds"][0]
    run = copy.deepcopy(manifest["runs"][0])
    case = manifest["cases"][0]
    if executor_kind == "hpx":
        run["executor"] = {
            "kind": "hpx",
            "requested_workers": 2,
            "effective_workers": 2,
            "scheduler": "local-priority-fifo",
            "pool": "default",
        }
    elif executor_kind == "openmp":
        run["executor"] = {
            "kind": "openmp",
            "requested_workers": 2,
            "effective_workers": 2,
            "scheduler": "libgomp",
            "pool": "default",
        }
    artifact_name = f"inverse.rank-{rank}.cali"
    artifact_path = root / artifact_name
    artifact_path.write_bytes(f"profile-{rank}".encode())
    attested = sidecars.attest_profile_artifact(artifact_path, root)
    null_counters = {key: None for key in sidecars.HPX_COUNTER_KEYS}
    unavailable = [f"hpx_counter_deltas.{key}" for key in sidecars.HPX_COUNTER_KEYS]
    record: dict[str, object] = {
        "schema_version": "0.4.0",
        "record_kind": "profile",
        "campaign_id": manifest["campaign_id"],
        "manifest_sha256": sidecars.canonical_sha256(manifest),
        "plan_id": plan["id"],
        "plan_sha256": sidecars.canonical_sha256(plan),
        "group_id": sidecars.profile_group_id(plan),
        "profile_id": sidecars.profile_id(plan),
        "implementation_id": "serial-0.3",
        "build_id": build["id"],
        "run_id": run["id"],
        "binary_sha256": build["binary_sha256"],
        "build_stamp_sha256": build["build_stamp_sha256"],
        "provenance_sha256": sidecars.run_provenance_sha256(
            manifest["implementations"][0], build, run
        ),
        "corpus": {
            key: value
            for key, value in manifest["corpus"].items()
            if key != "ordered_case_ids_sha256"
        },
        "case_id": case["case_id"],
        "family": case["family"],
        "source_basis": case["source_basis"],
        "degree": case["degree"],
        "scope": "inverse_only",
        "scope_contract_id": "inverse_only",
        "timed_input_sha256": "c" * 64,
        "input_inventory_sha256": "d" * 64,
        "mode": "canonical",
        "fft_backend": build["fft_backend"],
        "executor": run["executor"],
        "affinity": run["affinity"],
        "environment": run["environment"],
        "allocator_identity_sha256": build["allocator_identity_sha256"],
        "profiler": copy.deepcopy(plan["profiler"]),
        "requested_profiler_configuration_sha256": plan["profiler"][
            "configuration_sha256"
        ],
        "effective_profiler_configuration_sha256": plan["profiler"][
            "configuration_sha256"
        ],
        "process_shard": copy.deepcopy(plan["process_shard"]),
        "artifact": attested,
        "correctness_passed": True,
        "hpx_counter_deltas": null_counters,
        "unavailable_evidence": sorted(unavailable),
        "timestamp_utc": "2026-08-24T12:00:00Z",
    }
    if executor_kind == "hpx":
        record["hpx_counter_deltas"]["executed_threads"] = 7
        record["unavailable_evidence"].remove(
            "hpx_counter_deltas.executed_threads"
        )
    return record


class ProfileArtifactTests(unittest.TestCase):
    def test_publication_requires_the_artifact_below_the_destination_root(self) -> None:
        manifest = _profile_manifest()
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            artifacts = root / "artifacts"
            destination = root / "published"
            artifacts.mkdir()
            destination.mkdir()
            record = _profile_record(manifest, artifacts, 0)
            with self.assertRaisesRegex(
                sidecars.SidecarValidationError, "artifact root"
            ):
                sidecars.publish_immutable_json(
                    destination / sidecars.profile_sidecar_filename(record),
                    record,
                )

    def test_attestation_is_regular_nonempty_single_link_and_exact(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            artifact = root / "sample.rank-0.cali"
            artifact.write_bytes(b"profile")
            attested = sidecars.attest_profile_artifact(
                artifact,
                root,
                expected_size=7,
                expected_sha256=hashlib.sha256(b"profile").hexdigest(),
            )
            self.assertEqual(attested["relative_path"], artifact.name)
            self.assertEqual(attested["absolute_path"], str(artifact))
            self.assertEqual(attested["bytes"], 7)

            with self.assertRaisesRegex(sidecars.SidecarValidationError, "size"):
                sidecars.attest_profile_artifact(
                    artifact, root, expected_size=8, expected_sha256=attested["sha256"]
                )
            with self.assertRaisesRegex(sidecars.SidecarValidationError, "SHA-256"):
                sidecars.attest_profile_artifact(
                    artifact, root, expected_size=7, expected_sha256="0" * 64
                )

    def test_attestation_rejects_empty_symlink_hardlink_and_escape(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            empty = root / "empty.cali"
            empty.write_bytes(b"")
            with self.assertRaisesRegex(sidecars.SidecarValidationError, "non-empty"):
                sidecars.attest_profile_artifact(empty, root)

            source = root / "source.cali"
            source.write_bytes(b"profile")
            symlink = root / "symlink.cali"
            symlink.symlink_to(source.name)
            with self.assertRaisesRegex(sidecars.SidecarValidationError, "symlink"):
                sidecars.attest_profile_artifact(symlink, root)

            hardlink = root / "hardlink.cali"
            os.link(source, hardlink)
            with self.assertRaisesRegex(sidecars.SidecarValidationError, "single-link"):
                sidecars.attest_profile_artifact(source, root)

            outside = root.parent / "outside.cali"
            with self.assertRaisesRegex(sidecars.SidecarValidationError, "artifact root"):
                sidecars.attest_profile_artifact(outside, root)

    def test_attestation_rejects_a_symlinked_parent_component(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            real = root / "real"
            real.mkdir()
            (real / "profile.cali").write_bytes(b"profile")
            (root / "alias").symlink_to(real.name, target_is_directory=True)
            with self.assertRaisesRegex(sidecars.SidecarValidationError, "symlink"):
                sidecars.attest_profile_artifact(
                    root / "alias" / "profile.cali", root
                )


class ProfileRecordAndLoaderTests(unittest.TestCase):
    def test_runner_publishes_only_an_attested_existing_profile_artifact(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            manifest, _ = make_fixture(root, case_count=1)
            manifest["builds"][0]["instrumentation_kind"] = "profiling"
            manifest["runs"][0]["record_kinds"] = ["profile"]
            manifest["rss_plans"] = []
            manifest["profile_plans"] = [
                {
                    "id": "profile-serial-rank-0",
                    "run_id": manifest["runs"][0]["id"],
                    "case_id": manifest["cases"][0]["case_id"],
                    "scope_contract_id": "inverse_only",
                    "profiler": {
                        "name": "caliper",
                        "sidecar_schema_version": 1,
                        "format": "cali",
                        "configuration_sha256": "9" * 64,
                    },
                    "process_shard": {
                        "mpi_enabled": False,
                        "rank": 0,
                        "size": 1,
                    },
                }
            ]
            manifest["comparisons"] = [
                comparison
                for comparison in manifest["comparisons"]
                if comparison["id"] == "raw-openmp-scaling"
            ]
            record = _profile_record(manifest, root, 0)
            submission = root / "submission.json"
            manifest_path, _ = write_campaign(root, manifest, [])
            submission.write_bytes(sidecars.canonical_json_bytes(record))

            self.assertEqual(
                runner.publish_profile_sidecar(manifest_path, submission, root),
                0,
            )
            published = root / sidecars.profile_sidecar_filename(record)
            original = published.read_bytes()
            self.assertEqual(
                runner.publish_profile_sidecar(manifest_path, submission, root),
                0,
            )
            self.assertEqual(published.read_bytes(), original)

            record["artifact"]["bytes"] += 1
            submission.write_bytes(sidecars.canonical_json_bytes(record))
            with self.assertRaisesRegex(runner.CampaignRunError, "profile submission"):
                runner.publish_profile_sidecar(manifest_path, submission, root)

    def test_cli_exposes_profile_publication_without_running_a_timing_campaign(self) -> None:
        arguments = [
            "profile-publish",
            "--manifest",
            "/evidence/manifest.json",
            "--record",
            "/evidence/profile-submission.json",
            "--output",
            "/evidence/profile",
        ]
        with mock.patch.object(
            runner, "publish_profile_sidecar", return_value=0
        ) as publish, mock.patch.object(
            runner, "run_campaign", side_effect=AssertionError("timing runner used")
        ):
            self.assertEqual(runner.main(arguments), 0)
        publish.assert_called_once_with(
            Path("/evidence/manifest.json"),
            Path("/evidence/profile-submission.json"),
            Path("/evidence/profile"),
        )

    def test_sequenced_counters_are_all_named_unavailable(self) -> None:
        manifest = _profile_manifest()
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            record = _profile_record(manifest, root, 0)
            sidecars.validate_profile_record(
                record, manifest=manifest, artifact_root=root
            )

            incorrectly_available = copy.deepcopy(record)
            incorrectly_available["hpx_counter_deltas"]["executed_threads"] = 1
            incorrectly_available["unavailable_evidence"].remove(
                "hpx_counter_deltas.executed_threads"
            )
            with self.assertRaisesRegex(sidecars.SidecarValidationError, "sequenced"):
                sidecars.validate_profile_record(incorrectly_available)

            wrong_configuration = copy.deepcopy(record)
            wrong_configuration[
                "effective_profiler_configuration_sha256"
            ] = "0" * 64
            with self.assertRaisesRegex(sidecars.SidecarValidationError, "configuration"):
                sidecars.validate_profile_record(wrong_configuration)

    def test_hpx_counters_are_nonnegative_and_nulls_are_named_exactly(self) -> None:
        manifest = _profile_manifest()
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            record = _profile_record(manifest, root, 0, executor_kind="hpx")
            sidecars.validate_profile_record(record, artifact_root=root)

            missing_name = copy.deepcopy(record)
            missing_name["unavailable_evidence"].remove(
                "hpx_counter_deltas.executed_thread_phases"
            )
            with self.assertRaisesRegex(sidecars.SidecarValidationError, "exactly"):
                sidecars.validate_profile_record(missing_name)

            negative = copy.deepcopy(record)
            negative["hpx_counter_deltas"]["executed_threads"] = -1
            with self.assertRaisesRegex(sidecars.SidecarValidationError, "nonnegative"):
                sidecars.validate_profile_record(negative)

            openmp = _profile_record(
                manifest, root, 0, executor_kind="openmp"
            )
            openmp["hpx_counter_deltas"]["executed_threads"] = 1
            openmp["unavailable_evidence"].remove(
                "hpx_counter_deltas.executed_threads"
            )
            with self.assertRaisesRegex(sidecars.SidecarValidationError, "non-HPX"):
                sidecars.validate_profile_record(openmp)

    def test_profile_loader_requires_all_ranks_and_rank_aware_unique_paths(self) -> None:
        manifest = _profile_manifest(size=2)
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            rank_zero = _profile_record(manifest, root, 0)
            rank_one = _profile_record(manifest, root, 1)
            sidecars.publish_immutable_json(
                root / sidecars.profile_sidecar_filename(rank_zero), rank_zero
            )

            partial = sidecars.load_profile_sidecars(
                manifest, root, allow_partial=True
            )
            self.assertEqual(len(partial), 1)
            with self.assertRaisesRegex(sidecars.SidecarValidationError, "incomplete"):
                sidecars.load_profile_sidecars(manifest, root, allow_partial=False)

            sidecars.publish_immutable_json(
                root / sidecars.profile_sidecar_filename(rank_one), rank_one
            )
            complete = sidecars.load_profile_sidecars(
                manifest, root, allow_partial=False
            )
            self.assertEqual(
                [record["process_shard"]["rank"] for record in complete], [0, 1]
            )

            crossed = copy.deepcopy(rank_one)
            crossed["record_kind"] = "rss"
            with self.assertRaisesRegex(sidecars.SidecarValidationError, "record_kind"):
                sidecars.validate_profile_record(crossed)

            with self.assertRaises(sidecars.SidecarValidationError):
                analyze_rss_pairs([rank_zero])

        duplicate_rank_manifest = _profile_manifest(size=2)
        duplicate_rank_manifest["profile_plans"][1]["process_shard"]["rank"] = 0
        with tempfile.TemporaryDirectory() as tmp:
            with self.assertRaisesRegex(sidecars.SidecarValidationError, "duplicate ranks"):
                sidecars.load_profile_sidecars(
                    duplicate_rank_manifest, Path(tmp), allow_partial=True
                )

    def test_profile_loader_rejects_mixed_rss_sidecars(self) -> None:
        manifest = _profile_manifest()
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "foreign.rss.json").write_bytes(b"{}\n")
            with self.assertRaisesRegex(sidecars.SidecarValidationError, "homogeneous"):
                sidecars.load_profile_sidecars(manifest, root, allow_partial=True)


if __name__ == "__main__":
    unittest.main()
