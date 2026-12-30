# Boot application files

This page describes how the boot manager reads an application named by a BCD entry, and where ramdisk-backed images currently differ.

## Files on a volume

`BmStartApplication` reads a path from the boot device with `FwReadBootFile`, or from another volume with `FsReadFile`. The NTFS path uses `NrLoadPath`.

`NrAppendAttribute` refuses NTFS streams marked compressed or encrypted. A boot application stored in one of those streams cannot be read by this path.

## Files inside a ramdisk image

When a BCD entry names a ramdisk image, `BmStartApplication` calls `FsReadImageFile`. That function reads the application from a CDFS image. It does not read an application stored inside a WIM or a disk image on a RAM disk.

This is separate from the WIM-backed NTFS RAM disk that `OslBuildRamdisk` can build after `winload` has started. That later support does not let the boot manager read its initial application from a WIM.

The relevant paths are `BmStartApplication` in `bootloader/bootmgr/app.c`, `FsReadImageFile` in `bootloader/lib/fs.c`, `NrAppendAttribute` and `NrLoadPath` in `bootloader/lib/ntfsread.c`, and `OslBuildRamdisk` in `bootloader/winload/ramdisk.c`.
