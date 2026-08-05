# Doxygen Canonical Paths Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make warning-fatal Doxygen builds resolve Markdown references correctly when CMake configures QuEST-QSVT through any symlinked checkout path.

**Architecture:** Canonicalize existing filesystem paths only at the Doxygen boundary. A private CMake helper supplies one `file(REAL_PATH)` identity for the main page, source and binary roots, exact documentation inputs, public-header `FILE_SET` entries, figures, and project-owned exclusion patterns while leaving the configured output directory unchanged.

**Tech Stack:** CMake 3.30+, CTest, Doxygen, Ninja, repository CMake presets.

## Global Constraints

- Do not special-case `/home`, `/var/home`, Fedora, Bazzite, or any other path prefix.
- Do not rewrite Markdown links or add a Doxygen input filter.
- Do not change `CMAKE_SOURCE_DIR`, preset binary directories, install paths, or user-facing output locations.
- Keep Doxygen warnings fatal.
- Canonicalize only paths that exist at configure time.
- Preserve input order and duplicates; canonicalization changes identity spelling only.

---

### Task 1: Canonicalize Doxygen filesystem identity

**Files:**
- Create: `cmake/TestDoxygenCanonicalPaths.cmake`
- Modify: `cmake/Doxygen.cmake:1-212`
- Modify: `test/documentation/CMakeLists.txt:260-290`
- Test: `cmake/TestDoxygenCanonicalPaths.cmake`

**Interfaces:**
- Consumes: `PROJECT_SOURCE_DIR`, `CMAKE_CURRENT_BINARY_DIR`, public-header target `FILE_SET` paths, and existing Doxygen option variables.
- Produces: `_quest_qsvt_canonicalize_existing_paths(OUTPUT <paths...>)`, returning an ordered list of canonical absolute paths in `OUTPUT` through parent scope.
- Produces: CTest `documentation.doxygen_canonical_paths`, skipped with return code 77 only when the host cannot create a symbolic link.

- [ ] **Step 1: Add the failing symlink-identity test script**

Create `cmake/TestDoxygenCanonicalPaths.cmake`:

```cmake
if(NOT DEFINED PROJECT_SOURCE_DIR)
	message(FATAL_ERROR "PROJECT_SOURCE_DIR is required")
endif()
if(NOT DEFINED TEST_ROOT)
	message(FATAL_ERROR "TEST_ROOT is required")
endif()

include("${PROJECT_SOURCE_DIR}/cmake/Doxygen.cmake")

file(REMOVE_RECURSE "${TEST_ROOT}")
file(MAKE_DIRECTORY "${TEST_ROOT}/real")
file(WRITE "${TEST_ROOT}/real/page.md" "# Canonical path fixture\n")
file(
	CREATE_LINK "${TEST_ROOT}/real" "${TEST_ROOT}/alias"
	SYMBOLIC
	RESULT _quest_qsvt_link_result
)
if(NOT "${_quest_qsvt_link_result}" STREQUAL "0")
	message(STATUS "Symbolic-link creation unavailable: ${_quest_qsvt_link_result}")
	file(REMOVE_RECURSE "${TEST_ROOT}")
	cmake_language(EXIT 77)
endif()

_quest_qsvt_canonicalize_existing_paths(
	_quest_qsvt_canonical_paths
	"${TEST_ROOT}/real/page.md"
	"${TEST_ROOT}/alias/page.md"
)
list(GET _quest_qsvt_canonical_paths 0 _quest_qsvt_real_path)
list(GET _quest_qsvt_canonical_paths 1 _quest_qsvt_alias_path)
if(NOT "${_quest_qsvt_real_path}" STREQUAL "${_quest_qsvt_alias_path}")
	message(
		FATAL_ERROR
		"Canonical paths differ:\n"
		"  real: ${_quest_qsvt_real_path}\n"
		"  alias: ${_quest_qsvt_alias_path}"
	)
endif()

file(REMOVE_RECURSE "${TEST_ROOT}")
```

- [ ] **Step 2: Register the focused CTest**

Add after `documentation.contract` in `test/documentation/CMakeLists.txt`:

```cmake
add_test(
	NAME documentation.doxygen_canonical_paths
	COMMAND ${CMAKE_COMMAND}
		-D "PROJECT_SOURCE_DIR=${CMAKE_SOURCE_DIR}"
		-D "TEST_ROOT=${CMAKE_CURRENT_BINARY_DIR}/doxygen-canonical-paths"
		-P "${CMAKE_SOURCE_DIR}/cmake/TestDoxygenCanonicalPaths.cmake"
)
set_tests_properties(
	documentation.doxygen_canonical_paths
	PROPERTIES
		LABELS documentation
		SKIP_RETURN_CODE 77
)
```

- [ ] **Step 3: Configure and run the regression test to verify RED**

Run:

