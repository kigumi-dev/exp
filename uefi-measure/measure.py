#!/usr/bin/env python3
"""Offline reference for the Kigumi runtime code measurement.

Canonical form, independent of the load address:
  * PE headers, except the ImageBase field (UEFI rewrites it on load)
  * every non-writable section (code and read-only data), in section order
  * DIR64 relocation slots omitted

This mirrors exp/uefi-measure/main.kg `digestImage`.
"""
import hashlib
import struct
import sys

path = sys.argv[1] if len(sys.argv) > 1 else "build/BOOTX64.EFI"
data = open(path, "rb").read()

assert data[:2] == b"MZ", "not a PE"
pe = struct.unpack_from("<I", data, 0x3C)[0]
assert data[pe:pe + 4] == b"PE\0\0", "no PE signature"
nsec = struct.unpack_from("<H", data, pe + 6)[0]
opt = struct.unpack_from("<H", data, pe + 20)[0]
opt_off = pe + 24
magic = struct.unpack_from("<H", data, opt_off)[0]
assert magic in (0x10B, 0x20B), "not PE32/PE32+"
size_of_image = struct.unpack_from("<I", data, opt_off + 56)[0]
size_of_headers = struct.unpack_from("<I", data, opt_off + 60)[0]

secs = []
table = opt_off + opt
for i in range(nsec):
    s = table + i * 40
    name = data[s:s + 8].rstrip(b"\0").decode("ascii", "replace")
    vsize, va, rawsize, rawptr = struct.unpack_from("<IIII", data, s + 8)
    chars = struct.unpack_from("<I", data, s + 36)[0]
    secs.append((name, vsize, va, rawsize, rawptr, chars))

img = bytearray(size_of_image)
img[:size_of_headers] = data[:size_of_headers]
for name, vsize, va, rawsize, rawptr, chars in secs:
    n = min(rawsize, vsize)
    img[va:va + n] = data[rawptr:rawptr + n]

# DIR64 relocation targets, in .reloc order (ascending).
rel = next((s for s in secs if s[0] == ".reloc"), None)
targets = []
if rel is not None:
    _, rsize, rva, _, _, _ = rel
    p = rva
    end = rva + rsize
    while p + 8 <= end:
        page, block = struct.unpack_from("<II", img, p)
        if block < 8 or p + block > end:
            raise SystemExit("bad .reloc block")
        q = p + 8
        while q + 2 <= p + block:
            e = struct.unpack_from("<H", img, q)[0]
            if e >> 12 == 10:
                targets.append(page + (e & 0xFFF))
            q += 2
        p += block

h = hashlib.sha256()
ib = 4 if magic == 0x10B else 8
ib_off = opt_off + 24
h.update(img[:ib_off])
h.update(img[ib_off + ib:size_of_headers])
included = []
for name, vsize, va, rawsize, rawptr, chars in secs:
    if chars & 0x80000000:  # IMAGE_SCN_MEM_WRITE
        continue
    n = min(rawsize, vsize)
    start, end = va, va + n
    pos = start
    for t in targets:
        if start <= t and t + 8 <= end:
            h.update(img[pos:t])
            pos = t + 8
    h.update(img[pos:end])
    included.append(name)

print(f"file        {hashlib.sha256(data).hexdigest()}  ({len(data)} bytes)")
print(f"code        {h.hexdigest()}")
print(f"included    {' '.join(included)}")
