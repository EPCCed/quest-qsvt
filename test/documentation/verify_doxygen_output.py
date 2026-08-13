#!/usr/bin/env python3
"""Reject parser-only declarations that leak into rendered Doxygen output."""

from __future__ import annotations

import argparse
from html.parser import HTMLParser
import pathlib
import sys
from urllib.parse import unquote, urlsplit


SHIM_FILE_TOKEN = "external__template__stubs"
SHIM_SEARCH_TOKENS = (
    "external_template_stubs",
    "namespaceautodiff",
    "namespaceglz",
    "arithmetictraits",
    "glz::enumerate",
)
SHIM_NAMESPACE_PAGES = ("namespaceautodiff", "namespaceglz")
CIRCUIT_DETAIL_TOKEN = "qsvt__tools_1_1circuit_1_1detail"
PUBLIC_CIRCUIT_PAGE_ALTERNATIVES = (
    ("namespaceqsvt__tools_1_1circuit.html",),
    (
        "classqsvt__tools_1_1circuit_1_1Circuit.html",
        "classqsvt__tools_1_1circuit_1_1_circuit.html",
    ),
)


class LocalReferenceParser(HTMLParser):
    """Collect local-reference candidates from one generated HTML document."""

    def __init__(self) -> None:
        super().__init__(convert_charrefs=True)
        self.sources: list[str] = []
        self.links: list[str] = []

    def handle_starttag(
        self, tag: str, attributes: list[tuple[str, str | None]]
    ) -> None:
        for name, value in attributes:
            if tag == "img" and name == "src" and value:
                self.sources.append(value)
            if tag in {"a", "area"} and name == "href" and value:
                self.links.append(value)


class AnchorParser(HTMLParser):
    """Collect HTML identifiers which may be local-link fragment targets."""

    def __init__(self) -> None:
        super().__init__(convert_charrefs=True)
        self.identifiers: set[str] = set()

    def handle_starttag(
        self, tag: str, attributes: list[tuple[str, str | None]]
    ) -> None:
        for name, value in attributes:
            if value and (name == "id" or (tag == "a" and name == "name")):
                self.identifiers.add(value)


def local_image_target(
    html_root: pathlib.Path, page: pathlib.Path, source: str
) -> pathlib.Path | None:
    """Resolve a local image URL as it will be served from the HTML tree."""
    parsed = urlsplit(source)
    if parsed.scheme or parsed.netloc or not parsed.path:
        return None
    path = unquote(parsed.path)
    if path.startswith("/"):
        return html_root / path.lstrip("/")
    return page.parent / path


def local_link_target(
    html_root: pathlib.Path, page: pathlib.Path, link: str
) -> tuple[pathlib.Path, str] | None:
    """Resolve a local link and retain its decoded fragment, if any."""
    parsed = urlsplit(link)
    if parsed.scheme or parsed.netloc:
        return None
    path = unquote(parsed.path)
    if not path:
        target = page
    elif path.startswith("/"):
        target = html_root / path.lstrip("/")
    else:
        target = page.parent / path
    return target, unquote(parsed.fragment)


def generator_owned_index_page(page: pathlib.Path) -> bool:
    """Identify member indexes whose alphabet fragments are owned by Doxygen."""
    stem = page.stem
    return (
        stem == "functions"
        or stem.startswith("functions_")
        or stem == "globals"
        or stem.startswith("globals_")
    )


def generator_owned_index_link(
    page: pathlib.Path, target: pathlib.Path, fragment: str
) -> bool:
    """Identify Doxygen's cross-links between generated alphabet indexes."""
    return (
        fragment.startswith("index_")
        and generator_owned_index_page(page)
        and generator_owned_index_page(target)
    )


def validate(html_root: pathlib.Path) -> list[str]:
    """Return rendered-output contract violations below *html_root*."""
    errors: list[str] = []
    if not html_root.is_dir():
        return [f"Doxygen HTML directory is missing: {html_root}"]

    for alternatives in PUBLIC_CIRCUIT_PAGE_ALTERNATIVES:
        if not any((html_root / page).is_file() for page in alternatives):
            errors.append(
                "public circuit API page is missing: " + " or ".join(alternatives)
            )

    for artifact in html_root.rglob("*"):
        if SHIM_FILE_TOKEN in artifact.name:
            errors.append(f"parser shim artifact is generated: {artifact.relative_to(html_root)}")
        if CIRCUIT_DETAIL_TOKEN in artifact.name:
            errors.append(
                "private circuit detail artifact is generated: "
                f"{artifact.relative_to(html_root)}"
            )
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
            if CIRCUIT_DETAIL_TOKEN in contents:
                errors.append(
                    "private circuit detail is searchable: "
                    f"{artifact.relative_to(html_root)}"
                )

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
        if CIRCUIT_DETAIL_TOKEN in contents:
            errors.append(
                "private circuit detail navigation content is generated: "
                f"{navigation_file.relative_to(html_root)}"
            )

    anchor_cache: dict[pathlib.Path, set[str]] = {}
    for page in html_root.rglob("*.html"):
        parser = LocalReferenceParser()
        parser.feed(page.read_text(encoding="utf-8", errors="replace"))
        for source in parser.sources:
            target = local_image_target(html_root, page, source)
            if target is not None and not target.is_file():
                errors.append(
                    "local image target is missing: "
                    f"{page.relative_to(html_root)} -> {source}"
                )
        for link in parser.links:
            resolved = local_link_target(html_root, page, link)
            if resolved is None:
                continue
            target, fragment = resolved
            if not target.is_file():
                errors.append(
                    "local link target is missing: "
                    f"{page.relative_to(html_root)} -> {link}"
                )
                continue
            if (
                not fragment
                or target.suffix.lower() != ".html"
                or generator_owned_index_link(page, target, fragment)
            ):
                continue
            if target not in anchor_cache:
                anchors = AnchorParser()
                anchors.feed(target.read_text(encoding="utf-8", errors="replace"))
                anchor_cache[target] = anchors.identifiers
            if fragment not in anchor_cache[target]:
                errors.append(
                    "local link fragment is missing: "
                    f"{page.relative_to(html_root)} -> {link}"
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
