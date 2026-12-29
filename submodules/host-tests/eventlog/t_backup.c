/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A backup of an event log that fails is reported and leaves the log and every other handle alone
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "base/services/eventlog/file.c"
#undef NDEBUG
#include "sdk/lib/evtlib/evtlib.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FILE_COUNT 2
#define FILE_SIZE 0x20000
#define RECORD_COUNT 3
#define FILE_HANDLE(i) ((HANDLE)(ULONG_PTR)(0x100 + (i) * 4))
#define CHECK(e) do { Checks++; if (!(e)) { Failures++; printf("%s:%d: call %u: %s\n", Case, __LINE__, FailedCall, #e); } } while (0)

typedef struct _TEST_FILE
{
    const WCHAR *Name;
    BOOL Exists;
    unsigned Opens;
    ULONG Position;
    ULONG Size;
    UCHAR Data[FILE_SIZE];
} TEST_FILE;

static TEST_FILE Files[FILE_COUNT] = { { L"Log" }, { L"Backup" } };
static LOGFILE Log;
static const char *Case = "";
static unsigned Checks, Failures, Calls, FailedCall, Allocations;
static NTSTATUS InjectedStatus;

static BOOL Fails(void)
{
    return ++Calls == FailedCall;
}

static TEST_FILE *FileFromHandle(HANDLE Handle)
{
    unsigned i;

    for (i = 0; i < FILE_COUNT; i++)
    {
        if (Handle == FILE_HANDLE(i) && Files[i].Opens != 0)
            return &Files[i];
    }
    return NULL;
}

HANDLE WINAPI GetProcessHeap(VOID) { return (HANDLE)1; }

PVOID NTAPI RtlAllocateHeap(PVOID Heap, ULONG Flags, SIZE_T Size)
{
    if (Fails())
    {
        InjectedStatus = STATUS_NO_MEMORY;
        return NULL;
    }
    Allocations++;
    return calloc(1, Size);
}

LOGICAL NTAPI RtlFreeHeap(HANDLE Heap, ULONG Flags, PVOID Memory)
{
    CHECK(Memory != NULL);
    CHECK(Allocations != 0);
    Allocations--;
    free(Memory);
    return TRUE;
}

BOOLEAN NTAPI RtlAcquireResourceShared(PRTL_RESOURCE Resource, BOOLEAN Wait)
{
    CHECK(Resource == &Log.Lock);
    Resource->NumberActive++;
    return TRUE;
}

BOOLEAN NTAPI RtlAcquireResourceExclusive(PRTL_RESOURCE Resource, BOOLEAN Wait)
{
    return RtlAcquireResourceShared(Resource, Wait);
}

VOID NTAPI RtlReleaseResource(PRTL_RESOURCE Resource)
{
    CHECK(Resource == &Log.Lock);
    CHECK(Resource->NumberActive > 0);
    Resource->NumberActive--;
}

