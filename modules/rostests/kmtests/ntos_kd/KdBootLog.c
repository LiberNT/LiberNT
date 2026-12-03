/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Verify the kernel diagnostic log location, live writes, and shutdown trimming
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <bootlogpath.h>

/* The writer keeps up to two 128 KB reserve steps of zeroes past what it has written */
#define LOG_TAIL_BYTES (1024 * 1024)
#define LOG_HEAD_BYTES 4096
#define LOG_WHOLE_BYTES (8 * 1024 * 1024)
#define LOG_CLOSED_MARKER "Shutdown: closing the boot log"

static
BOOLEAN
IsTimestampBefore(
    _In_reads_bytes_(Offset) PUCHAR Buffer,
    _In_ ULONG Offset)
{
    ULONG Index;

    if (Offset < sizeof("[    0.000000] ") - 1)
        return FALSE;

    Index = Offset - (sizeof("[    0.000000] ") - 1);
    if (Buffer[Index] != '[' || Buffer[Offset - 2] != ']' || Buffer[Offset - 1] != ' ' ||
        Buffer[Offset - 9] != '.')
    {
        return FALSE;
    }

    for (Index = Offset - 8; Index < Offset - 2; Index++)
    {
        if (Buffer[Index] < '0' || Buffer[Index] > '9') return FALSE;
    }

    return TRUE;
}

static
BOOLEAN
LogContains(
    _In_ PUNICODE_STRING Name,
    _In_ PCSTR Marker,
    _Out_ PNTSTATUS OpenStatus,
    _Out_ PBOOLEAN Stamped,
    _Out_ PULONG Count)
{
    FILE_STANDARD_INFORMATION Standard;
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    LARGE_INTEGER Offset;
    SIZE_T MarkerLength = strlen(Marker);
    BOOLEAN Found = FALSE;
    PUCHAR Buffer;
    HANDLE File;
    ULONG Length, Index;
    NTSTATUS Status;

    InitializeObjectAttributes(&ObjectAttributes, Name,
                               OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    *Stamped = FALSE;
    *Count = 0;
    *OpenStatus = ZwOpenFile(&File, FILE_READ_DATA | SYNCHRONIZE, &ObjectAttributes, &IoStatus,
                             FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                             FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
    if (!NT_SUCCESS(*OpenStatus)) return FALSE;

    Status = ZwQueryInformationFile(File, &IoStatus, &Standard, sizeof(Standard),
                                    FileStandardInformation);
    Buffer = ExAllocatePoolWithTag(PagedPool, LOG_TAIL_BYTES, 'LBmK');
    if (NT_SUCCESS(Status) && Buffer != NULL)
    {
        Offset.QuadPart = (Standard.EndOfFile.QuadPart > LOG_TAIL_BYTES)
                          ? Standard.EndOfFile.QuadPart - LOG_TAIL_BYTES : 0;
        Status = ZwReadFile(File, NULL, NULL, NULL, &IoStatus, Buffer, LOG_TAIL_BYTES,
                            &Offset, NULL);
        if (NT_SUCCESS(Status))
        {
            Length = (ULONG)IoStatus.Information;
            for (Index = 0; Index + MarkerLength <= Length; Index++)
            {
                if (RtlCompareMemory(Buffer + Index, Marker, MarkerLength) != MarkerLength)
                    continue;
                if (!Found) *Stamped = IsTimestampBefore(Buffer, Index);
                Found = TRUE;
                (*Count)++;
            }
        }
    }

    if (Buffer != NULL) ExFreePoolWithTag(Buffer, 'LBmK');
    ZwClose(File);
    return Found;
}

static
ULONG
LogHeadNuls(
    _In_ PUNICODE_STRING Name)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    LARGE_INTEGER Offset;
    UCHAR Buffer[LOG_HEAD_BYTES];
    ULONG Nuls = MAXULONG, Index;
    HANDLE File;

    InitializeObjectAttributes(&ObjectAttributes, Name,
                               OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenFile(&File, FILE_READ_DATA | SYNCHRONIZE, &ObjectAttributes, &IoStatus,
                               FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT)))
        return Nuls;

    Offset.QuadPart = 0;
    if (NT_SUCCESS(ZwReadFile(File, NULL, NULL, NULL, &IoStatus, Buffer, sizeof(Buffer), &Offset, NULL)))
    {
        for (Nuls = 0, Index = 0; Index < (ULONG)IoStatus.Information; Index++)
            Nuls += (Buffer[Index] == 0);
    }

    ZwClose(File);
    return Nuls;
}

