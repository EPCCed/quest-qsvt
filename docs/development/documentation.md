# Documentation development

The active manual starts at `docs/index.md`. It describes the current
implementation and its supported interfaces. Historical audits, plans, and
superseded design records are reference material only: keep them under an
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

The standalone command checks document structure, links, example bytes, and
figures, then explicitly reports that target inventory and configured-example
membership are skipped. CTest supplies the authoritative installed/build-tree
target lists and enabled `docs/examples/*.cpp` target sources, so only the
configured `documentation.contract` performs the strict bidirectional
inventory and compilation-membership checks.

Use a `documentation-example` HTML comment containing the exact
`docs/examples/name.cpp` path immediately before the corresponding fenced
`cpp` block. An enabled CMake target must list the file as a source, and the
validator byte-compares the block to the compiled source. Active pages identify
each installed consumer target with a `documentation-target` HTML comment;
build-tree-only targets use the distinct `documentation-build-target` form,
and executables use `documentation-executable`. The markers make a bidirectional
inventory check possible without changing rendered prose.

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

`@mermaid-js/mermaid-cli` is pinned in `package-lock.json`. Graphviz `dot`
renders `.dot` files only when it reports the exact supported version 14.1.4;
SVG output varies between Graphviz releases, so this pin makes byte comparison
defensible. `--check` renders only to a temporary directory and leaves the
worktree unchanged.
