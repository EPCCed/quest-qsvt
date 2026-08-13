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

    def add_public_circuit_pages(
        self, root: pathlib.Path, *, lowercase_class_filename: bool = False
    ) -> None:
        (root / "namespaceqsvt__tools_1_1circuit.html").write_text(
            "qsvt_tools::circuit", encoding="utf-8"
        )
        class_page = (
            "classqsvt__tools_1_1circuit_1_1_circuit.html"
            if lowercase_class_filename
            else "classqsvt__tools_1_1circuit_1_1Circuit.html"
        )
        (root / class_page).write_text("Circuit", encoding="utf-8")

    def test_accepts_public_output_without_parser_shims(self) -> None:
        root = self.html_root()
        self.add_public_circuit_pages(root)
        self.assertEqual(validate(root), [])

    def test_accepts_doxygen_1_17_public_class_filename(self) -> None:
        root = self.html_root()
        self.add_public_circuit_pages(root, lowercase_class_filename=True)
        self.assertEqual(validate(root), [])

    def test_rejects_missing_public_circuit_api_pages(self) -> None:
        root = self.html_root()
        errors = validate(root)
        self.assertTrue(
            any("public circuit API page is missing" in error for error in errors)
        )

    def test_accepts_resolved_local_image_targets(self) -> None:
        root = self.html_root()
        self.add_public_circuit_pages(root)
        figures = root.parent / "figures"
        figures.mkdir()
        (figures / "architecture.svg").write_text("<svg/>", encoding="utf-8")
        (root / "manual.html").write_text(
            '<img src="../figures/architecture.svg" alt="Architecture">',
            encoding="utf-8",
        )
        self.assertEqual(validate(root), [])

    def test_rejects_missing_local_image_targets(self) -> None:
        root = self.html_root()
        self.add_public_circuit_pages(root)
        (root / "manual.html").write_text(
            '<img src="../figures/missing.svg" alt="Missing">', encoding="utf-8"
        )
        errors = validate(root)
        self.assertTrue(any("local image target is missing" in error for error in errors))

    def test_accepts_resolved_local_link_targets_and_fragments(self) -> None:
        root = self.html_root()
        self.add_public_circuit_pages(root)
        (root / "guide.html").write_text(
            '<h2 id="details">Details</h2>', encoding="utf-8"
        )
        (root / "manual.html").write_text(
            '<a href="guide.html#details">Guide details</a>', encoding="utf-8"
        )
        self.assertEqual(validate(root), [])

    def test_rejects_missing_local_link_targets(self) -> None:
        root = self.html_root()
        self.add_public_circuit_pages(root)
        (root / "manual.html").write_text(
            '<a href="../guides/missing.md#details">Missing guide</a>',
            encoding="utf-8",
        )
        errors = validate(root)
        self.assertTrue(any("local link target is missing" in error for error in errors))

    def test_rejects_missing_local_link_fragments(self) -> None:
        root = self.html_root()
        self.add_public_circuit_pages(root)
        (root / "guide.html").write_text("<h2>Guide</h2>", encoding="utf-8")
        (root / "manual.html").write_text(
            '<a href="guide.html#missing">Missing section</a>', encoding="utf-8"
        )
        errors = validate(root)
        self.assertTrue(any("local link fragment is missing" in error for error in errors))

    def test_ignores_generator_owned_member_index_fragments(self) -> None:
        root = self.html_root()
        self.add_public_circuit_pages(root)
        (root / "functions.html").write_text(
            '<a href="functions_~.html#index_~">~</a>', encoding="utf-8"
        )
        (root / "functions_~.html").write_text(
            '<h3 id="index__7E">~</h3>', encoding="utf-8"
        )
        (root / "globals.html").write_text(
            '<a href="#index_e">E</a><ul><li>ENTRY</li></ul>',
            encoding="utf-8",
        )
        self.assertEqual(validate(root), [])

    def test_rejects_missing_member_fragment_linked_from_generated_index(self) -> None:
        root = self.html_root()
        self.add_public_circuit_pages(root)
        (root / "functions.html").write_text(
            '<a href="classqsvt__tools_1_1circuit_1_1Circuit.html#missing">'
            "member</a>",
            encoding="utf-8",
        )
        errors = validate(root)
        self.assertTrue(any("local link fragment is missing" in error for error in errors))

    def test_rejects_parser_shim_pages_search_entries_and_namespaces(self) -> None:
        root = self.html_root()
        self.add_public_circuit_pages(root)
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

    def test_rejects_private_circuit_detail_output(self) -> None:
        root = self.html_root()
        self.add_public_circuit_pages(root)
        (root / "namespaceqsvt__tools_1_1circuit_1_1detail.html").write_text(
            "detail", encoding="utf-8"
        )
        (
            root
            / "classqsvt__tools_1_1circuit_1_1detail_1_1FreezePlanner.html"
        ).write_text("FreezePlanner", encoding="utf-8")
        (
            root
            / "structqsvt__tools_1_1circuit_1_1detail_1_1ErasedGate.html"
        ).write_text("ErasedGate", encoding="utf-8")
        (
            root
            / "structqsvt__tools_1_1circuit_1_1detail_1_1SharedExpressionToken.html"
        ).write_text("SharedExpressionToken", encoding="utf-8")
        search = root / "search"
        search.mkdir()
        (search / "classes_0.js").write_text(
            "classqsvt__tools_1_1circuit_1_1detail_1_1FreezePlanner",
            encoding="utf-8",
        )
        (root / "navtreeindex0.js").write_text(
            "namespaceqsvt__tools_1_1circuit_1_1detail", encoding="utf-8"
        )
        errors = validate(root)
        self.assertTrue(
            any("private circuit detail artifact" in error for error in errors)
        )
        self.assertTrue(
            any("private circuit detail is searchable" in error for error in errors)
        )
        self.assertTrue(
            any("private circuit detail navigation" in error for error in errors)
        )


if __name__ == "__main__":
    unittest.main()
