#!/usr/bin/env bash
# Load the devenv development environment into a CLion toolchain.
#
# In CLion open Settings > Build, Execution, Deployment > Toolchains, add a
# System toolchain, choose "Add environment > From file" and select this file,
# or clion-devenv.fish when the login shell is fish: CLion sources the file
# with the login shell. Run directly, this script prints the environment as
# fish commands for clion-devenv.fish.

# A desktop-launched CLion may not inherit the Nix profile PATH.
if ! command -v devenv >/dev/null 2>&1; then
	PATH="$HOME/.nix-profile/bin:/nix/var/nix/profiles/default/bin:$PATH"
fi

if [[ ${BASH_SOURCE[0]} != "$0" ]]; then
	eval "$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && devenv print-dev-env)"
	return
fi

cd -- "$(dirname -- "$0")/.." && eval "$(devenv print-dev-env)" >/dev/null || exit
for name in $(compgen -e); do
	case $name in PWD | OLDPWD | SHLVL | _) continue ;; esac
	value=${!name//\\/\\\\}
	printf "export %s='%s'\n" "$name" "${value//\'/\\\'}"
done
