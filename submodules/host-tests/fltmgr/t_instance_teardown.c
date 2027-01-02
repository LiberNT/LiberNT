/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Instances that are created while their volume or filter goes away
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filters/fltmgr/object.c"
#include "drivers/filters/fltmgr/instance.c"
#include "drivers/filters/fltmgr/filter.c"
#include "drivers/filters/fltmgr/volume.c"
#include <hostrt.h>
#include <pthread.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

FLTP_GLOBALS FltGlobals;

static UNICODE_STRING Altitude = RTL_CONSTANT_STRING(L"100000");
static DRIVER_OBJECT Driver;
static PFLT_FILTER Filter;
static PFLT_VOLUME Volume;
static VOID (*WhenAllocated)(VOID);
static VOID (*WhenSetUp)(VOID);
static NTSTATUS SetupStatus;
static ULONG Setups, TeardownStarts, TeardownCompletes, Instances, Drains;

PVOID ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    VOID (*Hook)(VOID) = WhenAllocated;

    if (Tag == FLT_TAG_INSTANCE)
    {
        Instances++;
        WhenAllocated = NULL;
        if (Hook)
            Hook();
    }
    return calloc(1, NumberOfBytes);
}

VOID ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    if (Tag == FLT_TAG_INSTANCE)
        Instances--;
    memset(P, 0xDD, Tag == FLT_TAG_INSTANCE ? sizeof(FLT_INSTANCE) : 1);
}

static VOID AcquireLock(PEX_PUSH_LOCK PushLock)
{
    HOST_CHECK_MSG(PushLock->Value == 0, "a lock was taken while it was held");
    PushLock->Value = 1;
}

static VOID ReleaseLock(PEX_PUSH_LOCK PushLock)
{
    HOST_CHECK_MSG(PushLock->Value == 1, "a lock was released while it was free");
    PushLock->Value = 0;
}

VOID ExfAcquirePushLockExclusive(PEX_PUSH_LOCK PushLock) { AcquireLock(PushLock); }
VOID ExfAcquirePushLockShared(PEX_PUSH_LOCK PushLock) { AcquireLock(PushLock); }
VOID ExfReleasePushLockExclusive(PEX_PUSH_LOCK PushLock) { ReleaseLock(PushLock); }
VOID ExfReleasePushLockShared(PEX_PUSH_LOCK PushLock) { ReleaseLock(PushLock); }

VOID FltpDrainInstance(PFLT_INSTANCE Instance) { Drains++; }
VOID FltpDeleteInstanceEnlistments(PFLT_INSTANCE Instance) { }
VOID FltpDeleteInstanceContexts(PFLT_INSTANCE Instance) { }
VOID FltpDeleteVolumeContexts(PFLT_VOLUME Object, PFLT_FILTER Owner) { }
VOID FltpDeleteFilterContexts(PFLT_FILTER Object) { }
VOID FltpCloseFilterPorts(PFLT_FILTER Object) { }

static NTSTATUS FLTAPI InstanceSetup(PCFLT_RELATED_OBJECTS Objects, FLT_INSTANCE_SETUP_FLAGS Flags, DEVICE_TYPE Device, FLT_FILESYSTEM_TYPE FileSystem)
{
    HOST_CHECK(Objects->Filter == Filter && Objects->Volume == Volume);
    HOST_CHECK(TeardownStarts == 0);
    Setups++;
    if (WhenSetUp)
        WhenSetUp();
    return SetupStatus;
}

static VOID FLTAPI TeardownStart(PCFLT_RELATED_OBJECTS Objects, FLT_INSTANCE_TEARDOWN_FLAGS Reason)
{
    TeardownStarts++;
}

static VOID FLTAPI TeardownComplete(PCFLT_RELATED_OBJECTS Objects, FLT_INSTANCE_TEARDOWN_FLAGS Reason)
{
    TeardownCompletes++;
}