NTSTATUS NTAPI NtCreateFile(PHANDLE Handle, ACCESS_MASK Access, POBJECT_ATTRIBUTES Attributes, PIO_STATUS_BLOCK Block,
                            PLARGE_INTEGER AllocationSize, ULONG FileAttributes, ULONG Share, ULONG Disposition,
                            ULONG Options, PVOID EaBuffer, ULONG EaLength)
{
    TEST_FILE *File = &Files[1];

    CHECK(Attributes->ObjectName->Buffer == File->Name);
    CHECK(Disposition == FILE_CREATE);
    if (Fails())
        return InjectedStatus = STATUS_DISK_FULL;
    if (File->Exists)
        return InjectedStatus = STATUS_OBJECT_NAME_COLLISION;
    File->Exists = TRUE;
    File->Opens++;
    File->Position = 0;
    File->Size = 0;
    *Handle = FILE_HANDLE(1);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtClose(HANDLE Handle)
{
    TEST_FILE *File = FileFromHandle(Handle);

    CHECK(File == &Files[1]);
    if (File == NULL)
        return STATUS_INVALID_HANDLE;
    File->Opens--;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtReadFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID Context, PIO_STATUS_BLOCK Block,
                          PVOID Buffer, ULONG Length, PLARGE_INTEGER Offset, PULONG Key)
{
    TEST_FILE *File = FileFromHandle(Handle);

    CHECK(File != NULL);
    Block->Information = 0;
    if (Fails())
        return InjectedStatus = STATUS_IO_DEVICE_ERROR;
    if (Offset != NULL)
        File->Position = Offset->LowPart;
    CHECK(File->Position + Length <= FILE_SIZE);
    memcpy(Buffer, File->Data + File->Position, Length);
    File->Position += Length;
    Block->Information = Length;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtWriteFile(HANDLE Handle, HANDLE Event, PIO_APC_ROUTINE Apc, PVOID Context, PIO_STATUS_BLOCK Block,
                           PVOID Buffer, ULONG Length, PLARGE_INTEGER Offset, PULONG Key)
{
    TEST_FILE *File = FileFromHandle(Handle);

    CHECK(File != NULL);
    Block->Information = 0;
    if (Fails())
        return InjectedStatus = STATUS_DISK_FULL;
    if (Offset != NULL)
        File->Position = Offset->LowPart;
    CHECK(File->Position + Length <= FILE_SIZE);
    memcpy(File->Data + File->Position, Buffer, Length);
    File->Position += Length;
    File->Size = max(File->Size, File->Position);
    Block->Information = Length;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI NtFlushBuffersFile(HANDLE Handle, PIO_STATUS_BLOCK Block)
{
    CHECK(FileFromHandle(Handle) != NULL);
    return Fails() ? (InjectedStatus = STATUS_IO_DEVICE_ERROR) : STATUS_SUCCESS;
}

NTSTATUS NTAPI NtSetInformationFile(HANDLE Handle, PIO_STATUS_BLOCK Block, PVOID Information, ULONG Length,
                                    FILE_INFORMATION_CLASS Class)
{
    CHECK(FileFromHandle(Handle) != NULL);
    return Fails() ? (InjectedStatus = STATUS_DISK_FULL) : STATUS_SUCCESS;
}

static void SetUp(void)
{
    struct { EVENTLOGRECORD Record; ULONG Length; } Entry;
    unsigned i;
    NTSTATUS Status;

    CHECK(Allocations == 0);
    FailedCall = 0;
    for (i = 0; i < FILE_COUNT; i++)
    {
        Files[i].Exists = i == 0;
        Files[i].Opens = i == 0;
        Files[i].Position = 0;
        Files[i].Size = 0;
        memset(Files[i].Data, 0, sizeof(Files[i].Data));
    }
    memset(&Log, 0, sizeof(Log));
    Log.FileHandle = FILE_HANDLE(0);
    Status = ElfCreateFile(&Log.LogFile, NULL, 0, 0x10000, 0, TRUE, FALSE, LogfpAlloc, LogfpFree, LogfpSetFileSize,
                           LogfpWriteFile, LogfpReadFile, LogfpFlushFile);
    CHECK(Status == STATUS_SUCCESS);
    for (i = 1; i <= RECORD_COUNT; i++)
    {
        memset(&Entry, 0, sizeof(Entry));
        Entry.Record.Length = sizeof(Entry);
        Entry.Record.Reserved = LOGFILE_SIGNATURE;
        Entry.Record.RecordNumber = i;
        Entry.Record.EventID = 100 + i;
        Entry.Length = sizeof(Entry);
        Status = ElfWriteRecord(&Log.LogFile, &Entry.Record, sizeof(Entry));
        CHECK(Status == STATUS_SUCCESS);
    }
    CHECK(ElfGetOldestRecord(&Log.LogFile) == 1);
    CHECK(ElfGetCurrentRecord(&Log.LogFile) == RECORD_COUNT + 1);
    InjectedStatus = STATUS_SUCCESS;
    Calls = 0;
}

static void TearDown(void)
{
    FailedCall = 0;
    CHECK(Files[0].Opens == 1);
    CHECK(Files[1].Opens == 0);
    CHECK(Log.Lock.NumberActive == 0);
    ElfCloseFile(&Log.LogFile);
    CHECK(Allocations == 0);
}

static void CheckRecords(const TEST_FILE *File)
{
    const EVENTLOGHEADER *Header = (const EVENTLOGHEADER *)File->Data;
    const EVENTLOGRECORD *Record;
    ULONG Offset = sizeof(EVENTLOGHEADER);
    unsigned i;

    CHECK(Header->Signature == LOGFILE_SIGNATURE);
    CHECK(Header->OldestRecordNumber == 1);
    CHECK(Header->CurrentRecordNumber == RECORD_COUNT + 1);
    CHECK((Header->Flags & ELF_LOGFILE_HEADER_DIRTY) == 0);
    for (i = 1; i <= RECORD_COUNT; i++)
    {
        Record = (const EVENTLOGRECORD *)(File->Data + Offset);
        CHECK(Record->RecordNumber == i);
        CHECK(Record->EventID == 100 + i);
        Offset += sizeof(EVENTLOGRECORD) + sizeof(ULONG);
    }
    CHECK(Header->EndOffset == Offset);
}

static void TestBackup(void)
{
    UNICODE_STRING Name;
    NTSTATUS Status;
    unsigned Count, i;

    Case = "backup";
    RtlInitEmptyUnicodeString(&Name, (PWSTR)Files[1].Name, sizeof(L"Backup"));
    Name.Length = sizeof(L"Backup") - sizeof(WCHAR);

    SetUp();
    Status = LogfBackupFile(&Log, &Name);
    Count = Calls;
    CHECK(Status == STATUS_SUCCESS);
    CheckRecords(&Files[1]);
    TearDown();

    for (i = 1; i <= Count; i++)
    {
        SetUp();
        FailedCall = i;
        Status = LogfBackupFile(&Log, &Name);
        CHECK(InjectedStatus != STATUS_SUCCESS);
        CHECK(Status == InjectedStatus);
        CHECK(ElfGetOldestRecord(&Log.LogFile) == 1);
        TearDown();
    }
}

static void TestClear(void)
{
    UNICODE_STRING Name;
    NTSTATUS Status;
    unsigned Count, i;

    Case = "clear";
    RtlInitEmptyUnicodeString(&Name, (PWSTR)Files[1].Name, sizeof(L"Backup"));
    Name.Length = sizeof(L"Backup") - sizeof(WCHAR);

    SetUp();
    Status = LogfBackupFile(&Log, &Name);
    Count = Calls;
    CHECK(Status == STATUS_SUCCESS);
    TearDown();

    for (i = 1; i <= Count; i++)
    {
        SetUp();
        FailedCall = i;
        Status = LogfClearFile(&Log, &Name);
        CHECK(Status == InjectedStatus);
        CHECK(ElfGetOldestRecord(&Log.LogFile) == 1);
        CHECK(ElfGetCurrentRecord(&Log.LogFile) == RECORD_COUNT + 1);
        TearDown();
    }

    SetUp();
    Status = LogfClearFile(&Log, &Name);
    CHECK(Status == STATUS_SUCCESS);
    CheckRecords(&Files[1]);
    CHECK(ElfGetOldestRecord(&Log.LogFile) == 0);
    TearDown();
}

static void TestExisting(void)
{
    UNICODE_STRING Name;
    NTSTATUS Status;

    Case = "existing";
    RtlInitEmptyUnicodeString(&Name, (PWSTR)Files[1].Name, sizeof(L"Backup"));
    Name.Length = sizeof(L"Backup") - sizeof(WCHAR);

    SetUp();
    Files[1].Exists = TRUE;
    Status = LogfBackupFile(&Log, &Name);
    CHECK(Status == STATUS_OBJECT_NAME_COLLISION);
    CHECK(Files[1].Size == 0);
    TearDown();

    SetUp();
    Files[1].Exists = TRUE;
    Status = LogfClearFile(&Log, &Name);
    CHECK(Status == STATUS_OBJECT_NAME_COLLISION);
    CHECK(ElfGetOldestRecord(&Log.LogFile) == 1);
    CHECK(Files[1].Size == 0);
    TearDown();
}

int main(void)
{
    TestBackup();
    TestClear();
    TestExisting();
    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
