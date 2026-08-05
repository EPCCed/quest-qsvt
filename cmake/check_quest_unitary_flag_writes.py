#!/usr/bin/env python3
"""Token-aware allowlist for every QuEST isApproxUnitary access.

The scanner examines every UTF-8 compiler fragment below the source root,
removes C++ translation-phase-two line splices, then ignores comments and all
ordinary/raw string and character literals. Every real identifier token must
then occur in one exact audited expression. This prevents a write from being
hidden behind a reference, pointer, helper, macro, mutation call, include,
index, compound assignment, or physical-line boundary while remaining
independent of compiler-specific AST tooling.
"""

from __future__ import annotations

import argparse
from dataclasses import dataclass
from pathlib import Path
import sys


FLAG = "isApproxUnitary"

CPP23_KEYWORDS = frozenset({
    "alignas", "alignof", "and", "and_eq", "asm", "atomic_cancel",
    "atomic_commit", "atomic_noexcept", "auto", "bitand", "bitor", "bool",
    "break", "case", "catch", "char", "char8_t", "char16_t", "char32_t",
    "class", "co_await", "co_return", "co_yield", "compl", "concept", "const",
    "consteval", "constexpr", "constinit", "const_cast", "continue", "decltype",
    "default", "delete", "do", "double", "dynamic_cast", "else", "enum",
    "explicit", "export", "extern", "false", "final", "float", "for", "friend",
    "goto", "if", "import", "inline", "int", "long", "module", "mutable",
    "namespace", "new", "noexcept", "not", "not_eq", "nullptr", "operator",
    "or", "or_eq", "override", "private", "protected", "public", "register",
    "reinterpret_cast", "requires", "return", "short", "signed", "sizeof",
    "static", "static_assert", "static_cast", "struct", "switch", "synchronized",
    "template", "this", "thread_local", "throw", "transaction_safe",
    "transaction_safe_dynamic", "true", "try", "typedef", "typeid", "typename",
    "union", "unsigned", "using", "virtual", "void", "volatile", "wchar_t",
    "while", "xor", "xor_eq",
})


@dataclass(frozen=True)
class Token:
    value: str
    line: int


def _remove_phase_two_line_splices(source: str) -> str:
    """Apply C++ translation phase 2 before recognizing comments/literals."""
    return (source.replace("\\\r\n", "")
                  .replace("\\\n", "")
                  .replace("\\\r", ""))


def _raw_literal_end(source: str, start: int) -> int | None:
    for prefix in ("u8R\"", "uR\"", "UR\"", "LR\"", "R\""):
        if not source.startswith(prefix, start):
            continue
        delimiter_start = start + len(prefix)
        opening = source.find("(", delimiter_start, delimiter_start + 17)
        if opening < 0:
            return None
        delimiter = source[delimiter_start:opening]
        closing = source.find(")" + delimiter + '"', opening + 1)
        return len(source) if closing < 0 else closing + len(delimiter) + 2
    return None


def _quoted_literal_end(source: str, start: int) -> int | None:
    prefixes = (
        "u8\"", "u\"", "U\"", "L\"", "\"",
        "u8'", "u'", "U'", "L'", "'",
    )
    for prefix in prefixes:
        if not source.startswith(prefix, start):
            continue
        quote = prefix[-1]
        index = start + len(prefix)
        while index < len(source):
            if source[index] == "\\":
                index += 2
                continue
            if source[index] == quote:
                return index + 1
            index += 1
        return len(source)
    return None


def cpp_tokens(source: str) -> list[Token]:
    source = _remove_phase_two_line_splices(source)
    tokens: list[Token] = []
    index = 0
    line = 1
    multi = ("%:%:", "%:", "->*", "<<=", ">>=", "<=>", "::", "->", "==", "!=",
             "<=", ">=", "++", "--", "+=", "-=", "*=", "/=", "%=",
             "&=", "|=", "^=", "&&", "||", "<<", ">>", "##", ".*")
    while index < len(source):
        char = source[index]
        if char.isspace():
            if char == "\n":
                line += 1
            index += 1
            continue
        if source.startswith("//", index):
            end = source.find("\n", index + 2)
            if end < 0:
                break
            index = end
            continue
        if source.startswith("/*", index):
            end = source.find("*/", index + 2)
            end = len(source) if end < 0 else end + 2
            line += source.count("\n", index, end)
            index = end
            continue
        literal_end = _raw_literal_end(source, index)
        if literal_end is None:
            literal_end = _quoted_literal_end(source, index)
        if literal_end is not None:
            line += source.count("\n", index, literal_end)
            index = literal_end
            continue
        if char.isalpha() or char == "_":
            end = index + 1
            while end < len(source) and (source[end].isalnum() or
                                         source[end] == "_"):
                end += 1
            tokens.append(Token(source[index:end], line))
            index = end
            continue
        if char.isdigit():
            end = index + 1
            while end < len(source) and (source[end].isalnum() or
                                         source[end] in "._'"):
                end += 1
            tokens.append(Token(source[index:end], line))
            index = end
            continue
        operator = next((value for value in multi
                         if source.startswith(value, index)), None)
        if operator is not None:
            tokens.append(Token(operator, line))
            index += len(operator)
            continue
        tokens.append(Token(char, line))
        index += 1
    return tokens


