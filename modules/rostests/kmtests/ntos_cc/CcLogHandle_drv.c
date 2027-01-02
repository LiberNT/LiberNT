/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test driver for the cache manager log handle and LSN writeback contract
 * COPYRIGHT:   Copyright 2026 Marcos Magueta <maguetamarcos@gmail.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

#define IOCTL_START_TEST  1
#define IOCTL_FINISH_TEST 2

#define TEST_PAGES 4
#define MAX_EVENTS 16
#define MAX_REPORTS 8

typedef struct _TEST_FCB
{
    FSRTL_ADVANCED_FCB_HEADER Header;
    SECTION_OBJECT_POINTERS SectionObjectPointers;
    FAST_MUTEX HeaderMutex;
} TEST_FCB, *PTEST_FCB;

typedef enum _TEST_EVENT_TYPE
{
    EventFlushToLsn = 1,
    EventWrite,
    EventLazyAcquire
} TEST_EVENT_TYPE;

typedef struct _TEST_EVENT
{
    TEST_EVENT_TYPE Type;
    PVOID LogHandle;
    LONGLONG Lsn;
    LONGLONG Offset;
    ULONG Length;
    NTSTATUS Status;
    ULONG PageData[TEST_PAGES];
} TEST_EVENT, *PTEST_EVENT;

typedef struct _DIRTY_REPORT
{
    PFILE_OBJECT FileObject;
    LONGLONG Offset;
    ULONG Length;
    LONGLONG OldestLsn;
    LONGLONG NewestLsn;
    PVOID Context1;
    PVOID Context2;
} DIRTY_REPORT, *PDIRTY_REPORT;

typedef struct _DIRTY_SCAN
{
    LONGLONG Result;
    ULONG Count;
    DIRTY_REPORT Reports[MAX_REPORTS];
} DIRTY_SCAN, *PDIRTY_SCAN;

#define NO_TEST_RUNS MAXULONG

static ULONG RunningTest = NO_TEST_RUNS;
static PFILE_OBJECT TestFileObject;
static PDEVICE_OBJECT TestDeviceObject;
static PTEST_FCB TestFcb;
static KMT_IRP_HANDLER TestIrpHandler;
static KMT_MESSAGE_HANDLER TestMessageHandler;
static ULONG TestLogHandle;
static ULONG TestContext2;

static TEST_EVENT Events[MAX_EVENTS];
static volatile LONG EventCount;
static ULONG PageData[TEST_PAGES];
static volatile LONG FailWrites;
static volatile LONG AllowLazyWrite;
static volatile LONG LazyWriteHeld;
static volatile LONG PinInWrite;
static volatile BOOLEAN PinInWriteResult;

static CC_FILE_SIZES FileSizes = {
    RTL_CONSTANT_LARGE_INTEGER((LONGLONG)TEST_PAGES * PAGE_SIZE),
    RTL_CONSTANT_LARGE_INTEGER((LONGLONG)TEST_PAGES * PAGE_SIZE),
    RTL_CONSTANT_LARGE_INTEGER((LONGLONG)TEST_PAGES * PAGE_SIZE)
};

NTSTATUS
TestEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PCUNICODE_STRING RegistryPath,
    _Out_ PCWSTR *DeviceName,
    _Inout_ INT *Flags)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DriverObject);
    UNREFERENCED_PARAMETER(RegistryPath);

    KmtRegisterMessageHandler(0, NULL, TestMessageHandler);
    KmtRegisterIrpHandler(IRP_MJ_WRITE, NULL, TestIrpHandler);
    KmtRegisterIrpHandler(IRP_MJ_READ, NULL, TestIrpHandler);

    *Flags = TESTENTRY_BUFFERED_IO_DEVICE | TESTENTRY_NO_READONLY_DEVICE | TESTENTRY_NO_EXCLUSIVE_DEVICE;
    *DeviceName = L"CcLogHandle";

    return STATUS_SUCCESS;
}

VOID
TestUnload(
    _In_ PDRIVER_OBJECT DriverObject)
{
    PAGED_CODE();

    UNREFERENCED_PARAMETER(DriverObject);
}

static
PTEST_EVENT
RecordEvent(
    _In_ TEST_EVENT_TYPE Type)
{
    static TEST_EVENT Overflow;
    LONG Index = InterlockedIncrement(&EventCount) - 1;
    PTEST_EVENT Event;

    ok(Index < MAX_EVENTS, "Event log overflow at %ld\n", Index);
    Event = (Index < MAX_EVENTS) ? &Events[Index] : &Overflow;
    RtlZeroMemory(Event, sizeof(*Event));
    Event->Type = Type;
    return Event;
}

static
BOOLEAN
NTAPI
AcquireForLazyWrite(
    _In_ PVOID Context,
    _In_ BOOLEAN Wait)
{
    PTEST_EVENT Event = RecordEvent(EventLazyAcquire);

    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Wait);

    /* The lazy writer would race with the checks; it may only run during teardown. */
    if (!AllowLazyWrite)
    {
        Event->Status = STATUS_CANT_WAIT;
        return FALSE;
    }

    InterlockedIncrement(&LazyWriteHeld);
    Event->Status = STATUS_SUCCESS;
    return TRUE;
}

