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

parser = argparse.ArgumentParser(description="Test F10 and the default hardware and VM timeouts with KVM.")
parser.add_argument("build", type=pathlib.Path, help="AMD64 build with bootloader and bootloadermediabcd")
parser.add_argument("--firmware", type=pathlib.Path, default=pathlib.Path("/usr/share/OVMF"))
args = parser.parse_args()
build = args.build.resolve()
loader = build / "bootloader"
tools = build / "host-tools/bin"
media = (loader / "image/media/bcd.inf").read_text()


def element(source, number, value):
    pattern = rf'(?m)^([^\n]*\\Elements\\{number}","Element",0x1,)[^\n]*$'
    updated, count = re.subn(pattern, (lambda m: m[1] + value) if value is not None else "", source)
    assert count == 1, number
    return updated


def make_disk(work, virtual_timeout, source):
    (work / "BCD").unlink(missing_ok=True)
    source = element(source, "16000010", "01")
    source = element(source, "260000a0", "01")
    if virtual_timeout != "default":
        source = element(source, "55000004", virtual_timeout)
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


def boot(work, guest, virtual_timeout, timeout, edit=False, text=False, autostart=False, source=media):
    disk = make_disk(work, virtual_timeout, source)
    log = work / "serial"
    monitor = work / "monitor"
    log.unlink(missing_ok=True)
    monitor.unlink(missing_ok=True)
    command = ["qemu-system-x86_64", "-machine", "q35,accel=kvm", "-cpu", "host" if guest else "host,hypervisor=off",
               "-m", "768", "-nic", "none", "-display", "none", "-no-reboot",
               "-drive", f"if=pflash,format=raw,readonly=on,file={args.firmware}/OVMF_CODE_4M.fd",
               "-drive", f"if=pflash,format=raw,snapshot=on,file={args.firmware}/OVMF_VARS_4M.fd",
               "-drive", f"if=virtio,format=raw,snapshot=on,file={disk}", "-serial", f"file:{log}",
               "-monitor", f"unix:{monitor},server=on,wait=off"]
    if text:
        command += ["-vga", "none"]
    with subprocess.Popen(command) as vm:
        deadline = time.monotonic() + 30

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
            print(f"{'text' if text else 'graphical'} menu, hypervisor={guest}, VirtTimeout={virtual_timeout}: {actual}s", flush=True)
            with socket.socket(socket.AF_UNIX) as keyboard:
                keyboard.connect(str(monitor))

                def key(name):
                    keyboard.sendall(f"sendkey {name} 40\n".encode())
                    time.sleep(.12)

                if edit:
                    key("f10")
                    time.sleep(.4)
                    key("spc")
                    key("x")
                    key("esc")
                    time.sleep(.3)
                    key("f10")
                    time.sleep(.4)
                    for name in ("spc", "n", "u", "m", "p", "r", "o", "c", "equal", "1", "ret"):
                        key(name)
                elif actual > 0 and not autostart:
                    key("spc")
                    time.sleep(.3)
                    key("ret")
                return wait_for(r"OS loader: system root [^\r\n]*, options ([^\r\n]*)\r")
        finally:
            vm.terminate()


def check_store_defaults():
    stores = [("template", False), ("", False), ("standard", False), ("vhd", True), ("media", True), ("mediawim", True)]
    if (loader / "image/media/pcat/bcd.inf").exists():
        stores.extend([("standardpcat", False), ("vhdpcat", True), ("media/pcat", True), ("mediawim/pcat", True)])
    for directory, virtual in stores:
        path = loader / "image" / directory / "bcd.inf"
        source = path.read_text()
        assert r"\Elements\25000004" in source, f"{path} lacks the regular timeout"
        assert (r"\Elements\55000004" in source) == virtual, f"{path} VirtTimeout expected={virtual}"


check_store_defaults()
with tempfile.TemporaryDirectory(prefix="libernt-boot-menu-") as directory:
    work = pathlib.Path(directory)
    installed = (loader / "image/template/bcd.inf").read_text()
    boot(work, True, "default", 13, source=element(installed, "25000004", "0d"))
    edited = boot(work, True, "default", 3, edit=True)
    regular = boot(work, False, "default", 30)
    assert edited == regular + " numproc=1", (edited, regular)
    assert boot(work, True, "default", 3, edit=True, text=True) == edited
    assert boot(work, True, "default", 3, autostart=True) == regular
    assert boot(work, True, "07", 7) == regular
    assert boot(work, True, None, 30) == regular
    assert boot(work, True, "00", 0) == regular
    print("PASS: F10, Escape, one-boot options, graphical and text input, and BCD timeout selection")
