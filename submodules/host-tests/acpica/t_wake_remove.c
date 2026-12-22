/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The wake state of a departed device is torn down before the device is freed, and failed releases are retried
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <stdint.h>

static unsigned Checks, Failures;
static const char *Scenario;
#define CHECK(e, ...) do { Checks++; if (!(e)) { Failures++; printf("%s:%d: [%s] check failed: %s: ", __FILE__, __LINE__, Scenario, #e); printf(__VA_ARGS__); putchar('\n'); } } while (0)

#define VOID void
#define NTAPI
#define TRUE 1
#define FALSE 0
#define _In_
#define _Inout_
#define ASSERT(x) do { if (!(x)) { printf("[%s] ASSERT %s failed\n", Scenario, #x); exit(1); } } while (0)
#define DPRINT(...) do { } while (0)
#define DPRINT1(...) do { } while (0)
#define UNREFERENCED_PARAMETER(x) (void)(x)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_CANCELLED ((NTSTATUS)0xC0000120)
#define STATUS_NO_SUCH_DEVICE ((NTSTATUS)0xC000000E)
#define STATUS_PENDING ((NTSTATUS)0x103)
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
#define IO_NO_INCREMENT 0
#define Executive 0
#define KernelMode 0
#define NotificationEvent 0
#define DelayedWorkQueue 1
#define ACPI_GPE_ENABLE 0
#define ACPI_GPE_DISABLE 1
#define ACPI_WAKE_TAG 'kWcA'
typedef int32_t NTSTATUS;
typedef uint8_t BOOLEAN, KIRQL;
typedef uint32_t ULONG, UINT32;
typedef uint64_t UINT64;
typedef void *PVOID, *ACPI_HANDLE;
typedef enum { PowerSystemWorking = 1, PowerSystemSleeping3 = 4 } SYSTEM_POWER_STATE;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { int Held; } KSPIN_LOCK;
typedef struct { int Signaled; int Initialized; } KEVENT;
typedef void (*PWORKER_THREAD_ROUTINE)(PVOID);
typedef struct { PWORKER_THREAD_ROUTINE WorkerRoutine; PVOID Parameter; } WORK_QUEUE_ITEM;
typedef struct _DEVICE_OBJECT DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct _IRP IRP, *PIRP;
typedef void (*PDRIVER_CANCEL)(PDEVICE_OBJECT, PIRP);
struct _IRP
{
    BOOLEAN Cancel;
    KIRQL CancelIrql;
    PDRIVER_CANCEL CancelRoutine;
    struct { NTSTATUS Status; uintptr_t Information; } IoStatus;
    struct { struct { PVOID DriverContext[4]; } Overlay; } Tail;
    int Completions;
};

static void InitializeListHead(PLIST_ENTRY Head) { Head->Flink = Head->Blink = Head; }
static void InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry)
{
    Entry->Flink = Head;
    Entry->Blink = Head->Blink;
    Head->Blink->Flink = Entry;
    Head->Blink = Entry;
}
static void RemoveEntryList(PLIST_ENTRY Entry)
{
    Entry->Blink->Flink = Entry->Flink;
    Entry->Flink->Blink = Entry->Blink;
}

struct acpi_device
{
    ACPI_HANDLE handle;
    struct { PVOID context; ACPI_HANDLE gpe_device; UINT64 gpe_number; UINT64 sleep_state; struct { int valid; } flags; } wakeup;
    struct { char bus_id[8]; } pnp;
    int freed;
};

static char DepartedNode[64];
static ACPI_HANDLE const AcpiDepartedHandle = DepartedNode;
static KIRQL Irql;
static int ContextFreed, PowerOffs, GpeDisables;
static int ReleaseFailures, ArmFails, WakePowerOn;
static WORK_QUEUE_ITEM *PendingWork;
static PIRP PendingCancel;
static struct acpi_device *WakeDevice;

