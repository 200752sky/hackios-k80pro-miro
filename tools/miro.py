#!/usr/bin/env python3
"""Host-only image builder for the 24 MiB miro ramdisk layout."""
import argparse
import gzip
import hashlib
import io
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib

REPO = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO / "scripts"))
from root_apfs import payload, read, require, verify
from check_system import inspect as check_system

SALT = "7c9ecc459dde9a87c1fd9d8c0227cee1957ac8cde7f9d6cbe9aba4a3cbf6f91d"
SIZE = 96 * 1024**2


def report(path):
    sha = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(1024**2), b""):
            sha.update(chunk)
    print(path, path.stat().st_size, sha.hexdigest())


def entries(data):
    payload(data)
    pos = 8
    while pos < len(data) - 24:
        name, size, flags = struct.unpack_from("<16sII", data, pos)
        require(flags == 0, "unrecognized XNUP flags")
        pos += 24
        yield name.rstrip(b"\0"), data[pos:pos+size]
        pos += (size + 15) & ~15


def encode(items):
    body = bytearray()
    for name, content in items:
        body += struct.pack("<16sII", name, len(content), 0)
        body += content + bytes(-len(content) % 16)
    body += bytes(24)
    result = struct.pack("<4sI", b"XNUP", len(body)) + body
    require(list(entries(result)) == items, "XNUP round trip failed")
    return result


def components(c):
    kernel, root, cmd, rd = [read(c[key]) for key in ("kernel", "root", "cmdline", "rdimage")]
    require(kernel.startswith(b"\xcf\xfa\xed\xfe\x0c\x00\x00\x01"), "expected arm64 Mach-O")
    verify(root)
    require(len(rd) == 4194304 and rd[32:36] == b"NXSB", "expected 4 MiB rdimage")
    cmd = cmd.rstrip(b"\0\r\n")
    require(0 < len(cmd) < 1024 and not any(x in cmd for x in b"\0\r\n"), "invalid cmdline")
    return [(b"kernel", kernel), (b"ramdisk", root), (b"cmdline", cmd.ljust(1024, b"\0")),
            (b"memsize", b"300000000\0"), (b"identity", b"v57\0"), (b"rdimage", rd)]


def split(c, image):
    data = read(image)
    require(data.startswith(b"ANDROID!") and len(data) == SIZE and data[-64:-60] == b"AVBf",
            "expected 96 MiB miro boot with AVB footer")
    raw_size, = struct.unpack_from(">Q", data, len(data)-52)
    size, = struct.unpack_from("<I", data, 8)
    require(4096+size <= raw_size < len(data)-64, "invalid AVB original image length")
    xnup, slot = payload(data)
    verify(xnup[slot])
    parts = dict(entries(xnup))
    require(list(parts) == [b"kernel", b"ramdisk", b"cmdline", b"memsize", b"identity", b"rdimage"]
            and encode(list(parts.items())) == xnup and parts[b"identity"] == b"v57\0"
            and parts[b"memsize"] == b"300000000\0", "unexpected payload profile")
    dec = zlib.decompressobj(31)
    prefix = dec.decompress(data[4096:4096+size], 176+3145728)
    files = dict(kernel=parts[b"kernel"], root=parts[b"ramdisk"], cmdline=parts[b"cmdline"],
                 rdimage=parts[b"rdimage"], uefi=prefix[176:], reference=data[:raw_size])
    paths = [c[k] for k in files]
    require(len(set(paths)) == len(paths) and not any(p.exists() for p in paths),
            "split requires six distinct new paths")
    for key, value in files.items():
        c[key].parent.mkdir(parents=True, exist_ok=True)
        with c[key].open("xb") as f:
            f.write(value)
        report(c[key])


