#!/usr/bin/env python3
# PROJECT:     LiberNT boot loader tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Keep the files outside boot.wim in the boot RAM disk when the firmware reads the WIM
# COPYRIGHT:   Copyright 2026 larperdev <cracanak@gmail.com>

import argparse
import os
import pathlib
import re
import selectors
import subprocess
import tempfile
import time

parser = argparse.ArgumentParser(description="Test the boot RAM disk built from a firmware-read boot.wim.")
parser.add_argument("build", type=pathlib.Path, help="debug AMD64 build with bootloader and host tools")
parser.add_argument("--firmware", type=pathlib.Path, default=pathlib.Path("/usr/share/OVMF"))
parser.add_argument("--code", type=pathlib.Path, help="UEFI firmware code image")
parser.add_argument("--vars", type=pathlib.Path, help="UEFI firmware variable image")
parser.add_argument("--qemu", default="qemu-system-x86_64", help="QEMU binary or wrapper")
parser.add_argument("--accel", default="kvm", help="QEMU accelerator")
parser.add_argument("--deadline", type=int, default=30, choices=range(1, 31), metavar="1-30",
                    help="Boot watchdog in seconds")
args = parser.parse_args()
build = args.build.resolve()
loader = build / "bootloader"
tools = build / "host-tools/bin"


def firmware_image(names):
    for name in names:
        path = args.firmware / name
        if path.exists():
            return path
    raise SystemExit(f"no {' or '.join(names)} in {args.firmware}")


code = args.code or firmware_image(["OVMF_CODE_4M.fd", "OVMF_CODE.fd"])
variables = args.vars or firmware_image(["OVMF_VARS_4M.fd", "OVMF_VARS.fd"])


def run(*command):
    subprocess.run([str(argument) for argument in command], check=True, stdout=subprocess.DEVNULL)


def build_wim(work):
    source = work / "wimsrc"
    (source / "Windows/system32").mkdir(parents=True)
    (source / "Windows/System32/config").mkdir(parents=True)
    for name in ["Windows/system32/ntdll.dll", "Windows/system32/kernel32.dll", "Windows/System32/config/SYSTEM"]:
        (source / name).write_bytes(b"test\n")
    wim = work / "boot.wim"
    run(tools / "wimage", "capture", source, wim, "LiberNT", "test", "--boot")
    return wim


def build_bcd(work):
    run(tools / "mkhive", "-h:BCD", "-u", "-d:" + str(work), loader / "image/mediawim/bcd.inf")
    bcd = work / "BCD"
    assert b"b\x00o\x00o\x00t\x00.\x00w\x00i\x00m" in bcd.read_bytes(), "the boot entry has no boot.wim"
    return bcd


def build_efisys(work, bcd, wim):
    efisys = work / "efisys.bin"
    run(tools / "fatten", efisys, "-format", "16384", "EFIBOOT",
        "-mkdir", "EFI", "-mkdir", "EFI/BOOT",
        "-add", loader / "bootmgfw.efi", "EFI/BOOT/bootx64.efi",
        "-mkdir", "EFI/LiberNT", "-mkdir", "EFI/LiberNT/Boot",
        "-add", loader / "winload.efi", "EFI/LiberNT/Boot/winload.efi",
        "-add", bcd, "EFI/LiberNT/Boot/BCD",
        "-add", wim, "boot.wim")
    return efisys


def build_iso(work, efisys, bcd):
    tree = work / "iso"
    (tree / "loader").mkdir(parents=True)
    (tree / "efi/boot").mkdir(parents=True)
    (tree / "efi/LiberNT/Boot").mkdir(parents=True)
    (tree / "medium").mkdir()
    (tree / "loader/efisys.bin").write_bytes(efisys.read_bytes())
    (tree / "loader/media.bcd").write_bytes(bcd.read_bytes())
    (tree / "efi/boot/bootx64.efi").write_bytes((loader / "bootmgfw.efi").read_bytes())
    (tree / "efi/LiberNT/Boot/winload.efi").write_bytes((loader / "winload.efi").read_bytes())
    (tree / "efi/LiberNT/Boot/BCD").write_bytes(bcd.read_bytes())
    (tree / "medium/sentinel.bin").write_bytes(bytes(2 * 1024 * 1024))
    iso = work / "ramdisk-medium.iso"
    run(tools / "mkisofs", "-quiet", "-o", iso, "-iso-level", "4", "-relaxed-filenames",
        "-volid", "LiberNT", "-volset", "LiberNT",
        "-eltorito-platform", "efi", "-eltorito-boot", "loader/efisys.bin", "-no-emul-boot",
        "-hide", "boot.catalog", "-duplicates-once", "-no-cache-inodes", "-graft-points", tree)
    return iso


def ramdisk_medium_files(serial):
    accounting = re.compile(rb"RAM disk: \d+ WIM entries, (\d+) MB of medium files")
    deadline = time.monotonic() + args.deadline
    trace = b""
    with selectors.DefaultSelector() as ready:
        ready.register(serial, selectors.EVENT_READ)
        while (remaining := deadline - time.monotonic()) > 0 and ready.select(remaining):
            chunk = os.read(serial.fileno(), 4096)
            if not chunk:
                break
            trace = (trace + chunk)[-65536:]
            match = accounting.search(trace)
            if match and b"RAM disk: built," in trace[match.end():]:
                return int(match[1])
            if b"RAM disk: failed," in trace:
                break
    raise AssertionError("The RAM disk did not finish building:\n" + trace[-4000:].decode("ascii", "replace"))


def boot(iso):
    command = [args.qemu, "-machine", "q35,accel=" + args.accel,
               "-cpu", "host" if args.accel in ("kvm", "hvf") else "max",
               "-m", "2048", "-smp", "2", "-nodefaults", "-no-user-config", "-nic", "none",
               "-display", "none", "-no-reboot",
               "-device", "VGA", "-monitor", "none",
               "-drive", f"if=pflash,format=raw,readonly=on,file={code}",
               "-drive", f"if=pflash,format=raw,snapshot=on,file={variables}",
               "-drive", f"file={iso},media=cdrom,readonly=on", "-serial", "stdio"]
    with subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE) as vm:
        try:
            return ramdisk_medium_files(vm.stdout)
        finally:
            vm.terminate()
            try:
                vm.wait(timeout=5)
            except subprocess.TimeoutExpired:
                vm.kill()
                vm.wait()


with tempfile.TemporaryDirectory(prefix="libernt-ramdisk-medium-") as directory:
    work = pathlib.Path(directory)
    wim = build_wim(work)
    bcd = build_bcd(work)
    iso = build_iso(work, build_efisys(work, bcd, wim), bcd)
    files = boot(iso)
    if files == 0:
        raise AssertionError("the firmware-read boot.wim left the medium files out of the RAM disk")
    print(f"PASS: the firmware-read boot.wim kept {files} MB of medium files")
