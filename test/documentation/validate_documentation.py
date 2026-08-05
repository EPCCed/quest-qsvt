#!/usr/bin/env python3
"""Check the repository's active Markdown documentation contract.

The checker uses only the Python standard library. It can validate a small
fixture root, so its behaviour remains covered without a configured CMake tree.
"""

from __future__ import annotations

import argparse
import pathlib
import re
import sys
from collections.abc import Iterable
from urllib.parse import unquote


ARCHIVE_DIRECTORIES = ("history", "plans", "superpowers")
FORBIDDEN_TERMS = ("TODO", "TBD", "FIXME")
LINK_PATTERN = re.compile(r"!?\[[^\]]*\]\(([^)]+)\)")
HEADING_PATTERN = re.compile(r"^#{1,6}\s+(.+?)\s*#*\s*$", re.MULTILINE)
HTML_ANCHOR_PATTERN = re.compile(r"<a\s+(?:name|id)=[\"']([^\"']+)[\"']", re.IGNORECASE)
EXAMPLE_PATTERN = re.compile(r"<!--\s*documentation-example:\s*([^\s]+)\s*-->")
TARGET_PATTERN = re.compile(r"<!--\s*documentation-target:\s*([^\s]+)\s*-->")
EXECUTABLE_PATTERN = re.compile(r"<!--\s*documentation-executable:\s*([^\s]+)\s*-->")


def _is_archive(path: pathlib.PurePath) -> bool:
    return any(part in ARCHIVE_DIRECTORIES for part in path.parts)


def _active_markdown(root: pathlib.Path) -> list[pathlib.Path]:
    docs = root / "docs"
    if not docs.exists():
        return []
    return sorted(path for path in docs.rglob("*.md") if not _is_archive(path.relative_to(docs)))


def _slug(value: str) -> str:
    value = re.sub(r"`([^`]*)`", r"\1", value).strip().lower()
    value = re.sub(r"[^\w\s-]", "", value, flags=re.UNICODE)
    return re.sub(r"[\s-]+", "-", value).strip("-")


def _anchors(markdown: str) -> set[str]:
    anchors = {_slug(match.group(1)) for match in HEADING_PATTERN.finditer(markdown)}
    anchors.update(match.group(1) for match in HTML_ANCHOR_PATTERN.finditer(markdown))
    return anchors


def _link_destination(value: str) -> tuple[str, str | None]:
    destination = value.strip()
    if destination.startswith("<") and ">" in destination:
        destination = destination[1 : destination.index(">")]
    else:
        destination = destination.split(maxsplit=1)[0]
    path, separator, fragment = unquote(destination).partition("#")
    return path.split("?", maxsplit=1)[0], fragment if separator else None


def _is_external(destination: str) -> bool:
    return destination.startswith(("http://", "https://", "mailto:", "tel:", "data:")) or "://" in destination


def _source_is_compiled(root: pathlib.Path, example: pathlib.Path) -> bool:
    normalized = example.as_posix()
    for cmake_file in root.rglob("CMakeLists.txt"):
        if ".git" in cmake_file.parts or "out" in cmake_file.parts:
            continue
        if normalized in cmake_file.read_text(encoding="utf-8"):
            return True
    return False


def _report(errors: Iterable[str]) -> int:
    errors = list(errors)
    for error in errors:
        print(f"documentation.contract: {error}", file=sys.stderr)
    return 1 if errors else 0


def validate(
    root: pathlib.Path,
    *,
    required_targets: set[str] | None = None,
    required_executables: set[str] | None = None,
) -> int:
    """Validate active docs beneath *root*, returning a process-style status."""
    root = root.resolve()
    docs = root / "docs"
    index = docs / "index.md"
    errors: list[str] = []
    active = _active_markdown(root)
    contents = {path: path.read_text(encoding="utf-8") for path in active}
    if not index.exists():
        errors.append("docs/index.md is required as the active documentation entry point")
        return _report(errors)

    reachable: set[pathlib.Path] = set()
    pending = [index]
    documented_targets: set[str] = set()
    documented_executables: set[str] = set()

    while pending:
        document = pending.pop()
        if document in reachable or document not in contents:
            continue
        reachable.add(document)
        text = contents[document]
        documented_targets.update(TARGET_PATTERN.findall(text))
        documented_executables.update(EXECUTABLE_PATTERN.findall(text))

        for term in FORBIDDEN_TERMS:
            if re.search(rf"\b{re.escape(term)}\b", text):
                errors.append(f"{document.relative_to(root)} contains forbidden term {term}")

        for marker in EXAMPLE_PATTERN.findall(text):
            example = (root / marker).resolve()
            try:
                example.relative_to(root)
            except ValueError:
                errors.append(f"{document.relative_to(root)} names an example outside the repository: {marker}")
                continue
            if not example.is_file():
                errors.append(f"{document.relative_to(root)} names missing compiled example: {marker}")
            elif not _source_is_compiled(root, example.relative_to(root)):
                errors.append(f"{document.relative_to(root)} names example not compiled by CMake: {marker}")

        for raw_link in LINK_PATTERN.findall(text):
            destination, fragment = _link_destination(raw_link)
            if not destination and not fragment or _is_external(destination):
                continue
            linked = document if not destination else (document.parent / destination).resolve()
            try:
                relative = linked.relative_to(root)
            except ValueError:
                errors.append(f"{document.relative_to(root)} links outside the repository: {raw_link}")
                continue
            if _is_archive(relative):
                errors.append(f"{document.relative_to(root)} links archive content: {relative}")
                continue
            if not linked.is_file():
                errors.append(f"{document.relative_to(root)} has missing local file link: {raw_link}")
                continue
            if fragment and linked.suffix.lower() == ".md":
                linked_text = linked.read_text(encoding="utf-8")
                if _slug(fragment) not in _anchors(linked_text):
                    errors.append(f"{document.relative_to(root)} has missing anchor: {raw_link}")
            if linked.suffix.lower() == ".md" and linked in contents:
                pending.append(linked)

    for document in active:
        if document not in reachable:
            errors.append(f"active document is unreachable from docs/index.md: {document.relative_to(root)}")

    figures = docs / "figures"
    if figures.exists():
        for source in sorted(path for extension in ("*.mmd", "*.dot") for path in figures.rglob(extension)):
            if not source.with_suffix(".svg").is_file():
                errors.append(f"figure source lacks rendered SVG: {source.relative_to(root)}")
        for svg in sorted(figures.rglob("*.svg")):
            if not svg.with_suffix(".mmd").is_file() and not svg.with_suffix(".dot").is_file():
                errors.append(f"rendered SVG lacks .mmd or .dot source: {svg.relative_to(root)}")

    for target in sorted((required_targets or set()) - documented_targets):
        errors.append(f"documented target inventory omits: {target}")
    for executable in sorted((required_executables or set()) - documented_executables):
        errors.append(f"documented executable inventory omits: {executable}")
    return _report(errors)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=pathlib.Path, default=pathlib.Path.cwd())
    parser.add_argument("--target", action="append", default=[], help="required documented library target")
    parser.add_argument("--executable", action="append", default=[], help="required documented executable")
    arguments = parser.parse_args()
    return validate(
        arguments.root,
        required_targets=set(arguments.target),
        required_executables=set(arguments.executable),
    )


if __name__ == "__main__":
    raise SystemExit(main())
