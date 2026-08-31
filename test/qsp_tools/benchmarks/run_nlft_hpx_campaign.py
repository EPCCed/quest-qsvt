#!/usr/bin/env python3
"""Canonical entry point for sequenced and HPX NLFT campaign runs."""

from __future__ import annotations

from run_nlft_openmp_campaign import *  # noqa: F403
from run_nlft_openmp_campaign import main


if __name__ == "__main__":
    raise SystemExit(main())