static
VOID
NTAPI
ReleaseFromLazyWrite(
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    ok(InterlockedDecrement(&LazyWriteHeld) >= 0, "ReleaseFromLazyWrite called without a successful acquire\n");
}

static
BOOLEAN
NTAPI
AcquireForReadAhead(
    _In_ PVOID Context,
    _In_ BOOLEAN Wait)
{
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Wait);
    return TRUE;
}

static
VOID
NTAPI
ReleaseFromReadAhead(
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
}

static CACHE_MANAGER_CALLBACKS Callbacks = {
    AcquireForLazyWrite,
    ReleaseFromLazyWrite,
    AcquireForReadAhead,
    ReleaseFromReadAhead,
};

static
VOID
NTAPI
FlushToLsn(
    _In_ PVOID LogHandle,
    _In_ LARGE_INTEGER Lsn)
{
    PTEST_EVENT Event = RecordEvent(EventFlushToLsn);

    Event->LogHandle = LogHandle;
    Event->Lsn = Lsn.QuadPart;
}

static
VOID
NTAPI
DirtyPageRoutine(
    _In_ PFILE_OBJECT FileObject,
    _In_ PLARGE_INTEGER FileOffset,
    _In_ ULONG Length,
    _In_ PLARGE_INTEGER OldestLsn,
    _In_ PLARGE_INTEGER NewestLsn,
    _In_ PVOID Context1,
    _In_ PVOID Context2)
{
    PDIRTY_SCAN Scan = CONTAINING_RECORD(Context1, DIRTY_SCAN, Result);
    PDIRTY_REPORT Report;

    if (Context2 != &TestContext2)
        return;

    if (Scan->Count >= MAX_REPORTS)
    {
        Scan->Count++;
        return;
    }

    Report = &Scan->Reports[Scan->Count++];
    Report->FileObject = FileObject;
    Report->Offset = FileOffset->QuadPart;
    Report->Length = Length;
    Report->OldestLsn = OldestLsn->QuadPart;
    Report->NewestLsn = NewestLsn->QuadPart;
    Report->Context1 = Context1;
    Report->Context2 = Context2;
}

static
VOID
ScanDirtyPages(
    _In_ PCSTR Label,
    _Out_ PDIRTY_SCAN Scan)
{
    LARGE_INTEGER Result;
    ULONG Index;

    RtlZeroMemory(Scan, sizeof(*Scan));
    Result = CcGetDirtyPages(&TestLogHandle, DirtyPageRoutine, &Scan->Result, &TestContext2);
    Scan->Result = Result.QuadPart;

    ok(Scan->Count <= MAX_REPORTS, "%s: %lu reports overflowed the table\n", Label, Scan->Count);
    for (Index = 0; Index < min(Scan->Count, MAX_REPORTS); Index++)
    {
        PDIRTY_REPORT Report = &Scan->Reports[Index];

        trace("%s: report %lu: offset 0x%I64x length 0x%lx oldest %I64d newest %I64d\n",
              Label, Index, Report->Offset, Report->Length, Report->OldestLsn, Report->NewestLsn);
        ok(Report->FileObject == TestFileObject, "%s: report %lu names file object %p\n", Label, Index, Report->FileObject);
        ok(Report->Context1 == &Scan->Result, "%s: report %lu got Context1 %p\n", Label, Index, Report->Context1);
        ok(Report->Context2 == &TestContext2, "%s: report %lu got Context2 %p\n", Label, Index, Report->Context2);
    }
}

static
VOID
CheckDirtyPages(
    _In_ PCSTR Label,
    _In_ LONGLONG ExpectedResult,
    _In_reads_(TEST_PAGES) const LONGLONG *ExpectedLsn,
    _In_ ULONG DirtyMask)
{
    DIRTY_SCAN Scan;
    ULONG Page;
    ULONG Index;
    ULONG Expected = 0;

    ScanDirtyPages(Label, &Scan);
    ok(Scan.Result == ExpectedResult, "%s: CcGetDirtyPages returned %I64d, expected %I64d\n",
       Label, Scan.Result, ExpectedResult);

    for (Page = 0; Page < TEST_PAGES; Page++)
    {
        ULONG Found = 0;

        if (DirtyMask & (1 << Page))
            Expected++;

        for (Index = 0; Index < min(Scan.Count, MAX_REPORTS); Index++)
        {
            PDIRTY_REPORT Report = &Scan.Reports[Index];

            if (Report->Offset != (LONGLONG)Page * PAGE_SIZE)
                continue;

            Found++;
            ok(Report->Length == PAGE_SIZE, "%s: page %lu reported with length 0x%lx\n", Label, Page, Report->Length);
            ok(Report->OldestLsn == ExpectedLsn[Page], "%s: page %lu oldest LSN %I64d, expected %I64d\n",
               Label, Page, Report->OldestLsn, ExpectedLsn[Page]);
            ok(Report->NewestLsn == ExpectedLsn[Page], "%s: page %lu newest LSN %I64d, expected %I64d\n",
               Label, Page, Report->NewestLsn, ExpectedLsn[Page]);
        }

        ok(Found == ((DirtyMask & (1 << Page)) ? 1 : 0), "%s: page %lu reported %lu time(s)\n", Label, Page, Found);
    }

    ok(Scan.Count == Expected, "%s: %lu report(s), expected %lu\n", Label, Scan.Count, Expected);
}

