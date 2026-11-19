#!/usr/bin/env python3
"""Admit a protocol child of the separately owned release guard."""
import fcntl
import json
import os
from pathlib import Path
import re

LOCK = Path('/tmp/quest-qsvt-release-build.lock')


def require(args) -> dict:
    if not 1 <= args.jobs <= 2147483647 or not 0 < args.memory_high_gib <= args.memory_max_gib or args.memory_swap_max_gib < 0:
        raise RuntimeError('invalid resource policy: positive jobs, 0 < high <= max and nonnegative swap required')
    if not os.environ.get('IN_NIX_SHELL') and not os.environ.get('DEVENV_ROOT'):
        raise RuntimeError('enter the ordinary project nix develop or devenv shell')
    limits = {'memory.high': args.memory_high_gib * 1024**3,
              'memory.max': args.memory_max_gib * 1024**3,
              'memory.swap.max': args.memory_swap_max_gib * 1024**3}
    relative = next(line[3:] for line in Path('/proc/self/cgroup').read_text().splitlines()
                    if line.startswith('0::'))
    scope = Path('/sys/fs/cgroup') / relative.lstrip('/')
    if not re.fullmatch(r'quest-qsvt-measure-[0-9a-f]{32}\.scope', scope.name):
        raise RuntimeError('release command requires a fresh owned bounded scope')
    if any((scope / key).read_text().strip() != str(value) for key, value in limits.items()):
        raise RuntimeError('release scope memory limits differ from the selected policy')
    available = next(int(line.split()[1]) * 1024
                     for line in Path('/proc/meminfo').read_text().splitlines()
                     if line.startswith('MemAvailable:'))
    if available < 3 * 1024**3:
        raise RuntimeError('host headroom below 3 GiB')
    invocation = json.loads((args.guard_receipt / 'invocation.json').read_text())
    if invocation['scope'] != str(scope):
        raise RuntimeError('guard receipt does not name this scope')
    if invocation['cwd'] != str(Path.cwd().resolve()):
        raise RuntimeError('guard receipt does not name this checkout')
    if any(invocation['before'].get(key) != value for key, value in limits.items()):
        raise RuntimeError('guard receipt memory limits differ from the selected policy')
    monitor_command = (Path('/proc') / str(invocation['monitor_pid']) / 'cmdline').read_bytes().split(b'\0')
    if os.fsencode(args.guard_tool.resolve(strict=True)) not in monitor_command:
        raise RuntimeError('guard receipt monitor does not run the selected guard program')
    temporary = json.loads((args.guard_receipt / 'temporary-directory.json').read_text())
    tmp = Path(os.environ['TMPDIR']).resolve(strict=True)
    if str(tmp) != temporary['path']:
        raise RuntimeError('TMPDIR differs from the guard-validated disk directory')
    with LOCK.open('r') as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            pass
        else:
            fcntl.flock(lock, fcntl.LOCK_UN)
            raise RuntimeError('shared release lock is not held')
    for key, value in (('CMAKE_BUILD_PARALLEL_LEVEL', str(args.jobs)), ('CTEST_PARALLEL_LEVEL', '1')):
        if os.environ.get(key) != value:
            raise RuntimeError(f'{key} must equal {value}')
    if os.environ.get('QUEST_RELEASE_ITERATIVE_CACHE') != '0' or os.environ.get('CCACHE_DISABLE') != '1':
        raise RuntimeError('release guard must disable the compiler cache')
    if any(os.environ.get(key) for key in ('CMAKE_C_COMPILER_LAUNCHER', 'CMAKE_CXX_COMPILER_LAUNCHER')):
        raise RuntimeError('release guard must clear ambient compiler launchers')
    return {'scope': str(scope), 'limits': limits, 'TMPDIR': str(tmp),
            'lock': str(LOCK), 'host_available_bytes': available, 'compile_jobs': args.jobs,
            'guard_receipt': str(args.guard_receipt)}
