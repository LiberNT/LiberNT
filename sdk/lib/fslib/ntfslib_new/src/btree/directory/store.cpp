/*
 * PROJECT:     LiberNT NTFS library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Stores one directory entry in the layout of an information class
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntfslib_new.h"
#include "ntfslib_new_internal.h"

/*
 * An entry fits when its name does; the padding that aligns the next one may be missing at the end of the buffer.
 * Of an entry that does not fit the beginning is stored, provided that the buffer reaches to the name.
 */
EXTERN_C
NTSTATUS
NtfsDirectoryStoreInfo(
    _In_ FILE_INFORMATION_CLASS InformationClass,
    _Inout_ PFILE_ID_BOTH_DIR_INFORMATION Info,
    _In_reads_bytes_(NameLength) PCWSTR Name,
    _In_ ULONG NameLength,
    _Out_writes_bytes_(*BufferLength) PVOID Buffer,
    _Inout_ PULONG BufferLength,
    _Out_ PULONG EntrySize)
{
    PUCHAR Entry = static_cast<PUCHAR>(Buffer);
    BOOLEAN HasShortName = FALSE;
    LARGE_INTEGER* FileId = NULL;
    ULONG NameOffset;
    ULONG Length;

    switch (InformationClass)
    {
        case FileNamesInformation:
            NameOffset = FIELD_OFFSET(FILE_NAMES_INFORMATION, FileName);
            break;
        case FileDirectoryInformation:
            NameOffset = FIELD_OFFSET(FILE_DIRECTORY_INFORMATION, FileName);
            break;
        case FileFullDirectoryInformation:
            NameOffset = FIELD_OFFSET(FILE_FULL_DIR_INFORMATION, FileName);
            break;
        case FileIdFullDirectoryInformation:
            NameOffset = FIELD_OFFSET(FILE_ID_FULL_DIR_INFORMATION, FileName);
            FileId = &reinterpret_cast<PFILE_ID_FULL_DIR_INFORMATION>(Entry)->FileId;
            break;
        case FileBothDirectoryInformation:
            NameOffset = FIELD_OFFSET(FILE_BOTH_DIR_INFORMATION, FileName);
            HasShortName = TRUE;
            break;
        case FileIdBothDirectoryInformation:
            NameOffset = FIELD_OFFSET(FILE_ID_BOTH_DIR_INFORMATION, FileName);
            FileId = &reinterpret_cast<PFILE_ID_BOTH_DIR_INFORMATION>(Entry)->FileId;
            HasShortName = TRUE;
            break;
        default:
            return STATUS_INVALID_INFO_CLASS;
    }

    Length = ALIGN_UP_BY(NameOffset + NameLength, sizeof(ULONGLONG));
    *EntrySize = Length;
    if (*BufferLength < NameOffset)
        return STATUS_BUFFER_OVERFLOW;
    if (Length > *BufferLength)
        Length = *BufferLength;
    RtlZeroMemory(Entry, Length);

    Info->NextEntryOffset = *EntrySize;
    Info->FileNameLength = NameLength;
    if (InformationClass == FileNamesInformation)
    {
        PFILE_NAMES_INFORMATION Names = reinterpret_cast<PFILE_NAMES_INFORMATION>(Entry);

        Names->NextEntryOffset = Info->NextEntryOffset;
        Names->FileIndex = Info->FileIndex;
        Names->FileNameLength = NameLength;
    }
    else
    {
        /* The other classes begin like FILE_DIRECTORY_INFORMATION, and all but that one have the size of the EAs next */
        RtlCopyMemory(Entry, Info, FIELD_OFFSET(FILE_DIRECTORY_INFORMATION, FileName));
        if (InformationClass != FileDirectoryInformation)
            reinterpret_cast<PFILE_FULL_DIR_INFORMATION>(Entry)->EaSize = Info->EaSize;
    }
    if (HasShortName)
    {
        PFILE_BOTH_DIR_INFORMATION Both = reinterpret_cast<PFILE_BOTH_DIR_INFORMATION>(Entry);

        Both->ShortNameLength = Info->ShortNameLength;
        RtlCopyMemory(Both->ShortName, Info->ShortName, sizeof(Both->ShortName));
    }
    if (FileId)
        *FileId = Info->FileId;

    if (NameLength > *BufferLength - NameOffset)
    {
        /* TODO: the short name, which the enumeration adds only to an entry that fits */
        RtlCopyMemory(Entry + NameOffset, Name, *BufferLength - NameOffset);
        reinterpret_cast<PFILE_NAMES_INFORMATION>(Entry)->NextEntryOffset = 0;
        return STATUS_BUFFER_OVERFLOW;
    }
    RtlCopyMemory(Entry + NameOffset, Name, NameLength);
    *BufferLength -= Length;
    return STATUS_SUCCESS;
}