static
VOID
CheckDirtyRange(
    _In_ PCSTR Label,
    _In_ LONGLONG Offset,
    _In_ ULONG Length,
    _In_ LONGLONG Lsn)
{
    DIRTY_SCAN Scan;

    ScanDirtyPages(Label, &Scan);
    ok(Scan.Result == Lsn, "%s: CcGetDirtyPages returned %I64d, expected %I64d\n", Label, Scan.Result, Lsn);
    if (!ok(Scan.Count == 1, "%s: %lu report(s), expected 1\n", Label, Scan.Count))
        return;

    ok(Scan.Reports[0].Offset == Offset, "%s: reported offset 0x%I64x, expected 0x%I64x\n",
       Label, Scan.Reports[0].Offset, Offset);
    ok(Scan.Reports[0].Length == Length, "%s: reported length 0x%lx, expected 0x%lx\n",
       Label, Scan.Reports[0].Length, Length);
    ok(Scan.Reports[0].OldestLsn == Lsn, "%s: oldest LSN %I64d, expected %I64d\n", Label, Scan.Reports[0].OldestLsn, Lsn);
    ok(Scan.Reports[0].NewestLsn == Lsn, "%s: newest LSN %I64d, expected %I64d\n", Label, Scan.Reports[0].NewestLsn, Lsn);
}

static
VOID
CheckFlushEvent(
    _In_ PCSTR Label,
    _In_ LONG Index,
    _In_ LONGLONG Lsn)
{
    PTEST_EVENT Event = &Events[Index];

    if (!ok(Index < EventCount && Index < MAX_EVENTS, "%s: missing FlushToLsn event %ld\n", Label, Index))
        return;

    ok(Event->Type == EventFlushToLsn, "%s: event %ld has type %d instead of FlushToLsn\n", Label, Index, Event->Type);
    ok(Event->LogHandle == &TestLogHandle, "%s: FlushToLsn got log handle %p\n", Label, Event->LogHandle);
    ok(Event->Lsn == Lsn, "%s: FlushToLsn LSN %I64d, expected %I64d\n", Label, Event->Lsn, Lsn);
}

static
VOID
CheckWriteEvent(
    _In_ PCSTR Label,
    _In_ LONG Index,
    _In_ NTSTATUS Status)
{
    PTEST_EVENT Event = &Events[Index];
    ULONG Page;

    if (!ok(Index < EventCount && Index < MAX_EVENTS, "%s: missing write event %ld\n", Label, Index))
        return;

    ok(Event->Type == EventWrite, "%s: event %ld has type %d instead of a write\n", Label, Index, Event->Type);
    ok(Event->Offset == 0, "%s: write at offset 0x%I64x\n", Label, Event->Offset);
    ok(Event->Length == 2 * PAGE_SIZE, "%s: write of length 0x%lx\n", Label, Event->Length);
    ok(Event->Status == Status, "%s: write completed with 0x%lx, expected 0x%lx\n", Label, Event->Status, Status);
    for (Page = 0; Page < 2; Page++)
    {
        ok(Event->PageData[Page] == PageData[Page], "%s: page %lu was written as %08lx instead of %08lx\n",
           Label, Page, Event->PageData[Page], PageData[Page]);
    }
}

static
VOID
DirtyPage(
    _In_ ULONG Page,
    _In_ LONGLONG Lsn)
{
    LARGE_INTEGER Offset;
    LARGE_INTEGER BcbLsn;
    PVOID Bcb = NULL;
    PULONG Buffer = NULL;
    BOOLEAN Ret = FALSE;

    Offset.QuadPart = (LONGLONG)Page * PAGE_SIZE;
    KmtStartSeh();
    Ret = CcPinRead(TestFileObject, &Offset, PAGE_SIZE, PIN_WAIT, &Bcb, (PVOID *)&Buffer);
    KmtEndSeh(STATUS_SUCCESS);

    if (!ok(Ret, "CcPinRead of page %lu failed\n", Page))
        return;

    PageData[Page] = 0xC0DE0000 | (ULONG)(Lsn & 0xFFFF);
    Buffer[0] = PageData[Page];
    BcbLsn.QuadPart = Lsn;
    CcSetDirtyPinnedData(Bcb, &BcbLsn);
    CcUnpinData(Bcb);
}

static
VOID
FlushFile(
    _In_ PCSTR Label,
    _In_ NTSTATUS ExpectedStatus,
    _In_ ULONG_PTR ExpectedInformation)
{
    IO_STATUS_BLOCK IoStatus;

    IoStatus.Status = STATUS_PENDING;
    IoStatus.Information = (ULONG_PTR)-1;
    CcFlushCache(&TestFcb->SectionObjectPointers, NULL, 0, &IoStatus);
    ok(IoStatus.Status == ExpectedStatus, "%s: CcFlushCache status 0x%lx, expected 0x%lx\n",
       Label, IoStatus.Status, ExpectedStatus);
    ok(IoStatus.Information == ExpectedInformation, "%s: CcFlushCache information 0x%Ix, expected 0x%Ix\n",
       Label, IoStatus.Information, ExpectedInformation);
}

