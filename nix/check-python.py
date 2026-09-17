"""Smoke the native, locked Python tooling: python nix/check-python.py."""
import importlib.metadata
import json
from pathlib import Path
import tempfile

import h5py
import matplotlib
import mpmath
import nlft_qsp
import numpy as np
import pyqsp
import scipy.linalg

sources = json.loads(Path(__file__).with_name("python-sources.json").read_text())
for name, source in sources.items():
    actual = importlib.metadata.version(name)
    assert actual == source["version"], (name, actual, source["version"])
assert importlib.metadata.version("nlft-qsp") == "1.0.4"
assert np.allclose(scipy.linalg.expm(np.zeros((2, 2))), np.eye(2))
with tempfile.TemporaryDirectory(prefix="quest-qsvt-python-") as directory:
    with h5py.File(Path(directory) / "smoke.h5", "w") as handle:
        handle["matrix"] = np.eye(2)
    with h5py.File(Path(directory) / "smoke.h5", "r") as handle:
        assert np.array_equal(handle["matrix"][:], np.eye(2))
    matplotlib.use("Agg")
    from matplotlib import pyplot as plt
    plt.plot([0, 1], [0, 1])
    plt.savefig(Path(directory) / "smoke.png")
print("Native Python imports, locked versions, SciPy, HDF5 and plotting passed.")
