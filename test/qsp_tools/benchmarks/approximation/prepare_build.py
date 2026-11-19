"""Explicit ordinary build preflight; never part of a numerical timing child."""
import argparse
from pathlib import Path
from approximation_provenance import prepare_build_receipt


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build-directory", type=Path, required=True)
    parser.add_argument("--harness", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--jobs", type=int, default=1)
    args = parser.parse_args()
    source = Path(__file__).resolve().parents[4]
    receipt = prepare_build_receipt(source, args.build_directory, args.harness, args.output, jobs=args.jobs)
    print(f"Build receipt: {args.output.resolve()} ({receipt['sha256']})")


if __name__ == "__main__":
    main()