static
VOID
TestDirtyFlushClean(VOID)
{
    static const LONGLONG Lsn[TEST_PAGES] = { 100, 200, 0, 0 };
    static const LONGLONG NoLsn[TEST_PAGES] = { 0 };
    LONG First;

    CheckDirtyPages("initial", 0, NoLsn, 0);

    DirtyPage(0, Lsn[0]);
    DirtyPage(1, Lsn[1]);
    CheckDirtyPages("a", Lsn[0], Lsn, 3);

    /* TODO: check b once CcGetLsnForFileObject has a prototype in the WDK or the Microsoft documentation */
    skip(FALSE, "b: CcGetLsnForFileObject has no documented prototype\n");

    First = EventCount;
    FlushFile("c", STATUS_SUCCESS, 2 * PAGE_SIZE);
    ok_eq_long(EventCount - First, 2L);
    CheckFlushEvent("c", First, Lsn[1]);
    CheckWriteEvent("c", First + 1, STATUS_SUCCESS);

    CheckDirtyPages("d", 0, NoLsn, 0);
}

static
VOID
TestFailedWriteback(VOID)
{
    static const LONGLONG Lsn[TEST_PAGES] = { 300, 400, 0, 0 };
    static const LONGLONG NoLsn[TEST_PAGES] = { 0 };
    LONG First;

    DirtyPage(0, Lsn[0]);
    DirtyPage(1, Lsn[1]);

    InterlockedExchange(&FailWrites, 1);
    First = EventCount;
    FlushFile("e-fail", STATUS_IO_DEVICE_ERROR, 0);
    ok_eq_long(FailWrites, 0L);
    ok_eq_long(EventCount - First, 2L);
    CheckFlushEvent("e-fail", First, Lsn[1]);
    CheckWriteEvent("e-fail", First + 1, STATUS_IO_DEVICE_ERROR);

    CheckDirtyPages("e-after-fail", 0, NoLsn, 3);

    First = EventCount;
    FlushFile("e-retry", STATUS_SUCCESS, 2 * PAGE_SIZE);
    ok_eq_long(EventCount - First, 1L);
    CheckWriteEvent("e-retry", First, STATUS_SUCCESS);

    CheckDirtyPages("e-clean", 0, NoLsn, 0);
}

static
VOID
TestUnpinnedWrite(VOID)
{
    static const LONGLONG NoLsn[TEST_PAGES] = { 0 };
    LARGE_INTEGER Offset;
    ULONG Data = 0xC0DE0F00;
    BOOLEAN Ret = FALSE;
    LONG First;

    Offset.QuadPart = 2 * PAGE_SIZE;
    KmtStartSeh();
    Ret = CcCopyWrite(TestFileObject, &Offset, sizeof(Data), TRUE, &Data);
    KmtEndSeh(STATUS_SUCCESS);
    ok(Ret, "f: CcCopyWrite failed\n");

    CheckDirtyPages("f", 0, NoLsn, 0);

    First = EventCount;
    FlushFile("f-flush", STATUS_SUCCESS, PAGE_SIZE);
    ok_eq_long(EventCount - First, 1L);
    if (ok(First < MAX_EVENTS && First < EventCount, "f-flush: missing write event\n"))
    {
        ok(Events[First].Type == EventWrite, "f-flush: event %ld has type %d instead of a write\n",
           First, Events[First].Type);
        ok(Events[First].Offset == 2 * PAGE_SIZE, "f-flush: write at offset 0x%I64x\n", Events[First].Offset);
        ok(Events[First].PageData[2] == Data, "f-flush: page 2 was written as %08lx\n", Events[First].PageData[2]);
    }

    CheckDirtyPages("f-clean", 0, NoLsn, 0);
}

static
VOID
TestSpanningBcb(VOID)
{
    static const LONGLONG Lsn[TEST_PAGES] = { 500, 500, 0, 0 };
    static const LONGLONG NoLsn[TEST_PAGES] = { 0 };
    LARGE_INTEGER Offset;
    LARGE_INTEGER BcbLsn;
    PVOID Bcb = NULL;
    PUCHAR Buffer = NULL;
    BOOLEAN Ret = FALSE;
    LONG First;
    ULONG Page;

    Offset.QuadPart = 0;
    KmtStartSeh();
    Ret = CcPinRead(TestFileObject, &Offset, 2 * PAGE_SIZE, PIN_WAIT, &Bcb, (PVOID *)&Buffer);
    KmtEndSeh(STATUS_SUCCESS);

    if (!ok(Ret, "g: CcPinRead of pages 0-1 failed\n"))
        return;

    for (Page = 0; Page < 2; Page++)
    {
        PageData[Page] = 0xC0DE0500 | Page;
        *(PULONG)(Buffer + Page * PAGE_SIZE) = PageData[Page];
    }
    BcbLsn.QuadPart = Lsn[0];
    CcSetDirtyPinnedData(Bcb, &BcbLsn);
    CcUnpinData(Bcb);

    CheckDirtyRange("g", 0, 2 * PAGE_SIZE, Lsn[0]);

    First = EventCount;
    FlushFile("g-flush", STATUS_SUCCESS, 2 * PAGE_SIZE);
    ok_eq_long(EventCount - First, 2L);
    CheckFlushEvent("g-flush", First, Lsn[0]);
    CheckWriteEvent("g-flush", First + 1, STATUS_SUCCESS);

    CheckDirtyPages("g-clean", 0, NoLsn, 0);
}

