#!/usr/bin/env bash
# Build the Kigumi UEFI demo, boot it twice under QEMU/OVMF at different
# memory sizes (different load addresses), and check that the runtime's
# code measurement equals the offline reference.
set -euo pipefail
cd "$(dirname "$0")"

KIGUMI=${KIGUMI:-/home/hayao/Git/kigumi/kigumi}
ZIG=${ZIG:-zig}
QEMU=${QEMU:-qemu-system-x86_64}
OVMF=${OVMF:-}
if [ -z "$OVMF" ]; then
    for f in /usr/share/ovmf/OVMF.fd /usr/share/OVMF/OVMF_CODE.fd /usr/share/OVMF/OVMF_CODE_4M.fd; do
        if [ -f "$f" ]; then OVMF=$f; break; fi
    done
fi
[ -n "$OVMF" ] || { echo "OVMF firmware not found (set OVMF=...)"; exit 1; }

mkdir -p build esp/EFI/BOOT

echo "== build archive (reproducible) =="
"$KIGUMI" build --no-local --reproducible --target x86_64-uefi -o build/kigumi.a .

echo "== compile shim =="
"$ZIG" cc -target x86_64-uefi -ffreestanding -fno-stack-protector \
    -fno-sanitize=all -mno-red-zone -c shim.c -o build/shim.obj

echo "== link BOOTX64.EFI (deterministic) =="
"$ZIG" lld-link /Brepro /subsystem:efi_application /entry:efi_main \
    /nodefaultlib /machine:x64 \
    /out:build/BOOTX64.EFI build/shim.obj build/kigumi.a

cp build/BOOTX64.EFI esp/EFI/BOOT/BOOTX64.EFI

echo "== offline reference =="
python3 measure.py build/BOOTX64.EFI | tee build/reference.txt
REF=$(awk '$1 == "code" { print $2 }' build/reference.txt)
[ -n "$REF" ] || { echo "no reference measurement"; exit 1; }

for MEM in 256 512; do
    echo "== boot -m $MEM =="
    LOG="build/serial-$MEM.log"
    rm -f "$LOG"
    set +e
    timeout 120 "$QEMU" -machine q35 -cpu max -m "$MEM" -bios "$OVMF" \
        -drive format=raw,file=fat:rw:esp \
        -device isa-debug-exit,iobase=0x501,iosize=0x04 \
        -serial "file:$LOG" -display none -no-reboot >/dev/null 2>&1
    rc=$?
    set -e
    if [ "$rc" -ne 0 ] && [ "$rc" -ne 1 ]; then
        echo "qemu failed for -m $MEM (rc=$rc)"
        cat "$LOG" 2>/dev/null || true
        exit 1
    fi
    grep -E "IMAGE base|MEASURE-CODE|MEASURE-TEXT|TASK|EFI-RET" "$LOG"
    grep -q "EFI-RET" "$LOG" || { echo "guest did not finish"; exit 1; }
    GOT=$(awk '/MEASURE-CODE sha256=/ { sub("MEASURE-CODE sha256=", ""); print }' "$LOG")
    if [ "$GOT" != "$REF" ]; then
        echo "MISMATCH: runtime $GOT != offline $REF"
        exit 1
    fi
done

echo "== tamper check =="
cp build/BOOTX64.EFI build/BOOTX64.tampered.EFI
python3 - <<'PY'
import struct
p = "build/BOOTX64.tampered.EFI"
d = bytearray(open(p, "rb").read())
pe = struct.unpack_from("<I", d, 0x3C)[0]
d[pe + 8] ^= 0xFF  # TimeDateStamp, inside the measured headers
open(p, "wb").write(d)
PY
cp build/BOOTX64.tampered.EFI esp/EFI/BOOT/BOOTX64.EFI
rm -f build/serial-tamper.log
set +e
timeout 120 "$QEMU" -machine q35 -cpu max -m 256 -bios "$OVMF" \
    -drive format=raw,file=fat:rw:esp \
    -device isa-debug-exit,iobase=0x501,iosize=0x04 \
    -serial "file:build/serial-tamper.log" -display none -no-reboot >/dev/null 2>&1
set -e
BAD=$(awk '/MEASURE-CODE sha256=/ { sub("MEASURE-CODE sha256=", ""); print }' build/serial-tamper.log)
cp build/BOOTX64.EFI esp/EFI/BOOT/BOOTX64.EFI
if [ -z "$BAD" ] || [ "$BAD" = "$REF" ]; then
    echo "tamper not detected (runtime $BAD, reference $REF)"
    exit 1
fi
echo "tamper detected: $BAD != $REF"

echo "PASS: runtime measurement == offline reference at two load addresses; tamper detected"
