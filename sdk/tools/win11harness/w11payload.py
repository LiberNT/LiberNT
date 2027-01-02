#!/usr/bin/env python3
"""w11payload.py — create and harvest partitioned FAT payload images for the
Windows 11 validation harness, without mtools.

The on-disk layout deliberately matches the original harness:
  - raw disk image, normally 96 MiB
  - MBR partition type 0x0c starting at LBA 2048 (byte offset 1 MiB)
  - FAT32 filesystem inside that partition
  - payload files at the filesystem root, conventionally including RUNTESTS.BAT
  - guest writes results to RESULTS\\, harvested back through byte offset 1 MiB

Commands:
  w11payload.py create IMAGE SOURCEDIR [--size 96M] [--label WIN11PAY]
  w11payload.py harvest IMAGE OUTDIR [--path /RESULTS]
  w11payload.py list IMAGE [PATH]

python3-pyfatfs is required.  mkfs.vfat is required only for create.
"""

import argparse
import os
import posixpath
import shutil
import struct
import subprocess
import sys

from pyfatfs.PyFatFS import PyFatFS

PART_OFFSET = 1024 * 1024
START_LBA = 2048


def parse_size(text):
    units = {"": 1, "B": 1, "K": 1024, "KB": 1024, "M": 1024**2, "MB": 1024**2,
             "G": 1024**3, "GB": 1024**3}
    s = str(text).strip().upper()
    for suffix in sorted(units, key=len, reverse=True):
        if suffix and s.endswith(suffix):
            return int(s[:-len(suffix)]) * units[suffix]
    return int(s)


def write_mbr(image, size_bytes):
    total_sectors = size_bytes // 512
    count = total_sectors - START_LBA
    if count <= 0:
        raise ValueError("image too small for a partition at LBA 2048")
    if count > 0xFFFFFFFF:
        raise ValueError("image too large for an MBR partition")
    mbr = bytearray(512)
    # Same conventional (not geometrically meaningful) CHS shape used by the
    # original harness.  Windows uses the LBA fields for type-0x0c partitions.
    mbr[446:462] = bytes([0x00, 0x20, 0x21, 0x00, 0x0C, 0x51, 0x01, 0x10]) + struct.pack("<II", START_LBA, count)
    mbr[510:512] = b"\x55\xaa"
    with open(image, "r+b") as f:
        f.seek(0)
        f.write(mbr)


def fat_join(parent, name):
    if parent == "/":
        return "/" + name
    return parent.rstrip("/") + "/" + name


def ensure_dir(fs, path):
    if path and path != "/":
        fs.makedirs(path, recreate=True)


def copy_tree_to_fat(fs, source):
    source = os.path.abspath(source)
    if not os.path.isdir(source):
        raise ValueError("source is not a directory: " + source)
    copied = 0
    for root, dirs, files in os.walk(source):
        rel = os.path.relpath(root, source)
        rel = "" if rel == "." else rel.replace(os.sep, "/")
        remote_root = "/" if not rel else "/" + rel
        ensure_dir(fs, remote_root)
        for d in sorted(dirs):
            ensure_dir(fs, fat_join(remote_root, d))
        for name in sorted(files):
            local = os.path.join(root, name)
            remote = fat_join(remote_root, name)
            with open(local, "rb") as src, fs.open(remote, "wb") as dst:
                shutil.copyfileobj(src, dst, 1024 * 512)
            copied += 1
    return copied


def find_child_ci(fs, parent, wanted):
    wanted = wanted.lower()
    for name in fs.listdir(parent):
        if name.lower() == wanted:
            return name
    return None


def resolve_ci(fs, path):
    """Resolve a forward-slash FAT path case-insensitively, returning canonical path."""
    if path in ("", "/"):
        return "/"
    cur = "/"
    for part in [p for p in path.replace("\\", "/").split("/") if p]:
        if not fs.isdir(cur):
            return None
        found = find_child_ci(fs, cur, part)
        if found is None:
            return None
        cur = fat_join(cur, found)
    return cur


def copy_fat_file(fs, remote, local):
    os.makedirs(os.path.dirname(os.path.abspath(local)), exist_ok=True)
    with fs.open(remote, "rb") as src, open(local, "wb") as dst:
        shutil.copyfileobj(src, dst, 1024 * 512)


