"""Versioned inputs for the explicit constrained minimax prototypes."""
import json
from pathlib import Path

HERE = Path(__file__).resolve().parent


def make_manifest():
    value = json.loads((HERE / "baseline-v1.json").read_text())
    value.pop("sha256")
    value.update(manifest_id="constrained-minimax-v1", cases=[], diagnostic_controls=[])
    return value
