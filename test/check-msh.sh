#!/bin/sh

set -eu

mode=$1
mesher=$2
test_dir=$(dirname "$0")
work_dir=$(mktemp -d)
trap 'rm -rf "$work_dir"' EXIT
trap 'exit 1' HUP INT TERM

# A flat 5-by-5 cloud with five Z levels gives one-grid-step offsets.
awk 'BEGIN {
    for (y = 0; y < 5; y++)
        for (x = 0; x < 5; x++)
            print x, y, 0
}' > "$work_dir/flat.xyz"

set -- --xpoints 5 --ypoints 5 --zpoints 5 --depth -4 --in "$work_dir/flat.xyz"

check_outside_center()
{
    if ! grep -Fq 'Double-couple center is outside the mesh volume' "$work_dir/error.log"; then
        cat "$work_dir/error.log" >&2
        exit 1
    fi
}

case "$mode" in
    sequential)
        for format in msh msh4; do
            "$mesher" "$@" --mesh "$format" --double-couple 2 2 -2 \
                --out "$work_dir/$format.msh" > /dev/null
            awk -v mode="$format" -v rank=-1 -v couple=1 \
                -f "$test_dir/check-msh.awk" "$work_dir/$format.msh"
            "$mesher" "$@" --mesh "$format" --double-couple 2.25 2.25 -2.25 \
                --out "$work_dir/snapped-$format.msh" > "$work_dir/snapped.log"
            grep -Fq 'Snapped hypocenter :: node 63 at (2, 2, -2)' "$work_dir/snapped.log"
            cmp "$work_dir/$format.msh" "$work_dir/snapped-$format.msh"
        done

        if "$mesher" "$@" --mesh msh --double-couple 2 2 0.25 \
            --out "$work_dir/missing.msh" > "$work_dir/error.log" 2>&1; then
            echo "Expected the sequential mesher to reject a center above the surface" >&2
            exit 1
        fi
        check_outside_center
        test ! -e "$work_dir/missing.msh"
        ;;
    arcane)
        set -- "$@" --format arcane --partition_x 2 --partition_y 1 --partition_z 1
        mkdir "$work_dir/plain" "$work_dir/couple" "$work_dir/snapped" "$work_dir/sloped" "$work_dir/missing"
        awk '{ print $1, $2, $1 }' "$work_dir/flat.xyz" > "$work_dir/sloped.xyz"

        mpirun --oversubscribe -np 2 "$mesher" "$@" --out "$work_dir/plain" > /dev/null
        mpirun --oversubscribe -np 2 "$mesher" "$@" --double-couple 2 2 -2 \
            --out "$work_dir/couple" > /dev/null
        mpirun --oversubscribe -np 2 "$mesher" "$@" --double-couple 2.25 2.25 -2.25 \
            --out "$work_dir/snapped" > "$work_dir/snapped.log"
        grep -Fq 'Snapped hypocenter :: node 63 at (2, 2, -2)' "$work_dir/snapped.log"
        mpirun --oversubscribe -np 2 "$mesher" "$@" --in "$work_dir/sloped.xyz" \
            --double-couple 2.25 2.25 -1.25 --out "$work_dir/sloped" > "$work_dir/sloped.log"
        grep -Fq 'Snapped hypocenter :: node 63 at (2, 2, -1)' "$work_dir/sloped.log"

        for rank in 0 1; do
            file=$(printf 'CPU%05d.msh' "$rank")
            awk -v mode=arcane -v rank="$rank" -v couple=0 \
                -f "$test_dir/check-msh.awk" "$work_dir/plain/$file"
            awk -v mode=arcane -v rank="$rank" -v couple=1 \
                -f "$test_dir/check-msh.awk" "$work_dir/couple/$file"
            cmp "$work_dir/couple/$file" "$work_dir/snapped/$file"
            awk -v mode=arcane -v rank="$rank" -v couple=1 -v slope=1 \
                -f "$test_dir/check-msh.awk" "$work_dir/sloped/$file"
        done

        if mpirun --oversubscribe -np 2 "$mesher" "$@" --double-couple 2 2 0.25 \
            --out "$work_dir/missing" > "$work_dir/error.log" 2>&1; then
            echo "Expected Arcane mode to reject a center above the surface" >&2
            exit 1
        fi
        check_outside_center
        set -- "$work_dir/missing/"*.msh
        test ! -e "$1"
        ;;
    *)
        echo "Unknown mesh test mode: $mode" >&2
        exit 1
        ;;
esac

echo "Checked $mode double-couple snapping and rejection outside the mesh"
