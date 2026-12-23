#!/usr/bin/env python3
"""Append a file entry to the root tree's etc/var.skel if not already present.

usage: add_var_skel.py var.skel DEST_PATH SRC_PATH [MODE UID GID]

init reads /etc/var.skel on every boot: an 'f' line copies SRC_PATH (path inside the
mounted root, e.g. /var/preferences/com.apple.libEDR.plist) to DEST_PATH on
/private/var only when DEST_PATH does not exist yet.
"""
import sys
from pathlib import Path

if len(sys.argv) not in (4, 7):
    sys.exit(__doc__)
skel = Path(sys.argv[1])
dest, src = sys.argv[2], sys.argv[3]
mode, uid, gid = (sys.argv[4], sys.argv[5], sys.argv[6]) if len(sys.argv) == 7 else ("644", "0", "0")
data = skel.read_bytes()
for line in data.decode("utf-8", errors="replace").splitlines():
    cols = line.split("\t")
    if len(cols) == 6 and cols[4] == dest:
        print(f"add_var_skel.py: {dest} already listed")
        break
else:
    if data and not data.endswith(b"\n"):
        data += b"\n"
    data += f"f\t{mode}\t{uid}\t{gid}\t{dest}\t{src}\n".encode()
    skel.write_bytes(data)
    print(f"add_var_skel.py: appended {dest} <- {src}")