static
VOID
CheckUnalignedPin(
    _In_ PCSTR Label,
    _In_ PCSTR FlushLabel,
    _In_ PCSTR CleanLabel,
    _In_ LONGLONG PinOffset,
    _In_ ULONG PinLength,
    _In_ LONGLONG Lsn,
    _In_ LONGLONG PageOffset,
    _In_ ULONG PageLength)
{
    static const LONGLONG NoLsn[TEST_PAGES] = { 0 };
    LARGE_INTEGER Offset;
    LARGE_INTEGER BcbLsn;
    PVOID Bcb = NULL;
    PULONG Buffer = NULL;
    BOOLEAN Ret = FALSE;
    LONG First;

    Offset.QuadPart = PinOffset;
    KmtStartSeh();
    Ret = CcPinRead(TestFileObject, &Offset, PinLength, PIN_WAIT, &Bcb, (PVOID *)&Buffer);
    KmtEndSeh(STATUS_SUCCESS);

    if (!ok(Ret, "%s: CcPinRead of 0x%lx bytes at 0x%I64x failed\n", Label, PinLength, PinOffset))
        return;

    Buffer[0] = 0xC0DE0700;
    BcbLsn.QuadPart = Lsn;
    CcSetDirtyPinnedData(Bcb, &BcbLsn);
    CcUnpinData(Bcb);

    CheckDirtyRange(Label, PageOffset, PageLength, Lsn);

    First = EventCount;
    FlushFile(FlushLabel, STATUS_SUCCESS, PageLength);
    ok_eq_long(EventCount - First, 2L);
    CheckFlushEvent(FlushLabel, First, Lsn);
    if (ok(First + 1 < MAX_EVENTS && First + 1 < EventCount, "%s: missing write event\n", FlushLabel))
    {
        ok(Events[First + 1].Type == EventWrite, "%s: event %ld has type %d instead of a write\n",
           FlushLabel, First + 1, Events[First + 1].Type);
        ok(Events[First + 1].Offset == PageOffset, "%s: write at offset 0x%I64x\n", FlushLabel, Events[First + 1].Offset);
        ok(Events[First + 1].Length == PageLength, "%s: write of length 0x%lx\n", FlushLabel, Events[First + 1].Length);
    }

    CheckDirtyPages(CleanLabel, 0, NoLsn, 0);
}

static
VOID
TestUnalignedBcb(VOID)
{
    CheckUnalignedPin("h", "h-flush", "h-clean", 2 * PAGE_SIZE + 64, 32, 700, 2 * PAGE_SIZE, PAGE_SIZE);
    CheckUnalignedPin("i", "i-flush", "i-clean", 2 * PAGE_SIZE - 32, 64, 800, PAGE_SIZE, 2 * PAGE_SIZE);
}

typedef struct _FLUSH_WORK
{
    KEVENT Done;
    IO_STATUS_BLOCK IoStatus;
} FLUSH_WORK, *PFLUSH_WORK;

static KSTART_ROUTINE FlushWorker;

static
VOID
NTAPI
FlushWorker(
    _In_ PVOID Context)
{
    PFLUSH_WORK Work = Context;

    CcFlushCache(&TestFcb->SectionObjectPointers, NULL, 0, &Work->IoStatus);
    KeSetEvent(&Work->Done, IO_NO_INCREMENT, FALSE);
}

