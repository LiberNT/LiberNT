/*
 * PROJECT:     LiberNT Kernel tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Synchronous read-only file services for the single boot process
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <mm/include/mm.h>
#include <mm/include/miproc.h>
#include <ndk/rtlfuncs.h>
#include <ff.h>
#include "service.h"

#define KI_FIRST_FILE (RTL_NUMBER_OF(((KI_BOOT_KEYS *)0)->Cells) + 1)

static FIL *
KiBootFileHandle(KI_BOOT_FILES *Files, ULONG_PTR Handle)
{
    ULONG_PTR Index = Handle / (OBJ_HANDLE_TAGBITS + 1) - KI_FIRST_FILE;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Files != NULL);
    ASSERT(Files->Closed <= Files->Opened);
    return Index < RTL_NUMBER_OF(Files->Handles) ? Files->Handles[Index] : NULL;
}

NTSTATUS
KiCloseBootFile(KI_BOOT_FILES *Files, ULONG_PTR Handle)
{
    FIL *File = KiBootFileHandle(Files, Handle);
    ULONG_PTR Index = Handle / (OBJ_HANDLE_TAGBITS + 1) - KI_FIRST_FILE;
    FRESULT Result;

    if (!File)
        return STATUS_INVALID_HANDLE;
    ASSERT(Files->Opened > Files->Closed);
    ASSERT(Files->Handles[Index] == File);
    Files->Handles[Index] = NULL;
    ++Files->Closed;
    Result = f_close(File);
    MiKmFree(File);
    return Result == FR_OK ? STATUS_SUCCESS : STATUS_IO_DEVICE_ERROR;
}

BOOLEAN
KiReleaseBootFiles(KI_BOOT_FILES *Files)
{
    ULONG Index;
    BOOLEAN Clean = TRUE;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Files != NULL);
    for (Index = 0; Index < RTL_NUMBER_OF(Files->Handles); ++Index)
    {
        if (Files->Handles[Index])
        {
            Clean = FALSE;
            KiCloseBootFile(Files, (Index + KI_FIRST_FILE) * (OBJ_HANDLE_TAGBITS + 1));
        }
    }
    ASSERT(Files->Opened == Files->Closed);
    return Clean && Files->Opened == Files->Closed;
}

C_ASSERT(FIELD_OFFSET(FILE_BASIC_INFORMATION, ChangeTime) == 3 * sizeof(ULONG64));
C_ASSERT(FIELD_OFFSET(FILE_BASIC_INFORMATION, FileAttributes) == sizeof(((KI_BOOT_FILES *)0)->FirstTimes));
C_ASSERT(AM_RDO == FILE_ATTRIBUTE_READONLY);
C_ASSERT(AM_HID == FILE_ATTRIBUTE_HIDDEN);
C_ASSERT(AM_SYS == FILE_ATTRIBUTE_SYSTEM);
C_ASSERT(AM_DIR == FILE_ATTRIBUTE_DIRECTORY);
C_ASSERT(AM_ARC == FILE_ATTRIBUTE_ARCHIVE);

typedef struct _KI_BOOT_NAMESPACE
{
    UNICODE_STRING Prefix;
    CHAR Root[sizeof("0:/LiberNT/")];
} KI_BOOT_NAMESPACE;

static const KI_BOOT_NAMESPACE KiBootNamespaces[] =
{
    {RTL_CONSTANT_STRING(L"\\SystemRoot\\"), "0:/LiberNT/"},
    {RTL_CONSTANT_STRING(L"\\??\\C:\\"), "0:/"},
};

static NTSTATUS
KiCaptureBootPath(ULONG_PTR Input, PCHAR Path, ULONG Capacity)
{
    const KI_BOOT_NAMESPACE *Space = NULL;
    OBJECT_ATTRIBUTES Attributes;
    KI_BOOT_BUFFER Buffer = {0};
    UNICODE_STRING Name;
    NTSTATUS Status;
    ULONG Index, Start, Count, Part, Root;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Path != NULL);
    ASSERT(Capacity > sizeof(KiBootNamespaces[0].Root));
    Status = KiCaptureBootInput(Input, &Attributes, sizeof(Attributes));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Attributes.Length != sizeof(Attributes))
        return STATUS_INVALID_PARAMETER;
    if (Attributes.RootDirectory || Attributes.Attributes != OBJ_CASE_INSENSITIVE)
        return STATUS_NOT_SUPPORTED;
    Status = KiPinBootName((ULONG_PTR)Attributes.ObjectName, &Name, &Buffer);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = STATUS_NOT_SUPPORTED;
    for (Index = 0; Index < RTL_NUMBER_OF(KiBootNamespaces); ++Index)
    {
        if (Name.Length > KiBootNamespaces[Index].Prefix.Length &&
            RtlPrefixUnicodeString(&KiBootNamespaces[Index].Prefix, &Name, TRUE))
        {
            Space = &KiBootNamespaces[Index];
            break;
        }
    }
    if (Space)
    {
        Root = (ULONG)strlen(Space->Root);
        ASSERT(Root < sizeof(Space->Root));
        Start = Space->Prefix.Length / sizeof(WCHAR);
        Count = (Name.Length - Space->Prefix.Length) / sizeof(WCHAR);
        if (Count >= Capacity - Root)
        {
            Status = STATUS_NAME_TOO_LONG;
            goto Exit;
        }
        RtlCopyMemory(Path, Space->Root, Root);
        Part = 0;
        for (Index = 0; Index < Count; ++Index)
        {
            WCHAR Ch = Name.Buffer[Start + Index];

            if (Ch == L'\\')
            {
                if (!Part || Name.Buffer[Start + Index - 1] == L'.')
                    goto Exit;
                Ch = L'/';
                Part = 0;
            }
            else
            {
                if (!((Ch >= L'A' && Ch <= L'Z') || (Ch >= L'a' && Ch <= L'z') ||
                      (Ch >= L'0' && Ch <= L'9') || Ch == L'_' || Ch == L'-' || Ch == L'.'))
                {
                    goto Exit;
                }
                ++Part;
            }
            Path[Root + Index] = (CHAR)Ch;
        }
        if (Part && Name.Buffer[Start + Count - 1] != L'.')
        {
            Path[Root + Count] = ANSI_NULL;
            Status = STATUS_SUCCESS;
        }
    }
Exit:
    KiReleaseBootBuffer(&Buffer);
    return Status;
}

static VOID
KiCompleteBootIo(KI_BOOT_BUFFER *Output, NTSTATUS Status, ULONG_PTR Bytes)
{
    IO_STATUS_BLOCK Io;

    ASSERT(Output->Mapping != NULL);
    ASSERT(NT_SUCCESS(Status) || !Bytes);
    RtlZeroMemory(&Io, sizeof(Io));
    Io.Status = Status;
    Io.Information = Bytes;
    RtlCopyMemory(Output->Mapping, &Io, sizeof(Io));
}

NTSTATUS
KiOpenBootFile(KI_BOOT_FILES *Files, PCONTEXT Frame)
{
    KI_BOOT_BUFFER Handle = {0}, Io = {0};
    CHAR Path[FF_MAX_LFN + 1];
    ULONG Index;
    NTSTATUS Status;
    FIL *File;
    FRESULT Result;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Files != NULL);
    ASSERT(Frame != NULL);
    if (((ULONG)Frame->A1 & ~(FILE_READ_DATA | FILE_READ_ATTRIBUTES | SYNCHRONIZE)) ||
        ((ULONG)Frame->A1 & (FILE_READ_DATA | SYNCHRONIZE)) != (FILE_READ_DATA | SYNCHRONIZE) ||
        !((ULONG)Frame->A4 & FILE_SHARE_READ) || ((ULONG)Frame->A4 & ~FILE_SHARE_VALID_FLAGS) ||
        (ULONG)Frame->A5 != (FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT))
    {
        return STATUS_NOT_SUPPORTED;
    }
    Status = KiCaptureBootPath(Frame->A2, Path, sizeof(Path));
    if (!NT_SUCCESS(Status))
        return Status;
    for (Index = 0; Index < RTL_NUMBER_OF(Files->Handles); ++Index)
    {
        if (!Files->Handles[Index])
            break;
    }
    if (Index == RTL_NUMBER_OF(Files->Handles))
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = KiMapBootBuffer(Frame->A0, sizeof(HANDLE), &Handle);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = KiMapBootBuffer(Frame->A3, sizeof(IO_STATUS_BLOCK), &Io);
    if (!NT_SUCCESS(Status))
        goto Exit;
    File = MiKmAllocate(sizeof(*File));
    if (!File)
    {
        Status = STATUS_INSUFFICIENT_RESOURCES;
        goto Exit;
    }
    Result = f_open(File, Path, FA_READ);
    if (Result != FR_OK)
    {
        MiKmFree(File);
        switch (Result)
        {
            case FR_NO_FILE: Status = STATUS_OBJECT_NAME_NOT_FOUND; break;
            case FR_NO_PATH: Status = STATUS_OBJECT_PATH_NOT_FOUND; break;
            case FR_NOT_ENOUGH_CORE: Status = STATUS_INSUFFICIENT_RESOURCES; break;
            default: Status = STATUS_IO_DEVICE_ERROR; break;
        }
    }
    else
    {
        ULONG_PTR Value = (KI_FIRST_FILE + Index) * (OBJ_HANDLE_TAGBITS + 1);

        ASSERT(!Files->Handles[Index]);
        ASSERT(!f_tell(File));
        Files->Handles[Index] = File;
        ++Files->Opened;
        ASSERT(KiBootFileHandle(Files, Value) == File);
        RtlCopyMemory(Handle.Mapping, &Value, sizeof(Value));
        KiCompleteBootIo(&Io, STATUS_SUCCESS, FILE_OPENED);
    }
Exit:
    KiReleaseBootBuffer(&Io);
    KiReleaseBootBuffer(&Handle);
    return Status;
}

#define KI_FAT_ENTRY_ATTRIBUTES 11
#define KI_FAT_ENTRY_CREATION_TENTHS 13
#define KI_FAT_ENTRY_CREATION_TIME 14
#define KI_FAT_ENTRY_CREATION_DATE 16
#define KI_FAT_ENTRY_ACCESS_DATE 18
#define KI_FAT_ENTRY_WRITE_TIME 22
#define KI_FAT_ENTRY_WRITE_DATE 24
#define KI_FAT_JANUARY_1980 (1 << 5 | 1)

static LARGE_INTEGER
KiFatTimeToSystemTime(WORD Date, WORD Time, UCHAR Tenths)
{
    PKUSER_SHARED_DATA Data = MmWriteableSharedUserData;
    TIME_FIELDS Fields;
    LARGE_INTEGER Result;

    ASSERT(Data != NULL);
    Fields.Year = (CSHORT)((Date >> 9) + 1980);
    Fields.Month = (CSHORT)((Date >> 5) & 15);
    Fields.Day = (CSHORT)(Date & 31);
    Fields.Hour = (CSHORT)(Time >> 11);
    Fields.Minute = (CSHORT)((Time >> 5) & 63);
    Fields.Second = (CSHORT)((Time & 31) * 2 + Tenths / 100);
    Fields.Milliseconds = (CSHORT)(Tenths % 100 * 10);
    Fields.Weekday = 0;
    if (Fields.Second > 59)
        Fields.Second = 0;
    if (!RtlTimeFieldsToTime(&Fields, &Result))
        return (LARGE_INTEGER){0};
    ASSERT(Data->TimeZoneBias.High1Time == Data->TimeZoneBias.High2Time);
    Result.QuadPart += ((LONGLONG)Data->TimeZoneBias.High1Time << 32) | Data->TimeZoneBias.LowPart;
    return Result;
}

static NTSTATUS
KiFatStatus(FRESULT Result)
{
    switch (Result)
    {
        case FR_OK: return STATUS_SUCCESS;
        case FR_NO_FILE: return STATUS_OBJECT_NAME_NOT_FOUND;
        case FR_NO_PATH: return STATUS_OBJECT_PATH_NOT_FOUND;
        case FR_NOT_ENOUGH_CORE: return STATUS_INSUFFICIENT_RESOURCES;
        default: return STATUS_IO_DEVICE_ERROR;
    }
}

static WORD
KiFatWord(const UCHAR *Entry, ULONG Offset)
{
    return (WORD)(Entry[Offset] | Entry[Offset + 1] << 8);
}

static NTSTATUS
KiReadFatEntry(PCSTR Path, const FILINFO *Info, UCHAR *Entry)
{
    FIL File;
    NTSTATUS Status;
    BOOLEAN Consistent;

    ASSERT(!(Info->fattrib & AM_DIR));
    Status = KiFatStatus(f_open(&File, Path, FA_READ));
    if (!NT_SUCCESS(Status))
        return Status;
    if (File.obj.fs->fs_type == FS_EXFAT)
        Status = STATUS_NOT_SUPPORTED;
    else
    {
        ASSERT(File.obj.fs->winsect == File.dir_sect);
        ASSERT(File.dir_ptr >= File.obj.fs->win && File.dir_ptr + 32 <= File.obj.fs->win + sizeof(File.obj.fs->win));
        RtlCopyMemory(Entry, File.dir_ptr, 32);
        Consistent = (Entry[KI_FAT_ENTRY_ATTRIBUTES] & 0x3f) == Info->fattrib &&
                     KiFatWord(Entry, KI_FAT_ENTRY_WRITE_TIME) == Info->ftime &&
                     KiFatWord(Entry, KI_FAT_ENTRY_WRITE_DATE) == Info->fdate &&
                     KiFatWord(Entry, KI_FAT_ENTRY_CREATION_TIME) == Info->crtime &&
                     KiFatWord(Entry, KI_FAT_ENTRY_CREATION_DATE) == Info->crdate;
        ASSERT(Consistent);
        if (!Consistent)
            Status = STATUS_IO_DEVICE_ERROR;
    }
    if (f_close(&File) != FR_OK && NT_SUCCESS(Status))
        Status = STATUS_IO_DEVICE_ERROR;
    return Status;
}

NTSTATUS
KiQueryBootAttributes(KI_BOOT_FILES *Files, PCONTEXT Frame)
{
    KI_BOOT_BUFFER Output = {0};
    FILE_BASIC_INFORMATION Info;
    CHAR Path[FF_MAX_LFN + 1];
    UCHAR Entry[32];
    FILINFO Found;
    NTSTATUS Status;
    WORD Date;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Files != NULL);
    ASSERT(Frame != NULL);
    ++Files->AttributeQueries;
    Status = KiMapBootBuffer(Frame->A1, sizeof(Info), &Output);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = KiCaptureBootPath(Frame->A0, Path, sizeof(Path));
    if (NT_SUCCESS(Status))
        Status = KiFatStatus(f_stat(Path, &Found));
    if (!NT_SUCCESS(Status))
        goto Exit;
    ASSERT(!(Found.fattrib & ~(AM_RDO | AM_HID | AM_SYS | AM_DIR | AM_ARC)));
    RtlZeroMemory(&Info, sizeof(Info));
    Info.FileAttributes = Found.fattrib ? Found.fattrib : FILE_ATTRIBUTE_NORMAL;
    Info.LastWriteTime = KiFatTimeToSystemTime(Found.fdate, Found.ftime, 0);
    if (Found.fattrib & AM_DIR)
    {
        /* FIXME: FatFs reports neither the last access date nor the creation hundredths of a directory */
        Info.CreationTime = Found.crdate ? KiFatTimeToSystemTime(Found.crdate, Found.crtime, 0)
                                         : KiFatTimeToSystemTime(KI_FAT_JANUARY_1980, 0, 0);
        Info.LastAccessTime = KiFatTimeToSystemTime(KI_FAT_JANUARY_1980, 0, 0);
    }
    else
    {
        Status = KiReadFatEntry(Path, &Found, Entry);
        if (!NT_SUCCESS(Status))
            goto Exit;
        Date = KiFatWord(Entry, KI_FAT_ENTRY_CREATION_DATE);
        Info.CreationTime = Date ? KiFatTimeToSystemTime(Date,
                                                         KiFatWord(Entry, KI_FAT_ENTRY_CREATION_TIME),
                                                         Entry[KI_FAT_ENTRY_CREATION_TENTHS])
                                 : KiFatTimeToSystemTime(KI_FAT_JANUARY_1980, 0, 0);
        Date = KiFatWord(Entry, KI_FAT_ENTRY_ACCESS_DATE);
        Info.LastAccessTime = KiFatTimeToSystemTime(Date ? Date : KI_FAT_JANUARY_1980, 0, 0);
    }
    RtlCopyMemory(Output.Mapping, &Info, sizeof(Info));
    if (!Files->AttributesFound++)
    {
        Files->FirstAttributes = Info.FileAttributes;
        RtlCopyMemory(Files->FirstTimes, &Info, sizeof(Files->FirstTimes));
    }
