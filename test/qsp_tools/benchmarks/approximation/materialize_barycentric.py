"""Versioned inputs for the explicit single-interval barycentric comparison."""
import json
from pathlib import Path

HERE = Path(__file__).resolve().parent


def make_manifest():
    # Baseline-shaped scaffold permits a runtime protocol regression before
    # the separate barycentric input manifest is materialized.
    value = json.loads((HERE / "baseline-v1.json").read_text())
    value.pop("sha256")
    return value
