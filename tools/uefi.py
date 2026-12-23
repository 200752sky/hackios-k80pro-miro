#!/usr/bin/env python3
"""Build a miro2 FD in a new workspace using the local Mu dependency cache."""
import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import sys
import tarfile

OVERLAY = Path(__file__).resolve().parents[1] / "board/uefi"
REV = "42fe563791e51bf5500c2e470ed294ca0c94b97c"
DEPS = {
    "Mu_Basecore": "cfb93724a06ff86ff5ba971413368a7809ee42a5",
    "Binaries": "029e6162365869a4388045bf38b7bbbd2e569da3",
    "Common/Mu": "566cf5c8c2c8adf8e1a337ced1d147bc6246856f",
    "Common/Mu_OEM_Sample": "9292f9254adb94c5e5bb09a370b9662fcd66a953",
    "Silicium-ACPI": "2d465ad77c25de908f0ec7bdfcb57f865b61233c",
    "Silicon/Silicium/OpensslPkg/Library/OpensslLib/openssl": "67b5686b4419b4cb8caa502711c41815f5279751",
}
INPUTS = {
    "Binaries/dada/QcomPkg/Drivers/UFSDxe/UFSDxe.miro.efi":
        "1d37e8d788b63a567d3c880f73ced9b103c7a31ed66138b3724bbb3d5cd6e9e6",
    "Platforms/Xiaomi/miro2Pkg/FdtBlob/sm8750-xiaomi-miro.dtb":
        "e40282fdef3c244d6467731163e74ca64dd00fe574c87957d3a3fedf7c719cc0",
    "UniXNUPkg/Application/UniXNU/loader-phone.efi":
        "9cba70e0e7e4a492a5c77c80234445a1b17fc823006591f6ce1b6440b86b8a55",
}


def run(where, *cmd):
    subprocess.run(cmd, cwd=where, check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("archive", type=Path)
    parser.add_argument("deps", type=Path)
    parser.add_argument("work", type=Path)
    parser.add_argument("--inputs", type=Path)
    a = parser.parse_args()
    src, dest = a.deps.resolve(), a.work.resolve()
    if dest.exists() or dest.is_relative_to(src):
        parser.error("use a new workspace outside the dependency cache")
    inputs = {}
    for name, expected in INPUTS.items():
        f = a.inputs / Path(name).name if a.inputs else src / name
        if hashlib.sha256(f.read_bytes()).hexdigest() != expected:
            parser.error(f"unverified input: {f}")
        inputs[name] = f
    for name, rev in DEPS.items():
        if subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=src / name,
                                   text=True).strip() != rev:
            parser.error("unexpected dependency revision: " + name)
    with tarfile.open(a.archive) as tar:
        if tar.pax_headers.get("comment") != REV:
            parser.error("wrong Mu archive revision")
        dest.mkdir()
        tar.extractall(dest, filter="data")
    roots = list(dest.iterdir())
    if len(roots) != 1:
        parser.error("expected one archive root")
    root = roots[0]
    for name in DEPS:
        shutil.copytree(src / name, root / name, symlinks=True, dirs_exist_ok=True,
                        ignore=shutil.ignore_patterns(".git", "__pycache__"))
    for name, patch in (("Mu_Basecore", "basecore"), ("Binaries", "ufs")):
        modified = subprocess.check_output(
            ["git", "diff", "HEAD", "--ignore-submodules", "--name-only", "-z"],
            cwd=src / name).decode().split("\0")
        for rel in filter(None, modified):
            path = root / name / rel
            if path.is_symlink():
                parser.error("unexpected symlink " + rel)
            path.write_bytes(subprocess.check_output(["git", "show", "HEAD:" + rel], cwd=src / name))
        # Restore the affected files only in the new copy, even for a patched cache.
        for line in (OVERLAY / (patch + ".patch")).read_text().splitlines():
            if line.startswith("--- a/"):
                rel = line[6:]
                content = subprocess.check_output(["git", "show", "HEAD:" + rel], cwd=src / name)
                (root / name / rel).write_bytes(content)
        run(root / name, "git", "apply", "--ignore-space-change", OVERLAY / (patch + ".patch"))
    run(root, "git", "apply", "--ignore-space-change", OVERLAY / "platform.patch")
    if shutil.which("nasm"):
        # This private build uses the host assembler instead of Stuart's NuGet package.
        (root / "Mu_Basecore/BaseTools/Bin/nasm_ext_dep.yaml").unlink(missing_ok=True)
    shutil.copytree(OVERLAY / "files", root, dirs_exist_ok=True)
    for name, f in inputs.items():
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(f, path)
    pkg = root / "Platforms/Xiaomi/miro2Pkg"
    run(pkg / "AcpiTables", sys.executable, "gen_acpi.py")
    run(pkg / "AcpiTables", "iasl", "DSDT.asl")
    # Fetch external binary dependencies (Mu-Basetools, onecrypto-bin) on a fresh build tree.
    run(pkg, sys.executable, "DeviceBuild.py", "--update")
    run(root, sys.executable, pkg / "DeviceBuild.py", "TARGET=RELEASE", "ENABLE_SECUREBOOT=0",
        "FD_BASE=0xa7100000", "FD_SIZE=0x300000", "FD_BLOCKS=0x300", "DEVICE_MODEL=0")
    data = (root / "Build/miro2Pkg/RELEASE_CLANGPDB/FV/SILICIUM_UEFI.fd").read_bytes()
    if len(data) != 3145728 or b"_FVH" not in data:
        parser.error("invalid FD")
    (dest / "miro.fd").write_bytes(data)
    print(dest / "miro.fd", len(data), hashlib.sha256(data).hexdigest())


if __name__ == "__main__":
    main()
