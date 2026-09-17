#!/usr/bin/env python3
"""Canonical analysis entry point for sequenced and HPX NLFT campaigns."""

from __future__ import annotations

from analyze_nlft_openmp_campaign import *  # noqa: F403
from analyze_nlft_openmp_campaign import main


if __name__ == "__main__":
    raise SystemExit(main())
