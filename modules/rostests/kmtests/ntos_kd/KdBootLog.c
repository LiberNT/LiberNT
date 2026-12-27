/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The kernel log reaches the file DEBUGPORT=FILE: names, or lastboot.log at the boot volume root, and a shutdown leaves it at its exact length
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <bootvolume.h>

/* The writer keeps up to two 128 KB reserve steps of zeroes past what it has written */
#define LOG_TAIL_BYTES (1024 * 1024)
#define LOG_HEAD_BYTES 4096
#define LOG_WHOLE_BYTES (8 * 1024 * 1024)
#define LOG_CLOSED_MARKER "Shutdown: closing the boot log"

static
NTSTATUS
GetBootLogName(
    _Out_ PUNICODE_STRING Name)
{
    UNICODE_STRING SystemRoot = RTL_CONSTANT_STRING(L"\\SystemRoot");
    OBJECT_ATTRIBUTES ObjectAttributes;
    UNICODE_STRING Target;
    HANDLE Link;
    NTSTATUS Status;

    InitializeObjectAttributes(&ObjectAttributes, &SystemRoot,
                               OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwOpenSymbolicLinkObject(&Link, SYMBOLIC_LINK_QUERY, &ObjectAttributes);
    if (!NT_SUCCESS(Status)) return Status;

    Name->MaximumLength = 512 * sizeof(WCHAR);
    Name->Length = 0;
    Name->Buffer = ExAllocatePoolWithTag(PagedPool, Name->MaximumLength, 'LBmK');
    if (Name->Buffer == NULL)
    {
        ZwClose(Link);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Target = *Name;
    Target.MaximumLength -= 32 * sizeof(WCHAR);
    Status = ZwQuerySymbolicLinkObject(Link, &Target, NULL);
    ZwClose(Link);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Name->Buffer, 'LBmK');
        return Status;
    }

    Name->Length = BootVolumeRootLength(&Target);
    if (Name->Length == 0)
    {
        ExFreePoolWithTag(Name->Buffer, 'LBmK');
        return STATUS_OBJECT_PATH_SYNTAX_BAD;
    }

    return RtlAppendUnicodeToString(Name, L"lastboot.log");
}

static
NTSTATUS
GetFilePortName(
    _Out_ PUNICODE_STRING Name)
{
    static const WCHAR Option[] = L"DEBUGPORT=FILE:";
    UNICODE_STRING KeyName = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Control");
    UNICODE_STRING ValueName = RTL_CONSTANT_STRING(L"SystemStartOptions");
    ULONG OptionLength = RTL_NUMBER_OF(Option) - 1;
    PKEY_VALUE_PARTIAL_INFORMATION Value;
    OBJECT_ATTRIBUTES ObjectAttributes;
    PCWSTR Options, Path;
    ULONG Size, Count, Index, Length;
    HANDLE Key;
    NTSTATUS Status;

    InitializeObjectAttributes(&ObjectAttributes, &KeyName,
                               OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwOpenKey(&Key, KEY_QUERY_VALUE, &ObjectAttributes);
    if (!NT_SUCCESS(Status)) return Status;

    Size = FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) + 1024 * sizeof(WCHAR);
    Value = ExAllocatePoolWithTag(PagedPool, Size, 'LBmK');
    if (Value == NULL)
    {
        ZwClose(Key);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Status = ZwQueryValueKey(Key, &ValueName, KeyValuePartialInformation, Value, Size, &Size);
    ZwClose(Key);
    if (NT_SUCCESS(Status) && Value->Type != REG_SZ) Status = STATUS_OBJECT_TYPE_MISMATCH;
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Value, 'LBmK');
        return Status;
    }

    Options = (PCWSTR)Value->Data;
    Count = Value->DataLength / sizeof(WCHAR);
    Status = STATUS_NOT_FOUND;
    for (Index = 0; Index + OptionLength <= Count; Index++)
    {
        if (Index != 0 && Options[Index - 1] != L' ' && Options[Index - 1] != L'/') continue;
        if (_wcsnicmp(&Options[Index], Option, OptionLength) != 0) continue;

        Path = &Options[Index + OptionLength];
        for (Length = 0; Index + OptionLength + Length < Count; Length++)
        {
            if (Path[Length] == UNICODE_NULL || Path[Length] == L' ' || Path[Length] == L',' || Path[Length] == L'\t')
                break;
        }

        if (Length == 0 || (Length >= 4 && _wcsnicmp(Path, L"GPT{", 4) == 0))
        {
            Status = STATUS_NOT_SUPPORTED;
            break;
        }

        Name->Length = (USHORT)(Length * sizeof(WCHAR));
        Name->MaximumLength = Name->Length + sizeof(WCHAR);
        Name->Buffer = ExAllocatePoolWithTag(PagedPool, Name->MaximumLength, 'LBmK');
        if (Name->Buffer == NULL)
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
            break;
        }

        RtlCopyMemory(Name->Buffer, Path, Name->Length);
        Name->Buffer[Length] = UNICODE_NULL;
        Status = STATUS_SUCCESS;
        break;
    }

    ExFreePoolWithTag(Value, 'LBmK');
    return Status;
}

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

