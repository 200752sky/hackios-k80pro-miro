#!/usr/bin/env python3
"""Assemble a separate miro root from a trusted local firmware tree or APFS."""
import argparse
import adsp
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile

from miro import build, require, verify, read

CAM = {"camera-ov20b-front-mode4.tab": ("ov20b40_front.bin", 4),
       "camera-ovx8000-wide-mode24.tab": ("ovx8000_wide.bin", 24)}
GPU = {"gen80000_aqe.fw", "gen80000_sqe.fw", "gen80000_gmu.bin", "gen80000_zap.mbn"}
ISP = {"camera-ov20b40.isp", "camera-ovx8000.isp"}
IRIS = "vpu35_4v.mbn"
SENSORS = {4: "a134e335d3f13f78709ae41bfaf556da8af47a8b94bf48f2babc8beed501ddc0",
           24: "c4f2ed6853b3d9beb2c116679358f4b58428dde0bce7e30e413dec11952b1efd"}
TABLES = {4: "843031f228bda891d3fdf0d7466f0c79c81f761bbfda3290bc6f2aa55aaf9c5f",
          24: "959abf26d6c543fcab8732698d70b330ab89f874b146441862b8595c6e4481bc"}
BASE = GPU | {IRIS} | set(CAM)
OPTIONAL = ISP | {"caldb.bin", "LICENSE.qcom.txt", "NOTICE.qcom.txt"}
# Additional device files the kernel reads from root.apfs /fw (not required by the
# minimum boot set above, installed when present in the firmware source directory):
#   Wi-Fi (Peach native pk driver): amss20.bin, regdb_xiaomi.bin/regdb.bin, bd_o11u.elf,
#     phy_ucode20.elf, aux_ucode20.elf, qdss_trace_config_v2.cfg, wlan_mac.bin
#   Bluetooth (Brahma ROM 20): brhbtfw20.tlv, brhbtfw20.ver, brhbtnv20.bin
EXTRA = {"amss20.bin", "regdb_xiaomi.bin", "regdb.bin", "bd_o11u.elf", "phy_ucode20.elf",
         "aux_ucode20.elf", "qdss_trace_config_v2.cfg", "wlan_mac.bin",
         "brhbtfw20.tlv", "brhbtfw20.ver", "brhbtnv20.bin"}
AUDIO = re.compile(r"adsp\.(?:mdt|b(?:0[2-9]|[1-9][0-9]))")


def wanted(name):
    return name in BASE | OPTIONAL | EXTRA


def from_image(image):
    import apfs
    verify(read(image))
    c = apfs.Container(str(image))
    try:
        vol, = c.volumes()
        require(vol.volname == "annibale", "wrong volume")
        fw, = [i for n, i, t in vol.dir_entries(2) if n == "fw" and t == 4]
        return {n: vol.inode(i).contents() for n, i, t in vol.dir_entries(fw)
                if t == 8 and wanted(n)}
    finally:
        c.close()


def profile(blob, mode):
    import camsensor_v5
    import camsensor_profile as exporter
    require(hashlib.sha256(blob).hexdigest() == SENSORS[mode], "unknown miro sensor revision")
    saved = exporter.FRONT_SOURCE_SHA256, exporter.BACK_SOURCE_SHA256
    original = camsensor_v5.Module.array

    def array(self, raw, offset, stride):
        # miro V5 mode records omit the last eight bytes of the 408-byte layout.
        if offset == 8 and stride == 408:
            count, sid = self.words(raw, offset, 2)
            if count and self.numeric[sid][1] == count * 400:
                data = self.value(sid, count * 400)
                return [data[i:i+400] + bytes(8) for i in range(0, len(data), 400)]
        return original(self, raw, offset, stride)

    try:
        camsensor_v5.Module.array = array
        exporter.FRONT_SOURCE_SHA256, exporter.BACK_SOURCE_SHA256 = SENSORS[4], SENSORS[24]
        return exporter.export(blob, mode)[0]
    finally:
        camsensor_v5.Module.array = original
        exporter.FRONT_SOURCE_SHA256, exporter.BACK_SOURCE_SHA256 = saved


def collect(source):
    if source.is_file():
        return from_image(source)
    require(source.is_dir(), "missing firmware source")
    blobs = {}
    modules = {raw for raw, _ in CAM.values()}
    for path in source.rglob("*"):
        name = path.name
        if not wanted(name) and name not in modules:
            continue
        require(path.is_file() and not path.is_symlink(), f"expected regular file {path}")
        data = read(path)
        require(name not in blobs or blobs[name] == data, f"conflicting copies of {name}")
        blobs[name] = data
    for name, (raw, mode) in CAM.items():
        if raw in blobs:
            tab = profile(blobs.pop(raw), mode)
            require(name not in blobs or blobs[name] == tab, f"mode table mismatch: {name}")
            blobs[name] = tab
    return blobs


