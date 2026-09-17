"""Capture canonical boundary evidence for devenv/flake shell parity."""
import importlib.metadata
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys


def executable(command):
    return str(Path(shutil.which(command) or command).resolve())


def version(command):
    result = subprocess.run(command, capture_output=True, text=True, check=True)
    return (result.stdout or result.stderr).strip().splitlines()[0]


compilers = {}
for variable in ("CC", "CXX"):
    command = shlex.split(os.environ[variable])
    compilers[variable] = {
        "executable": executable(command[0]),
        "version": version(command + ["--version"]),
    }

tools = {}
for name, flag in (("cmake", "--version"), ("ninja", "--version"),
                   ("doxygen", "--version"), ("mmdc", "--version"), ("dot", "-V"),
                   ("h5ls", "--version"), ("h5dump", "--version")):
    tools[name] = {"executable": executable(name), "version": version([name, flag])}

sources = json.loads(Path(__file__).with_name("python-sources.json").read_text())
manifest = {
    "compilers": compilers,
    "cmakePrefixes": list(dict.fromkeys(filter(None, os.environ["CMAKE_PREFIX_PATH"].split(os.pathsep)))),
    "python": {"version": sys.version.split()[0], "packages": {
        name: importlib.metadata.version(name) for name in sorted([*sources, "nlft-qsp"])
    }},
    "tools": tools,
    "browser": executable(os.environ["PUPPETEER_EXECUTABLE_PATH"]),
    "css": os.environ["DOXYGEN_AWESOME_CSS_DIR"],
}
print(json.dumps(manifest, indent=2, sort_keys=True))
