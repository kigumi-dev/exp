#!/usr/bin/env bash
# Reports symbols a Kigumi enclave archive still needs from outside trts.
#
# Why not just link it: the link error arrives at the end of a long build and says
# nothing about where the definition belongs. The archive already carries trts/libc
# and the entry stub, so its remaining external symbols should be exactly the ones
# the linker script defines; anything else is a libc function the Kigumi runtime
# started calling.
#
#   usage: trts/check_symbols.sh <enclave.a>
set -euo pipefail

archive=${1:-}
if [ -z "$archive" ] || [ ! -f "$archive" ]; then
    echo "usage: $0 <enclave.a>" >&2
    exit 2
fi

trts=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT

grep -v '^#' "$trts/freestanding_symbols.txt" | grep -v '^$' | sort -u > "$work/declared"
nm --undefined-only "$archive" | awk '$1 == "U" {print $2}' | sort -u > "$work/needed"
nm --defined-only "$archive" | awk '$2 ~ /^[A-Za-z]$/ {print $3}' | sort -u > "$work/inside"
comm -23 "$work/needed" "$work/inside" > "$work/external"

extra=$(comm -13 "$work/declared" "$work/external")
gone=$(comm -23 "$work/declared" "$work/external")

status=0
if [ -n "$extra" ]; then
    status=1
    echo "the Kigumi runtime needs symbols trts does not provide:" >&2
    for sym in $extra; do
        echo "  $sym" >&2
    done
    cat >&2 <<'HINT'

Implement each one in trts/libc (a real implementation if enclave code can reach it,
a stub that fails loudly if it cannot), declare it in trts/libc/libc.h, and report it
so the kigumi side can keep the freestanding symbol set declared and tested
(docs/handoff_2026-09-07.md §3.7-11).
HINT
fi
if [ -n "$gone" ]; then
    echo "declared but no longer needed (drop from trts/freestanding_symbols.txt):" >&2
    for sym in $gone; do
        echo "  $sym" >&2
    done
fi
[ $status -eq 0 ] && echo "external symbols match trts/freestanding_symbols.txt"
exit $status