static KIRQL KeGetCurrentIrql(void) { return Irql; }
static void KeInitializeSpinLock(KSPIN_LOCK *Lock) { Lock->Held = 0; }
static void KeAcquireSpinLock(KSPIN_LOCK *Lock, KIRQL *OldIrql) { ASSERT(!Lock->Held); Lock->Held = 1; *OldIrql = Irql; Irql = DISPATCH_LEVEL; }
static void KeReleaseSpinLock(KSPIN_LOCK *Lock, KIRQL OldIrql) { ASSERT(Lock->Held); Lock->Held = 0; Irql = OldIrql; }
static void KeInitializeEvent(KEVENT *Event, int Type, BOOLEAN State) { Event->Signaled = State; Event->Initialized = 1; }
static void KeSetEvent(KEVENT *Event, int Increment, BOOLEAN Wait) { ASSERT(Event->Initialized); Event->Signaled = 1; }
static void ExQueueWorkItem(WORK_QUEUE_ITEM *Item, int Queue)
{
    ASSERT(Queue == DelayedWorkQueue);
    ASSERT(PendingWork == NULL);
    PendingWork = Item;
}
static void RunWork(void)
{
    WORK_QUEUE_ITEM *Item = PendingWork;

    PendingWork = NULL;
    CHECK(!ContextFreed, "the wake worker runs on a freed context");
    ASSERT(Irql == PASSIVE_LEVEL);
    Item->WorkerRoutine(Item->Parameter);
}
static void RunCancel(void);
/* The adversarial order: the queued worker first, then the cancel routine, until the waiter is released */
static NTSTATUS KeWaitForSingleObject(KEVENT *Event, int Reason, int Mode, BOOLEAN Alertable, void *Timeout)
{
    ASSERT(Event->Initialized);
    ASSERT(Irql == PASSIVE_LEVEL);
    while (!Event->Signaled)
    {
        if (PendingWork != NULL)
            RunWork();
        else if (PendingCancel != NULL)
            RunCancel();
        else
        {
            printf("[%s] the remover waits for an event nothing will set\n", Scenario);
            exit(1);
        }
    }
    return STATUS_SUCCESS;
}
static void ExFreePoolWithTag(void *P, ULONG Tag) { ASSERT(Tag == ACPI_WAKE_TAG); memset(P, 0xA5, 16); ContextFreed = 1; }
static PDRIVER_CANCEL IoSetCancelRoutine(PIRP Irp, PDRIVER_CANCEL Routine)
{
    PDRIVER_CANCEL Old = Irp->CancelRoutine;

    Irp->CancelRoutine = Routine;
    return Old;
}
static void IoReleaseCancelSpinLock(KIRQL Irql) { }
static void IoCompleteRequest(PIRP Irp, int Increment) { Irp->Completions++; }
static void AcpiSetGpeWakeMask(ACPI_HANDLE GpeDevice, UINT32 GpeNumber, int Action)
{
    ASSERT(!WakeDevice->freed);
    if (Action == ACPI_GPE_DISABLE)
        GpeDisables++;
}
/* As busmgr/power.c: a failure clears the valid flag, arming is then refused, and a later release can still succeed */
static int acpi_enable_wakeup_device_power(struct acpi_device *Device, int State)
{
    ASSERT(!Device->freed);
    if (!Device->wakeup.flags.valid)
        return -1;
    WakePowerOn = 1;
    if (!ArmFails)
        return 0;
    Device->wakeup.flags.valid = 0;
    return -1;
}
static int acpi_disable_wakeup_device_power(struct acpi_device *Device)
{
    ASSERT(!Device->freed);
    PowerOffs++;
    if (ReleaseFailures > 0)
    {
        ReleaseFailures--;
        Device->wakeup.flags.valid = 0;
        return -1;
    }
    WakePowerOn = 0;
    return 0;
}
static int acpi_bus_get_device(ACPI_HANDLE Handle, struct acpi_device **Device)
{
    if (Handle != WakeDevice->handle || Handle == AcpiDepartedHandle)
        return -1;
    *Device = WakeDevice;
    return 0;
}

#include "wake_remove_code.h"

