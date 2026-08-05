#!/usr/bin/env python3
"""Generate the committed Pennylane inverse catalog C++ source from inverse.h5.

The script prefers the HDF5 CLI tools (``h5dump`` and ``h5ls``) and falls back
to h5py when those tools are unavailable.
"""

from __future__ import annotations

import argparse
import math
import re
import shutil
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path


REPO_ROOT = Path(__file__).resolve().parents[2]
DEFAULT_DATASET = REPO_ROOT / "data" / "pennylane" / "inverse" / "inverse.h5"
DEFAULT_OUTPUT = Path("src/io/json_reader/src/pennylane_inverse_catalog.cpp")
SHARD_HEADER = "shards.hpp"

SUPPORTED_ERROR_ORDER = (0.001, 0.01, 0.1)
VALIDATION_GRID = 4096
BOUNDEDNESS_GRID = 4096
SCALE_RELATIVE_TOLERANCE = 0.05
MAX_REASONABLE_ERROR = 0.25


@dataclass(frozen=True)
class Family:
    epsilon: float
    kappa: int
    degree: int
    reciprocal_scale: float
    coefficients: tuple[float, ...]

    @property
    def id(self) -> str:
        eps = f"{self.epsilon:g}".replace(".", "p")
        return f"pennylane-inverse-kappa{self.kappa}-eps{eps}-degree{self.degree}"

    @property
    def array_name(self) -> str:
        eps = f"{self.epsilon:g}".replace(".", "p")
        return f"coeffs_kappa_{self.kappa}_eps_{eps}"


def run_command(*args: str) -> str:
    return subprocess.check_output(args, text=True)


def have_hdf5_cli() -> bool:
    return shutil.which("h5ls") is not None and shutil.which("h5dump") is not None


def discover_grid(path: Path) -> tuple[list[float], list[int]]:
    if have_hdf5_cli():
        output = run_command("h5ls", "-r", str(path))
        entries = re.findall(r"/poly/([0-9.]+)/([0-9]+)", output)
        epsilons = sorted({float(epsilon) for epsilon, _ in entries})
        kappas = sorted({int(kappa) for _, kappa in entries})
    else:
        import h5py

        with h5py.File(path, "r") as handle:
            poly = handle["poly"]
            epsilons = sorted(float(epsilon) for epsilon in poly.keys())
            kappas = sorted(
                {int(kappa) for epsilon in poly.values() for kappa in epsilon.keys()}
            )
    if not epsilons or not kappas:
        raise RuntimeError("failed to discover the Pennylane inverse grid")
    return epsilons, kappas


def extract_dataset_values(text: str) -> list[float]:
    match = re.search(r"DATA \{([\s\S]*?)\n\s*\}\n", text)
    if not match:
        raise RuntimeError("failed to parse HDF5 dataset payload")
    return [float(value) for value in re.findall(r"[-+]?\d*\.?\d+(?:[eE][-+]?\d+)?", match.group(1))]


def load_dataset(path: Path, dataset: str) -> list[float]:
    if have_hdf5_cli():
        output = run_command(
            "h5dump", "-y", "-w", "0", "-m", "%.17g", "-d", dataset, str(path)
        )
        return extract_dataset_values(output)

    import h5py

    with h5py.File(path, "r") as handle:
        return [float(value) for value in handle[dataset][:]]


def chebyshev_value(x: float, coefficients: tuple[float, ...]) -> float:
    b_kplus1 = 0.0
    b_kplus2 = 0.0
    for coefficient in reversed(coefficients[1:]):
        b_k = 2.0 * x * b_kplus1 - b_kplus2 + coefficient
        b_kplus2 = b_kplus1
        b_kplus1 = b_k
    return x * b_kplus1 - b_kplus2 + coefficients[0]


def linspace(start: float, stop: float, count: int) -> list[float]:
    if count <= 1:
        return [start]
    step = (stop - start) / float(count - 1)
    return [start + step * idx for idx in range(count)]


def validate_family(family: Family) -> None:
    domain = linspace(1.0 / family.kappa, 1.0, VALIDATION_GRID)
    target_scale = family.reciprocal_scale
    numerator = 0.0
    denominator = 0.0
    max_error = 0.0
    for x in domain:
        signal = 1.0 / x
        value = chebyshev_value(x, family.coefficients)
        numerator += value * signal
        denominator += signal * signal
        max_error = max(max_error, abs(value - target_scale / x))

    fitted_scale = numerator / denominator
    if abs(fitted_scale - target_scale) > SCALE_RELATIVE_TOLERANCE * target_scale:
        raise RuntimeError(
            f"{family.id}: fitted scale {fitted_scale:.8g} does not match expected {target_scale:.8g}"
        )
    if max_error > MAX_REASONABLE_ERROR:
        raise RuntimeError(f"{family.id}: validation error {max_error:.8g} is implausibly large")

    boundedness_points = linspace(-1.0, 1.0, BOUNDEDNESS_GRID)
    max_abs = max(abs(chebyshev_value(x, family.coefficients)) for x in boundedness_points)
    if max_abs > 1.0 + 1e-9:
        raise RuntimeError(f"{family.id}: boundedness check failed with |P|={max_abs:.8g}")