/* The caller of an attach keeps both objects */
static VOID Start(VOID)
{
    ExInitializeResourceLite(&FltGlobals.Lock);
    InitializeListHead(&FltGlobals.FilterList);
    InitializeListHead(&FltGlobals.VolumeList);

    Filter = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Filter), FLT_TAG_FILTER);
    FltpInitializeObject(&Filter->Base, FLT_SIGNATURE_FILTER);
    InitializeListHead(&Filter->InstanceList);
    InsertTailList(&FltGlobals.FilterList, &Filter->Base.PrimaryLink);
    Filter->Flags = FLTP_FILTER_STARTED;
    Filter->DriverObject = &Driver;
    Filter->InstanceSetup = InstanceSetup;
    Filter->InstanceTeardownStart = TeardownStart;
    Filter->InstanceTeardownComplete = TeardownComplete;
    FltpReferencePointer(&Filter->Base);

    Volume = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Volume), FLT_TAG_VOLUME);
    FltpInitializeObject(&Volume->Base, FLT_SIGNATURE_VOLUME);
    InitializeListHead(&Volume->InstanceList);
    InsertTailList(&FltGlobals.VolumeList, &Volume->Base.PrimaryLink);
    FltpReferencePointer(&Volume->Base);
}

static VOID TeardownVolume(VOID)
{
    FltpTeardownVolume(Volume);
}

static VOID UnregisterFilter(VOID)
{
    FltUnregisterFilter(Filter);
}

static VOID CheckNoInstance(LONG FilterReferences, LONG VolumeReferences)
{
    HOST_CHECK_MSG(Instances == 0, "%d instances are left", (int)Instances);
    HOST_CHECK_MSG(IsListEmpty(&Volume->InstanceList), "the volume still has an instance");
    HOST_CHECK_MSG(IsListEmpty(&Filter->InstanceList), "the filter still has an instance");
    HOST_CHECK_MSG(Volume->InstanceCount == 0, "the volume counts %u instances", (unsigned)Volume->InstanceCount);
    HOST_CHECK_MSG(Filter->Base.PointerCount == FilterReferences, "%d filter references", (int)Filter->Base.PointerCount);
    HOST_CHECK_MSG(Volume->Base.PointerCount == VolumeReferences, "%d volume references", (int)Volume->Base.PointerCount);
    HOST_CHECK(TeardownStarts == TeardownCompletes && !KeAreApcsDisabled());
}

static VOID TestAttach(VOID)
{
    PFLT_INSTANCE Instance;

    Start();
    HOST_CHECK(FltAttachVolumeAtAltitude(Filter, Volume, &Altitude, NULL, &Instance) == STATUS_SUCCESS);
    HOST_CHECK(Volume->InstanceCount == 1 && Instances == 1 && Setups == 1 && Instance->Flags == 0);
    ExReleaseRundownProtection(&Instance->Base.RundownRef);
    TeardownVolume();
    HOST_CHECK(TeardownStarts == 1 && Drains == 1);
    CheckNoInstance(2, 1);
    HOST_CHECK(FltAttachVolumeAtAltitude(Filter, Volume, &Altitude, NULL, NULL) == STATUS_FLT_DELETING_OBJECT);
    UnregisterFilter();
    CheckNoInstance(1, 1);
}

static VOID TestSetupRefuses(VOID)
{
    Start();
    SetupStatus = STATUS_FLT_DO_NOT_ATTACH;
    HOST_CHECK(FltAttachVolumeAtAltitude(Filter, Volume, &Altitude, NULL, NULL) == STATUS_FLT_DO_NOT_ATTACH);
    HOST_CHECK(Setups == 1 && TeardownStarts == 0);
    CheckNoInstance(2, 2);
}

static VOID CheckLateAttach(VOID (*Teardown)(VOID), LONG FilterReferences, LONG VolumeReferences)
{
    NTSTATUS Status;

    Start();
    WhenAllocated = Teardown;
    Status = FltAttachVolumeAtAltitude(Filter, Volume, &Altitude, NULL, NULL);
    HOST_CHECK_MSG(Status == STATUS_FLT_DELETING_OBJECT, "status %#x", (unsigned)Status);
    HOST_CHECK_MSG(Setups == 0, "the filter was asked about an object that is gone");
    CheckNoInstance(FilterReferences, VolumeReferences);
}

static VOID TestVolumeGoesBeforeLink(VOID)
{
    CheckLateAttach(TeardownVolume, 2, 1);
}

static VOID TestFilterGoesBeforeLink(VOID)
{
    CheckLateAttach(UnregisterFilter, 1, 2);
}

static VOID CheckTeardownInSetup(VOID (*Teardown)(VOID), NTSTATUS Status, LONG FilterReferences, LONG VolumeReferences)
{
    PFLT_INSTANCE Instance = NULL;

    Start();
    WhenSetUp = Teardown;
    SetupStatus = Status;
    HOST_CHECK(!NT_SUCCESS(FltAttachVolumeAtAltitude(Filter, Volume, &Altitude, NULL, &Instance)));
    HOST_CHECK(Instance == NULL && Setups == 1 && TeardownStarts == 1);
    CheckNoInstance(FilterReferences, VolumeReferences);
}

