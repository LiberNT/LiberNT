# Boot application files

This page describes how the boot manager reads an application named by a BCD entry, and where the current file readers have limits.

## Files on a volume

`BmStartApplication` reads a path from the boot device with `FwReadBootFile`, or from another volume with `FsReadFile`. The BIOS implementation of `FwReadBootFile` goes through LiberNT's file reader. UEFI can read the boot file through the firmware file protocol.

`FsReadFile` narrows its UTF-16 path before calling `FsReadFileA`. `FsNarrowPath` rejects characters above U+007F, so the reader cannot open an NTFS application path containing non-ASCII characters. When `FsReadFileA` mounts an NTFS volume, it calls `NrLoadPath`.

The NTFS reader refuses compressed or encrypted streams in `NrAppendAttribute`. This restriction applies when the loader's own NTFS reader reads the file.

## Files inside a ramdisk image

When a BCD entry names a ramdisk image, `BmStartApplication` calls `FsReadImageFile`. That function reads the application from a CDFS image. It does not read an application stored inside a WIM or a disk image on a RAM disk.

This is separate from the WIM-backed NTFS RAM disk that `OslBuildRamdisk` can build after `winload` has started. That later support does not let the boot manager read its initial application from a WIM.

The relevant code is `BmStartApplication` in `bootloader/bootmgr/app.c`; BIOS `FwReadBootFile` in `bootloader/bios/disk.c:558` and UEFI `FwReadBootFile` in `bootloader/uefi/uefi.c:581`; `FsReadFileA` and `FsReadImageFile` in `bootloader/lib/fs.c:44` and `bootloader/lib/fs.c:128`; `NrLoadPath` and `NrAppendAttribute` in `bootloader/lib/ntfsread.c`; and `OslBuildRamdisk` in `bootloader/winload/ramdisk.c`.
