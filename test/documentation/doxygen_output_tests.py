"""Regression tests for rendered Doxygen output contracts."""

from __future__ import annotations

import pathlib
import sys
import tempfile
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).parent))

from verify_doxygen_output import validate


class DoxygenOutputTests(unittest.TestCase):
    def html_root(self) -> pathlib.Path:
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        root = pathlib.Path(temporary.name) / "html"
        root.mkdir()
        return root

    def test_accepts_public_output_without_parser_shims(self) -> None:
        root = self.html_root()
        (root / "circuit_2circuit_8hpp.html").write_text("FrozenGraph", encoding="utf-8")
        self.assertEqual(validate(root), [])

    def test_rejects_parser_shim_pages_search_entries_and_namespaces(self) -> None:
        root = self.html_root()
        (root / "external__template__stubs_8dox.html").write_text("shim", encoding="utf-8")
        search = root / "search"
        search.mkdir()
        (search / "all_e.js").write_text("external_template_stubs.dox", encoding="utf-8")
        (search / "all_a.js").write_text("ArithmeticTraits glz::enumerate", encoding="utf-8")
        (root / "navtreeindex0.js").write_text("namespaceautodiff", encoding="utf-8")
        (root / "namespaceautodiff_1_1detail.html").write_text("ArithmeticTraits", encoding="utf-8")
        (root / "namespaceglz.html").write_text("glz::enumerate", encoding="utf-8")
        errors = validate(root)
        self.assertTrue(any("shim artifact" in error for error in errors))
        self.assertTrue(any("search" in error for error in errors))
        self.assertTrue(any("namespace" in error for error in errors))
        self.assertTrue(any("navigation" in error for error in errors))


if __name__ == "__main__":
    unittest.main()