static
VOID
CheckReleasedOnLock(
    _In_ PUNICODE_STRING Name)
{
    OBJECT_ATTRIBUTES ObjectAttributes;
    IO_STATUS_BLOCK IoStatus;
    PFILE_OBJECT FileObject;
    HANDLE Watch, Log;
    NTSTATUS Status;

    InitializeObjectAttributes(&ObjectAttributes, Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwOpenFile(&Log, FILE_READ_DATA | SYNCHRONIZE, &ObjectAttributes, &IoStatus, 0,
                        FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
    ok_eq_hex(Status, STATUS_SHARING_VIOLATION);
    if (NT_SUCCESS(Status))
        ZwClose(Log);

    Status = ZwOpenFile(&Watch, FILE_READ_ATTRIBUTES | SYNCHRONIZE, &ObjectAttributes, &IoStatus,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = ObReferenceObjectByHandle(Watch, 0, *IoFileObjectType, KernelMode, (PVOID *)&FileObject, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Status = FsRtlNotifyVolumeEvent(FileObject, FSRTL_VOLUME_LOCK);
        ok_eq_hex(Status, STATUS_SUCCESS);

        Status = ZwOpenFile(&Log, FILE_READ_DATA | SYNCHRONIZE, &ObjectAttributes, &IoStatus, 0,
                            FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT);
        ok(NT_SUCCESS(Status), "%wZ is still open after its volume was announced locked (0x%08lx)\n", Name, Status);
        if (NT_SUCCESS(Status))
            ZwClose(Log);

        Status = FsRtlNotifyVolumeEvent(FileObject, FSRTL_VOLUME_LOCK_FAILED);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ObDereferenceObject(FileObject);
    }
    ZwClose(Watch);
}

static
VOID
CheckBootVolumeRoot(VOID)
{
    static const struct
    {
        UNICODE_STRING Target;
        UNICODE_STRING Root;
    } Tests[] =
    {
#define DEVICE L"\\ArcName\\multi(0)disk(0)rdisk(0)partition(2)"
        { RTL_CONSTANT_STRING(DEVICE L"\\Windows"), RTL_CONSTANT_STRING(DEVICE L"\\") },
        { RTL_CONSTANT_STRING(DEVICE L"\\OS\\Windows"), RTL_CONSTANT_STRING(DEVICE L"\\") },
        { RTL_CONSTANT_STRING(DEVICE L"\\A\\B\\WinX"), RTL_CONSTANT_STRING(DEVICE L"\\") },
#undef DEVICE
    };
    UNICODE_STRING Root;
    ULONG Index;

    for (Index = 0; Index < RTL_NUMBER_OF(Tests); Index++)
    {
        Root = Tests[Index].Target;
        Root.Length = BootVolumeRootLength(&Tests[Index].Target);
        ok(RtlEqualUnicodeString(&Root, &Tests[Index].Root, FALSE), "%wZ: the volume root is %wZ\n",
           &Tests[Index].Target, &Root);
    }
}

START_TEST(KdBootLog)
{
    UNICODE_STRING Name, Previous;
    LARGE_INTEGER Interval;
    CHAR Marker[64], QuietMarker[64];
    NTSTATUS Status, DisableStatus, OpenStatus = STATUS_UNSUCCESSFUL, QuietOpenStatus = STATUS_UNSUCCESSFUL;
    BOOLEAN Found = FALSE, Stamped = FALSE, QuietFound = FALSE, QuietStamped = FALSE;
    ULONG Try, Count = 0, QuietCount = 0;

    CheckBootVolumeRoot();

    Status = GetFilePortName(&Name);
    if (Status == STATUS_NOT_SUPPORTED)
    {
        skip(FALSE, "DEBUGPORT=FILE names a partition by its GUID\n");
        return;
    }
    if (Status == STATUS_NOT_FOUND)
        Status = GetBootLogName(&Name);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;

    Status = RtlStringCbPrintfA(Marker, sizeof(Marker), "KMT_BOOTLOG_%I64x",
                                KeQueryInterruptTime());
    ok_eq_hex(Status, STATUS_SUCCESS);
    DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, "%s\n", Marker);

    Status = RtlStringCbPrintfA(QuietMarker, sizeof(QuietMarker), "KMT_BOOTLOG_QUIET_%I64x",
                                KeQueryInterruptTime());
    ok_eq_hex(Status, STATUS_SUCCESS);
    DisableStatus = KdDisableDebugger();
    DbgPrintEx(DPFLTR_DEFAULT_ID, DPFLTR_ERROR_LEVEL, "%s\n", QuietMarker);
    if (NT_SUCCESS(DisableStatus))
        KdEnableDebugger();

    Interval.QuadPart = -10000LL * 250;
    for (Try = 0; Try < 20 && !(Found && QuietFound); Try++)
    {
        KeDelayExecutionThread(KernelMode, FALSE, &Interval);
        Found = LogContains(&Name, Marker, &OpenStatus, &Stamped, &Count);
        QuietFound = LogContains(&Name, QuietMarker, &QuietOpenStatus, &QuietStamped, &QuietCount);
    }

    ok_eq_hex(OpenStatus, STATUS_SUCCESS);
    ok(Found, "%s did not reach %wZ\n", Marker, &Name);
    ok(Stamped, "%s is not preceded by the time since boot\n", Marker);
    ok(Count == 1, "%s is in %wZ %lu times\n", Marker, &Name, Count);
    ok_eq_hex(QuietOpenStatus, STATUS_SUCCESS);
    ok(QuietFound, "%s did not reach %wZ\n", QuietMarker, &Name);
    ok(QuietStamped, "%s is not preceded by the time since boot\n", QuietMarker);
    ok(QuietCount == 1, "%s is in %wZ %lu times\n", QuietMarker, &Name, QuietCount);
    ok_eq_ulong(LogHeadNuls(&Name), 0UL);

    Status = GetPreviousLogName(&Name, &Previous);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        CheckClosedLog(&Previous);
        ExFreePoolWithTag(Previous.Buffer, 'LBmK');
    }

    CheckReleasedOnLock(&Name);
    ExFreePoolWithTag(Name.Buffer, 'LBmK');
}