```bash
cmake --preset=bazzite-gcc-debug
ctest --test-dir out/build/bazzite-gcc-debug \
  -R '^documentation\.doxygen_canonical_paths$' --output-on-failure
```

Expected: FAIL because `_quest_qsvt_canonicalize_existing_paths` is not yet a known CMake command.

- [ ] **Step 4: Add the minimal canonicalization helper**

Add before `_quest_qsvt_append_public_header_set` in `cmake/Doxygen.cmake`:

```cmake
function(_quest_qsvt_canonicalize_existing_paths OUTPUT)
	set(_quest_qsvt_canonical_paths)
	foreach(_quest_qsvt_path IN LISTS ARGN)
		if(NOT EXISTS "${_quest_qsvt_path}")
			message(FATAL_ERROR "Doxygen input path does not exist: ${_quest_qsvt_path}")
		endif()
		file(
			REAL_PATH "${_quest_qsvt_path}"
			_quest_qsvt_canonical_path
			BASE_DIRECTORY "${PROJECT_SOURCE_DIR}"
		)
		list(APPEND _quest_qsvt_canonical_paths "${_quest_qsvt_canonical_path}")
	endforeach()
	set("${OUTPUT}" "${_quest_qsvt_canonical_paths}" PARENT_SCOPE)
endfunction()
```

- [ ] **Step 5: Canonicalize all Doxygen-owned source identities**

At the start of `quest_qsvt_enable_doxygen`, canonicalize the source and current binary roots:

```cmake
_quest_qsvt_canonicalize_existing_paths(
	_quest_qsvt_doxygen_roots
	"${PROJECT_SOURCE_DIR}"
	"${CMAKE_CURRENT_BINARY_DIR}"
)
list(GET _quest_qsvt_doxygen_roots 0 _quest_qsvt_doxygen_source_root)
list(GET _quest_qsvt_doxygen_roots 1 _quest_qsvt_doxygen_binary_root)
```

Use `_quest_qsvt_doxygen_source_root` for the default `README.md`, source
exclusion patterns, QuEST-conditional excluded headers, the figure glob,
`README.md`, `docs`, and optional `examples`. Use
`_quest_qsvt_doxygen_binary_root` for the default `vcpkg_installed` and `_deps`
exclusion patterns.

After selecting the main page, canonicalize an explicitly supplied or default
value:

```cmake
if(DOXYGEN_USE_MDFILE_AS_MAINPAGE)
	_quest_qsvt_canonicalize_existing_paths(
		DOXYGEN_USE_MDFILE_AS_MAINPAGE
		"${DOXYGEN_USE_MDFILE_AS_MAINPAGE}"
	)
endif()
```

After appending every configured header and optional example directory,
canonicalize the complete exact input list:

```cmake
_quest_qsvt_canonicalize_existing_paths(
	_quest_qsvt_doxygen_inputs
	${_quest_qsvt_doxygen_inputs}
)
```

Do not canonicalize `DOXYGEN_OUTPUT_DIRECTORY`; keep
`${CMAKE_CURRENT_BINARY_DIR}/docs` so the configured preset spelling remains
the advertised output location.

- [ ] **Step 6: Reconfigure and run the focused test to verify GREEN**

Run:

```bash
cmake --preset=bazzite-gcc-debug
ctest --test-dir out/build/bazzite-gcc-debug \
  -R '^documentation\.doxygen_canonical_paths$' --output-on-failure
```

Expected: `1/1` passed, or skipped only when symbolic-link creation is unavailable.

- [ ] **Step 7: Reproduce the original command and verify the user-visible fix**

Run:

```bash
cmake --build --target quest-qsvt-docs --preset build-bazzite-gcc-debug
```

Expected: exit 0 with warning-fatal Doxygen output generated below
`out/build/bazzite-gcc-debug/docs/html` and no unresolved `README.md` reference.

- [ ] **Step 8: Run documentation and public-header verification**

Run:

```bash
cmake --build --preset=build-bazzite-gcc-debug \
  --target documentation_checks quest-qsvt-docs public_header_checks
ctest --preset=test-bazzite-gcc-debug -L documentation
git diff --check
```

Expected: all requested targets build, every documentation-labelled CTest
passes, and `git diff --check` emits no output.

- [ ] **Step 9: Inspect and commit the implementation**

Run:

```bash
git status --short
git diff -- cmake/Doxygen.cmake \
  cmake/TestDoxygenCanonicalPaths.cmake \
  test/documentation/CMakeLists.txt
git add cmake/Doxygen.cmake \
  cmake/TestDoxygenCanonicalPaths.cmake \
  test/documentation/CMakeLists.txt
git commit -m "fix(docs): canonicalize Doxygen input paths"
```

Expected: the commit contains only the helper, regression test, test
registration, and Doxygen-boundary path changes.
