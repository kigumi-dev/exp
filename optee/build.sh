#!/bin/sh
set -eu

ROOT=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
KIGUMI=${KIGUMI:-kigumi}
CROSS_COMPILE=${CROSS_COMPILE:-aarch64-linux-gnu-}
TA_DEV_KIT_DIR=${TA_DEV_KIT_DIR:?set TA_DEV_KIT_DIR to export-ta_arm64}
HOST_CC=${HOST_CC:-${CROSS_COMPILE}gcc}
LIBTEEC_DIR=${LIBTEEC_DIR:-}
LIBTEEC_INCLUDE=${LIBTEEC_INCLUDE:-${LIBTEEC_DIR:+$LIBTEEC_DIR/include}}
LIBTEEC_LIB=${LIBTEEC_LIB:-${LIBTEEC_DIR:+$LIBTEEC_DIR/lib}}
BUILD_DIR=${BUILD_DIR:-$ROOT/examples/hello/build}
TA_UUID=7b6f3a10-2f4c-4d8e-9a51-3c772b11640a

if [ ! -f "$TA_DEV_KIT_DIR/mk/ta_dev_kit.mk" ]; then
    echo "TA_DEV_KIT_DIR does not contain mk/ta_dev_kit.mk" >&2
    exit 1
fi
TA_DEV_KIT_DIR=$(CDPATH='' cd -- "$TA_DEV_KIT_DIR" && pwd)
if { [ -n "$LIBTEEC_INCLUDE" ] && [ -z "$LIBTEEC_LIB" ]; } ||
   { [ -z "$LIBTEEC_INCLUDE" ] && [ -n "$LIBTEEC_LIB" ]; }; then
    echo "set both LIBTEEC_INCLUDE and LIBTEEC_LIB, or LIBTEEC_DIR" >&2
    exit 1
fi
mkdir -p "$BUILD_DIR/ta"
BUILD_DIR=$(CDPATH='' cd -- "$BUILD_DIR" && pwd)

printf '%s\n' "kigumi archive"
"$KIGUMI" build --target aarch64-freestanding --sys none \
    -o "$BUILD_DIR/libkg.a" "$ROOT/examples/hello/app"

printf '%s\n' "TA link and sign"
set --
if [ -n "${TA_SIGN_KEY:-}" ]; then
    TA_SIGN_KEY=$(CDPATH='' cd -- "$(dirname -- "$TA_SIGN_KEY")" && pwd)/$(basename -- "$TA_SIGN_KEY")
    set -- "TA_SIGN_KEY=$TA_SIGN_KEY"
fi
make -C "$ROOT/examples/hello/ta" \
    TA_DEV_KIT_DIR="$TA_DEV_KIT_DIR" CROSS_COMPILE="$CROSS_COMPILE" \
    COMPILER=gcc O="$BUILD_DIR/ta" KG_ARCHIVE_DIR="$BUILD_DIR" "$@"

if [ -n "$LIBTEEC_INCLUDE" ]; then
    printf '%s\n' "host client"
    "$HOST_CC" -Wall -Wextra -Werror -I"$LIBTEEC_INCLUDE" \
        "$ROOT/examples/hello/host/host.c" \
        -L"$LIBTEEC_LIB" -lteec -lpthread -o "$BUILD_DIR/hello"
    printf 'Host: %s/hello\n' "$BUILD_DIR"
else
    printf '%s\n' "Host client skipped: set LIBTEEC_DIR or LIBTEEC_INCLUDE and LIBTEEC_LIB"
fi

printf 'TA: %s/ta/%s.ta\n' "$BUILD_DIR" "$TA_UUID"
printf 'Install it as /lib/optee_armtz/%s.ta\n' "$TA_UUID"
