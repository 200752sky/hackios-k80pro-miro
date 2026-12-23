#!/usr/bin/env python3
"""Recover the three pinned miro2 build inputs from a local FD, boot or FV."""
import argparse
import hashlib
import lzma
from pathlib import Path
import sys
import zlib

from uefi import INPUTS

LIMIT = 16 * 1024**2
LENGTHS = {"UFSDxe.miro.efi": 159744, "sm8750-xiaomi-miro.dtb": 906078,
           "loader-phone.efi": 163328}


def volumes(data):
    if data.startswith(b"ANDROID!"):
        size = int.from_bytes(data[8:12], "little")
        prefix = zlib.decompressobj(31).decompress(data[4096:4096+size], 176+3145728)
        data = prefix[176:]
    yield data
    offset = 0
    for _ in range(64):
        offset = data.find(b"\x5d\0\0", offset)
        if offset < 0:
            break
        try:
            dec = lzma.LZMADecompressor(format=lzma.FORMAT_ALONE, memlimit=64*1024**2)
            unpacked = dec.decompress(data[offset:], max_length=LIMIT)
            if dec.eof and b"_FVH" in unpacked:
                yield unpacked
        except lzma.LZMAError:
            pass
        offset += 1


def extract(source, dest):
    if source.stat().st_size > 128*1024**2 or dest.exists():
        raise ValueError("use a local image <=128 MiB and a new directory")
    found = {}
    for vol in volumes(source.read_bytes()):
        for rel in INPUTS:
            length = LENGTHS[Path(rel).name]
            marker = b"\xd0\x0d\xfe\xed" if rel.endswith(".dtb") else b"MZ"
            start = 0
            for _ in range(2048):
                pos = vol.find(marker, start)
                if pos < 0 or pos+length > len(vol):
                    break
                start = pos+1
                if pos % 4:
                    continue
                part = vol[pos:pos+length]
                if hashlib.sha256(part).hexdigest() == INPUTS[rel]:
                    found[rel] = part
                    break
        if len(found) == len(INPUTS):
            break
    if set(INPUTS) != set(found):
        raise ValueError("missing verified inputs: " + ", ".join(sorted(set(INPUTS)-found.keys())))
    dest.mkdir(mode=0o700)
    for name, content in found.items():
        (dest / Path(name).name).write_bytes(content)
        print(Path(name).name, len(content), INPUTS[name])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("dest", type=Path)
    args = parser.parse_args()
    try:
        extract(args.source, args.dest)
    except (OSError, ValueError, zlib.error) as error:
        sys.exit(str(error))
