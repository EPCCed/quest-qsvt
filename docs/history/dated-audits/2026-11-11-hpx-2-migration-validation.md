# HPX 2.0 migration validation, 2026-11-11

This records the dependency migration in `quest-qsvt-ewh.14`. The existing
future/executor graph, concrete executor types, C++23 consumer requirement,
and caller-owned runtime are retained. Scheduling consolidation and feature
experiments belong to later release work; this audit makes no performance
claim.

The implementation checkpoint has package-build and source-review evidence.
Project compilation, runtime tests, and installed-consumer validation have not
yet run on HPX 2.0; this checkpoint is not release qualification.

## Dependency identity

Both `flake.lock` and `devenv.lock` retain Nixpkgs revision
`4fe25e12eb9f4c744966dd3de5a05246cf098601`. The shared
[`nix/environment.nix`](../../../nix/environment.nix) selects HPX 2.0.0,
jemalloc 5.4.0, and external stdexec revision
`04de75de5807e73a229acf047c6976575e313359`. The HPX source hash is
`sha256-9ot3584DGSbT2Bqp0ejS8KyWzQn0fy1aYHcQ6TP1Bho=`; the stdexec source
hash is `sha256-uknI66hVGD6GOPSnWwXpRaWHQCMNnPKXMv+7e5HjHhs=`.

The evaluated `devenv` and flake shell `CMAKE_PREFIX_PATH` values match
exactly (20 package prefixes). HPX CMake dependency fetching, C++ modules,
and networking are disabled. HPX is a host runtime even when an independently
selected QuEST variant uses CUDA. The external stdexec headers receive HPX's
host atomic compatibility patch; the installed HPX CMake module propagates
`STDEXEC_NO_CUDA_STD_ATOMIC` to consumers. stdexec's installed license and Nix
metadata both identify Apache 2.0 with the LLVM exception.

The Linux HPX package built successfully using GCC 16.2.0 and libstdc++.
The derivation is
`cbpxfz6wy8lfd0iw224g48as0ibfsmdq-hpx-2.0.0.drv`, with output
`ay2b1mvmwiz6bq3pxzrzx39pvpf75lia-hpx-2.0.0`.
The installed configuration records the external stdexec root and jemalloc
root. Library resolution finds jemalloc 5.4.0 and GCC 16.2.0's libstdc++ with
no missing dependencies. This checks dependency resolution; it does not
measure allocation performance or prove process-wide malloc interposition.

Both project configuration and the installed package now require HPX 2.0 or
newer. The version-floor negative check rejected the previous HPX 1.11
installation. The C++23 configure probe is compile/link evidence only;
explicit runtime evidence is required separately because its startup block
is guarded by `argc == 0`.

## Reproduction environment

All compilation, including configure probes and installed consumers, uses a
single shared `flock /tmp/quest-qsvt-release-build.lock`, followed by
`systemd-run --user --scope -p MemoryHigh=24G -p MemoryMax=28G
-p MemorySwapMax=2G`. Builds use two jobs; nested consumer builds inherit
`CMAKE_BUILD_PARALLEL_LEVEL=2`. No competing heavy build is allowed.

This host realized the pinned shell in a repository-local Nix store so Nix
dependency compilation also remained inside the memory scope. The session
wrapper `/tmp/quest-qsvt-release-hpx2-env` selects that exact shell and its
already realized Bash. The older session wrapper selects HPX 1.11 and is not
valid migration evidence. The local wrapper is a session convenience; the
committed flake and devenv definitions are the reproducible dependency source.

Portable CPU configurations explicitly set
`CMAKE_DISABLE_FIND_PACKAGE_MPI=ON` to avoid unrelated host MPICH discovery.
Core configuration additionally sets `quest_qsvt_ENABLE_QUEST=OFF` and
`CMAKE_DISABLE_FIND_PACKAGE_QuEST=ON`. Compiler and QuEST variants use distinct,
fresh build directories under `out/build/`.

## Coverage limits

Darwin's HPX derivation was evaluated, but no macOS compilation or runtime
check was performed. GPU, MPI, multi-node, C++ modules, and other compiler or
standard-library configurations are not runtime validated by this migration.
The existing figure-rendering drift is tracked separately by
`quest-qsvt-nzx`; it is outside the dependency migration.
