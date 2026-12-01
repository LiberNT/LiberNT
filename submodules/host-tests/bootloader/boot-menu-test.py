#!/usr/bin/env python3
# PROJECT:     LiberNT boot loader tests
# LICENSE:     See COPYING in the top-level directory
# PURPOSE:     Exercise the boot menu timeout, F10 editing and cancellation in an AMD64 UEFI guest
# COPYRIGHT:   Copyright 2026 The LiberNT Project

import argparse
import pathlib
import re
import socket
import subprocess
import tempfile
import time

parser = argparse.ArgumentParser(description="Test F10 and the boot menu timeout in a QEMU guest.")
parser.add_argument("build", type=pathlib.Path, help="AMD64 build with bootloader and bootloadermediabcd")
parser.add_argument("--firmware", type=pathlib.Path, default=pathlib.Path("/usr/share/OVMF"))
parser.add_argument("--code", type=pathlib.Path, help="UEFI firmware code image")
parser.add_argument("--vars", type=pathlib.Path, help="UEFI firmware variable image")
parser.add_argument("--accel", default="kvm", help="QEMU accelerator")
parser.add_argument("--deadline", type=int, default=30, help="Seconds one boot may take")
args = parser.parse_args()
build = args.build.resolve()
loader = build / "bootloader"
tools = build / "host-tools/bin"
media = (loader / "image/media/bcd.inf").read_text()
code = args.code or args.firmware / "OVMF_CODE_4M.fd"
variables = args.vars or args.firmware / "OVMF_VARS_4M.fd"
keys = {" ": "spc", "=": "equal", ":": "shift-semicolon", "/": "slash", ".": "dot"}


def element(source, number, value):
    pattern = rf'(?m)^([^\n]*\\Elements\\{number}","Element",0x1,)[^\n]*$'
    updated, count = re.subn(pattern, lambda m: m[1] + value, source)
    assert count == 1, number
    return updated


def make_disk(work, source):
    (work / "BCD").unlink(missing_ok=True)
    source = element(source, "16000010", "01")
    source = element(source, "260000a0", "01")
    (work / "bcd.inf").write_text(source, encoding="utf-16")
    subprocess.run([tools / "mkhive", "-h:BCD", "-u", "-d:" + str(work), work / "bcd.inf"],
                   check=True, stdout=subprocess.DEVNULL)
    disk = work / "esp.img"
    with disk.open("wb") as stream:
        stream.truncate(32 * 1024 * 1024)
    subprocess.run(["mformat", "-i", disk, "::"], check=True)
    subprocess.run(["mmd", "-i", disk, "::/EFI", "::/EFI/BOOT", "::/EFI/LiberNT", "::/EFI/LiberNT/Boot",
                    "::/Windows", "::/Windows/system32"],
                   check=True)
    for source, target in [(loader / "bootmgfw.efi", "EFI/BOOT/BOOTX64.EFI"),
                           (loader / "winload.efi", "EFI/LiberNT/Boot/winload.efi"),
                           (loader / "winload.efi", "Windows/system32/winload.efi"),
                           (work / "BCD", "EFI/LiberNT/Boot/BCD")]:
        subprocess.run(["mcopy", "-i", disk, source, "::/" + target], check=True)
    return disk


def boot(work, timeout, edit=None, text=False, autostart=False, source=media):
    disk = make_disk(work, source)
    log = work / "serial"
    monitor = work / "monitor"
    log.unlink(missing_ok=True)
    monitor.unlink(missing_ok=True)
    command = ["qemu-system-x86_64", "-machine", "q35,accel=" + args.accel,
               "-cpu", "host" if args.accel in ("kvm", "hvf") else "max",
               "-m", "768", "-nic", "none", "-display", "none", "-no-reboot",
               "-drive", f"if=pflash,format=raw,readonly=on,file={code}",
               "-drive", f"if=pflash,format=raw,snapshot=on,file={variables}",
               "-drive", f"if=virtio,format=raw,snapshot=on,file={disk}", "-serial", f"file:{log}",
               "-monitor", f"unix:{monitor},server=on,wait=off"]
    if text:
        command += ["-vga", "none"]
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
            raise AssertionError(f"missing {pattern!r} in {serial[-2000:]!r}")

        try:
            actual = int(wait_for(r"BCD store [^\r\n]*timeout (-?\d+) s"))
            assert actual == timeout, (actual, timeout)
            print(f"{'text' if text else 'graphical'} menu, edit={edit!r}: {actual}s", flush=True)
            with socket.socket(socket.AF_UNIX) as keyboard:
                keyboard.connect(str(monitor))

                def key(name):
                    keyboard.sendall(f"sendkey {name} 40\n".encode())
                    time.sleep(.12)

                if edit is not None:
                    key("f10")
                    time.sleep(.4)
                    key("spc")
                    key("x")
                    key("esc")
                    time.sleep(.3)
                    key("f10")
                    time.sleep(.4)
                    for character in edit:
                        key(keys.get(character) or ("shift-" + character.lower() if character.isupper() else character))
                    key("ret")
                elif actual > 0 and not autostart:
                    key("spc")
                    time.sleep(.3)
                    key("ret")
                return wait_for(r"OS loader: system root [^\r\n]*, options ([^\r\n]*)\r")
        finally:
            vm.terminate()


def check_store_defaults():
    stores = ["template", "", "standard", "media", "mediawim"]
    if (loader / "image/media/pcat/bcd.inf").exists():
        stores.extend(["standardpcat", "media/pcat", "mediawim/pcat"])
    for directory in stores:
        path = loader / "image" / directory / "bcd.inf"
        source = path.read_text()
        assert r"\Elements\25000004" in source, f"{path} lacks the timeout"
        assert r"\Elements\55000004" not in source, f"{path} has a second timeout"


check_store_defaults()
with tempfile.TemporaryDirectory(prefix="libernt-boot-menu-") as directory:
    work = pathlib.Path(directory)
    installed = (loader / "image/template/bcd.inf").read_text()
    boot(work, 13, source=element(installed, "25000004", "0d"))
    regular = boot(work, 3)
    edited = boot(work, 3, edit=" numproc=1")
    assert edited == regular + " numproc=1", (edited, regular)
    assert boot(work, 3, edit=" numproc=1", text=True) == edited
    assert boot(work, 3, autostart=True) == regular
    assert boot(work, 0, source=element(media, "25000004", "00")) == regular
    print("PASS: F10, Escape, one-boot options, graphical and text input, and the BCD timeout")
