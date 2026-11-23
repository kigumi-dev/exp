#!/usr/bin/env bash
# Builds and runs the libc test suite:
#   1. host gcc, freestanding+nostdlib, linked and executed
#   2. zig cc for the real x86_64-freestanding-none target, compile-only
#   3. nm check that the only undefined symbol across all objects is rt_sys_exit
set -u

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
LIBC_DIR="$(cd "$SCRIPT_DIR/.." && pwd)"
BUILD_DIR="$(mktemp -d)"
trap 'rm -rf "$BUILD_DIR"' EXIT

ZIG="${ZIG:-$HOME/Git/zig/build/stage3/bin/zig}"

GCC_FLAGS="-ffreestanding -fno-builtin -nostdlib -static -fPIE -pie -Wall -Wextra -Werror -std=c11"
ZIG_FLAGS="-target x86_64-freestanding-none -ffreestanding -fno-stack-protector -fPIE -Wall -Wextra"

overall_status=0

echo "== 1. host gcc build + run =="
cd "$LIBC_DIR" || exit 1
# shellcheck disable=SC2086
if gcc $GCC_FLAGS *_freestanding.c test/test_main.c -o "$BUILD_DIR/libc_test" 2> "$BUILD_DIR/gcc_build.log"; then
    echo "gcc build: OK"
else
    echo "gcc build: FAILED"
    cat "$BUILD_DIR/gcc_build.log"
    overall_status=1
fi

if [ -x "$BUILD_DIR/libc_test" ]; then
    "$BUILD_DIR/libc_test"
    run_rc=$?
    if [ "$run_rc" -ne 0 ]; then
        echo "test run: FAILED (exit $run_rc)"
        overall_status=1
    else
        echo "test run: OK"
    fi
fi

echo
echo "== 2. zig cc build for x86_64-freestanding-none (compile-only) =="
mkdir -p "$BUILD_DIR/zigobjs"
zig_status=0
for f in *_freestanding.c; do
    obj="$BUILD_DIR/zigobjs/${f%.c}.o"
    # shellcheck disable=SC2086
    if ! "$ZIG" cc $ZIG_FLAGS -c "$f" -o "$obj" 2> "$BUILD_DIR/zig_$f.log"; then
        echo "zig cc $f: FAILED"
        cat "$BUILD_DIR/zig_$f.log"
        zig_status=1
    fi
done
if [ "$zig_status" -eq 0 ]; then
    echo "zig cc: all files compiled OK"
else
    overall_status=1
fi

# Extra (not strictly required): compile with -fno-sanitize=undefined and show
# the diff in undefined symbols, since zig's freestanding target pulls in
# __ubsan_handle_* stubs by default that the real enclave link must avoid.
mkdir -p "$BUILD_DIR/zigobjs_nosan"
for f in *_freestanding.c; do
    # shellcheck disable=SC2086
    "$ZIG" cc $ZIG_FLAGS -fno-sanitize=undefined -c "$f" -o "$BUILD_DIR/zigobjs_nosan/${f%.c}.o" 2>/dev/null
done

echo
echo "== 3. undefined symbol check (host gcc objects) =="
mkdir -p "$BUILD_DIR/objs"
nm_status=0
for f in *_freestanding.c; do
    # shellcheck disable=SC2086
    gcc $GCC_FLAGS -c "$f" -o "$BUILD_DIR/objs/${f%.c}.o" 2> "$BUILD_DIR/nm_build_$f.log" || nm_status=1
done
ld -r "$BUILD_DIR"/objs/*.o -o "$BUILD_DIR/merged.o"
undefined_syms="$(nm -u "$BUILD_DIR/merged.o" | awk '{print $2}' | sort -u)"
echo "undefined symbols: $(echo "$undefined_syms" | tr '\n' ' ')"
if [ "$undefined_syms" = "rt_sys_exit" ]; then
    echo "undefined symbol check: OK"
else
    echo "undefined symbol check: FAILED (expected exactly rt_sys_exit)"
    overall_status=1
    nm_status=1
fi
if [ "$nm_status" -ne 0 ] && [ "$undefined_syms" = "rt_sys_exit" ]; then
    : # object build had unrelated issues but symbol check itself still ran
fi

echo
echo "== also check zig objects (informational; libgcc/ubsan helpers allowed here) =="
zig_undef="$(nm -u "$BUILD_DIR"/zigobjs_nosan/*.o 2>/dev/null | awk '{print $2}' | sort -u | tr '\n' ' ')"
echo "zig (no-sanitize) undefined symbols: $zig_undef"

echo
if [ "$overall_status" -eq 0 ]; then
    echo "ALL CHECKS PASSED"
else
    echo "SOME CHECKS FAILED"
fi
exit $overall_status
