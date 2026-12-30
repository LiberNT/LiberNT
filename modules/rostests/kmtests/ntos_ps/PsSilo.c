/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Test silo context slots, silo monitors, host silo queries and thread accessors
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

static LONG CleanupCalls;
static LONG CreateCalls;
static PVOID LastCleanupContext;

static
VOID
NTAPI
TestSiloCleanup(
    _In_ PVOID Context)
{
    InterlockedIncrement(&CleanupCalls);
    LastCleanupContext = Context;
}

static
NTSTATUS
NTAPI
TestSiloCreate(
    _In_ PESILO Silo)
{
    InterlockedIncrement(&CreateCalls);
    ok(Silo == PsGetHostSilo(), "the create callback got silo %p\n", Silo);
    return STATUS_SUCCESS;
}

static
VOID
NTAPI
TestSiloTerminate(
    _In_ PESILO Silo)
{
    UNREFERENCED_PARAMETER(Silo);
}

static
VOID
TestContexts(VOID)
{
    PESILO Host = PsGetHostSilo();
    ULONG Slot = MAXULONG, Slot2 = MAXULONG;
    PVOID Context = NULL, Context2 = NULL, Out = NULL;
    NTSTATUS Status;

    Status = PsAllocSiloContextSlot(0, &Slot);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;
    ok_eq_hex(PsAllocSiloContextSlot(1, &Slot2), STATUS_SUCCESS);
    if (Slot2 != MAXULONG)
        ok_eq_hex(PsFreeSiloContextSlot(Slot2), STATUS_SUCCESS);

    CleanupCalls = 0;
    Status = PsCreateSiloContext(Host, 64, NonPagedPoolNx, TestSiloCleanup, &Context);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Context != NULL && ((ULONG_PTR)Context & (MEMORY_ALLOCATION_ALIGNMENT - 1)) == 0, "context %p\n", Context);
    if (!Context) goto free_slot;
    ok(RtlCompareMemoryUlong(Context, 64, 0) == 64, "the new context is not zeroed\n");
    ok_eq_hex(PsCreateSiloContext(Host, 0, NonPagedPoolNx, NULL, &Context2), STATUS_SUCCESS);
    ok(Context2 != NULL, "an empty context was not created\n");
    if (Context2)
        PsDereferenceSiloContext(Context2);
    Context2 = NULL;

    Status = PsGetSiloContext(Host, Slot, &Out);
    ok_eq_hex(Status, STATUS_NOT_FOUND);
    ok(Out == NULL, "an empty slot returned %p\n", Out);

    ok_eq_hex(PsInsertSiloContext(Host, Slot, Context), STATUS_SUCCESS);
    ok_eq_hex(PsInsertSiloContext(Host, Slot, Context), STATUS_NOT_SUPPORTED);
    Status = PsGetSiloContext(Host, Slot, &Out);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(Out == Context, "PsGetSiloContext returned %p instead of %p\n", Out, Context);
    if (Out) PsDereferenceSiloContext(Out);

    PsDereferenceSiloContext(Context);
    ok_eq_long(CleanupCalls, 0L);

    Status = PsCreateSiloContext(Host, 16, PagedPool, TestSiloCleanup, &Context2);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        Out = NULL;
        Status = PsReplaceSiloContext(Host, Slot, Context2, &Out);
        ok_eq_hex(Status, STATUS_SUCCESS);
        ok(Out == Context, "the replaced context is %p\n", Out);
        if (Out)
        {
            PsDereferenceSiloContext(Out);
            ok_eq_long(CleanupCalls, 1L);
            ok(LastCleanupContext == Context, "the cleanup got %p\n", LastCleanupContext);
        }
        PsDereferenceSiloContext(Context2);
        ok_eq_long(CleanupCalls, 1L);
    }

free_slot:
    ok_eq_hex(PsFreeSiloContextSlot(Slot), STATUS_SUCCESS);
    ok_eq_long(CleanupCalls, 1L);
    ok_eq_hex(PsFreeSiloContextSlot(Slot), STATUS_INVALID_PARAMETER);
    if (Context2 == NULL)
        return;
    Out = NULL;
    ok_eq_hex(PsGetSiloContext(Host, Slot, &Out), STATUS_SUCCESS);
    ok(Out == Context2, "a freed slot returned %p instead of %p\n", Out, Context2);
    if (Out)
        PsDereferenceSiloContext(Out);

    if (NT_SUCCESS(PsAllocSiloContextSlot(0, &Slot2)))
    {
        if (Slot2 == Slot)
        {
            Out = NULL;
            ok_eq_hex(PsRemoveSiloContext(Host, Slot2, &Out), STATUS_SUCCESS);
            ok(Out == Context2, "the reused slot held %p\n", Out);
            if (Out)
                PsDereferenceSiloContext(Out);
            ok_eq_long(CleanupCalls, 2L);
        }
        else
        {
            skip(FALSE, "the freed slot %lu was not reused (%lu)\n", Slot, Slot2);
        }
        PsFreeSiloContextSlot(Slot2);
    }
}

static
VOID
TestRemove(VOID)
{
    PESILO Host = PsGetHostSilo();
    ULONG Slot;
    PVOID Context = NULL, Out = NULL;

    NTSTATUS Status;

    if (!NT_SUCCESS(PsAllocSiloContextSlot(0, &Slot))) return;
    CleanupCalls = 0;
    if (NT_SUCCESS(PsCreateSiloContext(Host, 8, NonPagedPoolNx, TestSiloCleanup, &Context)))
    {
        ok_eq_hex(PsRemoveSiloContext(Host, Slot, &Out), STATUS_NOT_FOUND);
        ok_eq_hex(PsInsertPermanentSiloContext(Host, Slot, Context), STATUS_SUCCESS);
        Out = NULL;
        ok_eq_hex(PsGetPermanentSiloContext(Host, Slot, &Out), STATUS_SUCCESS);
        ok(Out == Context, "the permanent insert returned %p\n", Out);
        Out = (PVOID)1;
        Status = PsRemoveSiloContext(Host, Slot, &Out);
        ok(!NT_SUCCESS(Status), "a permanent context was removed: %lx\n", Status);
        trace("removing a permanent context: %lx, %p\n", Status, Out);
        ok_eq_hex(PsInsertPermanentSiloContext(Host, Slot, Context), STATUS_NOT_SUPPORTED);
        PsDereferenceSiloContext(Context);
    }
    ok_eq_long(CleanupCalls, 0L);
}