@dataclass(frozen=True)
class AllowedPattern:
    name: str
    values: tuple[str, ...]


ALLOWLIST: dict[str, tuple[AllowedPattern, ...]] = {
    "src/backend/quest/native_api.cpp": (
        AllowedPattern("capture", ("return", "UnitaryFlagIdentity", "{",
                                   "matrix", ".", FLAG, "}", ";")),
        AllowedPattern("invalidate-null-assert", ("assert", "(", "matrix", ".",
                                                  FLAG, "!=", "nullptr", ")", ";")),
        AllowedPattern("invalidate", ("*", "matrix", ".", FLAG,
                                      "=", "-", "1", ";")),
    ),
    "src/backend/quest/unitary_certificate.cpp": (
        AllowedPattern("mark-null-assert", ("assert", "(", "matrix", ".",
                                            FLAG, "!=", "nullptr", ")", ";")),
        AllowedPattern("certify", ("*", "matrix", ".", FLAG,
                                   "=", "1", ";")),
        AllowedPattern("validate-null", ("matrix", ".", "matrix_", "->",
                                         FLAG, "==", "nullptr")),
        AllowedPattern("read-state", ("auto", "const", "flag_state", "=", "*",
                                      "matrix", ".", "matrix_", "->", FLAG, ";")),
    ),
}

ALLOWLIST_IDENTIFIERS = frozenset(
    value
    for patterns in ALLOWLIST.values()
    for pattern in patterns
    for value in pattern.values
    if value.isidentifier()
)
PROTECTED_MACRO_NAMES = CPP23_KEYWORDS | ALLOWLIST_IDENTIFIERS


def _matches(tokens: list[Token], flag_index: int,
             values: tuple[str, ...]) -> bool:
    flag_offset = values.index(FLAG)
    start = flag_index - flag_offset
    if start < 0 or start + len(values) > len(tokens):
        return False
    return tuple(token.value for token in tokens[start:start + len(values)]) == values


def _protected_macro_errors(relative: str, tokens: list[Token]) -> list[str]:
    errors: list[str] = []
    for index, marker in enumerate(tokens):
        if marker.value not in {"#", "%:"}:
            continue
        if index > 0 and tokens[index - 1].line == marker.line:
            continue
        if index + 2 >= len(tokens):
            continue
        directive, name = tokens[index + 1:index + 3]
        if directive.line != marker.line or name.line != marker.line:
            continue
        if directive.value not in {"define", "undef"}:
            continue
        if name.value in PROTECTED_MACRO_NAMES:
            errors.append(
                f"{relative}:{marker.line}: #{directive.value} of protected "
                f"identifier {name.value} is forbidden"
            )
    return errors


def audit_file(source_root: Path, path: Path) -> list[str]:
    relative = path.relative_to(source_root).as_posix()
    try:
        source = path.read_bytes().decode("utf-8")
    except UnicodeDecodeError as error:
        return [f"{relative}: audited source is not UTF-8: {error}"]
    tokens = cpp_tokens(source)
    errors: list[str] = []
    errors.extend(_protected_macro_errors(relative, tokens))
    if any(token.value in {"##", "%:%:"} for token in tokens):
        errors.append(f"{relative}: token-pasting macros are forbidden in the "
                      "unitary-flag audited source tree")
    patterns = ALLOWLIST.get(relative, ())
    counts = {pattern.name: 0 for pattern in patterns}
    for index, token in enumerate(tokens):
        if token.value != FLAG:
            continue
        matches = [pattern for pattern in patterns
                   if _matches(tokens, index, pattern.values)]
        if len(matches) != 1:
            errors.append(f"{relative}:{token.line}: non-allowlisted {FLAG} access")
            continue
        counts[matches[0].name] += 1
    for pattern in patterns:
        if counts[pattern.name] != 1:
            errors.append(f"{relative}: expected exactly one {pattern.name} "
                          f"access, found {counts[pattern.name]}")
    return errors


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--source-root", required=True, type=Path)
    arguments = parser.parse_args()
    source_root = arguments.source_root.resolve()
    files = sorted(path for path in source_root.rglob("*") if path.is_file())
    errors: list[str] = []
    for path in files:
        errors.extend(audit_file(source_root, path))
    for relative in ALLOWLIST:
        if not (source_root / relative).is_file():
            errors.append(f"missing audited source: {relative}")
    if errors:
        print("\n".join(errors), file=sys.stderr)
        return 1
    print("Verified token-aware QuEST unitary-flag access: "
          "invalidate=-1, certify=1")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
