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
K90_TIP = PATCH / "k90-tip-20261224"
KERNEL = "12a0a6fc951651507588c63229422c22aec25d07"
USER = "a8aad6da9c08d0066ecdf65d6de26584b6804463"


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
    # K90 tip + the K80-on-tip overlay: xnu/xnu26/tools carry the K80 board
    # adaptations merged onto the latest K90 kernel sources; xnu-src/ carries the
    # merged bsd/conf/files (K90 tip + miro's FTS/pk entries) laid over apply.sh's tree.
    shutil.copytree(K90_TIP / "kernel", kernel, dirs_exist_ok=True, copy_function=copy_text)
    run(kernel, "bash", "xnu26/apply.sh")
    shutil.copytree(K90_TIP / "xnu-src", kernel / "xnu-src", dirs_exist_ok=True, copy_function=copy_text)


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
