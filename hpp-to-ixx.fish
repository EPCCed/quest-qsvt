#!/usr/bin/env fish

# Usage:
#   ./hpp-to-ixx.fish [directory]
#
# If no directory is given, use the current directory.

set -l dir .
if test (count $argv) -ge 1
    set dir $argv[1]
end

if not test -d "$dir"
    echo "error: '$dir' is not a directory" >&2
    exit 2
end

set -l files $dir/*.hpp

if test (count $files) -eq 0
    echo "No .hpp files found in '$dir'"
    exit 0
end

for old in $files
    set -l new (path change-extension ixx "$old")

    if test -e "$new"
        echo "Skipping '$old': '$new' already exists" >&2
        continue
    end

    echo "git mv -- '$old' '$new'"
    git mv -- "$old" "$new"; or exit $status
end
