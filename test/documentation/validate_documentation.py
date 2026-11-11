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


ARCHIVE_DIRECTORIES = ("history", "plan", "plans", "superpowers")
IGNORED_TOOL_DIRECTORIES = ("node_modules", "__pycache__")
FORBIDDEN_TERMS = ("TODO", "TBD", "FIXME")
LINK_PATTERN = re.compile(r"!?\[[^\]]*\]\(([^)]+)\)")
REFERENCE_LINK_PATTERN = re.compile(r"!?\[([^\]]+)\]\[([^\]]*)\]")
SHORTCUT_REFERENCE_PATTERN = re.compile(r"\[([^\]\n]+)\](?![\[(\:])")
FENCED_CODE_PATTERN = re.compile(r"^```.*?^```[ \t]*$", re.MULTILINE | re.DOTALL)
REFERENCE_DEFINITION_PATTERN = re.compile(
    r"^[ \t]{0,3}\[([^\]]+)\]:\s*(?:<([^>]+)>|(\S+))(?:\s+.*)?$", re.MULTILINE
)
HTML_IMAGE_PATTERN = re.compile(r"<img\b[^>]*\bsrc=[\"']([^\"']+)[\"'][^>]*>", re.IGNORECASE)
HEADING_PATTERN = re.compile(r"^#{1,6}\s+(.+?)\s*#*\s*$", re.MULTILINE)
EXPLICIT_HEADING_ID_PATTERN = re.compile(r"\s*\{#([A-Za-z][\w:.-]*)\}\s*$")
HTML_ANCHOR_PATTERN = re.compile(r"<a\s+(?:name|id)=[\"']([^\"']+)[\"']", re.IGNORECASE)
EXAMPLE_PATTERN = re.compile(r"<!--\s*documentation-example:\s*([^\s]+)\s*-->")
TARGET_PATTERN = re.compile(r"<!--\s*documentation-target:\s*([^\s]+)\s*-->")
BUILD_TARGET_PATTERN = re.compile(r"<!--\s*documentation-build-target:\s*([^\s]+)\s*-->")
EXECUTABLE_PATTERN = re.compile(r"<!--\s*documentation-executable:\s*([^\s]+)\s*-->")
NLFT_PERFORMANCE_REPORT_CONTRACT = {
    "environment and exact commands": (
        "The dated report must record the execution environment and exact commands"
    ),
    "statistics and scaling": (
        "medians and normalized MAD, paired target/reference ratios with 95% "
        "bootstrap intervals, and HPX speedup, scaling efficiency, and crossover"
    ),
    "correctness comparisons": "all correctness comparisons",
    "historical reference limitations": "the limitations of the historical reference",
    "flagged-result disposition": (
        "an evidence-backed explanation or an explicit unresolved disposition for "
        "every `slowdown_flag`, every algorithmic-route "
        "(`execution_route.phases`) change, and every status, error-stage, or exact "
        "correctness-metric change"
    ),
    "unresolved-item follow-up": (
        "An unresolved item must name the missing evidence or follow-up needed; "
        "it must not be omitted or silently waived"
    ),
}


def _is_archive(path: pathlib.PurePath) -> bool:
    return any(part in ARCHIVE_DIRECTORIES for part in path.parts)


def _is_tool_artifact(path: pathlib.PurePath) -> bool:
    return any(part in IGNORED_TOOL_DIRECTORIES for part in path.parts)


def _active_markdown(root: pathlib.Path) -> list[pathlib.Path]:
    docs = root / "docs"
    if not docs.exists():
        return []
    return sorted(
        path
        for path in docs.rglob("*.md")
        if not _is_archive(path.relative_to(docs))
        and not _is_tool_artifact(path.relative_to(docs))
        and not path.is_relative_to(docs / "agents")
    )


def _slug(value: str) -> str:
    value = re.sub(r"`([^`]*)`", r"\1", value).strip().lower()
    value = re.sub(r"[^\w\s-]", "", value, flags=re.UNICODE)
    return re.sub(r"[\s-]+", "-", value).strip("-")


def _anchors(markdown: str) -> set[str]:
    anchors: set[str] = set()
    for match in HEADING_PATTERN.finditer(markdown):
        heading = match.group(1)
        explicit_id = EXPLICIT_HEADING_ID_PATTERN.search(heading)
        if explicit_id:
            anchors.add(explicit_id.group(1))
            heading = heading[: explicit_id.start()]
        anchors.add(_slug(heading))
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


