#!/usr/bin/env python3
# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     An AddReg line with FLG_ADDREG_DELVAL for a value the key does not hold leaves the key as it was,
#              and the hive maker reads no uninitialized memory on the way
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
import argparse
import pathlib
import struct
import subprocess
import sys
import tempfile

INF = """[Version]
Signature = "$Windows NT$"

[AddReg]
HKLM,"SOFTWARE\\HostTest","Present",0x00000000,"kept"
HKLM,"SOFTWARE\\HostTest","Absent",0x00000004
HKLM,"SOFTWARE\\HostTest","Removed",0x00000000,"gone"
HKLM,"SOFTWARE\\HostTest","Removed",0x00000004
"""

HBIN = 0x1000
REG_SZ = 1


def cell(data, offset):
    return data[HBIN + offset + 4:]


def index_entries(data, offset):
    index = cell(data, offset)
    kind, count = index[:2], struct.unpack_from("<H", index, 2)[0]
    if kind in (b"lf", b"lh"):
        return [struct.unpack_from("<I", index, 4 + 8 * i)[0] for i in range(count)]
    if kind == b"li":
        return [struct.unpack_from("<I", index, 4 + 4 * i)[0] for i in range(count)]
    found = []
    for i in range(count):
        found += index_entries(data, struct.unpack_from("<I", index, 4 + 4 * i)[0])
    return found


def key_name(nk):
    flags, = struct.unpack_from("<H", nk, 0x02)
    length, = struct.unpack_from("<H", nk, 0x48)
    return nk[0x4C:0x4C + length].decode("latin-1" if flags & 0x20 else "utf-16-le")


def key_values(data, nk):
    count, list_offset = struct.unpack_from("<II", nk, 0x24)
    result = {}
    if not count:
        return result
    offsets = cell(data, list_offset)
    for i in range(count):
        vk = cell(data, struct.unpack_from("<I", offsets, 4 * i)[0])
        name_length, size, data_offset, kind, flags = struct.unpack_from("<HIIIH", vk, 2)
        name = vk[0x14:0x14 + name_length].decode("latin-1" if flags & 1 else "utf-16-le")
        size &= 0x7FFFFFFF
        raw = vk[8:8 + size] if size <= 4 else cell(data, data_offset)[:size]
        result[name] = raw.decode("utf-16-le").rstrip("\x00") if kind == REG_SZ else raw
    return result


def find_key(data, name):
    root = cell(data, struct.unpack_from("<I", data, 0x24)[0])
    if not struct.unpack_from("<I", root, 0x14)[0]:
        return None
    for offset in index_entries(data, struct.unpack_from("<I", root, 0x1C)[0]):
        nk = cell(data, offset)
        if key_name(nk).lower() == name.lower():
            return key_values(data, nk)
    return None


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--mkhive", required=True)
    parser.add_argument("--valgrind", required=True)
    args = parser.parse_args()

    with tempfile.TemporaryDirectory() as work:
        work = pathlib.Path(work)
        inf = work / "delval.inf"
        inf.write_text(INF)
        done = subprocess.run([args.valgrind, "-q", "--error-exitcode=99", "--track-origins=yes",
                               args.mkhive, "-h:SOFTWARE", f"-d:{work}", str(inf)],
                              capture_output=True, text=True, timeout=50)
        failures = []
        if done.returncode != 0:
            failures.append(f"mkhive exited {done.returncode}:\n{done.stdout}{done.stderr}")
        hive = work / "software"
        data = hive.read_bytes() if hive.exists() else b""
        if not data:
            failures.append("no SOFTWARE hive written")
        else:
            found = find_key(data, "HostTest")
            if found is None:
                failures.append("key HostTest missing from the hive")
            else:
                if found.get("Present") != "kept":
                    failures.append(f"Present is {found.get('Present')!r}, expected 'kept'")
                if "Absent" in found:
                    failures.append("Absent appeared although the INF only deletes it")
                if "Removed" in found:
                    failures.append("Removed is still there after its FLG_ADDREG_DELVAL line")
        for failure in failures:
            print("FAIL:", failure)
        print(f"mkhive.delete_absent_value: 4 checks, {len(failures)} failures")
        return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
