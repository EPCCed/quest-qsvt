#!/usr/bin/env python3
"""Exercise inverse-catalog formatter selection through the checker CLI."""

from __future__ import annotations

import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


CHECKER = Path(__file__).with_name("check_pennylane_inverse_catalog.py")


class FormatterSelectionTests(unittest.TestCase):
    def test_wrong_major_fallback_is_rejected_before_reading_dataset(self) -> None:
        with tempfile.TemporaryDirectory(prefix="inverse_catalog_formatter_") as name:
            directory = Path(name)
            formatter = directory / ("clang-format.cmd" if os.name == "nt" else "clang-format")
            formatter.write_text(
                "@echo clang-format version 23.1.5\n" if os.name == "nt" else
                f"#!{sys.executable}\nprint('clang-format version 23.1.5')\n",
                encoding="utf-8",
            )
            formatter.chmod(0o755)
            result = subprocess.run(
                [sys.executable, str(CHECKER), "--dataset", str(directory / "missing.h5")],
                env={**os.environ, "PATH": str(directory)},
                capture_output=True,
                text=True,
                check=False,
            )

        self.assertEqual(result.returncode, 2, result.stdout + result.stderr)
        self.assertIn("clang-format 22", result.stdout + result.stderr)
        self.assertIn("23.1.5", result.stdout + result.stderr)
        self.assertNotIn("Traceback", result.stdout + result.stderr)


if __name__ == "__main__":
    unittest.main()
