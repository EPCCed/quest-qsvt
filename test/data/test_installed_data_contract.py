"""Exercise installed-data validation with a controlled installation boundary."""

import argparse
import contextlib
import io
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import check_installed_data


class InstalledDataContractTests(unittest.TestCase):
    def test_unhydrated_git_lfs_pointer_is_rejected(self):
        pointer = (
            b"version https://git-lfs.github.com/spec/v1\n"
            b"oid sha256:dccb518a24395d73af9ab701a922431f4600f553e904cc57507b49863a6d30a3\n"
            b"size 970233\n"
        )
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            args = argparse.Namespace(
                build_dir=root / "build",
                prefix=root / "install",
                cmake_command=Path("cmake"),
                config="",
                dependency_prefix_path="",
                consumer_source=[],
            )

            def install_dataset(command):
                self.assertEqual(command[1], "--install")
                dataset = args.prefix / check_installed_data.PENNYLANE_DATASET
                dataset.parent.mkdir(parents=True)
                dataset.write_bytes(pointer)

            error = io.StringIO()
            with (
                patch.object(check_installed_data, "parse_args", return_value=args),
                patch.object(check_installed_data.subprocess, "check_call",
                             side_effect=install_dataset),
                contextlib.redirect_stderr(error),
            ):
                self.assertEqual(check_installed_data.main(), 1)
            self.assertIn("Git LFS pointer", error.getvalue())


if __name__ == "__main__":
    unittest.main()