static
NTSTATUS
GetPreviousLogName(
    _In_ PCUNICODE_STRING Current,
    _Out_ PUNICODE_STRING Name)
{
    USHORT Index;

    for (Index = Current->Length / sizeof(WCHAR); Index > 0; Index--)
    {
        if (Current->Buffer[Index - 1] == L'\\') break;
    }

    Name->Length = 0;
    Name->MaximumLength = Index * sizeof(WCHAR) + sizeof(L"prevboot.log");
    Name->Buffer = ExAllocatePoolWithTag(PagedPool, Name->MaximumLength, 'LBmK');
    if (Name->Buffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    RtlCopyMemory(Name->Buffer, Current->Buffer, Index * sizeof(WCHAR));
    Name->Length = Index * sizeof(WCHAR);
    return RtlAppendUnicodeToString(Name, L"prevboot.log");
}

static
NTSTATUS
ReadWholeLog(
    _In_ PUNICODE_STRING Name,
    _Outptr_result_maybenull_ PUCHAR *Data,
    _Out_ PULONG Length)
{
    FILE_STANDARD_INFORMATION Standard;
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    LARGE_INTEGER Offset;
    PUCHAR Buffer;
    HANDLE File;
    NTSTATUS Status;

    *Data = NULL;
    *Length = 0;

    InitializeObjectAttributes(&ObjectAttributes, Name,
                               OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwOpenFile(&File, FILE_READ_DATA | SYNCHRONIZE, &ObjectAttributes, &IoStatus,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
    if (!NT_SUCCESS(Status)) return Status;

    Status = ZwQueryInformationFile(File, &IoStatus, &Standard, sizeof(Standard),
                                    FileStandardInformation);
    if (NT_SUCCESS(Status) && (Standard.EndOfFile.QuadPart > LOG_WHOLE_BYTES))
        Status = STATUS_BUFFER_TOO_SMALL;
    if (NT_SUCCESS(Status) && (Standard.EndOfFile.QuadPart == 0))
        Status = STATUS_END_OF_FILE;
    if (!NT_SUCCESS(Status))
    {
        ZwClose(File);
        return Status;
    }

    Buffer = ExAllocatePoolWithTag(PagedPool, (SIZE_T)Standard.EndOfFile.QuadPart, 'LBmK');
    if (Buffer == NULL)
    {
        ZwClose(File);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Offset.QuadPart = 0;
    Status = ZwReadFile(File, NULL, NULL, NULL, &IoStatus, Buffer,
                        (ULONG)Standard.EndOfFile.QuadPart, &Offset, NULL);
    ZwClose(File);
    if (NT_SUCCESS(Status) && (IoStatus.Information == 0))
        Status = STATUS_END_OF_FILE;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Buffer, 'LBmK');
        return Status;
    }

    *Data = Buffer;
    *Length = (ULONG)IoStatus.Information;
    return STATUS_SUCCESS;
}

/* A boot log the shutdown closed keeps none of the reserve the crash writer needs while the system runs */
static
VOID
CheckClosedLog(
    _In_ PUNICODE_STRING Name)
{
    SIZE_T MarkerLength = sizeof(LOG_CLOSED_MARKER) - 1;
    BOOLEAN Closed = FALSE;
    ULONG Nuls = 0, Index;
    PUCHAR Data;
    ULONG Length;
    NTSTATUS Status;

    Status = ReadWholeLog(Name, &Data, &Length);
    if (skip(NT_SUCCESS(Status), "%wZ not read (0x%08lx)\n", Name, Status))
        return;

    for (Index = 0; Index < Length; Index++)
    {
        if (Data[Index] == 0) Nuls++;
        if (Index + MarkerLength > Length) continue;
        if (RtlCompareMemory(Data + Index, LOG_CLOSED_MARKER, MarkerLength) == MarkerLength)
            Closed = TRUE;
    }

    if (!skip(Closed, "%wZ is not from a boot that closed its log\n", Name))
    {
        ok_eq_ulong(Nuls, 0UL);
        ok(Data[Length - 1] == '\n', "%wZ ends with 0x%02x, not a full line\n", Name,
           Data[Length - 1]);
    }

    ExFreePoolWithTag(Data, 'LBmK');
}

START_TEST(KdBootLog)
{
    UNICODE_STRING Name, Previous;
    LARGE_INTEGER Interval;
    CHAR Marker[64];
    NTSTATUS Status, OpenStatus = STATUS_UNSUCCESSFUL;
    BOOLEAN Found = FALSE, Stamped = FALSE, LiveBoot;
    ULONG Try, Count = 0;

    Status = KmtGetConfiguredBootLogName(&Name, &LiveBoot, 'LBmK');
    if (Status == STATUS_NOT_SUPPORTED)
    {
        skip(FALSE, "DEBUGPORT=FILE names a partition by its GUID\n");
        return;
    }
    if (Status == STATUS_NOT_FOUND)
        Status = KmtGetDefaultBootLogName(&Name, LiveBoot, 'LBmK');
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    Status = RtlStringCbPrintfA(Marker, sizeof(Marker), "KMT_BOOTLOG_%I64x",
                                KeQueryInterruptTime());
    ok_eq_hex(Status, STATUS_SUCCESS);
    DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, "%s\n", Marker);

    Interval.QuadPart = -10000LL * 250;
    for (Try = 0; Try < 20 && !Found; Try++)
    {
        KeDelayExecutionThread(KernelMode, FALSE, &Interval);
        Found = LogContains(&Name, Marker, &OpenStatus, &Stamped, &Count);
    }

    ok_eq_hex(OpenStatus, STATUS_SUCCESS);
    ok(Found, "%s did not reach %wZ\n", Marker, &Name);
    ok(Stamped, "%s is not preceded by the time since boot\n", Marker);
    ok(Count == 1, "%s is in %wZ %lu times\n", Marker, &Name, Count);
    ok_eq_ulong(LogHeadNuls(&Name), 0UL);

    Status = GetPreviousLogName(&Name, &Previous);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        CheckClosedLog(&Previous);
        ExFreePoolWithTag(Previous.Buffer, 'LBmK');
    }

    ExFreePoolWithTag(Name.Buffer, 'LBmK');
}