Exit:
    KiReleaseBootBuffer(&Output);
    return Status;
}

NTSTATUS
KiQueryBootFile(KI_BOOT_FILES *Files, PCONTEXT Frame)
{
    KI_BOOT_BUFFER Io = {0}, Output = {0};
    union
    {
        FILE_STANDARD_INFORMATION Standard;
        FILE_POSITION_INFORMATION Position;
    } Info;
    FIL *File;
    ULONG Size;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Frame != NULL);
    File = KiBootFileHandle(Files, Frame->A0);
    if (!File)
        return STATUS_INVALID_HANDLE;
    RtlZeroMemory(&Info, sizeof(Info));
    if ((ULONG)Frame->A4 == FileStandardInformation)
    {
        ULONG64 Cluster = (ULONG64)File->obj.fs->csize * File->obj.fs->ssize;

        ASSERT(Cluster && !(Cluster & (Cluster - 1)));
        Info.Standard.EndOfFile.QuadPart = f_size(File);
        Info.Standard.AllocationSize.QuadPart = (f_size(File) + Cluster - 1) & ~(Cluster - 1);
        Info.Standard.NumberOfLinks = 1;
        Size = sizeof(Info.Standard);
    }
    else if ((ULONG)Frame->A4 == FilePositionInformation)
    {
        Info.Position.CurrentByteOffset.QuadPart = f_tell(File);
        Size = sizeof(Info.Position);
    }
    else
        return STATUS_NOT_SUPPORTED;
    if ((ULONG)Frame->A3 < Size)
        return STATUS_INFO_LENGTH_MISMATCH;
    if (Frame->A2 & (sizeof(ULONG) - 1))
        return STATUS_DATATYPE_MISALIGNMENT;
    Status = KiMapBootBuffer(Frame->A1, sizeof(IO_STATUS_BLOCK), &Io);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = KiMapBootBuffer(Frame->A2, Size, &Output);
    if (NT_SUCCESS(Status))
    {
        RtlCopyMemory(Output.Mapping, &Info, Size);
        KiCompleteBootIo(&Io, STATUS_SUCCESS, Size);
        ++Files->Queries;
        KiReleaseBootBuffer(&Output);
    }
    KiReleaseBootBuffer(&Io);
    return Status;
}

