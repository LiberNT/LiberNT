/*
 * PROJECT:     LiberNT Kernel-Mode Tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Contract of the default clock and the default allocator of ks.sys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "KsTest.h"

START_TEST(KsDefaultClock)
{
    PKSDEFAULTCLOCK Clock = NULL;
    LONGLONG First, Second;

    ok_eq_hex(KsAllocateDefaultClock(&Clock), STATUS_SUCCESS);
    if (Clock == NULL)
        return;
    ok_eq_int(KsGetDefaultClockState(Clock), KSSTATE_STOP);
    ok_eq_longlong(KsGetDefaultClockTime(Clock), 0LL);

    /* The time stands still unless the clock runs */
    KsSetDefaultClockTime(Clock, 5000000);
    ok_eq_longlong(KsGetDefaultClockTime(Clock), 5000000LL);
    KsSetDefaultClockState(Clock, KSSTATE_ACQUIRE);
    ok_eq_int(KsGetDefaultClockState(Clock), KSSTATE_ACQUIRE);
    ok_eq_longlong(KsGetDefaultClockTime(Clock), 5000000LL);
    KsSetDefaultClockState(Clock, KSSTATE_PAUSE);
    ok_eq_longlong(KsGetDefaultClockTime(Clock), 5000000LL);
    KsSetDefaultClockState(Clock, KSSTATE_RUN);
    ok_eq_int(KsGetDefaultClockState(Clock), KSSTATE_RUN);
    First = KsGetDefaultClockTime(Clock);
    ok(First >= 5000000LL, "The clock went back to %I64d\n", First);
    KsSetDefaultClockState(Clock, KSSTATE_PAUSE);
    Second = KsGetDefaultClockTime(Clock);
    ok(Second >= First, "The clock went back to %I64d\n", Second);
    ok_eq_longlong(KsGetDefaultClockTime(Clock), Second);
    KsSetDefaultClockState(Clock, KSSTATE_STOP);
    ok_eq_longlong(KsGetDefaultClockTime(Clock), Second);
    KsFreeDefaultClock(Clock);
}

static PKSDEFAULTCLOCK SharedClock;

static
NTSTATUS
ClockHandler(
    _In_ PIRP Irp)
{
    return KsCreateDefaultClock(Irp, SharedClock);
}

static
NTSTATUS
ClockQuery(
    _In_ const KST_FILE *File,
    _In_ ULONG Id,
    _Out_ PVOID Data,
    _In_ ULONG Length,
    _Out_ PULONG Information)
{
    KSPROPERTY Property;

    Property.Set = KSPROPSETID_Clock;
    Property.Id = Id;
    Property.Flags = KSPROPERTY_TYPE_GET;
    return KstObjectCall(File, IOCTL_KS_PROPERTY, &Property, sizeof(Property), Data, Length, Information);
}

static
BOOLEAN
ClockBegin(
    _Out_ PKST_FILE File)
{
    KSCLOCK_CREATE Create = { 0 };

    RtlZeroMemory(File, sizeof(*File));
    if (!KstStartDevice())
        return FALSE;
    ok_eq_hex(KsAllocateDefaultClock(&SharedClock), STATUS_SUCCESS);
    KsSetDefaultClockTime(SharedClock, 7000000);
    ok_eq_hex(KstOpen(ClockHandler, KSSTRING_Clock, &Create, sizeof(Create), File), STATUS_SUCCESS);
    return !skip(File->Object != NULL && File->Object->FsContext != NULL, "No clock object\n");
}

static
VOID
ClockEnd(
    _Inout_ PKST_FILE File)
{
    KstClose(File);
    KsFreeDefaultClock(SharedClock);
    KstStopDevice();
}

START_TEST(KsClockObject)
{
    KST_FILE File;

    ClockBegin(&File);
    ClockEnd(&File);
}

START_TEST(KsClockTimes)
{
    KSCORRELATED_TIME Correlated;
    KSRESOLUTION Resolution;
    ULONG Information;
    LONGLONG Time;
    KST_FILE File;
    KSSTATE State;

    if (ClockBegin(&File))
    {
        ok_eq_hex(ClockQuery(&File, KSPROPERTY_CLOCK_TIME, &Time, sizeof(Time), &Information), STATUS_SUCCESS);
        ok_eq_ulong(Information, (ULONG)sizeof(Time));
        ok_eq_longlong(Time, 7000000LL);
        ok_eq_hex(ClockQuery(&File, KSPROPERTY_CLOCK_STATE, &State, sizeof(State), &Information), STATUS_SUCCESS);
        ok_eq_int(State, KSSTATE_STOP);
        ok_eq_hex(ClockQuery(&File, KSPROPERTY_CLOCK_CORRELATEDTIME, &Correlated, sizeof(Correlated), &Information), STATUS_SUCCESS);
        ok_eq_longlong(Correlated.Time, 7000000LL);
        ok(Correlated.SystemTime != 0, "No system time\n");
        RtlZeroMemory(&Resolution, sizeof(Resolution));
        ok_eq_hex(ClockQuery(&File, KSPROPERTY_CLOCK_RESOLUTION, &Resolution, sizeof(Resolution), &Information), STATUS_SUCCESS);
        ok(Resolution.Granularity != 0, "No granularity\n");
        ok(Resolution.Granularity < KeQueryTimeIncrement(), "Granularity %I64d\n", Resolution.Granularity);
        ok_eq_longlong(Resolution.Error, (LONGLONG)KeQueryTimeIncrement() - Resolution.Granularity);
        ok_eq_hex(ClockQuery(&File, 99, &State, sizeof(State), &Information), STATUS_NOT_FOUND);
    }
    ClockEnd(&File);
}

