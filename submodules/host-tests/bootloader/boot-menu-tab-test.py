#!/usr/bin/env python3
# PROJECT:     LiberNT boot loader tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that Tab moves the boot menu selection like the Down key
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

import argparse
import pathlib
import re
import socket
import subprocess
import tempfile
import time

GUESTS = {
    "arm64": ("qemu-system-aarch64", "virt", "BOOTAA64.EFI"),
    "amd64": ("qemu-system-x86_64", "q35", "BOOTX64.EFI"),
}

parser = argparse.ArgumentParser(description="Test the Tab key of the boot menu in a QEMU guest.")
parser.add_argument("build", type=pathlib.Path, help="Build with bootloader and bootloadermediabcd")
parser.add_argument("--arch", choices=sorted(GUESTS), default="amd64", help="Architecture of the build")
parser.add_argument("--code", type=pathlib.Path, required=True, help="UEFI firmware code image")
parser.add_argument("--vars", type=pathlib.Path, help="UEFI firmware variable image")
parser.add_argument("--accel", default="kvm", help="QEMU accelerator")
parser.add_argument("--deadline", type=int, default=30, help="Seconds one boot may take")
args = parser.parse_args()
build = args.build.resolve()
loader = build / "bootloader"
tools = build / "host-tools/bin"
emulator, machine, boot_file = GUESTS[args.arch]


def element(source, number, value):
    pattern = rf'(?m)^([^\n]*\\Elements\\{number}","Element",0x1,)[^\n]*$'
    updated, count = re.subn(pattern, lambda m: m[1] + value, source)
    assert count == 1, number
    return updated


def make_disk(work):
    source = (loader / "image/media/bcd.inf").read_text()
    source = element(source, "16000010", "01")
    source = element(source, "260000a0", "01")
    source = element(source, "25000004", "14")
    (work / "bcd.inf").write_text(source, encoding="utf-16")
    subprocess.run([tools / "mkhive", "-h:BCD", "-u", "-d:" + str(work), work / "bcd.inf"],
                   check=True, stdout=subprocess.DEVNULL)
    disk = work / "esp.img"
    with disk.open("wb") as stream:
        stream.truncate(32 * 1024 * 1024)
    subprocess.run(["mformat", "-i", disk, "::"], check=True)
    subprocess.run(["mmd", "-i", disk, "::/EFI", "::/EFI/BOOT", "::/EFI/LiberNT", "::/EFI/LiberNT/Boot",
                    "::/Windows", "::/Windows/system32"], check=True)
    for source, target in [(loader / "bootmgfw.efi", "EFI/BOOT/" + boot_file),
                           (loader / "winload.efi", "EFI/LiberNT/Boot/winload.efi"),
                           (loader / "winload.efi", "Windows/system32/winload.efi"),
                           (work / "BCD", "EFI/LiberNT/Boot/BCD")]:
        subprocess.run(["mcopy", "-i", disk, source, "::/" + target], check=True)
    return disk


def boot(disk, work, keys):
    log = work / "serial"
    monitor = work / "monitor"
    log.unlink(missing_ok=True)
    monitor.unlink(missing_ok=True)
    command = [emulator, "-machine", machine + ",accel=" + args.accel,
               "-cpu", "host" if args.accel in ("kvm", "hvf") else "max",
               "-m", "768", "-nic", "none", "-display", "none", "-no-reboot",
               "-drive", f"if=pflash,format=raw,readonly=on,file={args.code}",
               "-drive", f"if=virtio,format=raw,snapshot=on,file={disk}", "-serial", f"file:{log}",
               "-monitor", f"unix:{monitor},server=on,wait=off"]
    if args.vars:
        command[command.index("-serial"):command.index("-serial")] = [
            "-drive", f"if=pflash,format=raw,snapshot=on,file={args.vars}"]
    if args.arch == "arm64":
        command += ["-device", "ramfb", "-device", "qemu-xhci", "-device", "usb-kbd"]
    with subprocess.Popen(command) as vm:
        deadline = time.monotonic() + args.deadline

        def wait_for(pattern):
            serial = ""
            while time.monotonic() < deadline and vm.poll() is None:
                serial = log.read_bytes().decode("ascii", "replace") if log.exists() else ""
                match = re.search(pattern, serial)
                if match:
                    return match[1]
                time.sleep(.04)
            raise AssertionError(f"{keys}: missing {pattern!r} in {serial[-2000:]!r}")

        try:
            wait_for(r"BCD store [^\r\n]*timeout (20) s")
            with socket.socket(socket.AF_UNIX) as keyboard:
                keyboard.connect(str(monitor))
                for name in ["spc"] + keys:
                    keyboard.sendall(f"sendkey {name} 40\n".encode())
                    time.sleep(.4)
            return wait_for(r"OS loader: system root [^\r\n]*, options ([^\r\n]*)\r")
        finally:
            vm.terminate()


with tempfile.TemporaryDirectory(prefix="libernt-boot-menu-tab-") as directory:
    work = pathlib.Path(directory)
    disk = make_disk(work)
    regular = boot(disk, work, ["ret"])
    debugging = boot(disk, work, ["down", "ret", "ret"])
    isolated = boot(disk, work, ["down", "ret", "down", "ret"])
    assert len({regular, debugging, isolated}) == 3, (regular, debugging, isolated)
    print(f"regular: {regular!r}\ndebugging: {debugging!r}\nisolated: {isolated!r}", flush=True)

    actual = boot(disk, work, ["tab", "ret", "ret"])
    assert actual == debugging, f"Tab, Enter, Enter starts with {actual!r}, Down does with {debugging!r}"
    actual = boot(disk, work, ["tab", "ret", "tab", "ret"])
    assert actual == isolated, f"Tab in the startup options starts with {actual!r}, Down does with {isolated!r}"
    actual = boot(disk, work, ["tab", "tab", "tab", "ret"])
    assert actual == regular, f"Tab past the last entry starts with {actual!r}, the first entry does with {regular!r}"
    print("PASS: Tab moves the selection to the next entry and wraps")
