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
MIRO_V0315 = PATCH / "miro-v0315"
KERNEL = "1ddda4fb6aae893c7ec7a99844e220931d760dad"
USER = "e86a9ced6d8d98337d394458490008cd1b43614b"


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
    # Clean K90 v0.3.15 baseline + minimal K80 Pro (miro) hardware adaptation overlay.
    shutil.copytree(MIRO_V0315 / "kernel", kernel, dirs_exist_ok=True, copy_function=copy_text)
    run(kernel, "bash", "xnu26/apply.sh")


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
    shutil.copytree(MIRO_V0315 / "userland", user / "userland", dirs_exist_ok=True, copy_function=copy_text)
    print("Prepared", kernel, user)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit("usage: prepare.py config.json")
    prepare(Path(sys.argv[1]))
