#!/usr/bin/env python3
"""Validate schema-0.4 NLFT timing JSONL before analysis."""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

from campaign_validation import ValidationError, load_campaign


def _parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Fail-closed validation for NLFT campaign schema 0.4.0."
    )
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--input", type=Path, required=True, dest="results")
    parser.add_argument(
        "--allow-partial",
        action="store_true",
        help="accept a strict subset of the rows enumerated by the manifest",
    )
    return parser


def main(argv: list[str] | None = None) -> int:
    args = _parser().parse_args(argv)
    try:
        campaign = load_campaign(
            args.manifest,
            args.results,
            allow_partial=args.allow_partial,
        )
    except ValidationError as error:
        print(f"validation failed: {error}", file=sys.stderr)
        return 2
    implementations = {
        item["id"]: item for item in campaign.manifest["implementations"]
    }
    builds = {item["id"]: item for item in campaign.manifest["builds"]}
    print(
        json.dumps(
            {
                "schema_version": campaign.manifest["schema_version"],
                "campaign_id": campaign.manifest["campaign_id"],
                "cases": len(campaign.manifest["cases"]),
                "rows": len(campaign.rows),
                "complete": len(campaign.rows)
                == sum(
                    len(campaign.manifest["cases"])
                    * len(
                        implementations[
                            builds[run["build_id"]]["implementation_id"]
                        ]["capabilities"]["scope_contract_ids"]
                    )
                    for run in campaign.manifest["runs"]
                ),
            },
            sort_keys=True,
        )
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