static
VOID
TestMonitor(VOID)
{
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"\\Driver\\kmtest");
    SILO_MONITOR_REGISTRATION Registration;
    PSILO_MONITOR Monitor = NULL;
    NTSTATUS Status;
    ULONG Slot;

    RtlZeroMemory(&Registration, sizeof(Registration));
    Registration.Version = SILO_MONITOR_REGISTRATION_VERSION;
    Registration.MonitorHost = TRUE;
    Registration.DriverObjectName = &Name;
    Registration.CreateCallback = TestSiloCreate;
    Registration.TerminateCallback = TestSiloTerminate;

    Status = PsRegisterSiloMonitor(&Registration, &Monitor);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status)) return;
    Slot = PsGetSiloMonitorContextSlot(Monitor);
    ok(Slot < 0x10000, "monitor slot %lu\n", Slot);
    CreateCalls = 0;
    Status = PsStartSiloMonitor(Monitor);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok(CreateCalls >= 1, "the host silo create callback was not called\n");
    PsUnregisterSiloMonitor(Monitor);

    Registration.Version = 2;
    Monitor = NULL;
    Status = PsRegisterSiloMonitor(&Registration, &Monitor);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        PsUnregisterSiloMonitor(Monitor);
}

static
VOID
TestQueries(VOID)
{
    PESILO Silo = (PESILO)1;
    PETHREAD Thread = PsGetCurrentThread();
    ULONG64 Stamp = 0, Cycles;
    LARGE_INTEGER Now;

    ok(PsGetCurrentSilo() == PsGetHostSilo(), "the current silo is %p\n", PsGetCurrentSilo());
    ok(PsIsHostSilo(PsGetCurrentSilo()), "the current silo is not the host\n");
    ok(PsGetThreadServerSilo(Thread) == PsGetHostSilo(), "the thread's server silo is not the host\n");
    ok(PsGetEffectiveServerSilo(PsGetHostSilo()) == PsGetHostSilo(), "the effective server silo is not the host\n");
    ok(PsGetSiloContainerId(PsGetHostSilo()) == NULL, "the host silo has a container ID\n");
    ok_eq_hex(PsGetJobServerSilo(NULL, &Silo), STATUS_INVALID_PARAMETER);
    ok_eq_hex(PsAcquireSiloHardReference(PsGetHostSilo()), STATUS_SUCCESS);
    PsReleaseSiloHardReference(PsGetHostSilo());

    KeQuerySystemTimePrecise(&Now);
    ok(PsGetThreadCreateTime(Thread) > 0 && PsGetThreadCreateTime(Thread) <= Now.QuadPart,
       "thread create time %I64d, now %I64d\n", PsGetThreadCreateTime(Thread), Now.QuadPart);
    ok_eq_hex(PsGetThreadExitStatus(Thread), STATUS_PENDING);
    Cycles = PsQueryTotalCycleTimeProcess(PsGetCurrentProcess(), &Stamp);
    ok(Stamp != 0, "no cycle time stamp\n");
    trace("process cycles %I64u, stamp %I64u\n", Cycles, Stamp);
}

static
VOID
NTAPI
TestThreadNotify(
    _In_ HANDLE ProcessId,
    _In_ HANDLE ThreadId,
    _In_ BOOLEAN Create)
{
    UNREFERENCED_PARAMETER(ProcessId);
    UNREFERENCED_PARAMETER(ThreadId);
    UNREFERENCED_PARAMETER(Create);
}

static
VOID
NTAPI
TestImageNotify(
    _In_opt_ PUNICODE_STRING FullImageName,
    _In_ HANDLE ProcessId,
    _In_ PIMAGE_INFO ImageInfo)
{
    UNREFERENCED_PARAMETER(FullImageName);
    UNREFERENCED_PARAMETER(ProcessId);
    UNREFERENCED_PARAMETER(ImageInfo);
}

static
VOID
TestNotifyEx(VOID)
{
    NTSTATUS Status;

    Status = PsSetCreateThreadNotifyRoutineEx(PsCreateThreadNotifyNonSystem, (PVOID)TestThreadNotify);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        ok_eq_hex(PsRemoveCreateThreadNotifyRoutine(TestThreadNotify), STATUS_SUCCESS);
    ok_eq_hex(PsSetCreateThreadNotifyRoutineEx((PSCREATETHREADNOTIFYTYPE)7, (PVOID)TestThreadNotify), STATUS_INVALID_PARAMETER);

    Status = PsSetLoadImageNotifyRoutineEx(TestImageNotify, PS_IMAGE_NOTIFY_CONFLICTING_ARCHITECTURE);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
        ok_eq_hex(PsRemoveLoadImageNotifyRoutine(TestImageNotify), STATUS_SUCCESS);
    ok_eq_hex(PsSetLoadImageNotifyRoutineEx(TestImageNotify, 0x80), STATUS_INVALID_PARAMETER_2);
}

START_TEST(PsSilo)
{
    TestContexts();
    TestRemove();
    TestMonitor();
    TestQueries();
    TestNotifyEx();
}
