#!/usr/bin/env python3
"""Exercise split, rebuild, AVB verification and APFS assembly using local inputs."""
import argparse
from pathlib import Path
import tempfile
import json
import subprocess
import sys

from miro import REPO


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path)
    parser.add_argument("avbtool", type=Path)
    parser.add_argument("userland", type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as d:
        work = Path(d)
        config = work / "config.json"
        paths = json.loads((REPO / "config/miro.example.json").read_text())
        paths.update(avbtool=str(args.avbtool.resolve()), userland_tree=str(args.userland.resolve()))
        config.write_text(json.dumps(paths))
        tool = [sys.executable, "-B", str(REPO / "tools/miro.py"), str(config)]
        for action in (["split", "--image", str(args.image)], ["verify"], ["xnup"], ["boot"]):
            subprocess.run(tool + action, check=True)
        if args.image.read_bytes() != (work / "out/boot.img").read_bytes():
            raise SystemExit("boot images differ (check profile and host compression versions)")
        if subprocess.run(tool + ["boot"], capture_output=True).returncode == 0:
            raise SystemExit("existing output was overwritten")
        # Tiny synthetic System volume, never suitable for booting.
        sbin = work / "inputs/sysroot/sbin"
        sbin.mkdir(parents=True)
        for name in ("launchd", "launchd.ios"):
            (sbin / name).write_bytes(b"test-only")
        meta = work / "system.manifest"
        meta.write_text("100755\t0\t0\t/sbin/launchd\n")
        paths["manifest"] = str(meta)
        config.write_text(json.dumps(paths))
        subprocess.run(tool + ["system"], check=True)
        print("boot byte match, overwrite refusal and System smoke test passed")


if __name__ == "__main__":
    main()
