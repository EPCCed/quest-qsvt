from __future__ import annotations

import hashlib
import json
import tempfile
import unittest
from pathlib import Path

import frozen_adapter_contract as frozen


def _fake_install(root: Path) -> tuple[Path, list[Path]]:
    prefix = root / "install"
    contents = {
        "lib/cmake/quest_qsvt/quest_qsvtConfig.cmake": "config",
        "lib/cmake/quest_qsvt/quest_qsvtConfigVersion.cmake": "version",
        "lib/cmake/quest_qsvt/quest_qsvtTargets.cmake": "targets",
        "include/nlft.hpp": "header",
        "include/config/eigen.hpp": "#define EIGEN_POCKETFFT_DEFAULT",
        "lib/libqsp_utils.a": "library",
    }
    files = []
    for relative, content in contents.items():
        path = prefix / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content)
        files.append(path)
    return prefix, files


def _fake_toolchain(root: Path) -> dict[str, object]:
    files = {}
    for name in ("cxx", "cmake", "ninja", "vcpkg.cmake"):
        path = root / "tools" / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(name)
        files[name] = path
    return {
        "compiler_id": "GNU",
        "compiler_version": "16.1.1",
        "compiler_target": "x86_64-linux-gnu",
        "cxx_executable": str(files["cxx"].resolve()),
        "cxx_sha256": hashlib.sha256(files["cxx"].read_bytes()).hexdigest(),
        "cmake_executable": str(files["cmake"].resolve()),
        "cmake_version": "4.1.0",
        "cmake_sha256": hashlib.sha256(files["cmake"].read_bytes()).hexdigest(),
        "ninja_executable": str(files["ninja"].resolve()),
        "ninja_version": "1.13.1",
        "ninja_sha256": hashlib.sha256(files["ninja"].read_bytes()).hexdigest(),
        "generator": "Ninja",
        "vcpkg_commit": "1" * 40,
        "vcpkg_clean": True,
        "vcpkg_toolchain_file": str(files["vcpkg.cmake"].resolve()),
        "vcpkg_toolchain_sha256": hashlib.sha256(
            files["vcpkg.cmake"].read_bytes()
        ).hexdigest(),
        "vcpkg_triplet": "x64-linux",
        "dependency_manifest_sha256": "2" * 64,
    }


def _description(generation: str, identity: str = "a" * 64) -> dict[str, object]:
    openmp = generation == "0.4"
    return {
        "schema_version": "0.4.0",
        "build_identity_sha256": identity,
        "api_generation": generation,
        "project_version": f"{generation}.0",
        "fft_backend": "pocketfft",
        "openmp_compiled": openmp,
        "uses_openmp": openmp,
        "cutoffs": (
            {
                "nlft_coefficients": 2048,
                "weiss_pointwise": 16384,
                "weiss_residual_pairs": 65536,
            }
            if openmp
            else None
        ),
        "cplusplus": 202302,
    }