def _source_is_compiled(example: pathlib.Path, compiled_examples: set[str] | None) -> bool:
    """Return whether CMake reported *example* as an enabled target source.

    ``None`` represents an unconfigured standalone invocation, where target
    source membership is deliberately outside the validator's authority. An
    empty set is the authoritative configured answer that no examples exist.
    """
    return compiled_examples is None or example.as_posix() in compiled_examples


def _reference_key(value: str) -> str:
    return " ".join(value.lower().split())


def _reference_definitions(markdown: str) -> dict[str, str]:
    return {
        _reference_key(match.group(1)): match.group(2) or match.group(3)
        for match in REFERENCE_DEFINITION_PATTERN.finditer(markdown)
    }


def _example_block(markdown: str, marker: str) -> bytes | None:
    expression = re.compile(
        re.escape(f"<!-- documentation-example: {marker} -->")
        + r"\s*```(?:cpp|c\+\+|C\+\+)?\s*\n(.*?)\n```",
        re.DOTALL,
    )
    match = expression.search(markdown)
    return None if match is None else (match.group(1) + "\n").encode()


def _report(errors: Iterable[str]) -> int:
    errors = list(errors)
    for error in errors:
        print(f"documentation.contract: {error}", file=sys.stderr)
    return 1 if errors else 0


