#!/usr/bin/env python3
"""Inspect miro root images and replace only the XNUP ramdisk."""
import argparse
import hashlib
from pathlib import Path
import struct
import sys
import zlib

BLOCK = 4096
ROOT_SIZE = 6144 * BLOCK
MAX_INPUT = 128 * 1024 * 1024
PREFIX = 176 + 0x300000


def require(ok, message):
    if not ok:
        raise ValueError(message)


def read(path):
    with path.open("rb") as file:
        data = file.read(MAX_INPUT + 1)
    require(len(data) <= MAX_INPUT, "input exceeds 128 MiB")
    return data


def payload(data):
    if data.startswith(b"ANDROID!"):
        require(len(data) >= BLOCK, "short boot header")
        size, = struct.unpack_from("<I", data, 8)
        require(BLOCK + size <= len(data), "truncated kernel")
        gz = zlib.decompressobj(31)
        blob = gz.decompress(data[BLOCK:BLOCK + size], MAX_INPUT)
        require(gz.eof, "oversized or truncated gzip")
        data = blob[PREFIX:]
    require(data.startswith(b"XNUP") and len(data) >= 8, "expected miro XNUP")
    require(struct.unpack_from("<I", data, 4)[0] == len(data) - 8, "bad XNUP size")
    pos = 8
    found = None
    while pos + 24 <= len(data):
        header = data[pos:pos + 24]
        pos += 24
        if header == bytes(24):
            require(pos == len(data) and found is not None, "missing ramdisk or trailing data")
            return data, found
        name, size, _ = struct.unpack("<16sII", header)
        end = pos + size
        require(name[0] and end <= len(data), "invalid XNUP entry")
        if name.rstrip(b"\0") == b"ramdisk":
            require(found is None and size == ROOT_SIZE, "duplicate or non-24 MiB ramdisk")
            found = slice(pos, end)
        pos = end + (-size % 16)
    raise ValueError("missing XNUP terminator")


def checksum(block):
    a = b = 0
    mod = 0xffffffff
    for word, in struct.iter_unpack("<I", block[8:]):
        a += word
        b += a
    low = mod - (a + b) % mod
    high = mod - (a + low) % mod
    return struct.pack("<II", low, high) == block[:8]


def verify(root, expected=None):
    require(len(root) == ROOT_SIZE, "expected a 24 MiB root")
    require(struct.unpack_from("<4sIQ", root, 32) == (b"NXSB", BLOCK, 6144)
            and checksum(root[:BLOCK]), "invalid container superblock")
    require(any(root[i+32:i+36] == b"APSB" and root[i+704:i+713] == b"annibale\0"
                and checksum(root[i:i+BLOCK]) for i in range(0, len(root), BLOCK)),
            "no valid annibale volume superblock")
    digest = hashlib.sha256(root).hexdigest()
    require(expected is None or digest == expected.lower(), "root SHA-256 mismatch")
    return digest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="root.apfs, standalone XNUP or miro boot.img")
    parser.add_argument("--sha256", help="expected SHA-256 of the original root")
    parser.add_argument("--replace", type=Path, help="replacement root for standalone XNUP only")
    parser.add_argument("-o", "--output", type=Path, help="new root file or replaced standalone")
    args = parser.parse_args()
    data = read(args.source)
    if data.startswith((b"ANDROID!", b"XNUP")):
        xnup, slot = payload(data)
        root = xnup[slot]
    else:
        root = data
    print("root.apfs", len(root), "SHA-256", verify(root, args.sha256))
    result = root
    if args.replace:
        require(data.startswith(b"XNUP") and args.output, "replacement requires standalone XNUP and -o")
        new = read(args.replace)
        print("replacement SHA-256", verify(new))
        result = xnup[:slot.start] + new + xnup[slot.stop:]
    if args.output:
        with args.output.open("xb") as file:
            file.write(result)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, zlib.error) as error:
        sys.exit(str(error))
