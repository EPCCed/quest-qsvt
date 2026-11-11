"""Contract tests for the repository documentation validator.

Each fixture is deliberately tiny: it isolates one broken documentation
contract a contributor could otherwise commit.
"""

from __future__ import annotations

import contextlib
import io
import pathlib
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).parent))

from validate_documentation import validate


class DocumentationValidatorTests(unittest.TestCase):
    def make_root(self, files: dict[str, str]) -> pathlib.Path:
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        root = pathlib.Path(temporary.name)
        for relative_path, content in files.items():
            destination = root / relative_path
            destination.parent.mkdir(parents=True, exist_ok=True)
            destination.write_text(content, encoding="utf-8")
        return root

    def configured_example_sources(self, root: pathlib.Path) -> set[str]:
        build = root / "cmake-build"
        subprocess.run(
            ["cmake", "-S", str(root), "-B", str(build)],
            check=True,
            capture_output=True,
            text=True,
        )
        sources = (build / "documentation-example-sources.txt").read_text(encoding="utf-8").split(";")
        return {
            pathlib.Path(source).resolve().relative_to(root).as_posix()
            if pathlib.Path(source).is_absolute()
            else pathlib.Path(source).as_posix()
            for source in sources
            if source
        }

    def errors_for(
        self,
        files: dict[str, str],
        *,
        compiled_examples: set[str] | None = None,
    ) -> list[str]:
        if compiled_examples is None:
            compiled_examples = {"docs/examples/hello.cpp"}
        stream = io.StringIO()
        with contextlib.redirect_stderr(stream):
            result = validate(
                self.make_root(files),
                required_targets={"quest_qsvt::qsvt_tools"},
                build_targets={"quest_qsvt::qsvt_tools"},
                required_executables={"qsvt_bin"},
                compiled_examples=compiled_examples,
            )
        self.assertNotEqual(result, 0)
        return stream.getvalue().splitlines()

    def valid_root(self) -> dict[str, str]:
        return {
            "docs/index.md": "# Manual\n\n[Guide](guide.md)\n\n[Development](development/documentation.md)\n",
            "docs/guide.md": (
                "# Guide\n\n"
                "![Architecture](figures/architecture.svg)\n\n"
                "[Details](details.md#details)\n\n"
                "<!-- documentation-example: docs/examples/hello.cpp -->\n"
                "```cpp\nint main() {}\n```\n"
                "<!-- documentation-target: quest_qsvt::qsvt_tools -->\n"
                "<!-- documentation-build-target: quest_qsvt::qsvt_tools -->\n"
                "<!-- documentation-executable: qsvt_bin -->\n"
            ),
            "docs/details.md": "# Details {#details}\n",
            "docs/figures/architecture.mmd": "graph TD; A --> B\n",
            "docs/figures/architecture.svg": "<svg/>\n",
            "docs/examples/hello.cpp": "int main() {}\n",
            "CMakeLists.txt": "add_executable(qsvt_bin docs/examples/hello.cpp)\n",
            "docs/development/documentation.md": "# Documentation\n",
        }

    def test_accepts_a_complete_fixture(self) -> None:
        self.assertEqual(
            validate(
                self.make_root(self.valid_root()),
                required_targets={"quest_qsvt::qsvt_tools"},
                build_targets={"quest_qsvt::qsvt_tools"},
                required_executables={"qsvt_bin"},
                compiled_examples={"docs/examples/hello.cpp"},
            ),
            0,
        )

    def test_accepts_a_complete_fixture_without_inventory_arguments(self) -> None:
        self.assertEqual(validate(self.make_root(self.valid_root())), 0)

    def test_accepts_documented_items_known_to_another_configuration(self) -> None:
        files = self.valid_root()
        files["docs/guide.md"] += (
            "\n<!-- documentation-target: quest_qsvt::quest_executor -->\n"
            "<!-- documentation-build-target: quest_qsvt::qsvt_driver -->\n"
            "<!-- documentation-executable: qsvt_bin_quest -->\n"
            "<!-- documentation-example: docs/examples/quest.cpp -->\n"
            "```cpp\nint quest() {}\n```\n"
        )
        files["docs/examples/quest.cpp"] = "int quest() {}\n"
        self.assertEqual(
            validate(
                self.make_root(files),
                required_targets={"quest_qsvt::qsvt_tools"},
                build_targets={"quest_qsvt::qsvt_tools"},
                required_executables={"qsvt_bin"},
                compiled_examples={"docs/examples/hello.cpp"},
                optional_targets={"quest_qsvt::quest_executor"},
                optional_build_targets={"quest_qsvt::qsvt_driver"},
                optional_executables={"qsvt_bin_quest"},
                optional_compiled_examples={"docs/examples/quest.cpp"},
            ),
            0,
        )

    def test_ignores_renderer_dependency_and_cache_artifacts(self) -> None:
        files = self.valid_root()
        files["docs/figures/node_modules/renderer/README.md"] = "# Dependency\n"
        files["docs/figures/node_modules/renderer/example.mmd"] = "graph TD; X --> Y\n"
        files["docs/figures/__pycache__/notes.md"] = "# Cache artifact\n"
        self.assertEqual(
            validate(
                self.make_root(files),
                required_targets={"quest_qsvt::qsvt_tools"},
                build_targets={"quest_qsvt::qsvt_tools"},
                required_executables={"qsvt_bin"},
                compiled_examples={"docs/examples/hello.cpp"},
            ),
            0,
        )

    def test_rejects_an_unreachable_active_markdown_file(self) -> None:
        files = self.valid_root()
        files["docs/orphan.md"] = "# Orphan\n"
        self.assertTrue(any("unreachable" in error for error in self.errors_for(files)))

    def test_ignores_agent_configuration_outside_the_manual(self) -> None:
        files = self.valid_root()
        files["docs/agents/domain.md"] = "# Domain docs for engineering skills\n"
        self.assertEqual(validate(self.make_root(files)), 0)

    def test_rejects_a_missing_local_file_link(self) -> None:
        files = self.valid_root()
        files["docs/guide.md"] = "# Guide\n\n[Missing](missing.md)\n"
        self.assertTrue(any("missing local file" in error for error in self.errors_for(files)))

    def test_rejects_a_missing_local_fragment(self) -> None:
        files = self.valid_root()
        files["docs/guide.md"] = "# Guide\n\n[Missing](details.md#missing)\n"
        self.assertTrue(any("missing anchor" in error for error in self.errors_for(files)))

    def test_rejects_a_missing_compiled_example(self) -> None:
        files = self.valid_root()
        files["docs/guide.md"] = "# Guide\n\n<!-- documentation-example: docs/examples/missing.cpp -->\n"
        self.assertTrue(any("compiled example" in error for error in self.errors_for(files)))

    def test_rejects_a_marker_that_only_appears_in_a_cmake_comment(self) -> None:
        files = self.valid_root()
        files["CMakeLists.txt"] = "# add_executable(qsvt_bin docs/examples/hello.cpp)\n"
        self.assertTrue(any("not compiled" in error for error in self.errors_for(files, compiled_examples=set())))

    def test_rejects_an_unused_cmake_variable_that_names_an_example(self) -> None:
        files = self.valid_root()
        files["CMakeLists.txt"] = "set(NOT_COMPILED docs/examples/hello.cpp)\n"
        self.assertTrue(any("not compiled" in error for error in self.errors_for(files, compiled_examples=set())))

    def test_rejects_an_example_from_a_disabled_cmake_target(self) -> None:
        files = self.valid_root()
        files["CMakeLists.txt"] = (
            "if(FALSE)\n"
            "  add_executable(dead_example docs/examples/hello.cpp)\n"
            "endif()\n"
        )
        self.assertTrue(any("not compiled" in error for error in self.errors_for(files, compiled_examples=set())))

    def test_accepts_an_authoritatively_configured_example_source(self) -> None:
        files = self.valid_root()
        files["CMakeLists.txt"] = (
            "cmake_minimum_required(VERSION 3.28)\n"
            "project(documentation_example LANGUAGES CXX)\n"
            "add_executable(live_example docs/examples/hello.cpp)\n"
            "get_target_property(example_sources live_example SOURCES)\n"
            "file(WRITE \"${CMAKE_BINARY_DIR}/documentation-example-sources.txt\" \"${example_sources}\")\n"
        )
        root = self.make_root(files)
        self.assertEqual(
            validate(
                root,
                required_targets={"quest_qsvt::qsvt_tools"},
                build_targets={"quest_qsvt::qsvt_tools"},
                required_executables={"qsvt_bin"},
                compiled_examples=self.configured_example_sources(root),
            ),
            0,
        )

    def test_rejects_a_compiled_example_with_different_documented_bytes(self) -> None:
        files = self.valid_root()
        files["docs/guide.md"] = files["docs/guide.md"].replace("int main() {}", "int main() { return 1; }")
        self.assertTrue(any("does not match" in error for error in self.errors_for(files)))

    def test_rejects_an_unpaired_figure_source(self) -> None:
        files = self.valid_root()
        files.pop("docs/figures/architecture.svg")
        self.assertTrue(any("rendered SVG" in error for error in self.errors_for(files)))

    def test_rejects_history_in_active_navigation(self) -> None:
        files = self.valid_root()
        files["docs/index.md"] = "# Manual\n\n[Old plan](history/old.md)\n"
        files["docs/history/old.md"] = "# Old\n"
        self.assertTrue(any("archive" in error for error in self.errors_for(files)))

    def test_rejects_repo_private_plan_artifacts_in_active_navigation(self) -> None:
        files = self.valid_root()
        files["docs/guide.md"] = (
            "# Guide\n\n[Private evidence](../plan/result.gcc.xml)\n"
        )
        files["plan/result.gcc.xml"] = "<testsuite/>\n"
        self.assertTrue(any("archive" in error for error in self.errors_for(files)))

    def test_rejects_forbidden_terms_in_active_docs(self) -> None:
        files = self.valid_root()
        files["docs/guide.md"] = "# Guide\n\nThis has TODO prose.\n"
        self.assertTrue(any("forbidden term" in error for error in self.errors_for(files)))

    def test_rejects_an_incomplete_documented_inventory(self) -> None:
        files = self.valid_root()
        files["docs/guide.md"] = "# Guide\n\n<!-- documentation-target: quest_qsvt::qsvt_tools -->\n"
        self.assertTrue(any("inventory" in error for error in self.errors_for(files)))

    def test_rejects_a_misspelled_documented_target(self) -> None:
        files = self.valid_root()
        files["docs/guide.md"] = files["docs/guide.md"].replace(
            "quest_qsvt::qsvt_tools", "quest_qsvt::qsvt_toosl"
        )
        self.assertTrue(any("unknown documented target" in error for error in self.errors_for(files)))

    def test_accepts_reference_style_links_and_images(self) -> None:
        files = self.valid_root()
        files["docs/index.md"] = (
            "# Manual\n\n[Guide][guide]\n\n[Development](development/documentation.md)\n\n[guide]: guide.md\n"
        )
        files["docs/guide.md"] = files["docs/guide.md"].replace(
            "![Architecture](figures/architecture.svg)", "![Architecture][architecture]"
        ) + "\n[architecture]: figures/architecture.svg\n"
        self.assertEqual(
            validate(
                self.make_root(files),
                required_targets={"quest_qsvt::qsvt_tools"},
                build_targets={"quest_qsvt::qsvt_tools"},
                required_executables={"qsvt_bin"},
            ),
            0,
        )

    def test_ignores_link_syntax_inside_fenced_code(self) -> None:
        files = self.valid_root()
        files["docs/guide.md"] += (
            "\n```bash\n"
            "tool '[benchmark][large]' --output '[missing](not-a-document.md)'\n"
            "```\n"
        )
        self.assertEqual(
            validate(
                self.make_root(files),
                required_targets={"quest_qsvt::qsvt_tools"},
                build_targets={"quest_qsvt::qsvt_tools"},
                required_executables={"qsvt_bin"},
                compiled_examples={"docs/examples/hello.cpp"},
            ),
            0,
        )

    def test_rejects_a_missing_html_image(self) -> None:
        files = self.valid_root()
        files["docs/guide.md"] += '\n<img src="figures/missing.svg" alt="Missing">\n'
        self.assertTrue(any("missing local file" in error for error in self.errors_for(files)))

    def test_rejects_a_missing_shortcut_reference_link(self) -> None:
        files = self.valid_root()
        files["docs/guide.md"] += "\n[Missing]\n\n[Missing]: missing.md\n"
        self.assertTrue(any("missing local file" in error for error in self.errors_for(files)))

    def test_rejects_an_incomplete_nlft_performance_report_contract(self) -> None:
        required_clauses = {
            "environment and exact commands": (
                "The dated report must record the execution environment and exact commands"
            ),
            "statistics and scaling": (
                "medians and normalized MAD, paired target/reference ratios with 95% "
                "bootstrap intervals, and HPX speedup, scaling efficiency, and crossover"
            ),
            "correctness comparisons": "all correctness comparisons",
            "historical reference limitations": (
                "the limitations of the historical reference"
            ),
            "flagged-result disposition": (
                "an evidence-backed explanation or an explicit unresolved disposition for "
                "every `slowdown_flag`, every algorithmic-route "
                "(`execution_route.phases`) change, and every status, error-stage, or "
                "exact correctness-metric change"
            ),
            "unresolved-item follow-up": (
                "An unresolved item must name the missing evidence or follow-up needed; "
                "it must not be omitted or silently waived"
            ),
        }
        complete_runbook = "# Benchmarks\n\n" + ".\n\n".join(
            required_clauses.values()
        ) + ".\n"

        complete_files = self.valid_root()
        complete_files["docs/guide.md"] += (
            "\n[Benchmarks](reference/testing_oracles_and_benchmarks.md)\n"
        )
        complete_files["docs/reference/testing_oracles_and_benchmarks.md"] = (
            complete_runbook
        )
        self.assertEqual(
            validate(
                self.make_root(complete_files),
                required_targets={"quest_qsvt::qsvt_tools"},
                build_targets={"quest_qsvt::qsvt_tools"},
                required_executables={"qsvt_bin"},
                compiled_examples={"docs/examples/hello.cpp"},
            ),
            0,
        )

        for requirement, clause in required_clauses.items():
            with self.subTest(requirement=requirement):
                files = self.valid_root()
                files["docs/guide.md"] += (
                    "\n[Benchmarks](reference/testing_oracles_and_benchmarks.md)\n"
                )
                files["docs/reference/testing_oracles_and_benchmarks.md"] = (
                    complete_runbook.replace(clause, "")
                )
                self.assertIn(
                    f"documentation.contract: dated NLFT performance report contract omits: {requirement}",
                    self.errors_for(files),
                )


if __name__ == "__main__":
    unittest.main()
