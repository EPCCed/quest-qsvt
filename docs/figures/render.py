#!/usr/bin/env python3
"""Render each Mermaid (.mmd) and Graphviz (.dot) figure to its paired SVG.

Mermaid figures use the Mermaid CLI ``mmdc`` and Graphviz figures use ``dot``;
both are taken from PATH.
"""

import pathlib
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent


def command(source: pathlib.Path) -> list[str]:
    output = str(source.with_suffix(".svg"))
    if source.suffix == ".mmd":
        return ["mmdc", "--configFile", str(ROOT / "mermaid.json"),
                "--input", str(source), "--output", output]
    return ["dot", "-Tsvg", str(source), "-o", output]


def main() -> int:
    sources = sorted([*ROOT.glob("*.mmd"), *ROOT.glob("*.dot")])
    for tool in sorted({command(source)[0] for source in sources}):
        if shutil.which(tool) is None:
            print(f"render.py: '{tool}' is not on PATH", file=sys.stderr)
            return 1
    for source in sources:
        subprocess.run(command(source), check=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