static void RunCancel(void)
{
    PIRP Irp = PendingCancel;

    PendingCancel = NULL;
    CHECK(!ContextFreed, "the cancel routine runs on a freed context");
    Irql = PASSIVE_LEVEL;
    AcpiWakeCancel(NULL, Irp);
}

static ACPI_WAKE_CONTEXT *Setup(struct acpi_device *Device, PIRP Irp, ACPI_HANDLE Handle)
{
    ACPI_WAKE_CONTEXT *Context = calloc(1, sizeof(*Context));

    memset(Device, 0, sizeof(*Device));
    memset(Irp, 0, sizeof(*Irp));
    Device->handle = Handle;
    Device->wakeup.context = Context;
    Device->wakeup.flags.valid = 1;
    Context->Device = Device;
    Context->WorkItem.WorkerRoutine = AcpiWakeWorker;
    Context->WorkItem.Parameter = Context;
    KeInitializeEvent(&Context->Idle, NotificationEvent, FALSE);
    InsertTailList(&AcpiWakeList, &Context->Link);
    WakeDevice = Device;
    ContextFreed = PowerOffs = GpeDisables = ReleaseFailures = WakePowerOn = 0;
    PendingWork = NULL;
    PendingCancel = NULL;

    /* IRP_MN_WAIT_WAKE pended and the worker armed the device */
    Context->Irp = Irp;
    Context->WakeState = PowerSystemSleeping3;
    Irp->Tail.Overlay.DriverContext[0] = Context;
    Irp->CancelRoutine = AcpiWakeCancel;
    Context->WorkQueued = TRUE;
    PendingWork = &Context->WorkItem;
    RunWork();
    ASSERT(Context->Armed && !Context->WorkQueued);
    return Context;
}

static void CancelAndRunWorker(PIRP Irp)
{
    Irp->CancelRoutine = NULL;
    PendingCancel = Irp;
    RunCancel();
    ASSERT(PendingWork != NULL);
    RunWork();
}

/* acpi_bus_remove frees the device once AcpiWakeRemoveDevice returns; then whatever is still queued runs */
static void FreeDeviceAndDrain(struct acpi_device *Device)
{
    Device->freed = 1;
    while (PendingWork != NULL || PendingCancel != NULL)
    {
        if (PendingWork != NULL)
            RunWork();
        else
            RunCancel();
    }
}