def make_boot(c, xnup, dst):
    ref, fd = read(c["reference"]), read(c["uefi"])
    require(len(fd) == 3145728 and ref.startswith(b"ANDROID!") and len(ref) >= 4096,
            "expected 3 MiB FD and Android reference")
    size, = struct.unpack_from("<I", ref, 8)
    require(0 < size <= len(ref)-4096 and ref[-64:-60] != b"AVBf",
            "expected unpadded reference without AVB footer")
    dec = zlib.decompressobj(31)
    rest = ref[4096:4096+size]
    shim = bytearray()
    total = 0
    while rest and not dec.eof:
        chunk = dec.decompress(rest, 4 * 1024**2)
        shim.extend(chunk[:176-len(shim)])
        total += len(chunk)
        require(total <= 256 * 1024**2, "reference expands beyond 256 MiB")
        rest = dec.unconsumed_tail
    require(dec.eof and total >= 176 + len(fd), "bad reference gzip")
    buf = io.BytesIO()
    with gzip.GzipFile(fileobj=buf, mode="wb", compresslevel=9, mtime=0) as gz:
        gz.write(shim + fd + xnup)
    kernel = buf.getvalue() + dec.unused_data
    header = bytearray(ref[:4096])
    struct.pack_into("<I", header, 8, len(kernel))
    raw = bytes(header) + kernel + ref[4096+size:]
    require(len(raw) < SIZE, "boot exceeds partition")
    dst.write_bytes(raw)
    avb = [sys.executable, str(c["avbtool"])]
    # LK's LoadImageAndAuthVB2 rejects a boot image whose AVB footer lacks the build
    # properties (observed in the blackbox log as "Footer osP_version prop not found" /
    # "Boot image header OS version == 0"), marks the slot unbootable and falls back to _a.
    # Keep the stock miro OS 3.0.304.0 identity here so a persistent _b boot is accepted.
    subprocess.run(avb + ["add_hash_footer", "--image", str(dst), "--partition_size", str(SIZE),
                           "--partition_name", "boot", "--hash_algorithm", "sha256", "--salt", SALT,
                           "--algorithm", "NONE", "--rollback_index", "1790812800",
                           "--rollback_index_location", "0",
                           "--prop", "com.android.build.boot.os_version:15",
                           "--prop", "com.android.build.boot.fingerprint:Redmi/miro/miro:15/AQ3A.250226.002/OS3.0.304.0.WOMCNXM:user/release-keys",
                           "--prop", "com.android.build.boot.security_patch:2026-08-01"], check=True)
    data = read(dst)
    require(len(data) == SIZE and data[-64:-60] == b"AVBf" and payload(data)[0] == xnup,
            "bad boot size, footer or embedded payload")
    subprocess.run(avb + ["verify_image", "--image", str(dst)], check=True)


def build_apfs(c, kind, dst):
    tree = c[kind + "_tree"]
    cmd = [sys.executable, str(c["userland_tree"] / "tools/apfs/mkapfs.py"), "-z", "-o", str(dst)]
    require(not dst.resolve().is_relative_to(tree.resolve()), "output inside staging directory")
    if kind == "root":
        for name in ("sbin/init", "etc/rc", "lib", "fw", "LaunchDaemons"):
            require((tree / name).exists(), "missing " + name)
        cmd += ["--plain", "fw", "--blocks", "6144", "annibale=" + str(tree)]
    else:
        for name in ("sbin/launchd", "sbin/launchd.ios"):
            require((tree / name).is_file(), "missing " + name)
        require(c["manifest"].is_file(), "missing system.manifest")
        cmd += [f"System={tree},manifest={c['manifest']}"]
    subprocess.run(cmd, check=True)
    if kind == "root":
        verify(read(dst))
    else:
        with dst.open("rb") as f:
            magic, block, count = struct.unpack_from("<4sIQ", f.read(48), 32)
        require(magic == b"NXSB" and block*count == dst.stat().st_size, "invalid system image")


