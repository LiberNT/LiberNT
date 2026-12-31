/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     File access on a block device
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <bl.h>
#include "ntfsread.h"

static DK_DEVICE FsMountedDevice;
static PNR_VOLUME FsMountedVolume;
static BOOLEAN FsMountedExFat;
static BOOLEAN FsMountedCdfs;

PVOID (*FsMemoryReader)(PCSTR Path, PULONG Size);
PCWSTR FsMemoryDriverName;

static
BOOLEAN
FsMount(
    _In_ PDK_DEVICE Device)
{
    if ((!FsMountedVolume && !FsMountedExFat && !FsMountedCdfs) ||
        FsMountedDevice.Firmware != Device->Firmware ||
        FsMountedDevice.Offset != Device->Offset)
    {
        if (FsMountedVolume)
            NrReleaseVolume(FsMountedVolume);

        FsMountedVolume = NrMountVolume(Device);
        FsMountedExFat = !FsMountedVolume && ExFatMount(Device);
        FsMountedCdfs = !FsMountedVolume && !FsMountedExFat && CdfsMount(Device);
        if (!FsMountedVolume && !FsMountedExFat && !FsMountedCdfs)
            return FALSE;

        FsMountedDevice = *Device;
    }

    return TRUE;
}

PVOID
FsReadFileA(
    _In_ PDK_DEVICE Device,
    _In_ PCSTR Path,
    _Out_ PULONG Size)
{
    *Size = 0;

    if (Device->Memory && FsMemoryReader)
        return FsMemoryReader(Path, Size);

    if (!FsMount(Device))
        return NULL;

    if (FsMountedVolume)
        return NrLoadPath(FsMountedVolume, Path, Size);

    return FsMountedExFat ? ExFatReadFile(Path, Size) : CdfsReadFile(Path, Size);
}

PVOID
FsOpenFileA(
    _In_ PDK_DEVICE Device,
    _In_ PCSTR Path,
    _Out_ PULONGLONG Size)
{
    *Size = 0;

    if ((Device->Memory && FsMemoryReader) || !FsMount(Device) || !FsMountedVolume)
        return NULL;

    return NrOpenPath(FsMountedVolume, Path, Size);
}

BOOLEAN
FsReadFileAt(
    _In_ PVOID File,
    _In_ ULONGLONG Offset,
    _Out_writes_bytes_(Length) PVOID Buffer,
    _In_ ULONG Length)
{
    return NrReadStream(File, Offset, Buffer, Length);
}

VOID
FsCloseFile(
    _In_ PVOID File)
{
    NrCloseStream(File);
}

static
BOOLEAN
FsNarrowPath(
    _In_ PCWSTR Path,
    _Out_writes_z_(BM_PATH_CHARS) PSTR AnsiPath)
{
    ULONG i;

    for (i = 0; Path[i] != UNICODE_NULL; i++)
    {
        if (i >= BM_PATH_CHARS - 1 || Path[i] > 0x7F)
            return FALSE;
        AnsiPath[i] = (CHAR)Path[i];
    }
    AnsiPath[i] = ANSI_NULL;
    return TRUE;
}

PVOID
FsReadFile(
    _In_ PDK_DEVICE Device,
    _In_ PCWSTR Path,
    _Out_ PULONG Size)
{
    CHAR AnsiPath[BM_PATH_CHARS];

    *Size = 0;
    if (!FsNarrowPath(Path, AnsiPath))
        return NULL;

    return FsReadFileA(Device, AnsiPath, Size);
}

BOOLEAN
FsRewriteFile(
    _In_ PDK_DEVICE Device,
    _In_ PCWSTR Path,
    _In_reads_bytes_(Size) const VOID* Data,
    _In_ ULONG Size)
{
    CHAR AnsiPath[BM_PATH_CHARS];

    /* TODO: rewrite files on NTFS volumes */
    if (Device->Memory || !FsNarrowPath(Path, AnsiPath) || !FsMount(Device) || !FsMountedExFat)
        return FALSE;

    if (ExFatRewriteFile(AnsiPath, Data, Size))
        return TRUE;

    /* After a failed write FatFs can still hold the old contents of a sector that reached the disk */
    ExFatUnmount();
    FsMountedExFat = FALSE;
    return FALSE;
}

PVOID
FsReadImageFile(
    _In_opt_ PDK_DEVICE Parent,
    _In_ PCWSTR ImagePath,
    _In_ PCWSTR Path,
    _Out_ PULONG Size)
{
    CHAR AnsiImage[BM_PATH_CHARS], AnsiPath[BM_PATH_CHARS];
    ULONGLONG FileSize;
    DK_DEVICE Image;
    PVOID File, Data = NULL, Buffer;
    ULONG BufferSize;

    *Size = 0;
    if (!FsNarrowPath(ImagePath, AnsiImage) || !FsNarrowPath(Path, AnsiPath))
        return NULL;

    File = Parent ? FsOpenFileA(Parent, AnsiImage, &FileSize) : NULL;
    if (File)
    {
        if (CdfsMountFile(File, FileSize))
            Data = CdfsReadFile(AnsiPath, Size);
        FsCloseFile(File);
    }
    else
    {
        Buffer = Parent ? FsReadFileA(Parent, AnsiImage, &BufferSize) : FwReadBootFile(ImagePath, &BufferSize);
        if (!Buffer)
            return NULL;
        RtlZeroMemory(&Image, sizeof(Image));
        Image.Memory = Buffer;
        Image.Length = BufferSize;
        Image.BlockSize = 1;
        if (CdfsMount(&Image))
            Data = CdfsReadFile(AnsiPath, Size);
        FwFreePages(Buffer, BufferSize);
    }

    /* TODO: applications inside WIM or disk images on a RAM disk are not read */
    FsMountedCdfs = FALSE;
    return Data;
}

PCWSTR
FsGetDriverName(
    _In_ PDK_DEVICE Device)
{
    if (Device->Memory && FsMemoryReader)
        return FsMemoryDriverName;

    if (FsMountedExFat)
        return ExFatIsExFat() ? L"exfat" : L"fastfat";

    if (FsMountedCdfs)
        return L"cdfs";

    return L"ntfs";
}
