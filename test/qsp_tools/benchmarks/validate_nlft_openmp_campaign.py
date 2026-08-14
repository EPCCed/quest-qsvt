#!/usr/bin/env python3
"""Validate NLFT OpenMP benchmark JSONL before analysis."""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

from campaign_validation import ValidationError, load_campaign


def _parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Fail-closed validation for NLFT campaign schema 0.3.0."
    )
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--input", type=Path, required=True, dest="results")
    parser.add_argument("--compile-contract-index", type=Path, required=True)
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
            compile_contract_index_path=args.compile_contract_index,
        )
    except ValidationError as error:
        print(f"validation failed: {error}", file=sys.stderr)
        return 2
    print(
        json.dumps(
            {
                "schema_version": campaign.manifest["schema_version"],
                "campaign_id": campaign.manifest["campaign_id"],
                "cases": len(campaign.manifest["cases"]),
                "rows": len(campaign.rows),
                "complete": len(campaign.rows)
                == len(campaign.manifest["cases"])
                * len(campaign.manifest["scopes"])
                * len(campaign.manifest["configurations"]),
            },
            sort_keys=True,
        )
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