def validate(files):
    missing = BASE.difference(files)
    require(not missing, f"missing {sorted(missing)}")
    for name, data in files.items():
        require(bool(data), f"empty {name}")
        if name in CAM:
            require(hashlib.sha256(data).hexdigest() == TABLES[CAM[name][1]], f"unexpected mode table {name}")
            require(data[:8] == b"RWCTAB03" and len(data) >= 12 and
                    struct.unpack_from("<I", data, 8)[0] == len(data), f"invalid {name}")
        if name in ISP:
            require(data.startswith(b"RWCISP02"), f"invalid {name}")
        if name.endswith((".mbn", ".mdt")):
            require(data.startswith(b"\x7fELF"), f"invalid {name}")


def stage(user, env, source, tools, audio):
    """Use a temporary sibling so upstream's relative paths remain valid."""
    sys.path[:0] = [str(user / "tools/apfs"), str(tools)]
    if audio:
        adsp.check(audio)
    files = collect(source)
    for name in GPU | OPTIONAL:
        path = user / "firmware-gen8" / name
        if name not in files and path.is_file():
            files[name] = read(path)
    validate(files)
    script = user / "userland/build.sh"
    text = script.read_text()
    start = text.index("for camera_sensor in front wide; do")
    end = text.index("python3 ./mkcameraresources.py", start)
    marker = "unset _iris_fw"
    require(text.count(marker) == 1, "unknown upstream firmware layout")
    text = text[:start] + text[end:]
    text = text.replace(marker, marker + '\ninstall -m 0644 "$MIRO_FW"/* root/fw/')
    with tempfile.TemporaryDirectory() as tmp, tempfile.NamedTemporaryFile(
            dir=script.parent, mode="w", suffix=".sh") as sibling:
        for name, data in files.items():
            (Path(tmp) / name).write_bytes(data)
        sibling.write(text)
        sibling.flush()
        run_env = dict(env, MIRO_FW=tmp, ADSP="")
        # MIRO_COMPILE_ONLY=1 stages root/ and stops before the multi-GiB APFS images
        # (the 11 GiB system26.apfs is built separately, or the three stock DMGs are written instead).
        if os.environ.get("MIRO_COMPILE_ONLY") == "1":
            run_env["COMPILE_ONLY"] = "1"
            run_env.pop("SYSTEM", None)
        subprocess.run(["bash", sibling.name], env=run_env, check=True)
        for name, data in files.items():
            require((script.parent / "root/fw" / name).read_bytes() == data, name)


def run():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("config", type=Path)
    p.add_argument("source", type=Path, help="dedicated input directory or 24 MiB root.apfs")
    p.add_argument("dest", type=Path, help="new output directory")
    p.add_argument("--audio", type=Path, help="check separate ADSP directory without embedding it")
    args = p.parse_args()
    c = {key: (args.config.resolve().parent / Path(val).expanduser()).resolve()
         for key, val in json.loads(args.config.read_text(encoding="utf-8-sig")).items()}
    sys.path[:0] = [str(c["userland_tree"] / "tools/apfs"), str(c["kernel_tree"] / "tools")]
    dest = args.dest.resolve()
    tree = c["root_tree"]
    require(not dest.exists() and not dest.is_relative_to(tree), "choose a new directory outside root")
    files = collect(args.source)
    if args.audio:
        adsp.check(args.audio)
    for name in GPU | OPTIONAL | {IRIS}:
        for path in (tree / "fw" / name, c["userland_tree"] / "firmware-gen8" / name):
            if name not in files and path.is_file() and not path.is_symlink():
                files[name] = read(path)
    validate(files)
    require((tree / "fw").is_dir() and not (tree / "fw").is_symlink(), "need real root/fw")
    require(not any(AUDIO.fullmatch(x.name) for x in (tree / "fw").iterdir()),
            "use a clean staging tree without old ADSP files")
    with tempfile.TemporaryDirectory(dir=dest.parent) as d:
        work = Path(d)
        root = work / "root"
        shutil.copytree(tree, root, symlinks=True)
        for name, data in files.items():
            path = root / "fw" / name
            require(not path.is_symlink(), f"unexpected link {name}")
            path.write_bytes(data)
            path.chmod(0o644)
        build(dict(c, root_tree=root, out=work), "root")
        actual = from_image(work / "root.apfs")
        require(files == actual, "firmware read-back mismatch")
        manifest = {k: hashlib.sha256(v).hexdigest() for k, v in sorted(files.items())}
        (work / "firmware.json").write_text(json.dumps(manifest, indent=2) + "\n")
        dest.mkdir()
        for name in ("root.apfs", "firmware.json"):
            (work / name).rename(dest / name)
    print("verified", len(files), "files in", dest)
    print("ADSP:", "checked separately" if args.audio else "not checked")
    print("optional files absent:", sorted(OPTIONAL.difference(files)))


if __name__ == "__main__":
    try:
        run()
    except (ValueError, OSError, subprocess.CalledProcessError) as err:
        sys.exit(str(err))
