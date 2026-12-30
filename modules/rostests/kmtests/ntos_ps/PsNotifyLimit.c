/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     How many process, thread and image notify routines drivers can register
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

/* More than any system accepts, so that every registration loop ends with a refusal */
#define ROUTINES 72
#define SYSTEM_LIMIT 64
/* The routines of the system itself and of its drivers leave at least this many */
#define FREE_AT_LEAST 40

static PETHREAD TestThread;
static LONG ThreadCalls[ROUTINES];

#define FOR_ALL(X) \
    X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(8) X(9) X(10) X(11) \
    X(12) X(13) X(14) X(15) X(16) X(17) X(18) X(19) X(20) X(21) X(22) X(23) \
    X(24) X(25) X(26) X(27) X(28) X(29) X(30) X(31) X(32) X(33) X(34) X(35) \
    X(36) X(37) X(38) X(39) X(40) X(41) X(42) X(43) X(44) X(45) X(46) X(47) \
    X(48) X(49) X(50) X(51) X(52) X(53) X(54) X(55) X(56) X(57) X(58) X(59) \
    X(60) X(61) X(62) X(63) X(64) X(65) X(66) X(67) X(68) X(69) X(70) X(71)

/* Each routine uses its own number, so that no two of them can be merged into one */
static LONG ProcessCalls[ROUTINES], ImageCalls[ROUTINES];

#define DEFINE_ROUTINES(n) \
static VOID NTAPI ProcessRoutine##n(HANDLE ParentId, HANDLE ProcessId, BOOLEAN Create) \
{ \
    InterlockedIncrement(&ProcessCalls[n]); \
} \
static VOID NTAPI ThreadRoutine##n(HANDLE ProcessId, HANDLE ThreadId, BOOLEAN Create) \
{ \
    if (Create && PsGetCurrentThread() == TestThread) InterlockedIncrement(&ThreadCalls[n]); \
} \
static VOID NTAPI ImageRoutine##n(PUNICODE_STRING FullImageName, HANDLE ProcessId, PIMAGE_INFO ImageInfo) \
{ \
    InterlockedIncrement(&ImageCalls[n]); \
}
FOR_ALL(DEFINE_ROUTINES)

#define PROCESS_ROUTINE(n) ProcessRoutine##n,
#define THREAD_ROUTINE(n) ThreadRoutine##n,
#define IMAGE_ROUTINE(n) ImageRoutine##n,
static const PCREATE_PROCESS_NOTIFY_ROUTINE ProcessRoutines[] = { FOR_ALL(PROCESS_ROUTINE) };
static const PCREATE_THREAD_NOTIFY_ROUTINE ThreadRoutines[] = { FOR_ALL(THREAD_ROUTINE) };
static const PLOAD_IMAGE_NOTIFY_ROUTINE ImageRoutines[] = { FOR_ALL(IMAGE_ROUTINE) };
C_ASSERT(RTL_NUMBER_OF(ProcessRoutines) == ROUTINES);
C_ASSERT(RTL_NUMBER_OF(ThreadRoutines) == ROUTINES);
C_ASSERT(RTL_NUMBER_OF(ImageRoutines) == ROUTINES);

static NTSTATUS AddProcess(ULONG i) { return PsSetCreateProcessNotifyRoutine(ProcessRoutines[i], FALSE); }
static NTSTATUS RemoveProcess(ULONG i) { return PsSetCreateProcessNotifyRoutine(ProcessRoutines[i], TRUE); }
static NTSTATUS AddThread(ULONG i) { return PsSetCreateThreadNotifyRoutine(ThreadRoutines[i]); }
static NTSTATUS RemoveThread(ULONG i) { return PsRemoveCreateThreadNotifyRoutine(ThreadRoutines[i]); }
static NTSTATUS AddImage(ULONG i) { return PsSetLoadImageNotifyRoutine(ImageRoutines[i]); }
static NTSTATUS RemoveImage(ULONG i) { return PsRemoveLoadImageNotifyRoutine(ImageRoutines[i]); }

static const struct
{
    PCSTR Name;
    NTSTATUS (*Add)(ULONG);
    NTSTATUS (*Remove)(ULONG);
    NTSTATUS Full;
} Kinds[] =
{
    { "process", AddProcess, RemoveProcess, STATUS_INVALID_PARAMETER },
    { "thread", AddThread, RemoveThread, STATUS_INSUFFICIENT_RESOURCES },
    { "image", AddImage, RemoveImage, STATUS_INSUFFICIENT_RESOURCES },
};

static
ULONG
FillKind(
    _In_ ULONG Kind)
{
    NTSTATUS Status = STATUS_SUCCESS;
    ULONG Count;

    for (Count = 0; Count < ROUTINES; Count++)
    {
        Status = Kinds[Kind].Add(Count);
        if (!NT_SUCCESS(Status)) break;
    }
    trace("%s: %lu routines registered, then 0x%08lx\n", Kinds[Kind].Name, Count, Status);
    ok(Count >= FREE_AT_LEAST, "%s: only %lu routines were accepted\n", Kinds[Kind].Name, Count);
    ok(Count <= SYSTEM_LIMIT, "%s: %lu routines were accepted\n", Kinds[Kind].Name, Count);
    ok_eq_hex(Status, Kinds[Kind].Full);
    return Count;
}

static
VOID
EmptyKind(
    _In_ ULONG Kind,
    _In_ ULONG Count)
{
    NTSTATUS Status;
    ULONG i;

    /* A freed place in the middle is used again */
    if (Count != 0)
    {
        Status = Kinds[Kind].Remove(Count / 2);
        ok_eq_hex(Status, STATUS_SUCCESS);
        Status = Kinds[Kind].Add(Count / 2);
        ok_eq_hex(Status, STATUS_SUCCESS);
        Status = Kinds[Kind].Add(Count);
        ok_eq_hex(Status, Kinds[Kind].Full);
    }
    for (i = 0; i < Count; i++)
    {
        Status = Kinds[Kind].Remove(i);
        ok(Status == STATUS_SUCCESS, "%s %lu: removal returned 0x%08lx\n", Kinds[Kind].Name, i, Status);
        Status = Kinds[Kind].Remove(i);
        ok(Status == STATUS_PROCEDURE_NOT_FOUND, "%s %lu: second removal returned 0x%08lx\n", Kinds[Kind].Name, i, Status);
    }
}

static
VOID
NTAPI
EmptyThread(
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
}

START_TEST(PsNotifyLimit)
{
    PKTHREAD Thread;
    ULONG Kind, Count, i;

    TestThread = PsGetCurrentThread();
    for (Kind = 0; Kind < RTL_NUMBER_OF(Kinds); Kind++)
    {
        Count = FillKind(Kind);
        if (Kinds[Kind].Add == AddThread)
        {
            Thread = KmtStartThread(EmptyThread, NULL);
            KmtFinishThread(Thread, NULL);
            for (i = 0; i < ROUTINES; i++)
                ok(ThreadCalls[i] == (i < Count), "thread routine %lu was called %ld times\n", i, ThreadCalls[i]);
        }
        EmptyKind(Kind, Count);
    }
}
