#!/usr/bin/env python3
"""Rebuild a trusted miro root on Linux/WSL, comparing every entry afterwards."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile

from root_apfs import read, require, verify


def snapshot(apfs, image):
    container = apfs.Container(str(image))
    try:
        volume, = container.volumes()
        entries = {}
        for path, name, inode, kind in apfs.walk(volume, 2):
            require(name not in ("", ".", "..") and "/" not in name, "invalid name")
            require(kind in (4, 8, 10) and path not in entries, path)
            node = volume.inode(inode)
            entries[path] = (kind, node.mode, node.owner, node.group,
                             b"" if kind == 4 else node.contents())
        return volume.inode(2).mode, entries
    finally:
        container.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tools", type=Path, help="trusted userland/tools/apfs directory")
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--file", action="append", default=[], metavar="/path=LOCAL")
    args = parser.parse_args()
    tools = args.tools.resolve()
    require((tools / "apfs.py").is_file(), "missing apfs.py")
    sys.path.insert(0, str(tools))
    import apfs

    verify(read(args.source))
    mode, entries = snapshot(apfs, args.source)
    changed = set()
    for item in args.file:
        key, _, src = item.partition("=")
        require(key in entries and entries[key][0] == 8 and key not in changed,
                "expected a unique existing regular file: " + key)
        entries[key] = (*entries[key][:4], read(Path(src)))
        changed.add(key)
    with tempfile.TemporaryDirectory() as tmp:
        tree = Path(tmp) / "root"
        tree.mkdir()
        tree.chmod(mode & 0o7777)
        for key, (kind, perms, _, _, data) in entries.items():
            dst = tree / key[1:]
            require(tree in dst.resolve().parents, "unsafe path")
            if kind == 4:
                dst.mkdir()
            elif kind == 10:
                dst.symlink_to(os.fsdecode(data))
                continue
            else:
                with dst.open("xb") as file:
                    file.write(data)
            dst.chmod(perms & 0o7777)
        result = Path(tmp) / "rebuilt.apfs"
        subprocess.run([sys.executable, str(tools / "mkapfs.py"), "-z", "--plain", "fw",
                        "--blocks", "6144", "-o", str(result), "annibale=" + str(tree)],
                       check=True)
        data = read(result)
        digest = verify(data)
        require(snapshot(apfs, result) == (mode, entries), "tree verification failed")
        with args.output.open("xb") as file:
            file.write(data)
        print(len(entries), "entries verified, SHA-256", digest)


if __name__ == "__main__":
    main()
