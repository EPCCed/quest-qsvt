#!/usr/bin/env python3
"""Render committed Mermaid and Graphviz documentation figures.

``--write`` updates the paired SVG files. ``--check`` renders into a temporary
directory and fails when a committed SVG is missing or stale.
"""

from __future__ import annotations

import argparse
import pathlib
import re
import shutil
import subprocess
import sys
import tempfile


ROOT = pathlib.Path(__file__).resolve().parent
GRAPHVIZ_VERSION = "14.1.4"
MERMAID_VERSION = "11.16.0"


def graphviz_version_is_pinned(executable: str) -> bool:
    """Return whether *executable* reports the SVG-producing Graphviz pin."""
    completed = subprocess.run(
        [executable, "-V"],
        check=True,
        capture_output=True,
        text=True,
    )
    return re.search(rf"\bversion {re.escape(GRAPHVIZ_VERSION)}\b", completed.stderr) is not None


def render(source: pathlib.Path, destination: pathlib.Path) -> None:
    if source.suffix == ".mmd":
        executable = shutil.which("mmdc")
        if executable is None:
            raise RuntimeError("Mermaid CLI 'mmdc' is required on PATH; enter the Nix development shell")
        version = subprocess.run(
            [executable, "--version"], check=True, capture_output=True, text=True
        ).stdout.strip()
        if version != MERMAID_VERSION:
            raise RuntimeError(f"Mermaid CLI {MERMAID_VERSION} is required for reproducible .mmd SVGs")
        command = [
            executable,
            "--configFile", str(ROOT / "mermaid.json"),
            "--input", str(source),
            "--output", str(destination),
        ]
    elif source.suffix == ".dot":
        executable = shutil.which("dot")
        if executable is None:
            raise RuntimeError("Graphviz 'dot' is required to render .dot figures")
        if not graphviz_version_is_pinned(executable):
            raise RuntimeError(f"Graphviz {GRAPHVIZ_VERSION} is required for reproducible .dot SVGs")
        command = [executable, "-Tsvg", str(source), "-o", str(destination)]
    else:
        raise ValueError(f"unsupported figure source: {source}")
    subprocess.run(command, check=True)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument("--write", action="store_true", help="write paired SVG files")
    mode.add_argument("--check", action="store_true", help="verify paired SVG files without changing them")
    arguments = parser.parse_args()
    sources = sorted([*ROOT.rglob("*.mmd"), *ROOT.rglob("*.dot")])
    if not sources:
        return 0

    try:
        if arguments.write:
            for source in sources:
                render(source, source.with_suffix(".svg"))
            return 0
        with tempfile.TemporaryDirectory() as temporary:
            temporary_root = pathlib.Path(temporary)
            stale: list[pathlib.Path] = []
            for source in sources:
                rendered = temporary_root / source.relative_to(ROOT).with_suffix(".svg")
                rendered.parent.mkdir(parents=True, exist_ok=True)
                render(source, rendered)
                committed = source.with_suffix(".svg")
                if not committed.is_file() or committed.read_bytes() != rendered.read_bytes():
                    stale.append(source)
            if stale:
                for source in stale:
                    print(f"stale or missing SVG for {source.relative_to(ROOT)}", file=sys.stderr)
                return 1
            return 0
    except (OSError, RuntimeError, subprocess.CalledProcessError) as error:
        print(f"figure rendering failed: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
