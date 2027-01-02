# Installing LiberNT

> **English** | [中文](translations/zh-CN/INSTALL.md) | [Français](translations/fr-FR/INSTALL.md) | [Español](translations/es-ES/INSTALL.md) | [日本語](translations/ja-JP/INSTALL.md) | [العربية](translations/ar-MA/INSTALL.md) | [Українська](translations/uk-UA/INSTALL.md)

## Building the images

Set up the build environment and configure a build as described in [Building](README.md#building). Then build the image you need from the output folder, for example `output-Clang-amd64-debug`:

| Command | Creates | Use it to |
|---|---|---|
| `ninja liberntiso` | `LiberNT.iso` | Run LiberNT from a CD image, or start LiberNT Setup from it and install LiberNT on a disk. |
| `ninja liberntimg` | `LiberNT.img` | Boot a disk with LiberNT already installed. It boots with UEFI or BIOS. |
| `ninja liberntvhd` | `LiberNT.vhd`, `LiberNT.vhdx` | Use the same preinstalled disk in virtual machines: the VHD in VirtualBox and Hyper-V Generation 1, the VHDX in Hyper-V Generation 2, which does not take VHD disks. |

Each target builds everything it needs first, and the files are written to the output folder.

## Installing from the setup CD

Boot `LiberNT.iso` in a virtual machine or on a PC, and follow the instructions of LiberNT Setup. Setup lists the drives the way Windows Setup does, and can create, delete, format, shrink and extend partitions. It installs LiberNT on NTFS and creates the EFI system partition it needs.

In an EFI VM with an installed disk attached, mount `LiberNT.iso` as a virtual DVD and choose the DVD in the firmware's boot manager. VirtualBox's **Boot Device Order** setting applies to BIOS guests. [VirtualBox motherboard settings](https://docs.oracle.com/en/virtualization/virtualbox/7.2/user/working-with-vms.html#settings-motherboard)

## Booting from Ventoy

`LiberNT.iso` boots from Ventoy. This was tested with Ventoy 1.1.19, an MBR layout, and the `LiberNT.iso` of master copied to the data partition.

In UEFI mode Ventoy starts `\EFI\LiberNT\Boot\bootmgfw.efi` without a prompt. In BIOS mode Ventoy starts the ISO's boot sector, and you have to press a key at **Press any key to boot from CD or DVD**, the same prompt Windows install media show. Without the key press the boot sector falls back to the hard disk, which is Ventoy again, so the boot loops back to the Ventoy menu. After the key press, the LiberNT Boot Manager and the OS loader start from Ventoy's emulated CD drive, boot drive `0xE0`.

## Using the preinstalled disk

`LiberNT.img` needs no setup. Start it in a virtual machine such as QEMU, or write it to a USB drive or an SD card and boot the machine from it. Use `LiberNT.vhd` for virtual machines that take VHD disks, and `LiberNT.vhdx` for Hyper-V Generation 2 virtual machines, with Secure Boot turned off.

For a GRUB setup, present `LiberNT.img` as a disk device. GRUB's `loopback` can read the EFI loader inside the image. After the handoff, FreeLoader needs to access the image's boot configuration and system partition. [GRUB loopback booting](https://www.gnu.org/software/grub/manual/grub/html_node/Loopback-booting.html)

The preinstalled disk also carries LiberNT Setup. Run `C:\<architecture>\libernt.exe`, for example `C:\arm64\libernt.exe`, to install LiberNT on another disk from the running system.

## Running in QEMU

The preinstalled disk starts in QEMU when it is attached as an NVMe device. Its release zip names the file `ReactOS.img`. The commands below were run with the nt10.0-043-2555 images and reach the desktop about a minute after the firmware hands over to FreeLoader.

| Host | Architecture | Acceleration | Firmware |
|---|---|---|---|
| macOS on Apple silicon | arm64 | `hvf` | `edk2-aarch64-code.fd` |
| Linux x86\_64 | amd64 | `kvm` | `OVMF_CODE.fd` |

`vars.fd` is a writable copy of the matching variables file, `edk2-arm-vars.fd` or `OVMF_VARS.fd`; `OVMF_CODE.fd` is the image without Secure Boot.

arm64:

```sh
qemu-system-aarch64 -M virt -accel hvf -cpu host -smp 4 -m 4096 \
  -drive if=pflash,format=raw,file=edk2-aarch64-code.fd,readonly=on \
  -drive if=pflash,format=raw,file=vars.fd \
  -drive file=ReactOS.img,format=raw,if=none,id=hd0 \
  -device nvme,drive=hd0,serial=LIBERNT1 \
  -device ramfb -device qemu-xhci -device usb-kbd -device usb-tablet
```

amd64:

```sh
qemu-system-x86_64 -M q35 -accel kvm -cpu host -smp 4 -m 4096 \
  -drive if=pflash,format=raw,file=OVMF_CODE.fd,readonly=on \
  -drive if=pflash,format=raw,file=vars.fd \
  -drive file=ReactOS.img,format=raw,if=none,id=hd0 \
  -device nvme,drive=hd0,serial=LIBERNT1 \
  -vga std -device qemu-xhci -device usb-kbd -device usb-tablet
```

Two settings that a host can pick by default stop the kernel before the desktop:

| Setting | What happens |
|---|---|
| Disk on an AHCI or IDE controller | amd64 stops with `0x7B` at `IopMarkBootPartition` on AHCI and `0xCA` at `PiDevNodeStateMachine` on PIIX IDE |
| `usb-tablet` attached to an ICH9 EHCI controller | `0xCA` at `PiDevNodeStateMachine`; the same tablet on `qemu-xhci` boots |

## Help

For a hardware or driver problem, open **Device Manager** in **Control Panel**. If the affected device is listed, open its **Properties** and include the device name and **Device status** in your report.

If something goes wrong, report it in [Issues](https://github.com/LiberNT/LiberNT/issues) with the architecture, the build type, the commit you built and the steps that lead to the problem. Guides and notes are in the [Wiki](https://libernt.com/wiki/), and you can ask the team on [Discord](https://discord.gg/ETvp4kxHDZ) or [Matrix](https://matrix.to/#/#libernt:matrix.org).

By default, LiberNT keeps kernel diagnostic logs at the root of the boot volume. `lastboot.log` is the latest log and `prevboot.log` is the previous one, when present.

To keep these two files under the Windows directory, create `%SystemRoot%\Logs`. Open **Settings → System → Boot loader**, select the LiberNT entry and edit **Kernel parameters**. Set the `DEBUGPORT` option to `DEBUGPORT=FILE:\SystemRoot\Logs\lastboot.log`, leaving the other parameters in place, and restart. If LiberNT cannot open that path, it retries before falling back to the boot-volume root.

To record driver load results, open **Settings → System → Boot loader**, select the LiberNT entry, enable **Boot log**, and restart. The driver list is in `%SystemRoot%\ntbtlog.txt`.
