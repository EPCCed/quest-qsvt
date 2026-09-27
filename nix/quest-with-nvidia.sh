#!/usr/bin/env bash
set -euo pipefail

if (( $# == 0 )); then
  printf '%s\n' 'quest-with-nvidia: expected a command to run' >&2
  exit 2
fi

driver_dir=""
if [[ ${QUEST_NVIDIA_DRIVER_DIR+x} ]]; then
  if [[ -d ${QUEST_NVIDIA_DRIVER_DIR} && -f ${QUEST_NVIDIA_DRIVER_DIR}/libcuda.so.1 ]]; then
    driver_dir=${QUEST_NVIDIA_DRIVER_DIR}
  else
    printf 'quest-with-nvidia: QUEST_NVIDIA_DRIVER_DIR must contain libcuda.so.1: %s\n' \
      "${QUEST_NVIDIA_DRIVER_DIR}" >&2
    exit 1
  fi
else
  for candidate in /run/opengl-driver/lib /usr/lib64 \
                   /usr/lib/x86_64-linux-gnu /usr/lib/aarch64-linux-gnu; do
    if [[ -f $candidate/libcuda.so.1 ]]; then
      driver_dir=$candidate
      break
    fi
  done
  if [[ -z $driver_dir ]]; then
    printf '%s\n' 'quest-with-nvidia: no host NVIDIA driver found (libcuda.so.1); set QUEST_NVIDIA_DRIVER_DIR' >&2
    exit 1
  fi
fi

# Resolve a relative override before making links inside the temporary directory.
driver_dir=$(cd -- "$driver_dir" && pwd -P)
private_dir=$(mktemp -d "${TMPDIR:-/tmp}/quest-nvidia.XXXXXXXX")
# shellcheck disable=SC2329 # Invoked through the EXIT trap.
cleanup() {
  rm -rf -- "$private_dir"
}
trap cleanup EXIT

# Link only driver libraries. In particular, never expose host libstdc++, libc,
# or libm to the packaged command through this directory.
for pattern in 'libcuda.so*' 'libnvidia-ml.so*' \
               'libnvidia-ptxjitcompiler.so*' 'libnvidia-nvvm*.so*' \
               'libnvidia-gpucomp.so*' 'libnvidia-pkcs11*.so*' \
               'libnvidia-tileiras.so*'; do
  for source in "$driver_dir"/$pattern; do
    [[ -f $source ]] || continue
    ln -s -- "$source" "$private_dir/${source##*/}"
  done
done

# Omit empty inherited components: each would make the loader search the
# current working directory.
IFS=: read -r -a inherited_paths <<< "${LD_LIBRARY_PATH-}"
loader_path=$private_dir
for path_entry in "${inherited_paths[@]}"; do
  if [[ -n $path_entry ]]; then
    loader_path+=":$path_entry"
  fi
done
export LD_LIBRARY_PATH=$loader_path

child_pid=""
# shellcheck disable=SC2329 # Invoked through the INT and TERM traps.
on_signal() {
  local signal_name=$1
  trap - INT TERM
  if [[ -n $child_pid ]]; then
    kill -s "$signal_name" "$child_pid" 2>/dev/null || true
    wait "$child_pid" 2>/dev/null || true
  fi
  if [[ $signal_name == INT ]]; then
    exit 130
  fi
  exit 143
}
trap 'on_signal INT' INT
trap 'on_signal TERM' TERM

# Bash otherwise gives asynchronous commands /dev/null on stdin and makes
# them ignore SIGINT. Reset SIGINT in the child shell before replacing it with
# the requested command, while keeping the wrapper able to forward signals.
(trap - INT; exec "$@") <&0 &
child_pid=$!
set +e
wait "$child_pid"
status=$?
set -e
exit "$status"
