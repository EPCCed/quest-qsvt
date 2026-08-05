# Documentation development

The active manual starts at [`docs/index.md`](../index.md). It describes the
current implementation and its supported interfaces. Historical audits, plans,
and superseded design records are reference material only: keep them under an
archive directory and never link to them from active manual navigation.

## Local checks

The `documentation.contract` CTest checks the active Markdown graph, local
links and anchors, rendered-figure pairing, examples, archive boundaries,
forbidden placeholders, and documented target and executable inventory. The
same check is available without CTest:

```bash
python test/documentation/validate_documentation.py --root .
cmake --build out/build/unix-clang-docs --target documentation_checks
ctest --preset=test-unix-clang-docs -R documentation.contract
```

Use `<!-- documentation-example: relative/path.cpp -->` next to a snippet that
is compiled by CMake. Active pages identify each supported library target with
`<!-- documentation-target: quest_qsvt::name -->` and each executable with
`<!-- documentation-executable: name -->`; the markers make inventory coverage
machine-checkable without changing rendered prose.

## Figures

Figure sources live in `docs/figures`. Every `.mmd` or `.dot` file has a
committed SVG with the same basename. Normal CMake documentation builds use the
committed SVG files and do not require Node.

To update or verify Mermaid figures, install the pinned local tool once:

```bash
cd docs/figures
npm ci
python render.py --write
python render.py --check
```

`@mermaid-js/mermaid-cli` is pinned in `package-lock.json`; Graphviz `dot`
renders `.dot` files. `--check` renders only to a temporary directory and
leaves the worktree unchanged.
