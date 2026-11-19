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


def validate_child_record(row):
    if row.get("schema_version") != "1.0.0":
        raise ValueError("unsupported numerical record version")
    if row.get("analysis_requested") or row.get("analysis_outcomes_present"):
        raise ValueError("numerical process performed optional analysis")
    if row.get("status") == "completed" and row.get("execution_failure") is not None:
        raise ValueError("completed record carries execution failure")
    for key, values in row.items():
        if key.endswith("duration_samples_ns") and values is not None:
            if not isinstance(values, list) or any(type(v) is not int or v < 0 for v in values):
                raise ValueError("durations must be nonnegative integer nanoseconds")
        if key.endswith("_bytes") and values is not None:
            if type(values) is not int or values < 0:
                raise ValueError("memory must use nonnegative integer bytes")
    statuses = row.get("sample_statuses", [])
    if row.get("status") == "completed" and (not row.get("numerical_completed") or
                                              any(s != "completed" for s in statuses)):
        raise ValueError("completed record has an incomplete numerical execution")
    if len(statuses) != len(row.get("duration_samples_ns", [])):
        raise ValueError("sample status/duration count mismatch")
    return row


def comparable_numerical(row):
    return (row.get("status") == "completed" and row.get("numerical_completed") is True
            and row.get("execution_failure") is None
            and not row.get("analysis_requested") and not row.get("analysis_outcomes_present")
            and all(status == "completed" for status in row.get("sample_statuses", [])))
