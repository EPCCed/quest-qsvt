"""Unit tests for deterministic Graphviz figure rendering."""

from __future__ import annotations

import pathlib
import sys
import unittest
from unittest import mock


sys.path.insert(0, str(pathlib.Path(__file__).parents[2] / "docs" / "figures"))

from render import graphviz_version_is_pinned


class GraphvizPinTests(unittest.TestCase):
    def test_accepts_the_pinned_graphviz_version(self) -> None:
        completed = mock.Mock(stdout="", stderr="dot - graphviz version 14.1.4 (20260201.1200)\n")
        with mock.patch("render.subprocess.run", return_value=completed):
            self.assertTrue(graphviz_version_is_pinned("/usr/bin/dot"))

    def test_rejects_an_unpinned_graphviz_version(self) -> None:
        completed = mock.Mock(stdout="", stderr="dot - graphviz version 13.0.0 (20250101.1200)\n")
        with mock.patch("render.subprocess.run", return_value=completed):
            self.assertFalse(graphviz_version_is_pinned("/usr/bin/dot"))


if __name__ == "__main__":
    unittest.main()
