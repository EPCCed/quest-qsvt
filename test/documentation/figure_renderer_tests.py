#!/usr/bin/env python3
"""Exercise figure-tool discovery without a browser or dependency downloads."""

from __future__ import annotations

import importlib.util
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch


MODULE_PATH = Path(__file__).resolve().parents[2] / "docs/figures/render.py"
SPEC = importlib.util.spec_from_file_location("figure_renderer", MODULE_PATH)
assert SPEC is not None and SPEC.loader is not None
renderer = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(renderer)


class FigureRendererTests(unittest.TestCase):
    def setUp(self) -> None:
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.source = self.root / "diagram.mmd"
        self.source.write_text("graph TD; A --> B\n")
        self.destination = self.root / "diagram.svg"

    def install_mermaid(self, version: str) -> None:
        executable = self.root / "mmdc"
        executable.write_text(
            f"#!{sys.executable}\n"
            "import pathlib, sys\n"
            f"if '--version' in sys.argv: print({version!r})\n"
            "else: pathlib.Path(sys.argv[sys.argv.index('--output') + 1]).write_text('<svg/>')\n"
        )
        executable.chmod(0o755)

    def test_renders_with_the_pinned_mermaid_on_path(self) -> None:
        self.install_mermaid("11.16.0")
        with patch.dict(os.environ, {"PATH": str(self.root)}):
            renderer.render(self.source, self.destination)
        self.assertEqual(self.destination.read_text(), "<svg/>")

    def test_missing_mermaid_names_the_environment_requirement(self) -> None:
        with patch.dict(os.environ, {"PATH": str(self.root)}):
            with self.assertRaisesRegex(RuntimeError, "mmdc.*PATH"):
                renderer.render(self.source, self.destination)
        self.assertFalse(self.destination.exists())

    def test_rejects_a_different_mermaid_version_before_rendering(self) -> None:
        self.install_mermaid("11.17.0")
        with patch.dict(os.environ, {"PATH": str(self.root)}):
            with self.assertRaisesRegex(RuntimeError, "11.16.0"):
                renderer.render(self.source, self.destination)
        self.assertFalse(self.destination.exists())


if __name__ == "__main__":
    unittest.main()