class FrozenAdapterContractTests(unittest.TestCase):
    def test_exact_generations_expose_only_observable_capabilities(self) -> None:
        self.assertEqual(
            frozen.implementation_capabilities(),
            {
                "main-0.2": {
                    "commit": "a932e7e081ac3766cad19ad6f8f4b920c8fa7fcf",
                    "tree": "197677b853cb071da43dcfc2f2f4a48890f7cfd2",
                    "scopes": ["inverse_only", "forward_only"],
                    "executors": ["sequenced"],
                    "correctness": [
                        "completion_error_l2",
                        "inlft_error_l2",
                        "inlft_error_linf",
                        "forward_error_linf",
                        "gamma_count",
                    ],
                    "resource_policy": [],
                    "task_policy": [],
                },
                "serial-0.3": {
                    "commit": "37b5f974a77dceefb53f5c5f60cbc1fef13e21a3",
                    "tree": "c061a9cf7831b11745c6b362f87ec447550b408d",
                    "scopes": [
                        "inverse_only",
                        "forward_only",
                        "completion_inverse",
                        "validated_roundtrip",
                    ],
                    "executors": ["sequenced"],
                    "correctness": [
                        "completion_error_l2",
                        "inlft_error_l2",
                        "inlft_error_linf",
                        "forward_error_linf",
                        "gamma_count",
                    ],
                    "resource_policy": [
                        "policy_id",
                        "admitted",
                        "logical_work",
                        "work_limit",
                        "workspace_limit_bytes",
                    ],
                    "task_policy": [],
                },
                "openmp-0.4": {
                    "commit": "a073b3352f7d5f8ef4582f460485ca6e8cbf2f8e",
                    "tree": "589774186885fbb52253ae6c457d38e1f7859224",
                    "scopes": [
                        "inverse_only",
                        "forward_only",
                        "completion_inverse",
                        "validated_roundtrip",
                    ],
                    "executors": ["openmp"],
                    "correctness": [
                        "completion_error_l2",
                        "inlft_error_l2",
                        "inlft_error_linf",
                        "forward_error_linf",
                        "gamma_count",
                    ],
                    "resource_policy": [
                        "policy_id",
                        "admitted",
                        "logical_work",
                        "work_limit",
                        "workspace_limit_bytes",
                    ],
                    "task_policy": [
                        "coefficient_cutoff",
                        "weiss_pointwise_cutoff",
                        "weiss_residual_pair_cutoff",
                    ],
                },
            },
        )

    def test_strict_stamp_binds_frozen_install_and_adapter_sources(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            binary = root / "adapter"
            binary.write_bytes(b"adapter")
            prefix, packages = _fake_install(root)
            source = root / "api_0_2.cpp"
            source.write_text("source")

            stamp = frozen.make_build_stamp(
                build_id="main-0.2-pocketfft",
                implementation_id="main-0.2",
                implementation_commit="a932e7e081ac3766cad19ad6f8f4b920c8fa7fcf",
                implementation_tree="197677b853cb071da43dcfc2f2f4a48890f7cfd2",
                source_clean_before=True,
                source_clean_after=True,
                install_prefix=prefix,
                package_version="0.2.0",
                package_files=packages,
                adapter_sources=[source],
                configure_command=["cmake", "-S", "adapter"],
                toolchain=_fake_toolchain(root),
                executable=binary,
                description=_description("0.2"),
            )

            frozen.validate_build_stamp(stamp)
            changed = json.loads(json.dumps(stamp))
            changed["adapter"]["files"][0]["sha256"] = "0" * 64
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "adapter source"):
                frozen.validate_build_stamp(changed)

            changed = json.loads(json.dumps(stamp))
            changed["frozen_source"]["clean_after"] = False
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "clean"):
                frozen.validate_build_stamp(changed)

            self.assertEqual(
                stamp["executable"]["sha256"],
                hashlib.sha256(binary.read_bytes()).hexdigest(),
            )

            crossed = json.loads(json.dumps(stamp))
            crossed["implementation_id"] = "serial-0.3"
            with self.assertRaisesRegex(
                frozen.FrozenAdapterError, "capability|source"
            ):
                frozen.validate_build_stamp(crossed)

            source.write_text("mutated after stamp")
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "live file"):
                frozen.validate_build_stamp(stamp)

    def test_stamp_requires_complete_installed_package_and_exact_backend(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            binary = root / "adapter"
            binary.write_bytes(b"adapter")
            prefix, packages = _fake_install(root)
            source = root / "api_0_3.cpp"
            source.write_text("source")
            stamp = frozen.make_build_stamp(
                build_id="serial-0.3-pocketfft",
                implementation_id="serial-0.3",
                implementation_commit="37b5f974a77dceefb53f5c5f60cbc1fef13e21a3",
                implementation_tree="c061a9cf7831b11745c6b362f87ec447550b408d",
                source_clean_before=True,
                source_clean_after=True,
                install_prefix=prefix,
                package_version="0.3.0",
                package_files=packages,
                adapter_sources=[source],
                configure_command=["cmake", "-S", "adapter"],
                toolchain=_fake_toolchain(root),
                executable=binary,
                description=_description("0.3"),
            )

            missing = json.loads(json.dumps(stamp))
            missing["install"]["files"] = [
                record
                for record in missing["install"]["files"]
                if record["role"] != "generated_backend"
            ]
            missing["install"]["bundle_sha256"] = frozen._canonical_sha256(
                missing["install"]["files"]
            )
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "incomplete"):
                frozen.validate_build_stamp(missing)

            wrong_backend = json.loads(json.dumps(stamp))
            wrong_backend["install"]["fft_backend"] = "fftw"
            with self.assertRaisesRegex(frozen.FrozenAdapterError, "identity"):
                frozen.validate_build_stamp(wrong_backend)

    def test_exact_package_configure_command_is_generation_and_runtime_bound(self) -> None:
        command = frozen.adapter_configure_command(
            generation="0.3",
            source=Path("/adapter/api_0_3"),
            build=Path("/build/api_0_3"),
            prefix=Path("/install/api_0_3"),
            toolchain=Path("/vcpkg/scripts/buildsystems/vcpkg.cmake"),
            installed=Path("/vcpkg-installed"),
            triplet="x64-linux",
            identity_sha256="a" * 64,
        )
        self.assertIn("-DQUEST_QSVT_ADAPTER_API=0.3", command)
        self.assertIn("-Dquest_qsvt_DIR=/install/api_0_3/lib/cmake/quest_qsvt", command)
        self.assertIn("-DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=ON", command)
        self.assertIn("-DBUILD_SHARED_LIBS=OFF", command)
        self.assertNotIn("0.2", " ".join(command))

        openmp = frozen.adapter_configure_command(
            generation="0.4",
            source=Path("/adapter/api_0_4"),
            build=Path("/build/api_0_4"),
            prefix=Path("/install/api_0_4"),
            toolchain=Path("/vcpkg/scripts/buildsystems/vcpkg.cmake"),
            installed=Path("/vcpkg-installed"),
            triplet="x64-linux",
            identity_sha256="b" * 64,
        )
        self.assertIn("-DCMAKE_DISABLE_FIND_PACKAGE_OpenMP=OFF", openmp)


if __name__ == "__main__":
    unittest.main()