START_TEST(KsClockFunctions)
{
    KSCLOCK_FUNCTIONTABLE Functions;
    ULONG Information;
    KST_FILE File;

    if (ClockBegin(&File))
    {
        RtlZeroMemory(&Functions, sizeof(Functions));
        ok_eq_hex(ClockQuery(&File, KSPROPERTY_CLOCK_FUNCTIONTABLE, &Functions, sizeof(Functions), &Information), STATUS_SUCCESS);
        ok(Functions.GetTime != NULL && Functions.GetPhysicalTime != NULL && Functions.GetCorrelatedTime != NULL &&
           Functions.GetCorrelatedPhysicalTime != NULL, "A function is missing\n");
        if (Functions.GetTime != NULL)
            ok_eq_longlong(Functions.GetTime(File.Object), 7000000LL);
    }
    ClockEnd(&File);
}

static
NTSTATUS
AllocatorHandler(
    _In_ PIRP Irp)
{
    return KsCreateDefaultAllocator(Irp);
}

static
NTSTATUS
AllocatorCreate(
    _Out_ PKST_FILE File,
    _In_ ULONG Options,
    _In_ ULONG PoolType,
    _In_ ULONG Frames,
    _In_ ULONG FrameSize,
    _In_ ULONG Alignment)
{
    KSALLOCATOR_FRAMING Framing;

    RtlZeroMemory(&Framing, sizeof(Framing));
    Framing.OptionsFlags = Options;
    Framing.PoolType = (POOL_TYPE)PoolType;
    Framing.Frames = Frames;
    Framing.FrameSize = FrameSize;
    Framing.FileAlignment = Alignment;
    return KstOpen(AllocatorHandler, KSSTRING_Allocator, &Framing, sizeof(Framing), File);
}

static
NTSTATUS
AllocatorMethod(
    _In_ const KST_FILE *File,
    _In_ ULONG Id,
    _Inout_ PVOID *Frame,
    _Out_ PULONG Information)
{
    KSMETHOD Method;

    Method.Set = KSMETHODSETID_StreamAllocator;
    Method.Id = Id;
    Method.Flags = KSMETHOD_TYPE_SEND;
    return KstObjectCall(File, IOCTL_KS_METHOD, &Method, sizeof(Method), Frame, sizeof(*Frame), Information);
}

static
VOID
TestDefaultAllocator(VOID)
{
    KSSTREAMALLOCATOR_FUNCTIONTABLE Functions;
    KSSTREAMALLOCATOR_STATUS Report;
    PVOID First = NULL, Second = NULL;
    ULONG Information;
    KSPROPERTY Property;
    KST_FILE File;
    NTSTATUS Status;

    Status = AllocatorCreate(&File, KSALLOCATOR_OPTIONF_SYSTEM_MEMORY, PagedPool, 2, 100, 5);
    ok_eq_hex(Status, STATUS_SUCCESS);
    KstClose(&File);
    Status = AllocatorCreate(&File, 0, PagedPool, 2, 100, FILE_QUAD_ALIGNMENT);
    ok_eq_hex(Status, STATUS_SUCCESS);
    KstClose(&File);

    Status = AllocatorCreate(&File, KSALLOCATOR_OPTIONF_SYSTEM_MEMORY, PagedPool, 2, 100, FILE_QUAD_ALIGNMENT);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (NT_SUCCESS(Status))
    {
        ok_eq_hex(AllocatorMethod(&File, KSMETHOD_STREAMALLOCATOR_ALLOC, &First, &Information), STATUS_SUCCESS);
        ok_eq_ulong(Information, (ULONG) sizeof(PVOID));
        ok(First != NULL, "No frame\n");

        Property.Set = KSPROPSETID_StreamAllocator;
        Property.Id = KSPROPERTY_STREAMALLOCATOR_STATUS;
        Property.Flags = KSPROPERTY_TYPE_GET;
        RtlZeroMemory(&Report, sizeof(Report));
        ok_eq_hex(KstObjectCall(&File, IOCTL_KS_PROPERTY, &Property, sizeof(Property), &Report, sizeof(Report), &Information), STATUS_SUCCESS);
        ok_eq_ulong(Information, (ULONG) sizeof(Report));
        ok_eq_ulong(Report.Framing.Frames, 2UL);
        ok_eq_ulong(Report.Framing.FrameSize, 100UL);
        ok_eq_ulong(Report.AllocatedFrames, 1UL);

        Property.Id = KSPROPERTY_STREAMALLOCATOR_FUNCTIONTABLE;
        RtlZeroMemory(&Functions, sizeof(Functions));
        ok_eq_hex(KstObjectCall(&File, IOCTL_KS_PROPERTY, &Property, sizeof(Property), &Functions, sizeof(Functions), &Information), STATUS_SUCCESS);
        ok(Functions.AllocateFrame != NULL && Functions.FreeFrame != NULL, "A function is missing\n");
        if (Functions.AllocateFrame != NULL && Functions.FreeFrame != NULL)
        {
            ok_eq_hex(Functions.AllocateFrame(File.Object, &Second), STATUS_SUCCESS);
            ok(Second != NULL && Second != First, "The same frame\n");
            Functions.FreeFrame(File.Object, Second);
        }
        ok_eq_hex(AllocatorMethod(&File, KSMETHOD_STREAMALLOCATOR_FREE, &First, &Information), STATUS_SUCCESS);
    }
    KstClose(&File);
}

START_TEST(KsDefaultAllocator)
{
    if (!KstStartDevice())
        return;
    TestDefaultAllocator();
    KstStopDevice();
}
