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

## Using the preinstalled disk

`LiberNT.img` needs no setup. Start it in a virtual machine such as QEMU, or write it to a USB drive or an SD card and boot the machine from it. Use `LiberNT.vhd` for virtual machines that take VHD disks, and `LiberNT.vhdx` for Hyper-V Generation 2 virtual machines, with Secure Boot turned off.

For a GRUB setup, present `LiberNT.img` as a disk device. GRUB's `loopback` can read the EFI loader inside the image. After the handoff, FreeLoader needs to access the image's boot configuration and system partition. [GRUB loopback booting](https://www.gnu.org/software/grub/manual/grub/html_node/Loopback-booting.html)

The preinstalled disk also carries LiberNT Setup. Run `C:\<architecture>\libernt.exe`, for example `C:\arm64\libernt.exe`, to install LiberNT on another disk from the running system.

## Help

For a hardware or driver problem, open **Device Manager** in **Control Panel**. If the affected device is listed, open its **Properties** and include the device name and **Device status** in your report.

If something goes wrong, report it in [Issues](https://github.com/LiberNT/LiberNT/issues) with the architecture, the build type, the commit you built and the steps that lead to the problem. Guides and notes are in the [Wiki](https://github.com/LiberNT/LiberNT/wiki), and you can ask the team on [Discord](https://discord.gg/ETvp4kxHDZ) or [Matrix](https://matrix.to/#/#libernt:matrix.org).

By default, LiberNT keeps kernel diagnostic logs in `%SystemRoot%\Logs`. `lastboot.log` is the latest log and `prevboot.log` is the previous one, when present. If LiberNT cannot create or open that directory, for example on read-only media, both files stay at the root of the boot volume instead, and that root has to be writable for the log to be kept at all.

To keep them somewhere else, open **Settings → System → Boot loader**, select the LiberNT entry and edit **Kernel parameters**. Set the `DEBUGPORT` option to `DEBUGPORT=FILE:<path>`, leaving the other parameters in place, and restart. If LiberNT cannot open that path, it retries before falling back to the boot-volume root.

To record driver load results, open **Settings → System → Boot loader**, select the LiberNT entry, enable **Boot log**, and restart. The driver list is in `%SystemRoot%\ntbtlog.txt`.
