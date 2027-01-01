/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The wake state of a departed device is torn down before the device is freed
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/bus/acpi/wake.c"
#include <hostrt.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(e) HOST_CHECK_MSG(e, "[%s] " #e, Scenario)

static const char *Scenario;
static UCHAR DepartedNode[64];
ACPI_HANDLE const AcpiDepartedHandle = DepartedNode;
static BOOLEAN ContextFreed, DeviceFreed;
static int PowerOffs, GpeDisables, Completions;
static PWORK_QUEUE_ITEM PendingWork;
static PIRP PendingCancel;
static struct acpi_device *WakeDevice;

VOID NTAPI ExQueueWorkItem(PWORK_QUEUE_ITEM Item, WORK_QUEUE_TYPE Queue)
{
    HOST_CHECK(Queue == DelayedWorkQueue && PendingWork == NULL);
    PendingWork = Item;
}

static void RunWork(void)
{
    PWORK_QUEUE_ITEM Item = PendingWork;

    PendingWork = NULL;
    CHECK(!ContextFreed);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Item->WorkerRoutine(Item->Parameter);
}

static void RunCancel(void)
{
    PIRP Irp = PendingCancel;

    PendingCancel = NULL;
    CHECK(!ContextFreed);
    AcpiWakeCancel(NULL, Irp);
}

/* The adversarial order: the queued worker first, then the cancel routine, until the waiter is released */
NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL);
    while (!((PKEVENT)Object)->Header.SignalState)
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

VOID NTAPI ExFreePoolWithTag(PVOID Pool, ULONG Tag)
{
    HOST_CHECK(Tag == ACPI_WAKE_TAG);
    RtlFillMemory(Pool, sizeof(ACPI_WAKE_CONTEXT), 0xA5);
    ContextFreed = TRUE;
}

VOID NTAPI IoReleaseCancelSpinLock(KIRQL Irql) { }
VOID FASTCALL IofCompleteRequest(PIRP Irp, CCHAR Boost) { Completions++; }

ACPI_STATUS AcpiSetGpeWakeMask(ACPI_HANDLE GpeDevice, UINT32 GpeNumber, UINT8 Action)
{
    HOST_CHECK(!DeviceFreed);
    if (Action == ACPI_GPE_DISABLE)
        GpeDisables++;
    return AE_OK;
}

int acpi_enable_wakeup_device_power(struct acpi_device *Device, int State) { HOST_CHECK(!DeviceFreed); return 0; }
int acpi_disable_wakeup_device_power(struct acpi_device *Device) { HOST_CHECK(!DeviceFreed); PowerOffs++; return 0; }

int acpi_bus_get_device(ACPI_HANDLE Handle, struct acpi_device **Device)
{
    if (Handle != WakeDevice->handle || Handle == AcpiDepartedHandle)
        return -1;
    *Device = WakeDevice;
    return 0;
}

static PACPI_WAKE_CONTEXT Attach(struct acpi_device *Device, ACPI_HANDLE Handle)
{
    PACPI_WAKE_CONTEXT Context = calloc(1, sizeof(*Context));

    RtlZeroMemory(Device, sizeof(*Device));
    Device->handle = Handle;
    Device->wakeup.context = Context;
    Context->Device = Device;
    ExInitializeWorkItem(&Context->WorkItem, AcpiWakeWorker, Context);
    KeInitializeEvent(&Context->Idle, NotificationEvent, FALSE);
    InsertTailList(&AcpiWakeList, &Context->Link);
    WakeDevice = Device;
    ContextFreed = DeviceFreed = FALSE;
    PowerOffs = GpeDisables = Completions = 0;
    PendingWork = NULL;
    PendingCancel = NULL;
    return Context;
}

/* IRP_MN_WAIT_WAKE pended and the worker armed the device */
static void Setup(struct acpi_device *Device, PIRP Irp, ACPI_HANDLE Handle)
{
    PACPI_WAKE_CONTEXT Context = Attach(Device, Handle);

    RtlZeroMemory(Irp, sizeof(*Irp));
    Context->Irp = Irp;
    Context->WakeState = PowerSystemSleeping3;
    Irp->Tail.Overlay.DriverContext[0] = Context;
    Irp->CancelRoutine = AcpiWakeCancel;
    Context->WorkQueued = TRUE;
    PendingWork = &Context->WorkItem;
    RunWork();
    HOST_CHECK(Context->Armed && !Context->WorkQueued);
}

/* acpi_bus_remove frees the device once AcpiWakeRemoveDevice returns; then whatever is still queued runs */
static void FreeDeviceAndDrain(void)
{
    DeviceFreed = TRUE;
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
    IRP Irp;

    AcpiWakeInitialize();

    Scenario = "removal of a departed device with a wait-wake IRP pending";
    Setup(&Device, &Irp, AcpiDepartedHandle);
    AcpiWakeRemoveDevice(&Device);
    CHECK(Completions == 1 && Irp.IoStatus.Status == STATUS_NO_SUCH_DEVICE);
    CHECK(Device.wakeup.context == NULL);
    CHECK(GpeDisables == 1);
    CHECK(PowerOffs == 0);
    CHECK(ContextFreed);
    FreeDeviceAndDrain();
    CHECK(IsListEmpty(&AcpiWakeList));

    Scenario = "removal of a present device with a wait-wake IRP pending";
    Setup(&Device, &Irp, &Device);
    AcpiWakeRemoveDevice(&Device);
    CHECK(Completions == 1 && Irp.IoStatus.Status == STATUS_NO_SUCH_DEVICE);
    CHECK(GpeDisables == 1 && PowerOffs == 1);
    CHECK(ContextFreed);
    FreeDeviceAndDrain();

    Scenario = "removal while the IRP's cancel routine is pending";
    Setup(&Device, &Irp, &Device);
    Irp.Cancel = TRUE;
    Irp.CancelRoutine = NULL;
    PendingCancel = &Irp;
    AcpiWakeRemoveDevice(&Device);
    FreeDeviceAndDrain();
    CHECK(Completions == 1 && Irp.IoStatus.Status == STATUS_CANCELLED);
    CHECK(ContextFreed);

    Scenario = "removal of a device that is not armed";
    Attach(&Device, &Device);
    AcpiWakeRemoveDevice(&Device);
    CHECK(ContextFreed && PendingWork == NULL && GpeDisables == 0);
    return HOST_CHECK_DONE();
}
