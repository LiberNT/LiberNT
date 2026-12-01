/*
 * PROJECT:     LiberNT SMB client redirector
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     MRxQueryVolumeInfo: the volume classes a share answers locally
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 *
 * GetFileInformationByHandle asks FileFsVolumeInformation for every file (kernel32
 * fileinfo.c), GetDiskFreeSpace asks the size classes and GetVolumeInformation the
 * attribute class. The wire has no volume upcall (the opcode list is frozen), so the
 * answers are the share's own: the share's name as the label and a serial number made
 * from it (stable for a share, different between shares), the attributes of a
 * case-preserving Unicode file system, and nominal sizes. FileFsDeviceInformation never
 * comes here: the I/O manager answers it from the device object.
 */
#define MINIRDR__NAME "Value is ignored, only fact of definition"
#include <rx.h>
#include <windef.h>
#include <winerror.h>
#include <debug.h>

#define MRXSMB_KERNEL
#include "mrxsmb.h"
#include "mrxsmb_write.h"

/* nominal sizes: 4 KiB clusters, 64 GiB of which half is free */
#define MRXSMB_SECTOR_SIZE          512
#define MRXSMB_SECTORS_PER_UNIT     8
#define MRXSMB_TOTAL_UNITS          (16 * 1024 * 1024)
#define MRXSMB_FREE_UNITS           (8 * 1024 * 1024)

/* the last component of \server\share */
static VOID
MrxsmbShareLeaf(PRX_CONTEXT RxContext, PWCH *Name, PUSHORT Length)
{
    PMRX_NET_ROOT NetRoot = RxContext->pFcb->pNetRoot;
    PUNICODE_STRING Full = (NetRoot != NULL) ? NetRoot->pNetRootName : NULL;
    USHORT i;

    *Name = NULL;
    *Length = 0;
    if (Full == NULL || Full->Buffer == NULL)
        return;
    for (i = Full->Length / sizeof(WCHAR); i > 0; i--)
    {
        if (Full->Buffer[i - 1] == L'\\')
            break;
    }
    *Name = &Full->Buffer[i];
    *Length = Full->Length - i * sizeof(WCHAR);
}

/* FNV-1a over the upper-cased \server\share: one serial per share */
static ULONG
MrxsmbShareSerial(PRX_CONTEXT RxContext)
{
    PMRX_NET_ROOT NetRoot = RxContext->pFcb->pNetRoot;
    PUNICODE_STRING Full = (NetRoot != NULL) ? NetRoot->pNetRootName : NULL;
    ULONG Hash = 2166136261u;
    USHORT i;

    if (Full == NULL || Full->Buffer == NULL)
        return Hash;
    for (i = 0; i < Full->Length / sizeof(WCHAR); i++)
    {
        Hash ^= RtlUpcaseUnicodeChar(Full->Buffer[i]);
        Hash *= 16777619u;
    }
    return Hash;
}

NTSTATUS NTAPI
MrxsmbQueryVolumeInfo(PRX_CONTEXT RxContext)
{
    PVOID Buffer = RxContext->Info.Buffer;
    LONG Length = RxContext->Info.Length;
    PWCH Label;
    USHORT LabelLength, ToCopy;

    switch (RxContext->Info.FsInformationClass)
    {
    case FileFsVolumeInformation:
    {
        PFILE_FS_VOLUME_INFORMATION Info = Buffer;

        if (Length < (LONG)FIELD_OFFSET(FILE_FS_VOLUME_INFORMATION, VolumeLabel))
            return STATUS_BUFFER_TOO_SMALL;
        MrxsmbShareLeaf(RxContext, &Label, &LabelLength);
        Info->VolumeCreationTime.QuadPart = 0;
        Info->VolumeSerialNumber = MrxsmbShareSerial(RxContext);
        Info->VolumeLabelLength = LabelLength;
        Info->SupportsObjects = FALSE;
        Length -= FIELD_OFFSET(FILE_FS_VOLUME_INFORMATION, VolumeLabel);
        ToCopy = (USHORT)min((LONG)LabelLength, Length);
        if (ToCopy != 0)
            RtlCopyMemory(Info->VolumeLabel, Label, ToCopy);
        RxContext->Info.Length = Length - ToCopy;
        return (ToCopy < LabelLength) ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
    }

    case FileFsAttributeInformation:
    {
        static const WCHAR FsName[] = L"NTFS";
        PFILE_FS_ATTRIBUTE_INFORMATION Info = Buffer;

        if (Length < (LONG)FIELD_OFFSET(FILE_FS_ATTRIBUTE_INFORMATION, FileSystemName))
            return STATUS_BUFFER_TOO_SMALL;
        Info->FileSystemAttributes = FILE_CASE_PRESERVED_NAMES | FILE_UNICODE_ON_DISK;
        Info->MaximumComponentNameLength = 255;
        Info->FileSystemNameLength = sizeof(FsName) - sizeof(WCHAR);
        Length -= FIELD_OFFSET(FILE_FS_ATTRIBUTE_INFORMATION, FileSystemName);
        ToCopy = (USHORT)min((LONG)(sizeof(FsName) - sizeof(WCHAR)), Length);
        if (ToCopy != 0)
            RtlCopyMemory(Info->FileSystemName, FsName, ToCopy);
        RxContext->Info.Length = Length - ToCopy;
        return (ToCopy < sizeof(FsName) - sizeof(WCHAR)) ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
    }

    case FileFsSizeInformation:
    {
        PFILE_FS_SIZE_INFORMATION Info = Buffer;

        if (Length < (LONG)sizeof(FILE_FS_SIZE_INFORMATION))
            return STATUS_BUFFER_TOO_SMALL;
        Info->TotalAllocationUnits.QuadPart = MRXSMB_TOTAL_UNITS;
        Info->AvailableAllocationUnits.QuadPart = MRXSMB_FREE_UNITS;
        Info->SectorsPerAllocationUnit = MRXSMB_SECTORS_PER_UNIT;
        Info->BytesPerSector = MRXSMB_SECTOR_SIZE;
        RxContext->Info.Length = Length - sizeof(FILE_FS_SIZE_INFORMATION);
        return STATUS_SUCCESS;
    }

    case FileFsFullSizeInformation:
    {
        PFILE_FS_FULL_SIZE_INFORMATION Info = Buffer;

        if (Length < (LONG)sizeof(FILE_FS_FULL_SIZE_INFORMATION))
            return STATUS_BUFFER_TOO_SMALL;
        Info->TotalAllocationUnits.QuadPart = MRXSMB_TOTAL_UNITS;
        Info->CallerAvailableAllocationUnits.QuadPart = MRXSMB_FREE_UNITS;
        Info->ActualAvailableAllocationUnits.QuadPart = MRXSMB_FREE_UNITS;
        Info->SectorsPerAllocationUnit = MRXSMB_SECTORS_PER_UNIT;
        Info->BytesPerSector = MRXSMB_SECTOR_SIZE;
        RxContext->Info.Length = Length - sizeof(FILE_FS_FULL_SIZE_INFORMATION);
        return STATUS_SUCCESS;
    }

    default:
        return STATUS_INVALID_PARAMETER;
    }
}
