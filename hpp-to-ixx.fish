#!/usr/bin/env fish

function __hpp_to_ixx_usage
    printf '%s\n' \
        'Usage: hpp-to-ixx [-n|--dry-run] [directory]' \
        '' \
        'Rename every .hpp file directly inside directory to .ixx using git mv.' \
        'If directory is omitted, use the current directory.'
end

function hpp-to-ixx --description 'Rename .hpp files to .ixx using git mv'
    argparse -n hpp-to-ixx --max-args=1 h/help n/dry-run -- $argv
    or return

    if set -q _flag_help
        __hpp_to_ixx_usage
        return 0
    end

    set -l dir .
    set -q argv[1]; and set dir $argv[1]

    if not path is -d -- $dir
        printf 'hpp-to-ixx: not a directory: %s\n' (string escape -- $dir) >&2
        return 2
    end

    if not git -C $dir rev-parse --is-inside-work-tree >/dev/null 2>&1
        printf 'hpp-to-ixx: not inside a Git work tree: %s\n' (string escape -- $dir) >&2
        return 2
    end

    set -l files (path filter -f -- $dir/*.hpp)

    if test (count $files) -eq 0
        printf 'hpp-to-ixx: no .hpp files found in %s\n' (string escape -- $dir)
        return 0
    end

    # Preflight first, so we do not perform a partial rename set.
    set -l failed 0

    for old in $files
        set -l new (path change-extension ixx -- $old)

        if path is -- $new
            printf 'hpp-to-ixx: target already exists: %s\n' (string escape -- $new) >&2
            set failed 1
        end
    end

    if test $failed -ne 0
        printf 'hpp-to-ixx: refusing to rename because at least one target exists\n' >&2
        return 1
    end

    for old in $files
        set -l new (path change-extension ixx -- $old)

        set -l old_name (path basename -- $old)
        set -l new_name (path basename -- $new)

        if set -q _flag_dry_run
            printf 'git -C %s mv -- %s %s\n' \
                (string escape -- $dir) \
                (string escape -- $old_name) \
                (string escape -- $new_name)
        else
            git -C $dir mv -- $old_name $new_name
            or return $status
        end
    end
end

hpp-to-ixx $argv