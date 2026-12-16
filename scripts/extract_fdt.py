#!/usr/bin/env python3
"""Scan vendor_boot_a.img / dtbo_a.img for Flattened Device Tree blobs and extract them."""
import os, struct, sys

OUT = '/mnt/g/ios26/device/fdt'
os.makedirs(OUT, exist_ok=True)
MAGIC = b'\xd0\x0d\xfe\xed'

def extract(path, tag):
    data = open(path, 'rb').read()
    found = []
    i = 0
    while True:
        i = data.find(MAGIC, i)
        if i < 0: break
        if i + 8 <= len(data):
            total = struct.unpack('>I', data[i+4:i+8])[0]
            if 0x1000 <= total <= 8*1024*1024 and i + total <= len(data):
                found.append((i, total))
                i += total
                continue
        i += 4
    for n, (off, size) in enumerate(found):
        p = f'{OUT}/{tag}_{n:02d}_0x{off:x}.dtb'
        open(p, 'wb').write(data[off:off+size])
        print(f'{p}  size={size}')
    return found

a = extract('/mnt/g/ios26/device/vendor_boot_a.img', 'vb')
b = extract('/mnt/g/ios26/device/dtbo_a.img', 'dtbo')
print('vendor_boot fdt blobs:', len(a), '| dtbo fdt blobs:', len(b))