def validate(
    root: pathlib.Path,
    *,
    required_targets: set[str] | None = None,
    build_targets: set[str] | None = None,
    required_executables: set[str] | None = None,
    compiled_examples: set[str] | None = None,
    optional_targets: set[str] | None = None,
    optional_build_targets: set[str] | None = None,
    optional_executables: set[str] | None = None,
    optional_compiled_examples: set[str] | None = None,
) -> int:
    """Validate active docs beneath *root*, returning a process-style status."""
    root = root.resolve()
    docs = root / "docs"
    index = docs / "index.md"
    errors: list[str] = []
    active = _active_markdown(root)
    contents = {path: path.read_text(encoding="utf-8") for path in active}
    benchmark_runbook = docs / "reference" / "testing_oracles_and_benchmarks.md"
    if benchmark_runbook in contents:
        normalized_runbook = " ".join(contents[benchmark_runbook].split())
        for requirement, text in NLFT_PERFORMANCE_REPORT_CONTRACT.items():
            if text not in normalized_runbook:
                errors.append(
                    "dated NLFT performance report contract omits: "
                    f"{requirement}"
                )
    accepted_compiled_examples = (
        None
        if compiled_examples is None
        else compiled_examples | (optional_compiled_examples or set())
    )
    if not index.exists():
        errors.append("docs/index.md is required as the active documentation entry point")
        return _report(errors)

    reachable: set[pathlib.Path] = set()
    pending = [index]
    documented_targets: set[str] = set()
    documented_build_targets: set[str] = set()
    documented_executables: set[str] = set()

    while pending:
        document = pending.pop()
        if document in reachable or document not in contents:
            continue
        reachable.add(document)
        text = contents[document]
        documented_targets.update(TARGET_PATTERN.findall(text))
        documented_build_targets.update(BUILD_TARGET_PATTERN.findall(text))
        documented_executables.update(EXECUTABLE_PATTERN.findall(text))

        for term in FORBIDDEN_TERMS:
            if re.search(rf"\b{re.escape(term)}\b", text):
                errors.append(f"{document.relative_to(root)} contains forbidden term {term}")

        for marker in EXAMPLE_PATTERN.findall(text):
            example = (root / marker).resolve()
            documented_bytes = _example_block(text, marker)
            if documented_bytes is None:
                errors.append(f"{document.relative_to(root)} marker lacks an associated C++ fenced block: {marker}")
            try:
                example.relative_to(root)
            except ValueError:
                errors.append(f"{document.relative_to(root)} names an example outside the repository: {marker}")
                continue
            if not example.is_file():
                errors.append(f"{document.relative_to(root)} names missing compiled example: {marker}")
            elif not _source_is_compiled(example.relative_to(root), accepted_compiled_examples):
                errors.append(f"{document.relative_to(root)} names example not compiled by CMake: {marker}")
            elif not marker.startswith("docs/examples/") or example.suffix != ".cpp":
                errors.append(f"{document.relative_to(root)} example marker must name docs/examples/*.cpp: {marker}")
            elif documented_bytes is not None and example.read_bytes() != documented_bytes:
                errors.append(f"{document.relative_to(root)} fenced example does not match source bytes: {marker}")

        link_text = FENCED_CODE_PATTERN.sub("", text)
        links = list(LINK_PATTERN.findall(link_text))
        references = _reference_definitions(link_text)
        reference_links = list(REFERENCE_LINK_PATTERN.finditer(link_text))
        for reference_link in reference_links:
            label, reference = reference_link.groups()
            destination = references.get(_reference_key(reference or label))
            if destination is None:
                errors.append(f"{document.relative_to(root)} has missing reference link definition: [{reference or label}]")
            else:
                links.append(destination)
        for shortcut in SHORTCUT_REFERENCE_PATTERN.finditer(link_text):
            if any(reference.start() <= shortcut.start() < reference.end() for reference in reference_links):
                continue
            destination = references.get(_reference_key(shortcut.group(1)))
            if destination is not None:
                links.append(destination)
        links.extend(HTML_IMAGE_PATTERN.findall(link_text))
        for raw_link in links:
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
        for source in sorted(
            path
            for extension in ("*.mmd", "*.dot")
            for path in figures.rglob(extension)
            if not _is_tool_artifact(path.relative_to(figures))
        ):
            if not source.with_suffix(".svg").is_file():
                errors.append(f"figure source lacks rendered SVG: {source.relative_to(root)}")
        for svg in sorted(
            path
            for path in figures.rglob("*.svg")
            if not _is_tool_artifact(path.relative_to(figures))
        ):
            if not svg.with_suffix(".mmd").is_file() and not svg.with_suffix(".dot").is_file():
                errors.append(f"rendered SVG lacks .mmd or .dot source: {svg.relative_to(root)}")

    required_targets = required_targets or set()
    build_targets = build_targets or set()
    required_executables = required_executables or set()
    optional_targets = optional_targets or set()
    optional_build_targets = optional_build_targets or set()
    optional_executables = optional_executables or set()
    if required_targets or build_targets or required_executables:
        for target in sorted(required_targets - documented_targets):
            errors.append(f"documented target inventory omits: {target}")
        for target in sorted(documented_targets - required_targets - optional_targets):
            errors.append(f"unknown documented target: {target}")
        for target in sorted(build_targets - documented_build_targets):
            errors.append(f"documented build-target inventory omits: {target}")
        for target in sorted(
            documented_build_targets - build_targets - optional_build_targets
        ):
            errors.append(f"unknown documented build target: {target}")
        for executable in sorted(required_executables - documented_executables):
            errors.append(f"documented executable inventory omits: {executable}")
        for executable in sorted(
            documented_executables - required_executables - optional_executables
        ):
            errors.append(f"unknown documented executable: {executable}")
    return _report(errors)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=pathlib.Path, default=pathlib.Path.cwd())
    parser.add_argument("--target", action="append", default=[], help="required documented library target")
    parser.add_argument("--build-target", action="append", default=[], help="required documented build-tree target")
    parser.add_argument("--executable", action="append", default=[], help="required documented executable")
    parser.add_argument(
        "--compiled-examples-configured",
        action="store_true",
        help="treat --compiled-example values as CMake's authoritative enabled-source list",
    )
    parser.add_argument("--compiled-example", action="append", default=[], help="enabled CMake example source")
    parser.add_argument(
        "--optional-target",
        action="append",
        default=[],
        help="documented target available only in another supported configuration",
    )
    parser.add_argument(
        "--optional-build-target",
        action="append",
        default=[],
        help="documented build target available only in another supported configuration",
    )
    parser.add_argument(
        "--optional-executable",
        action="append",
        default=[],
        help="documented executable available only in another supported configuration",
    )
    parser.add_argument(
        "--optional-compiled-example",
        action="append",
        default=[],
        help="documented example compiled only in another supported configuration",
    )
    arguments = parser.parse_args()
    if not (
        arguments.target
        or arguments.build_target
        or arguments.executable
        or arguments.compiled_examples_configured
    ):
        print(
            "documentation.contract: inventory and compiled-example validation skipped; "
            "CTest supplies authoritative CMake lists",
            file=sys.stderr,
        )
    return validate(
        arguments.root,
        required_targets=set(arguments.target),
        build_targets=set(arguments.build_target),
        required_executables=set(arguments.executable),
        compiled_examples=set(arguments.compiled_example) if arguments.compiled_examples_configured else None,
        optional_targets=set(arguments.optional_target),
        optional_build_targets=set(arguments.optional_build_target),
        optional_executables=set(arguments.optional_executable),
        optional_compiled_examples=set(arguments.optional_compiled_example),
    )


if __name__ == "__main__":
    raise SystemExit(main())
