#!/usr/bin/env python3
"""Create a fresh pair of source trees. Never reset existing checkouts."""
from pathlib import Path
import json
import os
import shutil
import subprocess
import sys

HERE = Path(__file__).resolve().parents[1]
PATCH = HERE / "patches-local"
LATEST = PATCH / "current-20261222"
KERNEL = "832b78b47270351ab0558f05805494ac95943009"
USER = "481e41f936fc235c37cff278f682492b9750e0e7"


def run(folder, *cmd):
    subprocess.run(cmd, cwd=folder, check=True)


def clone(folder, name, rev, key):
    source = os.environ.get(key, "https://github.com/iola1999/" + name + ".git")
    folder.mkdir(parents=True)
    run(folder, "git", "init", "-q")
    run(folder, "git", "config", "core.autocrlf", "false")
    run(folder, "git", "remote", "add", "origin", source)
    run(folder, "git", "fetch", "--depth=1", "origin", rev)
    run(folder, "git", "checkout", "-q", "--detach", rev)


def copy_text(src, dst):
    Path(dst).write_bytes(Path(src).read_bytes().replace(b"\r\n", b"\n"))


def overlay(kernel):
    for day in (16, 18):
        for part in ("xnu", "xnu26"):
            src = PATCH / f"current-202612{day}" / part
            shutil.copytree(src, kernel / part, dirs_exist_ok=True, copy_function=copy_text)
    run(kernel, "git", "apply", "--whitespace=nowarn", LATEST / "miro-overlay.patch")
    shutil.copytree(LATEST / "kernel", kernel, dirs_exist_ok=True)
    run(kernel, "bash", "xnu26/apply.sh")
    tree = kernel / "xnu-src/xnu-12377.121.6"
    run(tree, "git", "apply", LATEST / "rot23-timebase.patch")
    run(tree, "git", "apply", LATEST / "boot-defaults.patch")
    copy_text(PATCH / "current-20261218/xnu-src/xnu-12377.121.6/bsd/conf/files",
                    tree / "bsd/conf/files")


def prepare(config):
    paths = json.loads(config.read_text(encoding="utf-8-sig"))
    kernel, user = [(config.resolve().parent / Path(paths[key]).expanduser()).resolve()
                    for key in ("kernel_tree", "userland_tree")]
    if kernel.exists() or user.exists() or kernel == user or kernel.parent != user.parent:
        sys.exit("Select two new sibling directories")
    if kernel.name != "hackios-xnu-kernel":
        sys.exit("Upstream build.sh expects a sibling named hackios-xnu-kernel")
    clone(kernel, "hackios-xnu-kernel", KERNEL, "MIRO_KERNEL_URL")
    clone(user, "hackios-xnu-userland", USER, "MIRO_USERLAND_URL")
    overlay(kernel)
    shutil.copytree(LATEST / "userland", user / "userland", dirs_exist_ok=True)
    print("Prepared", kernel, user)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("usage: prepare.py config.json")
    prepare(Path(sys.argv[1]))