int main(void)
{
    struct acpi_device Device;
    ACPI_WAKE_CONTEXT *Context;
    IRP Irp;

    KeInitializeSpinLock(&AcpiWakeLock);
    InitializeListHead(&AcpiWakeList);

    Scenario = "removal of a departed device with a wait-wake IRP pending";
    Context = Setup(&Device, &Irp, AcpiDepartedHandle);
    AcpiWakeRemoveDevice(&Device);
    CHECK(Irp.Completions == 1 && Irp.IoStatus.Status == STATUS_NO_SUCH_DEVICE, "IRP %s, status 0x%x",
          Irp.Completions ? "completed" : "left pending", Irp.IoStatus.Status);
    CHECK(Device.wakeup.context == NULL, "context still attached");
    CHECK(GpeDisables == 1, "wake GPE left enabled: %d", GpeDisables);
    CHECK(PowerOffs == 0, "_DSW/_PSW of the deleted node evaluated");
    CHECK(ContextFreed, "context not freed when the device goes");
    FreeDeviceAndDrain(&Device);
    CHECK(AcpiWakeList.Flink == &AcpiWakeList, "context left in the wake list");

    Scenario = "removal of a present device with a wait-wake IRP pending";
    Context = Setup(&Device, &Irp, &Device);
    AcpiWakeRemoveDevice(&Device);
    CHECK(Irp.Completions == 1 && Irp.IoStatus.Status == STATUS_NO_SUCH_DEVICE, "IRP not completed");
    CHECK(GpeDisables == 1 && PowerOffs == 1, "not disarmed before the device is freed: GPE %d, power %d", GpeDisables,
          PowerOffs);
    CHECK(ContextFreed, "context not freed when the device goes");
    FreeDeviceAndDrain(&Device);

    Scenario = "removal while the IRP's cancel routine is pending";
    Context = Setup(&Device, &Irp, &Device);
    Irp.Cancel = TRUE;
    Irp.CancelRoutine = NULL;
    PendingCancel = &Irp;
    AcpiWakeRemoveDevice(&Device);
    FreeDeviceAndDrain(&Device);
    CHECK(Irp.Completions == 1 && Irp.IoStatus.Status == STATUS_CANCELLED, "IRP %d completions, status 0x%x",
          Irp.Completions, Irp.IoStatus.Status);
    CHECK(ContextFreed, "context leaked");

    Scenario = "removal of a device that is not armed";
    Context = calloc(1, sizeof(*Context));
    memset(&Device, 0, sizeof(Device));
    Device.handle = &Device;
    Device.wakeup.context = Context;
    Context->Device = &Device;
    Context->WorkItem.WorkerRoutine = AcpiWakeWorker;
    Context->WorkItem.Parameter = Context;
    KeInitializeEvent(&Context->Idle, NotificationEvent, FALSE);
    InsertTailList(&AcpiWakeList, &Context->Link);
    WakeDevice = &Device;
    ContextFreed = PowerOffs = GpeDisables = 0;
    AcpiWakeRemoveDevice(&Device);
    CHECK(ContextFreed && PendingWork == NULL && GpeDisables == 0, "freed %d, work %p", ContextFreed, (void *)PendingWork);

    Scenario = "a wake power release that fails once";
    Context = Setup(&Device, &Irp, &Device);
    ReleaseFailures = 1;
    CancelAndRunWorker(&Irp);
    CHECK(!WakePowerOn && PowerOffs == 2, "wake power %d after %d releases", WakePowerOn, PowerOffs);
    AcpiWakeRemoveDevice(&Device);
    FreeDeviceAndDrain(&Device);

    Scenario = "a wake power release that fails until the system resumes";
    Context = Setup(&Device, &Irp, &Device);
    ReleaseFailures = 2;
    CancelAndRunWorker(&Irp);
    CHECK(WakePowerOn && PowerOffs == 2 && PendingWork == NULL, "power %d, %d releases, work %p", WakePowerOn, PowerOffs,
          (void *)PendingWork);
    AcpiWakeFinishSleep();
    CHECK(PendingWork != NULL, "the resume does not retry the release");
    if (PendingWork != NULL)
        RunWork();
    CHECK(!WakePowerOn, "wake power left on after the resume");
    AcpiWakeFinishSleep();
    CHECK(PendingWork == NULL, "a finished release is retried");
    AcpiWakeRemoveDevice(&Device);
    FreeDeviceAndDrain(&Device);

    Scenario = "a wake power release that fails until the device goes";
    Context = Setup(&Device, &Irp, &Device);
    ReleaseFailures = 2;
    CancelAndRunWorker(&Irp);
    AcpiWakeRemoveDevice(&Device);
    CHECK(!WakePowerOn && ContextFreed, "wake power %d, context freed %d", WakePowerOn, ContextFreed);
    FreeDeviceAndDrain(&Device);

    Scenario = "a failed arm that leaves wake power on";
    ArmFails = 1;
    Context = Setup(&Device, &Irp, &Device);
    ArmFails = 0;
    CHECK(!WakePowerOn && Irp.Completions == 0, "wake power %d, IRP completions %d", WakePowerOn, Irp.Completions);
    AcpiWakeRemoveDevice(&Device);
    FreeDeviceAndDrain(&Device);

    Scenario = "a resume with the device armed";
    Context = Setup(&Device, &Irp, &Device);
    AcpiWakeFinishSleep();
    CHECK(WakePowerOn && PowerOffs == 0 && PendingWork == NULL, "power %d, %d releases", WakePowerOn, PowerOffs);
    AcpiWakeRemoveDevice(&Device);
    FreeDeviceAndDrain(&Device);

    printf("%u checks, %u failures\n", Checks, Failures);
    return Failures != 0;
}