def load_families(dataset_path: Path) -> list[Family]:
    epsilons, kappas = discover_grid(dataset_path)
    families: list[Family] = []
    for epsilon in epsilons:
        epsilon_name = f"{epsilon:g}"
        for kappa in kappas:
            coefficients = tuple(load_dataset(dataset_path, f"/poly/{epsilon_name}/{kappa}"))
            family = Family(
                epsilon=epsilon,
                kappa=kappa,
                degree=len(coefficients) - 1,
                reciprocal_scale=1.0 / (2.0 * float(kappa)),
                coefficients=coefficients,
            )
            validate_family(family)
            families.append(family)
    families.sort(key=lambda item: (item.kappa, item.epsilon))
    return families


def format_float(value: float) -> str:
    if math.isfinite(value):
        return f"{value:.17g}"
    raise RuntimeError(f"encountered non-finite value {value!r}")


def shard_dir(output: Path) -> Path:
    return output.parent / output.stem


def shard_name(family: Family) -> str:
    return f"{family.array_name}.cpp"


def render_shard_header(families: list[Family]) -> str:
    lines = [
        "// Generated by test/data/gen_pennylane_inverse_catalog.py.",
        "// Source dataset: PennyLane inverse.h5",
        "",
        "#pragma once",
        "",
        "#include <array>",
        "",
        "namespace utils::reader::inverse::detail {",
        "",
    ]
    for family in families:
        lines.append(
            f"extern std::array<double, {len(family.coefficients)}> const {family.array_name};"
        )
    lines.extend(
        [
            "",
            "}  // namespace utils::reader::inverse::detail",
            "",
        ]
    )
    return "\n".join(lines)


def render_shard(family: Family) -> str:
    lines = [
        "// Generated by test/data/gen_pennylane_inverse_catalog.py.",
        "// Source dataset: PennyLane inverse.h5",
        "",
        f'#include "{SHARD_HEADER}"',
        "",
        "namespace utils::reader::inverse::detail {",
        "",
        f"std::array<double, {len(family.coefficients)}> const {family.array_name} = {{",
    ]
    for coefficient in family.coefficients:
        lines.append(f"\t{format_float(coefficient)},")
    lines.extend(
        [
            "};",
            "",
            "}  // namespace utils::reader::inverse::detail",
            "",
        ]
    )
    return "\n".join(lines)


