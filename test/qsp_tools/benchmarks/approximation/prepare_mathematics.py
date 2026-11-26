"""Prepare portable Wolfram checks against this exact frozen fixture manifest.

Creates a named evidence directory; does not invoke Wolfram or measure anything.
"""
import argparse
from fractions import Fraction
import json
from pathlib import Path
import shutil
from approximation_campaign import digest, file_sha256, load_manifest


def wolfram(value):
    if isinstance(value, Fraction): return f"({value.numerator}/{value.denominator})"
    if isinstance(value, str): return json.dumps(value, ensure_ascii=True)
    if isinstance(value, bool): return "True" if value else "False"
    if isinstance(value, int): return str(value)
    if isinstance(value, list): return "{"+",".join(map(wolfram, value))+"}"
    if isinstance(value, dict): return "<|"+",".join(wolfram(k)+"->"+wolfram(v) for k, v in value.items())+"|>"
    raise ValueError("unsupported Wolfram literal")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", type=Path, default=Path(__file__).with_name("baseline-v1.json"))
    parser.add_argument("--output-directory", type=Path, required=True)
    args = parser.parse_args()
    manifest = load_manifest(args.manifest)
    rows = []
    for case in manifest["cases"] + manifest["diagnostic_controls"]:
        for candidate in case["candidates"]:
            if candidate["source"]["kind"] == "catalog_import": continue
            for component in candidate["components"]:
                rows.append({**{k: case[k] for k in ("case_id", "family", "parity", "standard_map", "output_scale")},
                    "candidate_id": candidate["candidate_id"], "component_name": component["name"],
                    "source": candidate["source"],
                    "coefficients": [Fraction.from_float(float.fromhex(x)) for x in component["raw_coefficients"]]})
    args.output_directory.mkdir(parents=True, exist_ok=False)
    fixture = args.output_directory/"fixture-data.wl"
    fixture.write_text("(* Exact rational values of the frozen binary64 coefficients; catalog excluded. *)\nfixtureRows="+wolfram(rows)+";\n")
    sources = {}
    for source in sorted(Path(__file__).with_name("mathematics").glob("approximation-checks.wl*")):
        destination = args.output_directory/source.name.removesuffix(".in")
        if source.suffix == ".in":
            destination.write_text(source.read_text().replace("@CHECK_SOURCE@", wolfram(str((args.output_directory/"approximation-checks.wl").resolve()))))
        else: shutil.copyfile(source, destination)
        sources[source.name] = {"source_sha256": file_sha256(source), "prepared_sha256": file_sha256(destination)}
    receipt = {"manifest_sha256": manifest["sha256"], "manifest_file_sha256": file_sha256(args.manifest),
               "fixture_data_sha256": file_sha256(fixture), "component_count": len(rows),
               "source_files": sources, "preparer_sha256": file_sha256(__file__),
               "catalog_symbolic_validation": "not_performed", "wolfram_execution": "not_invoked"}
    receipt["sha256"] = digest(receipt)
    (args.output_directory/"preparation.json").write_text(json.dumps(receipt, indent=2)+"\n")


if __name__ == "__main__": main()
