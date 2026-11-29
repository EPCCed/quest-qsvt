# Documentation development

The manual starts at `docs/index.md` and describes the current implementation
and its supported interfaces. Doxygen renders it together with the installed
public headers:

```bash
cmake --preset docs
cmake --build --preset docs --target quest-qsvt-docs
```

The HTML entry page is `out/build/docs/docs/html/index.html`. Doxygen warnings
are errors, so broken references and undocumented public entities fail the
build. Doxygen discovers its separately installed Awesome CSS assets during
configuration; the Nix environment provides them.

Guide examples live in `docs/examples/` and are ordinary programs. Build them
with `-Dquest_qsvt_BUILD_EXAMPLES=ON`; keep a guide's code block in step with
the corresponding file when either changes.

## Figures

Figure sources live in `docs/figures`. Every `.mmd` (Mermaid) or `.dot`
(Graphviz) file has a committed SVG with the same basename, and documentation
builds use the committed SVGs. After editing a source, regenerate the SVGs:

```bash
python docs/figures/render.py
```

The development shell provides Graphviz. The Mermaid CLI, `mmdc`, is not part
of it and should be installed on the host, for example with
`npm install --global @mermaid-js/mermaid-cli` or `brew install mermaid-cli`.
