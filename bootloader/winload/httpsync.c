/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     httpsync: apply the archive of changed files to the operating system volume
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include "winload.h"
#include <ntfsbl.h>

#define OSL_TAR_BLOCK          512
#define OSL_TAR_NAME_OFFSET    0
#define OSL_TAR_NAME_CHARS     100
#define OSL_TAR_SIZE_OFFSET    124
#define OSL_TAR_SIZE_CHARS     12
#define OSL_TAR_CHECKSUM_OFFSET 148
#define OSL_TAR_CHECKSUM_CHARS 8
#define OSL_TAR_TYPE_OFFSET    156
#define OSL_TAR_MAGIC_OFFSET   257
#define OSL_TAR_PREFIX_OFFSET  345
#define OSL_TAR_PREFIX_CHARS   155
#define OSL_SYNC_ID_FILE       "SYNC.ID"
#define OSL_SYNC_STATE_FILE    "LiberNT.sync"
#define OSL_SYNC_ID_CHARS      128
#define OSL_SYNC_NAME_CHARS    (OSL_TAR_PREFIX_CHARS + 1 + OSL_TAR_NAME_CHARS + 1)

typedef struct _OSL_TAR_ENTRY
{
    CHAR Name[OSL_SYNC_NAME_CHARS];
    CHAR Type;
    PUCHAR Data;
    ULONG Size;
} OSL_TAR_ENTRY, *POSL_TAR_ENTRY;

typedef struct _OSL_SYNC_STATE
{
    CHAR Applied[OSL_SYNC_ID_CHARS];
    ULONG AppliedLength;
    BOOLEAN UpToDate;
} OSL_SYNC_STATE, *POSL_SYNC_STATE;

static
BOOLEAN
OslTarNumber(
    _In_reads_(Chars) const UCHAR* Field,
    _In_ ULONG Chars,
    _Out_ PULONGLONG Value)
{
    ULONG i = 0;

    *Value = 0;
    while (i < Chars && Field[i] == ' ')
        i++;
    for (; i < Chars && Field[i] >= '0' && Field[i] <= '7'; i++)
        *Value = (*Value << 3) | (Field[i] - '0');
    return i == Chars || Field[i] == ANSI_NULL || Field[i] == ' ';
}

static
BOOLEAN
OslTarPathValid(
    _In_z_ PCSTR Name)
{
    PCSTR Component = Name;
    SIZE_T Length;

    if (*Name == ANSI_NULL || *Name == '/')
        return FALSE;

    for (;;)
    {
        Length = strcspn(Component, "/");
        if ((Length == 1 && Component[0] == '.') ||
            (Length == 2 && Component[0] == '.' && Component[1] == '.') ||
            memchr(Component, '\\', Length) ||
            memchr(Component, ':', Length))
        {
            return FALSE;
        }
        if (Component[Length] == ANSI_NULL)
            return TRUE;
        Component += Length + 1;
    }
}

static
BOOLEAN
OslTarNext(
    _In_ PUCHAR Archive,
    _In_ ULONG Size,
    _Inout_ PULONG Offset,
    _Out_ POSL_TAR_ENTRY Entry,
    _Out_ PBOOLEAN End)
{
    PUCHAR Header = Archive + *Offset;
    ULONGLONG Value, Checksum = 0;
    ULONG i, Prefix;

    *End = FALSE;
    if (Size - *Offset < OSL_TAR_BLOCK)
        return FALSE;

    for (i = 0; i < OSL_TAR_BLOCK && Header[i] == 0; i++)
        ;
    if (i == OSL_TAR_BLOCK)
    {
        *End = TRUE;
        return TRUE;
    }

    for (i = 0; i < OSL_TAR_BLOCK; i++)
    {
        Checksum += (i >= OSL_TAR_CHECKSUM_OFFSET && i < OSL_TAR_CHECKSUM_OFFSET + OSL_TAR_CHECKSUM_CHARS)
                    ? ' ' : Header[i];
    }

    if (memcmp(Header + OSL_TAR_MAGIC_OFFSET, "ustar", 5) != 0 ||
        !OslTarNumber(Header + OSL_TAR_CHECKSUM_OFFSET, OSL_TAR_CHECKSUM_CHARS, &Value) ||
        Value != Checksum ||
        !OslTarNumber(Header + OSL_TAR_SIZE_OFFSET, OSL_TAR_SIZE_CHARS, &Value) ||
        Value > Size - *Offset - OSL_TAR_BLOCK)
    {
        return FALSE;
    }

    Prefix = (ULONG)strnlen((PCSTR)Header + OSL_TAR_PREFIX_OFFSET, OSL_TAR_PREFIX_CHARS);
    RtlZeroMemory(Entry->Name, sizeof(Entry->Name));
    if (Prefix != 0)
    {
        RtlCopyMemory(Entry->Name, Header + OSL_TAR_PREFIX_OFFSET, Prefix);
        Entry->Name[Prefix++] = '/';
    }
    RtlCopyMemory(Entry->Name + Prefix,
                  Header + OSL_TAR_NAME_OFFSET,
                  strnlen((PCSTR)Header + OSL_TAR_NAME_OFFSET, OSL_TAR_NAME_CHARS));

    Entry->Type = (CHAR)Header[OSL_TAR_TYPE_OFFSET];
    Entry->Data = Header + OSL_TAR_BLOCK;
    Entry->Size = (ULONG)Value;
    *Offset += OSL_TAR_BLOCK + (ULONG)ALIGN_UP_BY(Value, OSL_TAR_BLOCK);
    return *Offset <= Size;
}

