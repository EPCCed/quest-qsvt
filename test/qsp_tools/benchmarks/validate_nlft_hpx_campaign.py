#!/usr/bin/env python3
"""Canonical validation entry point for sequenced and HPX NLFT campaigns."""

from __future__ import annotations

from validate_nlft_openmp_campaign import *  # noqa: F403
from validate_nlft_openmp_campaign import main


if __name__ == "__main__":
    raise SystemExit(main())
