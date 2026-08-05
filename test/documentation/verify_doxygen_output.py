#!/usr/bin/env python3
"""Reject parser-only declarations that leak into rendered Doxygen output."""

from __future__ import annotations

import argparse
import pathlib
import sys


SHIM_FILE_TOKEN = "external__template__stubs"
SHIM_SEARCH_TOKENS = (
    "external_template_stubs",
    "namespaceautodiff",
    "namespaceglz",
    "arithmetictraits",
    "glz::enumerate",
)
SHIM_NAMESPACE_PAGES = ("namespaceautodiff", "namespaceglz")


def validate(html_root: pathlib.Path) -> list[str]:
    """Return rendered-output contract violations below *html_root*."""
    errors: list[str] = []
    if not html_root.is_dir():
        return [f"Doxygen HTML directory is missing: {html_root}"]

    for artifact in html_root.rglob("*"):
        if SHIM_FILE_TOKEN in artifact.name:
            errors.append(f"parser shim artifact is generated: {artifact.relative_to(html_root)}")
    for namespace in SHIM_NAMESPACE_PAGES:
        for artifact in html_root.glob(f"{namespace}*.html"):
            errors.append(f"parser shim namespace page is generated: {artifact.relative_to(html_root)}")

    search = html_root / "search"
    if search.is_dir():
        for artifact in search.rglob("*"):
            if not artifact.is_file():
                continue
            contents = artifact.read_text(encoding="utf-8", errors="replace").lower()
            if any(token in contents for token in SHIM_SEARCH_TOKENS):
                errors.append(f"parser shim is searchable: {artifact.relative_to(html_root)}")

    for navigation_file in (
        *html_root.glob("navtreeindex*.js"),
        *html_root.glob("namespaces*.js"),
        *html_root.glob("namespaces*.html"),
        html_root / "doxygen_crawl.html",
    ):
        if not navigation_file.is_file():
            continue
        contents = navigation_file.read_text(encoding="utf-8", errors="replace").lower()
        if any(token in contents for token in SHIM_SEARCH_TOKENS):
            errors.append(
                "parser shim navigation content is generated: "
                f"{navigation_file.relative_to(html_root)}"
            )
    return errors


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--html", required=True, type=pathlib.Path, help="generated Doxygen HTML directory")
    arguments = parser.parse_args()
    errors = validate(arguments.html)
    for error in errors:
        print(f"documentation.doxygen: {error}", file=sys.stderr)
    return 1 if errors else 0


if __name__ == "__main__":
    raise SystemExit(main())
