# Doxygen canonical path identity

Status: approved design, pending implementation

## Problem

Documentation builds fail when CMake configures the project through a
symlinked checkout path. Doxygen receives inputs using the configured path
spelling, but canonicalizes relative Markdown link targets through filesystem
symlinks. It then treats the configured and canonical spellings as different
files and rejects otherwise valid references while warnings are fatal.

The observed Fedora layout exposes the checkout through `/home` while its
canonical location is under `/var/home`, but the fix must support arbitrary
symlink chains and must not encode either prefix.

## Root cause

`cmake/Doxygen.cmake` currently passes `PROJECT_SOURCE_DIR`, documentation
directories, public-header `FILE_SET` entries, and the Markdown main page to
Doxygen without resolving symlinks. Doxygen independently resolves Markdown
targets, so one documentation graph contains two filesystem identities for the
same source file.

Running the generated configuration with only the checkout prefix changed to
its canonical spelling succeeds. This isolates path identity as the cause; the
Markdown reference itself is valid.

## Design

Canonicalization belongs at the Doxygen boundary, not in project-wide CMake
state or authored Markdown.

1. Add a private CMake helper that accepts existing filesystem paths and
   returns their `file(REAL_PATH)` identities without changing order.
2. Resolve a Doxygen-local canonical source root and binary root.
3. Build the Doxygen input list from canonical paths, including `README.md`,
   the active `docs` tree, optional examples, configured headers, and every
   public-header `FILE_SET` entry.
4. Construct source- and build-root exclusion patterns from the matching
   canonical roots so exclusions continue to apply to canonical inputs.
5. Set `DOXYGEN_USE_MDFILE_AS_MAINPAGE` to the same canonical `README.md`
   identity.
6. Keep the configured output directory spelling unchanged. Users should
   continue to find generated HTML beneath the build directory selected by
   their preset.

All paths being canonicalized must exist at configure time. This matches the
current exact-input contract and avoids inventing behavior for missing paths.

## Regression coverage

Add a focused CMake-script test that creates a real directory and a symlink
alias, invokes the private canonicalization helper on a file through both
spellings, and requires identical canonical output. Register it with the
documentation tests where platform symlink creation is available.

Verify the user-visible boundary by rebuilding `quest-qsvt-docs` through the
existing `build-bazzite-gcc-debug` preset. Also run the documentation contract
tests, rendered-output checks, and `git diff --check`.

## Non-goals

- Do not special-case `/home`, `/var/home`, Fedora, or Bazzite.
- Do not rewrite Markdown links or add an input filter.
- Do not change `CMAKE_SOURCE_DIR`, preset binary directories, install paths,
  or user-facing output locations.
- Do not weaken warning-fatal Doxygen validation.
