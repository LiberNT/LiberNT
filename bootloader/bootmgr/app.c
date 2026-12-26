/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Boot application image loading
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <bl.h>

#define BM_STARTUP_CHARS 48

static
ULONG
BmFoldChecksum(
    _In_ ULONG Sum)
{
    return (Sum & 0xFFFF) + (Sum >> 16);
}

static
ULONG
BmSubtractChecksum(
    _In_ ULONG Sum,
    _In_ ULONG Word)
{
    if ((Sum & 0xFFFF) >= Word)
        return Sum - Word;

    return (((Sum & 0xFFFF) - Word) & 0xFFFF) - 1;
}

static
ULONG
BmImageChecksum(
    _In_reads_bytes_(Length) const UCHAR* Image,
    _In_ ULONG Length,
    _In_ ULONG HeaderSum)
{
    ULONG Sum = 0;
    ULONG i;

    for (i = 0; i + 1 < Length; i += 2)
        Sum = BmFoldChecksum(Sum + (Image[i] | (Image[i + 1] << 8)));

    if (Length & 1)
        Sum = BmFoldChecksum(Sum + Image[Length - 1]);

    Sum = BmFoldChecksum(Sum) & 0xFFFF;
    Sum = BmSubtractChecksum(Sum, HeaderSum & 0xFFFF);
    Sum = BmSubtractChecksum(Sum, HeaderSum >> 16);

    return Sum + Length;
}

static
VOID
BmPrintGuid(
    _In_reads_bytes_(16) const UCHAR* Guid)
{
    FwPrint(L"%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
            Guid[3], Guid[2], Guid[1], Guid[0],
            Guid[5], Guid[4], Guid[7], Guid[6],
            Guid[8], Guid[9], Guid[10], Guid[11], Guid[12], Guid[13], Guid[14], Guid[15]);
}

static
VOID
BmPrintDeviceIdentity(
    _In_ PBCD_DEVICE BcdDevice)
{
    switch (BcdDevice->Type)
    {
        case BcdDeviceMbrPartition:
            FwPrint(L"The boot entry expects the system on the disk with signature 0x%08lx, "
                    L"in the partition starting at byte 0x%I64x.\r\n",
                    BcdDevice->Signature, BcdDevice->PartitionOffset);
            break;

        case BcdDeviceGptPartition:
            FwPrint(L"The boot entry expects the system in partition ");
            BmPrintGuid(BcdDevice->Partition);
            FwPrint(L" of disk ");
            BmPrintGuid(BcdDevice->Disk);
            FwPrint(L".\r\n");
            break;

        case BcdDeviceLocate:
            FwPrint(L"The boot entry expects the system on any disk containing %s.\r\n",
                    BcdDevice->LocatePath);
            break;

        default:
            break;
    }
}