def render_manifest(families: list[Family]) -> str:
    lines: list[str] = []
    lines.extend(
        [
            "// Generated by test/data/gen_pennylane_inverse_catalog.py.",
            "// Source dataset: PennyLane inverse.h5",
            "",
            '#include "pennylane_inverse_catalog.hpp"',
            '#include "pennylane_inverse_catalog/shards.hpp"',
            "",
            "#include <algorithm>",
            "#include <array>",
            "#include <cmath>",
            "",
            "#include <fmt/format.h>",
            "",
            "namespace utils::reader::inverse {",
            "namespace {",
            "",
            "using Family = PennylaneInverseCatalog::Family;",
            "",
            "constexpr auto almost_equal(double lhs, double rhs, double tol = 1e-12)",
            "\t\t-> bool {",
            "\treturn std::abs(lhs - rhs) <= tol;",
            "}",
            "",
            "constexpr std::array<double, 3> supported_errors_storage = {",
            "\t0.001,",
            "\t0.01,",
            "\t0.1,",
            "};",
            "",
            "constexpr std::array<int, 7> supported_kappas_storage = {",
            "\t5,",
            "\t50,",
            "\t100,",
            "\t250,",
            "\t500,",
            "\t1000,",
            "\t1500,",
            "};",
            "",
        ]
    )

    lines.append(f"std::array<Family, {len(families)}> const families_storage = {{")
    for family in families:
        lines.append(
            "\tFamily{"
            f'.id = "{family.id}", '
            f".kappa = {family.kappa}, "
            f".epsilon = {format_float(family.epsilon)}, "
            f".degree = {family.degree}, "
            f".reciprocal_scale = {format_float(family.reciprocal_scale)}, "
            f".chebyshev_coefficients = std::span<double const>{{detail::{family.array_name}}}"
            "},"
        )
    lines.extend(
        [
            "};",
            "",
            "}  // namespace",
            "",
            "auto PennylaneInverseCatalog::families() -> std::span<Family const> {",
            "\treturn families_storage;",
            "}",
            "",
            "auto PennylaneInverseCatalog::supported_errors() -> std::span<double const> {",
            "\treturn supported_errors_storage;",
            "}",
            "",
            "auto PennylaneInverseCatalog::supported_kappas() -> std::span<int const> {",
            "\treturn supported_kappas_storage;",
            "}",
            "",
            "auto PennylaneInverseCatalog::find(int kappa, double epsilon) -> Family const* {",
            "\tauto const it = std::ranges::find_if(",
            "\t\t\tfamilies_storage,",
            "\t\t\t[kappa, epsilon](Family const& family) {",
            "\t\t\t\treturn family.kappa == kappa && almost_equal(family.epsilon, epsilon);",
            "\t\t\t});",
            "\treturn it == families_storage.end() ? nullptr : &*it;",
            "}",
            "",
            "auto PennylaneInverseCatalog::select_for_condition_number(",
            "\t\tdouble condition_number, double max_error)",
            "\t\t-> std::expected<Selection, std::string> {",
            "\tif (!std::isfinite(condition_number) || condition_number <= 0.0) {",
            '\t\treturn std::unexpected("Condition number must be a positive finite value");',
            "\t}",
            "",
            "\tauto const error_it = std::ranges::find_if(",
            "\t\t\tsupported_errors_storage,",
            "\t\t\t[max_error](double candidate) {",
            "\t\t\t\treturn almost_equal(candidate, max_error);",
            "\t\t\t});",
            "\tif (error_it == supported_errors_storage.end()) {",
            '\t\treturn std::unexpected(fmt::format("Unsupported inverse max error {:.12g}; supported values are 0.1, 0.01, and 0.001", max_error));',
            "\t}",
            "",
            "\tint kappa_bucket = supported_kappas_storage.front();",
            "\tbool found_bucket = false;",
            "\tfor (int const candidate : supported_kappas_storage) {",
            "\t\tif (condition_number <= static_cast<double>(candidate) + 1e-12) {",
            "\t\t\tkappa_bucket = candidate;",
            "\t\t\tfound_bucket = true;",
            "\t\t\tbreak;",
            "\t\t}",
            "\t}",
            "\tif (!found_bucket) {",
            '\t\treturn std::unexpected(fmt::format("Matrix condition number {:.12g} exceeds the supported Pennylane inverse catalog range up to kappa = {}", condition_number, supported_kappas_storage.back()));',
            "\t}",
            "",
            "\tSelection selection{",
            "\t\t.condition_number = condition_number,",
            "\t\t.kappa_bucket = kappa_bucket,",
            "\t\t.requested_max_error = *error_it,",
            "\t\t.families = {},",
            "\t};",
            "\tselection.families.reserve(static_cast<std::size_t>(supported_errors_storage.end() - error_it));",
            "\tfor (auto it = error_it; it != supported_errors_storage.end(); ++it) {",
            "\t\tauto const* family = find(kappa_bucket, *it);",
            "\t\tif (family == nullptr) {",
            '\t\t\treturn std::unexpected(fmt::format("Internal inverse catalog error: missing family for kappa={} and epsilon={}", kappa_bucket, *it));',
            "\t\t}",
            "\t\tselection.families.emplace_back(*family);",
            "\t}",
            "\treturn selection;",
            "}",
            "",
            "}  // namespace utils::reader::inverse",
            "",
        ]
    )
    return "\n".join(lines)


def write_catalog(output: Path, families: list[Family]) -> None:
    output.parent.mkdir(parents=True, exist_ok=True)
    shards = shard_dir(output)
    shards.mkdir(parents=True, exist_ok=True)
    for stale in shards.glob("coeffs_kappa_*.cpp"):
        stale.unlink()
    (shards / SHARD_HEADER).write_text(render_shard_header(families), encoding="utf-8")
    for family in families:
        (shards / shard_name(family)).write_text(render_shard(family), encoding="utf-8")
    output.write_text(render_manifest(families), encoding="utf-8")


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--dataset", type=Path, default=DEFAULT_DATASET)
    parser.add_argument("--output", type=Path, default=DEFAULT_OUTPUT)
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    families = load_families(args.dataset)
    write_catalog(args.output, families)
    return 0


if __name__ == "__main__":
    sys.exit(main())