static
VOID
CheckPinnedFlush(
    _In_ PCSTR Label,
    _In_ PCSTR CleanLabel,
    _In_ ULONG PinFlags)
{
    static const LONGLONG Lsn[TEST_PAGES] = { 900, 1000, 0, 0 };
    static const LONGLONG NoLsn[TEST_PAGES] = { 0 };
    LARGE_INTEGER Offset;
    LARGE_INTEGER BcbLsn;
    LARGE_INTEGER Timeout;
    PVOID Bcb = NULL;
    PULONG Buffer = NULL;
    BOOLEAN Ret = FALSE;
    FLUSH_WORK Work;
    PKTHREAD Thread;
    NTSTATUS Status;
    LONG First;

    DirtyPage(1, Lsn[1]);

    Offset.QuadPart = 0;
    KmtStartSeh();
    Ret = CcPinRead(TestFileObject, &Offset, PAGE_SIZE, PIN_WAIT | PinFlags, &Bcb, (PVOID *)&Buffer);
    KmtEndSeh(STATUS_SUCCESS);
    if (!ok(Ret, "%s: CcPinRead of page 0 failed\n", Label))
        return;

    PageData[0] = 0xC0DE0000 | (ULONG)Lsn[0];
    Buffer[0] = PageData[0];
    BcbLsn.QuadPart = Lsn[0];
    CcSetDirtyPinnedData(Bcb, &BcbLsn);

    First = EventCount;
    KeInitializeEvent(&Work.Done, NotificationEvent, FALSE);
    Work.IoStatus.Status = STATUS_PENDING;
    Work.IoStatus.Information = (ULONG_PTR)-1;
    Thread = KmtStartThread(FlushWorker, &Work);
    if (skip(Thread != NULL, "%s: no flush thread\n", Label))
    {
        CcUnpinData(Bcb);
        return;
    }

    Timeout.QuadPart = -10 * 1000 * 1000;
    Status = KeWaitForSingleObject(&Work.Done, Executive, KernelMode, FALSE, &Timeout);
    ok(Status == STATUS_TIMEOUT, "%s: CcFlushCache returned while page 0 was pinned (0x%lx, status 0x%lx)\n",
       Label, Status, Work.IoStatus.Status);
    ok(EventCount == First, "%s: %ld event(s) while page 0 was pinned\n", Label, EventCount - First);
    CheckDirtyPages(Label, Lsn[0], Lsn, 3);

    CcUnpinData(Bcb);
    Status = KeWaitForSingleObject(&Work.Done, Executive, KernelMode, FALSE, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    KmtFinishThread(Thread, NULL);

    ok(Work.IoStatus.Status == STATUS_SUCCESS, "%s: CcFlushCache status 0x%lx, expected 0x0\n",
       Label, Work.IoStatus.Status);
    ok(Work.IoStatus.Information == 2 * PAGE_SIZE, "%s: CcFlushCache information 0x%Ix, expected 0x%x\n",
       Label, Work.IoStatus.Information, 2 * PAGE_SIZE);
    ok(EventCount - First == 2, "%s: %ld event(s), expected 2\n", Label, EventCount - First);
    CheckFlushEvent(Label, First, Lsn[1]);
    CheckWriteEvent(Label, First + 1, STATUS_SUCCESS);

    CheckDirtyPages(CleanLabel, 0, NoLsn, 0);
}

static
VOID
TestPinnedFlush(VOID)
{
    CheckPinnedFlush("j", "j-clean", 0);
    CheckPinnedFlush("k", "k-clean", PIN_EXCLUSIVE);
}

static
VOID
TestPinInWrite(VOID)
{
    static const LONGLONG NoLsn[TEST_PAGES] = { 0 };
    LONG First;

    DirtyPage(0, 1100);
    PinInWriteResult = FALSE;
    InterlockedExchange(&PinInWrite, 1);
    First = EventCount;
    FlushFile("l-flush", STATUS_SUCCESS, PAGE_SIZE);
    ok_eq_long(PinInWrite, 0L);
    ok(PinInWriteResult, "l-flush: CcPinRead with PIN_WAIT inside the paging write failed\n");
    ok(EventCount - First == 2, "l-flush: %ld event(s), expected 2\n", EventCount - First);
    CheckFlushEvent("l-flush", First, 1100);
    if (ok(First + 1 < MAX_EVENTS && First + 1 < EventCount, "l-flush: missing write event\n"))
    {
        ok(Events[First + 1].Type == EventWrite, "l-flush: event %ld has type %d instead of a write\n",
           First + 1, Events[First + 1].Type);
        ok(Events[First + 1].Offset == 0, "l-flush: write at offset 0x%I64x\n", Events[First + 1].Offset);
        ok(Events[First + 1].Length == PAGE_SIZE, "l-flush: write of length 0x%lx\n", Events[First + 1].Length);
        ok(Events[First + 1].PageData[0] == PageData[0], "l-flush: page 0 was written as %08lx instead of %08lx\n",
           Events[First + 1].PageData[0], PageData[0]);
    }

    CheckDirtyPages("l-clean", 0, NoLsn, 0);
}

static
VOID
TestFlushWhilePinned(VOID)
{
    static const LONGLONG Lsn[TEST_PAGES] = { 900, 1000, 0, 0 };
    static const LONGLONG NoLsn[TEST_PAGES] = { 0 };
    IO_STATUS_BLOCK IoStatus;
    LARGE_INTEGER Offset;
    LARGE_INTEGER BcbLsn;
    LARGE_INTEGER Timeout;
    PVOID Bcb = NULL;
    PULONG Buffer = NULL;
    BOOLEAN Ret = FALSE;
    FLUSH_WORK Work;
    PKTHREAD Thread;
    NTSTATUS Status;
    LONG First;

    DirtyPage(1, Lsn[1]);

    Offset.QuadPart = 0;
    KmtStartSeh();
    Ret = CcPinRead(TestFileObject, &Offset, PAGE_SIZE, PIN_WAIT, &Bcb, (PVOID *)&Buffer);
    KmtEndSeh(STATUS_SUCCESS);
    if (!ok(Ret, "m: CcPinRead of page 0 failed\n"))
        return;

    PageData[0] = 0xC0DE0000 | (ULONG)Lsn[0];
    Buffer[0] = PageData[0];
    BcbLsn.QuadPart = Lsn[0];
    CcSetDirtyPinnedData(Bcb, &BcbLsn);

    First = EventCount;
    KeInitializeEvent(&Work.Done, NotificationEvent, FALSE);
    Work.IoStatus.Status = STATUS_PENDING;
    Work.IoStatus.Information = (ULONG_PTR)-1;
    Thread = KmtStartThread(FlushWorker, &Work);
    if (skip(Thread != NULL, "m: no flush thread\n"))
    {
        CcUnpinData(Bcb);
        return;
    }

    Timeout.QuadPart = -10 * 1000 * 1000;
    Status = KeWaitForSingleObject(&Work.Done, Executive, KernelMode, FALSE, &Timeout);
    ok(Status == STATUS_TIMEOUT, "m: CcFlushCache returned while page 0 was pinned (0x%lx, status 0x%lx)\n",
       Status, Work.IoStatus.Status);

    Offset.QuadPart = 3 * PAGE_SIZE;
    IoStatus.Status = STATUS_PENDING;
    IoStatus.Information = (ULONG_PTR)-1;
    CcFlushCache(&TestFcb->SectionObjectPointers, &Offset, PAGE_SIZE, &IoStatus);
    trace("m-own: CcFlushCache of page 3 returned 0x%lx information 0x%Ix, %ld event(s)\n",
          IoStatus.Status, IoStatus.Information, EventCount - First);
    ok(IoStatus.Status == STATUS_SUCCESS, "m-own: CcFlushCache status 0x%lx, expected 0x0\n", IoStatus.Status);
    ok(EventCount == First, "m-own: %ld event(s) while page 0 was pinned\n", EventCount - First);
    Timeout.QuadPart = 0;
    Status = KeWaitForSingleObject(&Work.Done, Executive, KernelMode, FALSE, &Timeout);
    ok(Status == STATUS_TIMEOUT, "m-own: the full flush returned while page 0 was pinned (0x%lx)\n", Status);
    CheckDirtyPages("m-own", Lsn[0], Lsn, 3);

    CcUnpinData(Bcb);
    Status = KeWaitForSingleObject(&Work.Done, Executive, KernelMode, FALSE, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    KmtFinishThread(Thread, NULL);

    ok(Work.IoStatus.Status == STATUS_SUCCESS, "m: CcFlushCache status 0x%lx, expected 0x0\n", Work.IoStatus.Status);
    ok(Work.IoStatus.Information == 2 * PAGE_SIZE, "m: CcFlushCache information 0x%Ix, expected 0x%x\n",
       Work.IoStatus.Information, 2 * PAGE_SIZE);
    ok(EventCount - First == 2, "m: %ld event(s), expected 2\n", EventCount - First);
    CheckFlushEvent("m", First, Lsn[1]);
    CheckWriteEvent("m", First + 1, STATUS_SUCCESS);

    CheckDirtyPages("m-clean", 0, NoLsn, 0);
}

static
VOID
PerformTest(
    ULONG TestId,
    PDEVICE_OBJECT DeviceObject)
{
    /* The test before this one has to have finished */
    ok_eq_ulong(RunningTest, NO_TEST_RUNS);
    ok_eq_pointer(TestDeviceObject, NULL);
    ok_eq_pointer(TestFileObject, NULL);

    RunningTest = TestId;
    TestDeviceObject = DeviceObject;
    EventCount = 0;
    FailWrites = 0;
    AllowLazyWrite = 0;
    LazyWriteHeld = 0;
    PinInWrite = 0;
    RtlZeroMemory(PageData, sizeof(PageData));

    TestFileObject = IoCreateStreamFileObject(NULL, DeviceObject);
    if (skip(TestFileObject != NULL, "Failed to allocate FO\n"))
        return;

    TestFcb = ExAllocatePoolWithTag(NonPagedPool, sizeof(TEST_FCB), 'hLcC');
    if (skip(TestFcb != NULL, "Out of memory\n"))
        return;

    RtlZeroMemory(TestFcb, sizeof(TEST_FCB));
    ExInitializeFastMutex(&TestFcb->HeaderMutex);
    FsRtlSetupAdvancedHeader(&TestFcb->Header, &TestFcb->HeaderMutex);
    TestFcb->Header.AllocationSize = FileSizes.AllocationSize;
    TestFcb->Header.FileSize = FileSizes.FileSize;
    TestFcb->Header.ValidDataLength = FileSizes.ValidDataLength;
    TestFileObject->FsContext = TestFcb;
    TestFileObject->SectionObjectPointer = &TestFcb->SectionObjectPointers;

    KmtStartSeh();
    CcInitializeCacheMap(TestFileObject, &FileSizes, TRUE, &Callbacks, TestFcb);
    KmtEndSeh(STATUS_SUCCESS);

    if (skip(CcIsFileCached(TestFileObject), "CcInitializeCacheMap failed\n"))
        return;

    CcSetLogHandleForFile(TestFileObject, &TestLogHandle, FlushToLsn);

    switch (TestId)
    {
        case 0:
            TestDirtyFlushClean();
            break;
        case 1:
            TestFailedWriteback();
            break;
        case 2:
            TestUnpinnedWrite();
            break;
        case 3:
            TestSpanningBcb();
            break;
        case 4:
            TestUnalignedBcb();
            break;
        case 5:
            TestPinnedFlush();
            break;
        case 6:
            TestPinInWrite();
            break;
        case 7:
            TestFlushWhilePinned();
            break;
        default:
            ok(FALSE, "Unknown test %lu\n", TestId);
            break;
    }
}

static
VOID
CleanupTest(
    ULONG TestId,
    PDEVICE_OBJECT DeviceObject)
{
    LARGE_INTEGER Zero = RTL_CONSTANT_LARGE_INTEGER(0LL);
    CACHE_UNINITIALIZE_EVENT CacheUninitEvent;
    NTSTATUS Status;
    LONG Index;

    ok_eq_pointer(TestDeviceObject, DeviceObject);
    ok_eq_ulong(RunningTest, TestId);

    for (Index = 0; Index < min(EventCount, MAX_EVENTS); Index++)
    {
        ok(Events[Index].Type != EventLazyAcquire, "test %lu: the lazy writer ran during the checks\n", TestId);
    }

    if (TestFileObject != NULL)
    {
        if (CcIsFileCached(TestFileObject))
        {
            InterlockedExchange(&AllowLazyWrite, 1);
            KeInitializeEvent(&CacheUninitEvent.Event, NotificationEvent, FALSE);
            CcUninitializeCacheMap(TestFileObject, &Zero, &CacheUninitEvent);
            KeWaitForSingleObject(&CacheUninitEvent.Event, Executive, KernelMode, FALSE, NULL);
            InterlockedExchange(&AllowLazyWrite, 0);
            Status = CcWaitForCurrentLazyWriterActivity();
            ok_eq_hex(Status, STATUS_SUCCESS);
            ok_eq_long(LazyWriteHeld, 0L);
        }

        ok(TestFcb == NULL || TestFcb->SectionObjectPointers.SharedCacheMap == NULL,
           "The shared cache map outlived CcUninitializeCacheMap\n");

        TestFileObject->FsContext = NULL;
        TestFileObject->SectionObjectPointer = NULL;
        ObDereferenceObject(TestFileObject);
    }

    if (TestFcb != NULL)
        ExFreePoolWithTag(TestFcb, 'hLcC');

    TestFcb = NULL;
    RunningTest = NO_TEST_RUNS;
    TestDeviceObject = NULL;
    TestFileObject = NULL;
}

static NTSTATUS
TestMessageHandler(_In_ PDEVICE_OBJECT DeviceObject, _In_ ULONG ControlCode, _In_opt_ PVOID Buffer,
                   _In_ SIZE_T InLength, _Inout_ PSIZE_T OutLength)
{
    ULONG TestId;

    UNREFERENCED_PARAMETER(OutLength);

    if (InLength != sizeof(TestId) || Buffer == NULL)
        return STATUS_INVALID_PARAMETER;
    if (ControlCode != IOCTL_START_TEST && ControlCode != IOCTL_FINISH_TEST)
        return STATUS_NOT_IMPLEMENTED;

    TestId = *(PULONG)Buffer;

    FsRtlEnterFileSystem();
    if (ControlCode == IOCTL_START_TEST)
        PerformTest(TestId, DeviceObject);
    else
        CleanupTest(TestId, DeviceObject);
    FsRtlExitFileSystem();

    return STATUS_SUCCESS;
}

static
NTSTATUS
TestIrpHandler(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IoStack)
{
    NTSTATUS Status = STATUS_SUCCESS;
    LARGE_INTEGER Offset;
    ULONG Length;
    PUCHAR Buffer;

    ASSERT(IoStack->MajorFunction == IRP_MJ_READ || IoStack->MajorFunction == IRP_MJ_WRITE);
    ok_eq_pointer(DeviceObject, TestDeviceObject);
    ok_eq_pointer(IoStack->FileObject, TestFileObject);
    ok(FlagOn(Irp->Flags, IRP_PAGING_IO), "IRP %u is not paging I/O\n", IoStack->MajorFunction);
    ok(Irp->MdlAddress != NULL, "IRP %u has no MDL\n", IoStack->MajorFunction);

    Irp->IoStatus.Information = 0;
    Buffer = Irp->MdlAddress != NULL ? MmGetSystemAddressForMdlSafe(Irp->MdlAddress, NormalPagePriority) : NULL;

    if (IoStack->MajorFunction == IRP_MJ_READ)
    {
        Length = IoStack->Parameters.Read.Length;
        if (Buffer != NULL)
        {
            RtlFillMemory(Buffer, Length, 0xBA);
            Irp->IoStatus.Information = Length;
        }
        else
        {
            Status = STATUS_INSUFFICIENT_RESOURCES;
        }
    }
    else
    {
        PTEST_EVENT Event = RecordEvent(EventWrite);
        ULONG Page;

        Offset = IoStack->Parameters.Write.ByteOffset;
        Length = IoStack->Parameters.Write.Length;

        if (InterlockedExchange(&PinInWrite, 0))
        {
            PVOID PinBcb = NULL;
            PVOID PinBuffer = NULL;

            PinInWriteResult = FALSE;
            KmtStartSeh();
            PinInWriteResult = CcPinRead(TestFileObject, &IoStack->Parameters.Write.ByteOffset, sizeof(ULONG),
                                         PIN_WAIT, &PinBcb, &PinBuffer);
            KmtEndSeh(STATUS_SUCCESS);
            if (PinInWriteResult)
                CcUnpinData(PinBcb);
        }

        if (InterlockedDecrement(&FailWrites) >= 0)
            Status = STATUS_IO_DEVICE_ERROR;
        else
            InterlockedExchange(&FailWrites, 0);

        Event->Offset = Offset.QuadPart;
        Event->Length = Length;
        Event->Status = Status;
        for (Page = 0; Page < TEST_PAGES && Buffer != NULL; Page++)
        {
            LONGLONG Start = (LONGLONG)Page * PAGE_SIZE - Offset.QuadPart;

            if (Start >= 0 && Start < (LONGLONG)Length)
                Event->PageData[Page] = *(PULONG)(Buffer + Start);
        }

        if (NT_SUCCESS(Status))
            Irp->IoStatus.Information = Length;
    }

    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}