NTSTATUS
KiReadBootHandle(KI_BOOT_FILES *Files, PCONTEXT Frame)
{
    KI_BOOT_BUFFER Io = {0}, Data = {0};
    ULONG Length, Bytes = 0;
    ULONG_PTR Key;
    LARGE_INTEGER Offset;
    FIL *File;
    UINT Transferred;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(Frame != NULL);
    File = KiBootFileHandle(Files, Frame->A0);
    if (!File)
        return STATUS_INVALID_HANDLE;
    Status = KiCaptureBootInput(Frame->Sp, &Key, sizeof(Key));
    if (!NT_SUCCESS(Status))
        return Status;
    if (Frame->A1 || Frame->A2 || Frame->A3 || Key)
        return STATUS_NOT_SUPPORTED;
    Offset.QuadPart = f_tell(File);
    if (Frame->A7)
    {
        Status = KiCaptureBootInput(Frame->A7, &Offset, sizeof(Offset));
        if (!NT_SUCCESS(Status))
            return Status;
        if (Offset.HighPart == -1 && Offset.LowPart == FILE_USE_FILE_POINTER_POSITION)
            Offset.QuadPart = f_tell(File);
        else if (Offset.QuadPart < 0)
            return STATUS_INVALID_PARAMETER;
    }
    Status = KiMapBootBuffer(Frame->A4, sizeof(IO_STATUS_BLOCK), &Io);
    if (!NT_SUCCESS(Status))
        return Status;
    Length = (ULONG)Frame->A6;
    if (Length && (ULONG64)Offset.QuadPart >= f_size(File))
        Status = STATUS_END_OF_FILE;
    else if (Length)
    {
        Bytes = (ULONG)min(Length, f_size(File) - (ULONG64)Offset.QuadPart);
        Status = KiMapBootBuffer(Frame->A5, Bytes, &Data);
        if (!NT_SUCCESS(Status))
            goto Exit;
        if (f_lseek(File, Offset.QuadPart) != FR_OK || f_tell(File) != (ULONG64)Offset.QuadPart ||
            f_read(File, Data.Mapping, Bytes, &Transferred) != FR_OK || Transferred != Bytes)
        {
            Status = STATUS_IO_DEVICE_ERROR;
            Bytes = 0;
        }
        else
        {
            ASSERT(f_tell(File) == (ULONG64)Offset.QuadPart + Bytes);
            Files->Crc = RtlComputeCrc32(Files->Crc, Data.Mapping, Bytes);
            Files->Bytes += Bytes;
            ++Files->Reads;
        }
        KiReleaseBootBuffer(&Data);
    }
    KiCompleteBootIo(&Io, Status, Bytes);
Exit:
    KiReleaseBootBuffer(&Io);
    return Status;
}
