#!/usr/bin/env python3
"""Extract the two miro ADSP sets from a local modem FAT image, without mounting."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile


def check(folder):
    sizes = {}
    for stem in ("adsp", "adsp_dtb"):
        name = stem + ".mdt"
        data = (folder / name).read_bytes()
        if data[:6] != b"\x7fELF\x01\x01" or len(data) < 52:
            raise ValueError("invalid ELF32 MDT: " + name)
        start, = struct.unpack_from("<I", data, 28)
        stride, count = struct.unpack_from("<HH", data, 42)
        if stride != 32 or not 2 <= count <= 100 or start < 52 or start + count*stride > len(data):
            raise ValueError("invalid program table: " + name)
        sizes[name] = len(data)
        for i in range(count):
            length, = struct.unpack_from("<I", data, start + stride*i + 16)
            if length:
                sizes[f"{stem}.b{i:02}"] = length
    manifest = {}
    for name, size in sizes.items():
        p = folder / name
        if not p.is_file() or p.is_symlink() or p.stat().st_size != size:
            raise ValueError(f"expected {name} ({size} bytes)")
        manifest[name] = dict(size=size, sha256=hashlib.sha256(p.read_bytes()).hexdigest())
    return manifest


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("source", type=Path, help="modem.img or extracted image directory")
    p.add_argument("output", type=Path, help="new local directory")
    args = p.parse_args()
    if args.output.exists():
        p.error("output already exists")
    with tempfile.TemporaryDirectory(dir=args.output.parent) as tmp:
        source = args.source
        if not source.is_dir():
            source = Path(tmp)
            for stem in ("adsp", "adsp_dtb"):
                subprocess.run(["mcopy", "-i", str(args.source.resolve()),
                                "::/image/" + stem + ".mdt", "::/image/" + stem + ".b??",
                                str(source)], check=True)
        files = check(source)
        args.output.mkdir(mode=0o700)
        for name in files:
            shutil.copyfile(source / name, args.output / name)
        if check(args.output) != files:
            raise ValueError("read-back failed")
        (args.output / "manifest.json").write_text(json.dumps(files, indent=2) + "\n")
        print(len(files), "files,", sum(i["size"] for i in files.values()), "bytes")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        sys.exit(str(error))