static
VOID
OslSyncCount(
    _In_ PUCHAR Archive,
    _In_ ULONG Size,
    _In_ ULONG Offset,
    _Out_ PULONG Files,
    _Out_ PULONGLONG Bytes)
{
    OSL_TAR_ENTRY Entry;
    BOOLEAN End;

    *Files = 0;
    *Bytes = 0;
    while (OslTarNext(Archive, Size, &Offset, &Entry, &End) && !End)
    {
        if (Entry.Type != '0' && Entry.Type != ANSI_NULL)
            continue;
        (*Files)++;
        *Bytes += Entry.Size;
    }
}

static
BOOLEAN
OslSyncArchiveId(
    _In_reads_bytes_(Size) PUCHAR Archive,
    _In_ ULONG Size,
    _Out_ PULONG Offset,
    _Out_writes_z_(OSL_SYNC_ID_CHARS) PSTR Id,
    _Out_ PULONG IdLength)
{
    OSL_TAR_ENTRY Entry;
    BOOLEAN End;

    *Offset = 0;
    if (!OslTarNext(Archive, Size, Offset, &Entry, &End) ||
        End ||
        strcmp(Entry.Name, OSL_SYNC_ID_FILE) != 0 ||
        Entry.Size == 0 ||
        Entry.Size >= OSL_SYNC_ID_CHARS)
    {
        return FALSE;
    }

    RtlCopyMemory(Id, Entry.Data, Entry.Size);
    Id[Entry.Size] = ANSI_NULL;
    *IdLength = Entry.Size;
    return TRUE;
}

C_ASSERT(FW_DOWNLOAD_START_BYTES >= OSL_TAR_BLOCK + ALIGN_UP_BY(OSL_SYNC_ID_CHARS, OSL_TAR_BLOCK));

static
BOOLEAN
OslSyncWanted(
    _Inout_opt_ PVOID Context,
    _In_reads_bytes_(Size) PUCHAR Start,
    _In_ ULONG Size)
{
    POSL_SYNC_STATE State = Context;
    CHAR Id[OSL_SYNC_ID_CHARS];
    ULONG Offset, IdLength;

    if (!OslSyncArchiveId(Start, Size, &Offset, Id, &IdLength))
        return TRUE;

    State->UpToDate = State->AppliedLength == IdLength && memcmp(State->Applied, Id, IdLength) == 0;
    return !State->UpToDate;
}

static
BOOLEAN
OslSyncReadState(
    _In_ PDK_DEVICE OsDevice,
    _Out_ POSL_SYNC_STATE State)
{
    NTSTATUS Status;

    RtlZeroMemory(State, sizeof(*State));
    Status = NtfsBlMount(OsDevice);
    if (!NT_SUCCESS(Status))
    {
        FwPrint(L"SYNC: the system volume could not be opened for writing (0x%08lx).\r\n", Status);
        return FALSE;
    }

    Status = NtfsBlReadFile(OSL_SYNC_STATE_FILE, State->Applied, sizeof(State->Applied) - 1, &State->AppliedLength);
    if (!NT_SUCCESS(Status))
        State->AppliedLength = 0;
    State->Applied[State->AppliedLength] = ANSI_NULL;
    NtfsBlUnmount();

    if (State->AppliedLength != 0)
        FwPrint(L"Sync: this disk has build %hs.\r\n", State->Applied);
    else
        FwPrint(L"Sync: this disk has no build recorded (0x%08lx).\r\n", Status);
    return TRUE;
}

