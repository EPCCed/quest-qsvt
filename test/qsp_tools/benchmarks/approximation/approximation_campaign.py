"""Build-tree approximation campaign input and orchestration contract."""
from fractions import Fraction
import hashlib
import json
import math
from pathlib import Path


def rational(value):
    return Fraction(value)


def digest(value):
    return hashlib.sha256(json.dumps(value, sort_keys=True, separators=(",", ":"),
                                     allow_nan=False).encode()).hexdigest()


def load_manifest(path):
    value = json.loads(Path(path).read_text())
    if value.get("schema_version") != "1.0.0":
        raise ValueError("unsupported approximation manifest version")
    if value.get("sha256") != digest({k: v for k, v in value.items() if k != "sha256"}):
        raise ValueError("manifest digest mismatch")
    ids = set()
    for case in value["cases"] + value["diagnostic_controls"]:
        if case["case_id"] in ids:
            raise ValueError("duplicate case id")
        ids.add(case["case_id"])
        if rational(case["output_scale"]) != (1-rational(case["strict_slack"]))/rational(case["normalization"]):
            raise ValueError("normalization identity mismatch")
        a, b = map(rational, case["physical_domain"])
        previous = None
        for piece in case["fitting_pieces"]:
            lo, hi = map(rational, piece["interval"])
            if not a <= lo <= hi <= b or (previous is not None and previous >= lo):
                raise ValueError("invalid fitting set")
            previous = hi
        for candidate in case["candidates"]:
            if candidate["sha256"] != digest({k: v for k, v in candidate.items() if k != "sha256"}):
                raise ValueError("candidate digest mismatch")
            for component in candidate["components"]:
                coefficients = [float.fromhex(x) for x in component["raw_coefficients"]]
                if not coefficients or not all(map(math.isfinite, coefficients)):
                    raise ValueError("invalid stored coefficients")
                if component["actual_degree"] != len(coefficients)-1 or (len(coefficients)>1 and coefficients[-1] == 0):
                    raise ValueError("actual degree includes zero padding")
    return value
