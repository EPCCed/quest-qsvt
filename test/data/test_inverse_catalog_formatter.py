"""Check cosmetic normalization without hiding inverse-catalog content drift."""

import os
from pathlib import Path
import shlex
import sys
import tempfile
import unittest


from check_pennylane_inverse_catalog import compare_files


class FormatterComparisonTests(unittest.TestCase):
    def setUp(self) -> None:
        temporary = tempfile.TemporaryDirectory(prefix="inverse_catalog_formatter_")
        self.addCleanup(temporary.cleanup)
        directory = Path(temporary.name)
        self.expected = directory / "committed" / "pennylane_inverse_catalog.cpp"
        self.actual = directory / "generated" / "pennylane_inverse_catalog.cpp"
        self.expected.parent.mkdir()
        self.actual.parent.mkdir()
        formatter_script = directory / "formatter.py"
        formatter_script.write_text(
            "from pathlib import Path\nimport sys\n"
            "text = Path(sys.argv[-1]).read_text()\n"
            "sys.stdout.write(''.join(line.lstrip(' \\t') "
            "for line in text.splitlines(keepends=True)))\n",
            encoding="utf-8",
        )
        self.formatter = directory / ("formatter.cmd" if os.name == "nt" else "formatter")
        self.formatter.write_text(
            f'@"{sys.executable}" "{formatter_script}" %*\n' if os.name == "nt" else
            f"#!/bin/sh\nexec {shlex.quote(sys.executable)} "
            f'{shlex.quote(str(formatter_script))} "$@"\n',
            encoding="utf-8",
        )
        self.formatter.chmod(0o755)

    def test_formatter_whitespace_differences_match_without_modifying_files(self) -> None:
        expected = "\tconstexpr double coefficient = 0.5;\n"
        actual = "    constexpr double coefficient = 0.5;\n"
        self.expected.write_text(expected)
        self.actual.write_text(actual)
        self.assertEqual(compare_files(self.expected, self.actual, self.formatter), (True, ""))
        self.assertEqual(self.expected.read_text(), expected)
        self.assertEqual(self.actual.read_text(), actual)

    def test_coefficient_and_identifier_changes_are_rejected(self) -> None:
        self.expected.write_text("\tconstexpr double coefficient = 0.5;\n")
        for content in (
            "    constexpr double coefficient = 0.25;\n",
            "    constexpr double other_coefficient = 0.5;\n",
        ):
            with self.subTest(content=content):
                self.actual.write_text(content)
                matches, diff = compare_files(self.expected, self.actual, self.formatter)
                self.assertFalse(matches)
                self.assertIn("-constexpr double coefficient = 0.5;", diff)
                self.assertIn("+" + content.lstrip(), diff + "\n")

    def test_missing_catalog_shard_is_rejected(self) -> None:
        self.expected.write_text("constexpr double coefficient = 0.5;\n")
        self.actual.write_text(self.expected.read_text())
        shards = self.expected.with_suffix("")
        shards.mkdir()
        (shards / "coefficients.cpp").write_text("constexpr double coefficient = 0.5;\n")
        matches, diff = compare_files(self.expected, self.actual, self.formatter)
        self.assertFalse(matches)
        self.assertIn("Generated catalog file set differs", diff)


if __name__ == "__main__":
    unittest.main()