def copy_dir_contents(fs, remote_dir, outdir):
    os.makedirs(outdir, exist_ok=True)
    files_copied = 0
    dirs_created = 0
    for name in sorted(fs.listdir(remote_dir)):
        remote = fat_join(remote_dir, name)
        local = os.path.join(outdir, name)
        if fs.isdir(remote):
            os.makedirs(local, exist_ok=True)
            dirs_created += 1
            f, d = copy_dir_contents_counted(fs, remote, local)
            files_copied += f
            dirs_created += d
        elif fs.isfile(remote):
            copy_fat_file(fs, remote, local)
            files_copied += 1
    return files_copied, dirs_created


def copy_dir_contents_counted(fs, remote_dir, outdir):
    return copy_dir_contents(fs, remote_dir, outdir)


def create_payload(args):
    size = parse_size(args.size)
    if size < 8 * 1024 * 1024:
        raise ValueError("payload size must be at least 8 MiB")
    size -= size % 512
    image = os.path.abspath(args.image)
    if os.path.exists(image):
        os.remove(image)
    with open(image, "wb") as f:
        f.truncate(size)
    write_mbr(image, size)
    cmd = ["mkfs.vfat", "--offset", str(START_LBA), "-F", "32"]
    if args.label:
        cmd += ["-n", args.label]
    cmd.append(image)
    subprocess.check_call(cmd, stdout=subprocess.DEVNULL)
    with PyFatFS(image, offset=PART_OFFSET) as fs:
        copied = copy_tree_to_fat(fs, args.source)
        # The original payloads carried an empty RESULTS directory too.  It is
        # harmless, and makes the intended output convention visible in the guest.
        fs.makedirs("/RESULTS", recreate=True)
    print("payload-created image=%s size=%d files=%d partition_offset=%d" % (image, size, copied, PART_OFFSET))


def harvest_payload(args):
    image = os.path.abspath(args.image)
    outdir = os.path.abspath(args.outdir)
    os.makedirs(outdir, exist_ok=True)
    with PyFatFS(image, offset=PART_OFFSET, read_only=True) as fs:
        remote = resolve_ci(fs, args.path)
        if remote is None:
            print("harvest-missing path=%s image=%s" % (args.path, image))
            return 4
        if fs.isfile(remote):
            name = posixpath.basename(remote) or "payload-file"
            copy_fat_file(fs, remote, os.path.join(outdir, name))
            files, dirs = 1, 0
        else:
            files, dirs = copy_dir_contents(fs, remote, outdir)
    print("harvested image=%s path=%s outdir=%s files=%d dirs=%d" % (image, remote, outdir, files, dirs))
    return 0


def list_payload(args):
    image = os.path.abspath(args.image)
    path = args.path or "/"
    with PyFatFS(image, offset=PART_OFFSET, read_only=True) as fs:
        remote = resolve_ci(fs, path)
        if remote is None:
            print("no such path: " + path, file=sys.stderr)
            return 4
        for name in sorted(fs.listdir(remote)):
            child = fat_join(remote, name)
            kind = "dir " if fs.isdir(child) else "file"
            try:
                size = fs.getsize(child) if fs.isfile(child) else 0
            except Exception:
                size = 0
            print("%s %10d %s" % (kind, size, child))
    return 0


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)

    c = sub.add_parser("create", help="create a fresh partitioned FAT payload image")
    c.add_argument("image")
    c.add_argument("source")
    c.add_argument("--size", default="96M")
    c.add_argument("--label", default="WIN11PAY")
    c.set_defaults(func=lambda a: create_payload(a) or 0)

    h = sub.add_parser("harvest", help="copy files out of a payload image")
    h.add_argument("image")
    h.add_argument("outdir")
    h.add_argument("--path", default="/RESULTS")
    h.set_defaults(func=harvest_payload)

    l = sub.add_parser("list", help="list a directory in a payload image")
    l.add_argument("image")
    l.add_argument("path", nargs="?", default="/")
    l.set_defaults(func=list_payload)

    args = ap.parse_args(argv)
    try:
        return int(args.func(args) or 0)
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        print("w11payload-error: %s" % exc, file=sys.stderr)
        return 3


if __name__ == "__main__":
    sys.exit(main())