static VOID TestVolumeGoesInSetup(VOID)
{
    CheckTeardownInSetup(TeardownVolume, STATUS_SUCCESS, 2, 1);
}

static VOID TestFilterGoesInSetup(VOID)
{
    CheckTeardownInSetup(UnregisterFilter, STATUS_SUCCESS, 1, 2);
}

static VOID TestVolumeGoesInRefusedSetup(VOID)
{
    CheckTeardownInSetup(TeardownVolume, STATUS_FLT_DO_NOT_ATTACH, 2, 1);
}

static VOID TestFilterGoesInRefusedSetup(VOID)
{
    CheckTeardownInSetup(UnregisterFilter, STATUS_FLT_DO_NOT_ATTACH, 1, 2);
}

/* The first request takes the setup of a new volume while the volume goes */
#define ROUNDS 200000

static volatile LONG Round, Taken;

static void *TakeSetup(void *Argument)
{
    LONG i;

    for (i = 1; i <= ROUNDS; i++)
    {
        while (Round != i)
            YieldProcessor();
        InterlockedAnd((PLONG)&Volume->Flags, ~FLTP_VOLUME_SETUP_PENDING);
        Taken = i;
    }
    return NULL;
}

static VOID TestSetupTakenOnce(VOID)
{
    ULONG Returned = 0, Lost = 0;
    pthread_t Thread;
    LONG i;

    Start();
    HOST_CHECK(pthread_create(&Thread, NULL, TakeSetup, NULL) == 0);
    for (i = 1; i <= ROUNDS; i++)
    {
        FltpInitializeObject(&Volume->Base, FLT_SIGNATURE_VOLUME);
        Volume->Base.PointerCount = 2;
        InitializeListHead(&FltGlobals.VolumeList);
        InsertTailList(&FltGlobals.VolumeList, &Volume->Base.PrimaryLink);
        Volume->Flags = FLTP_VOLUME_SETUP_PENDING;
        InterlockedExchange(&Round, i);
        FltpTeardownVolume(Volume);
        while (Taken != i)
            YieldProcessor();
        Returned += (Volume->Flags & FLTP_VOLUME_SETUP_PENDING) != 0;
        Lost += (Volume->Flags & FLTP_VOLUME_DISMOUNTED) == 0;
    }
    pthread_join(Thread, NULL);
    HOST_CHECK_MSG(Returned == 0, "the setup came back %u times", (unsigned)Returned);
    HOST_CHECK(Lost == 0);
}

/* Every case has a process of its own */
static VOID RunCase(PCSTR Name, VOID (*Case)(VOID))
{
    unsigned int Counts[2] = {0, 0};
    int Pipe[2], Status = 0;
    pid_t Child;

    fflush(NULL);
    if (pipe(Pipe) || (Child = fork()) < 0)
        HostFail("%s: no process", Name);
    if (!Child)
    {
        HostChecks = HostCheckFailures = 0;
        alarm(20);
        Case();
        Counts[0] = HostChecks;
        Counts[1] = HostCheckFailures;
        fflush(NULL);
        _exit(write(Pipe[1], Counts, sizeof(Counts)) == sizeof(Counts) ? 0 : 3);
    }
    close(Pipe[1]);
    waitpid(Child, &Status, 0);
    if (read(Pipe[0], Counts, sizeof(Counts)) != sizeof(Counts) || Status)
    {
        Counts[0]++;
        Counts[1]++;
        fprintf(stderr, "%s: ended early, status %#x\n", Name, Status);
    }
    close(Pipe[0]);
    HostChecks += Counts[0];
    HostCheckFailures += Counts[1];
    printf("%s: %u checks, %u failures\n", Name, Counts[0], Counts[1]);
}

#define RUN_CASE(Case) RunCase(#Case, Case)

int main(void)
{
    RUN_CASE(TestAttach);
    RUN_CASE(TestSetupRefuses);
    RUN_CASE(TestVolumeGoesBeforeLink);
    RUN_CASE(TestFilterGoesBeforeLink);
    RUN_CASE(TestVolumeGoesInSetup);
    RUN_CASE(TestFilterGoesInSetup);
    RUN_CASE(TestVolumeGoesInRefusedSetup);
    RUN_CASE(TestFilterGoesInRefusedSetup);
    RUN_CASE(TestSetupTakenOnce);
    return HOST_CHECK_DONE();
}