BOOLEAN
BmStartApplication(
    _In_ PBM_ENTRY Entry,
    _In_ PCWSTR StorePath,
    _In_ PBM_STARTUP Startup,
    _Out_ PBOOLEAN Cancelled)
{
    WCHAR Options[BM_PATH_CHARS + BCD_ID_CHARS + BM_STARTUP_CHARS +
                  BM_LOAD_OPTIONS_CHARS + RTL_NUMBER_OF(BM_LOAD_OPTIONS_PREFIX)];
    WCHAR Path[BM_PATH_CHARS];
    PIMAGE_NT_HEADERS NtHeaders;
    BCD_DEVICE BcdDevice;
    DK_DEVICE Device;
    PVOID Image;
    ULONG Size;
    BOOLEAN Started = FALSE;

    *Cancelled = FALSE;

    if (Entry->FirmwareDevice)
    {
        Started = FwStartFirmwareApplication(Entry->FirmwareDevice, Entry->FirmwarePath, Entry->FirmwareOptions);
        if (!Started)
            FwPrint(L"%s could not be started.\r\n", Entry->FirmwarePath);
        return Started;
    }

    if (!BcdGetDevice(&Entry->Object, BcdLibraryDevice_ApplicationDevice, &BcdDevice) ||
        !BcdGetString(&Entry->Object, BcdLibraryString_ApplicationPath, Path, RTL_NUMBER_OF(Path)))
    {
        FwPrint(L"The boot entry has no application device or path.\r\n");
        return FALSE;
    }

    if (BcdDevice.Ramdisk && BcdDevice.RamdiskPath[0] != UNICODE_NULL)
    {
        if (BcdDevice.Type == BcdDeviceBoot)
        {
            Image = FsReadImageFile(NULL, BcdDevice.RamdiskPath, Path, &Size);
        }
        else if (DkOpenBcdDevice(&BcdDevice, &Device))
        {
            Image = FsReadImageFile(&Device, BcdDevice.RamdiskPath, Path, &Size);
        }
        else
        {
            FwPrint(L"The volume holding %s was not found.\r\n", BcdDevice.RamdiskPath);
            return FALSE;
        }
    }
    else if (BcdDevice.Type == BcdDeviceBoot)
    {
        Image = FwReadBootFile(Path, &Size);
    }
    else if (DkOpenBcdDevice(&BcdDevice, &Device))
    {
        Image = FsReadFile(&Device, Path, &Size);
    }
    else
    {
        FwPrint(L"The operating system could not be loaded because the disk or partition it is on could not be found.\r\n");
        BmPrintDeviceIdentity(&BcdDevice);
        FwPrint(L"File: %s\r\nStatus: 0xc000000e\r\nInfo: The boot selection failed because a required device is inaccessible.\r\n", Path);
        return FALSE;
    }

    if (!Image)
    {
        FwPrint(L"%s could not be read.\r\n", Path);
        return FALSE;
    }

    if (!NT_SUCCESS(RtlImageNtHeaderEx(0, Image, Size, &NtHeaders)) ||
        ((NtHeaders->FileHeader.Machine != IMAGE_FILE_MACHINE_NATIVE) &&
         (NtHeaders->FileHeader.Machine != FwApplicationMachine)) ||
        BmImageChecksum(Image, Size, NtHeaders->OptionalHeader.CheckSum) !=
            NtHeaders->OptionalHeader.CheckSum)
    {
        FwPrint(L"%s is not a valid boot application.\r\n", Path);
        FwFreePages(Image, Size);
        return FALSE;
    }

    if (NtHeaders->OptionalHeader.Subsystem == FwApplicationSubsystem)
    {
        if (!NT_SUCCESS(RtlStringCchPrintfW(Options, RTL_NUMBER_OF(Options), L"%s %s %s%lu%s%s%s%s",
                                            Entry->Id, StorePath, BM_STARTUP_OPTION, Startup->Profile,
                                            Startup->UndoUpdate ? L" " BM_UNDO_UPDATE_OPTION : L"",
                                            Startup->LastStartFailed ? L" " BM_LAST_START_FAILED_OPTION : L"",
                                            Entry->EditedOptions ? L" " BM_LOAD_OPTIONS_PREFIX : L"",
                                            Entry->EditedOptions ? Entry->EditedOptions : L"")))
        {
            FwPrint(L"The boot options are too long.\r\n");
            FwFreePages(Image, Size);
            return FALSE;
        }
        Started = FwStartImage(Path, Image, Size, Options, Cancelled);
        if (!Started && !*Cancelled)
            FwPrint(L"%s did not start the operating system.\r\n", Path);
    }
    else if (NtHeaders->OptionalHeader.Subsystem == IMAGE_SUBSYSTEM_WINDOWS_BOOT_APPLICATION)
    {
        FwPrint(L"%s is a Windows boot application, which this boot manager cannot start.\r\n", Path);
    }
    else
    {
        FwPrint(L"%s is not a boot application.\r\n", Path);
    }

    FwFreePages(Image, Size);
    return Started;
}