def build(c, kind):
    out = c["out"]
    out.mkdir(parents=True, exist_ok=True)
    name = {"root": "root.apfs", "system": "system.apfs", "xnup": "standalone.xnup",
            "boot": "boot.img"}[kind]
    dest = out / name
    require(not dest.exists(), f"output exists: {dest}")
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        dst = Path(tmp) / name
        if kind in ("root", "system"):
            build_apfs(c, kind, dst)
        elif kind == "xnup":
            dst.write_bytes(encode(components(c)))
        else:
            data = read(out / "standalone.xnup")
            require(data == encode(components(c)), "XNUP does not match configured inputs")
            make_boot(c, data, dst)
        os.link(dst, dest)
    report(dest)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("config", type=Path)
    p.add_argument("action", choices=["root", "system", "xnup", "boot", "verify", "fetch", "stage", "media", "split", "kernel", "check-system"])
    p.add_argument("--image", type=Path)
    p.add_argument("--firmware", type=Path, help="miro firmware directory or 24 MiB root for stage")
    p.add_argument("--audio", type=Path, help="validate separate ADSP directory")
    args = p.parse_args()
    if args.firmware and args.action != "stage" or args.audio and not args.firmware:
        p.error("use stage --firmware SOURCE [--audio DIR]")
    base = args.config.resolve().parent
    c = {k: (base / Path(v).expanduser()).resolve() for k, v in json.loads(
        args.config.read_text(encoding="utf-8-sig")).items()}
    action = args.action
    if action == "check-system":
        check_system(args.image or c["out"] / "system.apfs", c["userland_tree"] / "tools/apfs")
    elif action == "split":
        require(args.image is not None, "split requires --image")
        split(c, args.image)
    elif action == "kernel":
        obj = c["kernel_tree"] / "xnu-src/xnu-12377.121.6/BUILD/obj/DEVELOPMENT_ARM64_BCM2837/bsd/DEVELOPMENT"
        obj.mkdir(parents=True, exist_ok=True)
        subprocess.run(["bash", "tools/mk-wlfw-ath12k.sh"], cwd=c["kernel_tree"], check=True)
        subprocess.run(["bash", "xnu26/build-macos.sh"], cwd=c["kernel_tree"], check=True)
    elif action == "verify":
        for name, path in c.items():
            print(name, "present" if path.exists() else "missing", path)
        for name in ("kernel", "root", "cmdline", "rdimage"):
            report(c[name])
        encode(components(c))
    elif action == "media":
        c["out"].mkdir(parents=True, exist_ok=True)
        subprocess.run(["bash", REPO / "tools/build_media.sh", c["userland_tree"],
                        c["kernel_tree"], c["out"] / "media"], check=True)
    elif action in ("stage", "fetch"):
        user = c["userland_tree"]
        env = dict(os.environ, IPSW_DIR=str(c["ipsw_dir"]), IOS=str(user / "ios26"))
        if action == "fetch":
            for f in ("os.dmg", "systemos.dmg", "appos.dmg"):
                require((c["ipsw_dir"] / f).is_file(), "missing " + f)
            subprocess.run(["bash", user / "ios26/fetch.sh"], env=env, check=True)
        else:
            require((user / "ios26/system.manifest").is_file(), "run fetch first")
            for name in ("root26.apfs", "system26.apfs"):
                require(not (user / "userland" / name).exists(), "move previous output first: " + name)
            env.update(SYSTEM="1", COMPILE_ONLY="", FLASHBOOT_ONLY="")
            if args.firmware:
                from firmware import stage
                stage(user, env, args.firmware, c["kernel_tree"] / "tools", args.audio)
            else:
                subprocess.run(["bash", user / "userland/build.sh"], env=env, check=True)
            check_system(user / "userland/system26.apfs", user / "tools/apfs")
            for f in ("root26.apfs", "system26.apfs"):
                report(user / "userland" / f)
    else:
        build(c, action)


if __name__ == "__main__":
    try:
        main()
    except (ValueError, KeyError, OSError, subprocess.CalledProcessError, zlib.error) as err:
        sys.exit(str(err))