static
BOOLEAN
OslSyncApply(
    _In_ PDK_DEVICE OsDevice,
    _In_ PUCHAR Archive,
    _In_ ULONG Size)
{
    CHAR Id[OSL_SYNC_ID_CHARS];
    OSL_TAR_ENTRY Entry;
    NTSTATUS Status;
    ULONG Offset, Files = 0, Total, IdLength;
    ULONGLONG Bytes = 0, TotalBytes;
    BOOLEAN End;

    if (!OslSyncArchiveId(Archive, Size, &Offset, Id, &IdLength))
    {
        FwPrint(L"SYNC: the archive has no %hs entry.\r\n", OSL_SYNC_ID_FILE);
        return FALSE;
    }

    OslSyncCount(Archive, Size, Offset, &Total, &TotalBytes);
    FwPrint(L"Sync: the server has build %hs, %lu changed files, %I64u bytes.\r\n", Id, Total, TotalBytes);

    Status = NtfsBlMount(OsDevice);
    if (!NT_SUCCESS(Status))
    {
        FwPrint(L"SYNC: the system volume could not be opened for writing (0x%08lx).\r\n", Status);
        return FALSE;
    }

    for (;;)
    {
        if (!OslTarNext(Archive, Size, &Offset, &Entry, &End))
        {
            FwPrint(L"SYNC: the archive is truncated or corrupt after %lu files.\r\n", Files);
            Status = STATUS_FILE_CORRUPT_ERROR;
            break;
        }
        if (End)
            break;

        if (!OslTarPathValid(Entry.Name))
        {
            FwPrint(L"SYNC: the archive path %hs is not valid.\r\n", Entry.Name);
            Status = STATUS_OBJECT_NAME_INVALID;
            break;
        }

        if (Entry.Type == '5')
        {
            Status = NtfsBlCreateDirectory(Entry.Name);
        }
        else if (Entry.Type == '0' || Entry.Type == ANSI_NULL)
        {
            Files++;
            FwPrint(L"Sync: writing %lu of %lu, %hs, %lu bytes\r\n", Files, Total, Entry.Name, Entry.Size);
            Status = NtfsBlWriteFile(Entry.Name, Entry.Data, Entry.Size);
            Bytes += Entry.Size;
        }
        else
        {
            FwPrint(L"SYNC: %hs has the unsupported archive type %hc.\r\n", Entry.Name, Entry.Type);
            Status = STATUS_NOT_SUPPORTED;
        }

        if (!NT_SUCCESS(Status))
        {
            FwPrint(L"SYNC: %hs could not be written (0x%08lx).\r\n", Entry.Name, Status);
            break;
        }
    }

    if (NT_SUCCESS(Status))
        Status = NtfsBlWriteFile(OSL_SYNC_STATE_FILE, Id, IdLength);
    if (!NT_SUCCESS(NtfsBlUnmount()) && NT_SUCCESS(Status))
        Status = STATUS_UNEXPECTED_IO_ERROR;

    if (NT_SUCCESS(Status))
        FwPrint(L"SYNC: %lu files, %lu KiB written (%hs).\r\n", Files, (ULONG)(Bytes >> 10), Id);
    else
        FwPrint(L"SYNC: the update stopped (0x%08lx); the system may be partly updated.\r\n", Status);
    return NT_SUCCESS(Status);
}

VOID
OslHttpSync(
    _In_ PDK_DEVICE OsDevice,
    _In_ PCSTR Url,
    _In_opt_ PCSTR Address)
{
    OSL_SYNC_STATE State;
    PVOID Archive;
    ULONG Size;

    if (!OslSyncReadState(OsDevice, &State))
    {
        FwPrint(L"Sync failed, continuing to boot.\r\n");
        return;
    }

    Archive = FwDownloadFile(Url, Address, FALSE, OslSyncWanted, &State, &Size);
    if (State.UpToDate || (Archive && !OslSyncWanted(&State, Archive, Size)))
    {
        FwPrint(L"SYNC: the system is up to date (%hs).\r\n", State.Applied);
        FwPrint(L"Sync: nothing to transfer.\r\n");
        FwPrint(L"Sync successful, continuing to boot.\r\n");
        if (Archive)
            FwFreePages(Archive, Size);
        return;
    }

    if (!Archive)
    {
        FwPrint(L"SYNC: %hs could not be downloaded; starting the installed system.\r\n", Url);
        return;
    }

    FwPrint(L"Sync: received %lu bytes.\r\n", Size);
    if (OslSyncApply(OsDevice, Archive, Size))
        FwPrint(L"Sync successful, continuing to boot.\r\n");
    else
        FwPrint(L"Sync failed, continuing to boot.\r\n");
    FwFreePages(Archive, Size);
}
