"""Exercise lock parity, including rejection through the normal shared entry."""
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

root = Path(__file__).resolve().parent.parent
with tempfile.TemporaryDirectory(prefix="quest-qsvt-locks-") as directory:
    fixture = Path(directory)
    shutil.copytree(root / "nix", fixture / "nix")
    for name in ("devenv.lock", "flake.lock"):
        shutil.copyfile(root / name, fixture / name)
    command = ["nix", "eval", "--impure", "--expr", f"import {fixture}/nix/check-locks.nix"]
    subprocess.run(command, check=True, capture_output=True)
    for field in ("rev", "narHash"):
        lock = json.loads((root / "flake.lock").read_text())
        lock["nodes"]["nixpkgs"]["locked"][field] = "mismatched-lock"
        (fixture / "flake.lock").write_text(json.dumps(lock))
        result = subprocess.run(command, capture_output=True)
        assert result.returncode != 0 and b"assert" in result.stderr, result.stderr.decode()
        # No pkgs fields are usable: the normal environment must fail first at
        # the lock guard, before dependency evaluation or build realization.
        normal = command[:-1] + [f"import {fixture}/nix/environment.nix {{ pkgs = {{}}; }}"]
        result = subprocess.run(normal, capture_output=True)
        assert result.returncode != 0 and b"assert" in result.stderr, result.stderr.decode()
print("Lock rev/hash parity and normal-entry drift rejection passed.")
