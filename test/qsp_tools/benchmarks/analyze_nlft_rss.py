#!/usr/bin/env python3
"""Analyze signed deltas from already validated fresh-process RSS pairs."""

from __future__ import annotations

import argparse
import sys
from collections import defaultdict
from collections.abc import Mapping, Sequence
from pathlib import Path
from typing import Any

import campaign_sidecars as sidecars
import campaign_validation as contract


RSS_ANALYSIS_SCHEMA_VERSION = "nlft-rss-analysis-1"


def analyze_rss_pairs(
    records: Sequence[Mapping[str, Any]],
    *,
    allow_partial: bool = False,
) -> dict[str, Any]:
    """Return signed ``case - control`` bytes for complete successful pairs.

    Error observations remain visible in ``excluded_pairs`` and never enter the
    numerical output.  Signed deltas are intentionally neither clamped nor gated.
    """

    grouped: dict[str, list[dict[str, Any]]] = defaultdict(list)
    identities: set[tuple[str, int, str]] = set()
    for value in records:
        record = sidecars.validate_rss_record(value)
        identity = (
            record["plan_id"],
            record["pair_index"],
            record["observation_role"],
        )
        if identity in identities:
            raise sidecars.SidecarValidationError(
                f"duplicate RSS analysis identity: {identity}"
            )
        identities.add(identity)
        grouped[record["pair_id"]].append(record)

    pairs: list[dict[str, Any]] = []
    excluded: list[dict[str, Any]] = []
    for pair_id, observations in grouped.items():
        if len(observations) != 2:
            if allow_partial and len(observations) == 1:
                observation = observations[0]
                if observation["status"] != "ok":
                    role = observation["observation_role"]
                    excluded.append(
                        {
                            "plan_id": observation["plan_id"],
                            "pair_index": observation["pair_index"],
                            "pair_id": pair_id,
                            "observation_state": "incomplete",
                            "observed_roles": [role],
                            "control_error_code": (
                                observation["error_code"]
                                if role == "control"
                                else None
                            ),
                            "case_error_code": (
                                observation["error_code"] if role == "case" else None
                            ),
                        }
                    )
                continue
            raise sidecars.SidecarValidationError(
                f"RSS analysis pair {pair_id} is incomplete"
            )
        control, case = sidecars.validate_rss_pair(observations)
        if control["status"] != "ok" or case["status"] != "ok":
            excluded.append(
                {
                    "plan_id": control["plan_id"],
                    "pair_index": control["pair_index"],
                    "pair_id": pair_id,
                    "observation_state": "complete",
                    "observed_roles": ["control", "case"],
                    "control_error_code": control["error_code"],
                    "case_error_code": case["error_code"],
                }
            )
            continue
        pairs.append(
            {
                "plan_id": control["plan_id"],
                "pair_index": control["pair_index"],
                "pair_id": pair_id,
                "pair_contract_sha256": control["pair_contract_sha256"],
                "control_peak_rss_bytes": control["peak_rss_bytes"],
                "case_peak_rss_bytes": case["peak_rss_bytes"],
                "signed_delta_bytes": (
                    case["peak_rss_bytes"] - control["peak_rss_bytes"]
                ),
            }
        )
    key = lambda item: (item["plan_id"], item["pair_index"])
    pairs.sort(key=key)
    excluded.sort(key=key)
    return {
        "schema_version": RSS_ANALYSIS_SCHEMA_VERSION,
        "pair_count": len(pairs),
        "pairs": pairs,
        "excluded_pair_count": len(excluded),
        "excluded_pairs": excluded,
    }


def _parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Analyze validated NLFT fresh-process RSS sidecars"
    )
    parser.add_argument("manifest", type=Path)
    parser.add_argument("sidecar_directory", type=Path)
    parser.add_argument(
        "--allow-partial",
        action="store_true",
        help="admit only a logical-prefix campaign and ignore its final half-pair",
    )
    return parser


def main(argv: Sequence[str] | None = None) -> int:
    arguments = _parser().parse_args(argv)
    try:
        manifest = contract.load_manifest(arguments.manifest)
        records = sidecars.load_rss_sidecars(
            manifest,
            arguments.sidecar_directory,
            allow_partial=arguments.allow_partial,
        )
        analysis = analyze_rss_pairs(records, allow_partial=arguments.allow_partial)
    except (contract.ValidationError, sidecars.SidecarValidationError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 2
    sys.stdout.buffer.write(sidecars.canonical_json_bytes(analysis))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
