#!/usr/bin/env python3
# PROJECT:     LiberNT boot loader tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Check that the boot manager replaces what the firmware left on the screen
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

parser = argparse.ArgumentParser(description="Test the screen of the boot menu countdown in a QEMU guest.")
parser.add_argument("build", type=pathlib.Path, help="Build with bootloader and bootloadermediabcd")
parser.add_argument("--arch", choices=sorted(GUESTS), default="amd64", help="Architecture of the build")
parser.add_argument("--code", type=pathlib.Path, required=True, help="UEFI firmware code image")
parser.add_argument("--vars", type=pathlib.Path, help="UEFI firmware variable image")
parser.add_argument("--accel", default="kvm", help="QEMU accelerator")
parser.add_argument("--deadline", type=int, default=30, help="Seconds the boot may take")
parser.add_argument("--keep", type=pathlib.Path, help="Copy the screen dump to this file")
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
    subprocess.run(["mmd", "-i", disk, "::/EFI", "::/EFI/BOOT", "::/EFI/LiberNT", "::/EFI/LiberNT/Boot"], check=True)
    for source, target in [(loader / "bootmgfw.efi", "EFI/BOOT/" + boot_file),
                           (work / "BCD", "EFI/LiberNT/Boot/BCD")]:
        subprocess.run(["mcopy", "-i", disk, source, "::/" + target], check=True)
    return disk


def read_screen(path):
    data = path.read_bytes()
    header = re.match(rb"P6\s+(\d+)\s+(\d+)\s+255\s", data)
    assert header, data[:32]
    width, height = int(header[1]), int(header[2])
    pixels = data[header.end():]
    assert len(pixels) == width * height * 3, (len(pixels), width, height)
    return width, height, pixels


def lit_pixels(screen, left, top, right, bottom):
    width, _, pixels = screen
    count = 0
    for row in range(top, bottom):
        line = pixels[(row * width + left) * 3:(row * width + right) * 3]
        count += sum(1 for index in range(0, len(line), 3) if line[index:index + 3] != b"\0\0\0")
    return count


def countdown_box(screen):
    width, height, _ = screen
    return 0, height - 110, width, height - 40


def countdown_screen(work):
    disk = make_disk(work)
    log = work / "serial"
    monitor = work / "monitor"
    dump = work / "screen.ppm"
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
        command += ["-device", "ramfb"]
    with subprocess.Popen(command) as vm:
        deadline = time.monotonic() + args.deadline
        try:
            serial = ""
            while not re.search(r"BCD store [^\r\n]*timeout 20 s", serial):
                assert time.monotonic() < deadline and vm.poll() is None, f"no boot menu in {serial[-2000:]!r}"
                time.sleep(.04)
                serial = log.read_bytes().decode("ascii", "replace") if log.exists() else ""
            with socket.socket(socket.AF_UNIX) as control:
                control.connect(str(monitor))
                while True:
                    assert time.monotonic() < deadline and vm.poll() is None, "no countdown on the screen"
                    dump.unlink(missing_ok=True)
                    control.sendall(f"screendump {dump}\n".encode())
                    time.sleep(.3)
                    if not dump.exists() or dump.stat().st_size < 16:
                        continue
                    screen = read_screen(dump)
                    if lit_pixels(screen, *countdown_box(screen)):
                        return screen
        finally:
            vm.terminate()


with tempfile.TemporaryDirectory(prefix="libernt-fw-screen-") as directory:
    work = pathlib.Path(directory)
    screen = countdown_screen(work)
    if args.keep:
        args.keep.write_bytes((work / "screen.ppm").read_bytes())
    width, height, _ = screen
    left_over = {"top": (0, 0, width, height // 5),
                 "left": (0, 0, width // 5, height * 3 // 4),
                 "right": (width * 4 // 5, 0, width, height * 3 // 4),
                 "bottom": (0, height - 24, width, height)}
    for name, box in left_over.items():
        lit = lit_pixels(screen, *box)
        assert lit == 0, f"{lit} pixels of the firmware's screen are left at the {name}"
    assert lit_pixels(screen, width // 5, height // 5, width * 4 // 5, height * 3 // 4), "the firmware logo is not drawn"
    print("PASS: the countdown is on a black screen with the firmware logo")
