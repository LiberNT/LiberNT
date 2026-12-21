/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The host runtime refuses an IRP completed a second time, but completes one a completion routine held
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <hostrt.h>
#include <sys/wait.h>
#include <unistd.h>

#define END_OF_STACK(Irp) ((PIO_STACK_LOCATION)((Irp) + 1) + (Irp)->StackCount)

static DRIVER_OBJECT Driver;
static DEVICE_OBJECT Device;
static ULONG Held;

/* The lower driver completes what it is given; its sender's completion routine holds the packet */
static NTSTATUS NTAPI Dispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);

    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static NTSTATUS NTAPI Hold(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);
    UNREFERENCED_PARAMETER(Context);

    Held++;
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static int CompleteTwice(PIRP Irp)
{
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IofCompleteRequest(Irp, IO_NO_INCREMENT);
    IofCompleteRequest(Irp, IO_NO_INCREMENT);
    return 3;
}

static int SendAfterCompletion(PIRP Irp)
{
    IofCallDriver(&Device, Irp);
    return 3;
}

/* What a driver must not do with a finished packet, done in a child: did the runtime stop the child? */
static int IsRefused(int (*Action)(PIRP), PIRP Irp)
{
    pid_t Pid = fork();
    int Status = 0;

    if (!Pid)
        _exit(Action(Irp));
    HOST_CHECK(Pid > 0 && waitpid(Pid, &Status, 0) == Pid);
    return WIFSIGNALED(Status) && WTERMSIG(Status) == SIGABRT;
}

/* Held by the routine, completed by its owner: the packet ends where a held one waits, and is not reusable */
static VOID CheckHeldAndCompleted(PIRP Irp)
{
    IoSetCompletionRoutine(Irp, Hold, NULL, TRUE, TRUE, TRUE);
    HOST_CHECK(IofCallDriver(&Device, Irp) == STATUS_MORE_PROCESSING_REQUIRED);
    HOST_CHECK(Irp->CurrentLocation == Irp->StackCount + 1);
    HOST_CHECK(IoGetCurrentIrpStackLocation(Irp) == END_OF_STACK(Irp));
    IofCompleteRequest(Irp, IO_NO_INCREMENT);
    HOST_CHECK(Irp->CurrentLocation == Irp->StackCount + 1);
    HOST_CHECK(IoGetCurrentIrpStackLocation(Irp) == END_OF_STACK(Irp));
    HOST_CHECK_MSG(IsRefused(SendAfterCompletion, Irp), "a finished IRP of %d locations was sent to a driver",
                   Irp->StackCount);
    HOST_CHECK_MSG(IsRefused(CompleteTwice, Irp), "a finished IRP of %d locations was completed again", Irp->StackCount);
}

int main(VOID)
{
    PIRP Irp = IoAllocateIrp(1, FALSE);
    ULONG Completed = HostCompletedIrps;

    Driver.MajorFunction[IRP_MJ_CREATE] = Dispatch;
    Device.DriverObject = &Driver;

    /* A completion routine holds the packet, and its owner completes it from where it stopped */
    CheckHeldAndCompleted(Irp);
    HOST_CHECK(Held == 1);
    HOST_CHECK(HostCompletedIrps == Completed + 1);
    HOST_CHECK_MSG(IsRefused(CompleteTwice, IoAllocateIrp(1, FALSE)), "a second completion was accepted");
    HOST_CHECK(HostCompletedIrps == Completed + 1);

    /* A packet initialized again goes through a driver and is completed like a new one */
    IoReuseIrp(Irp, STATUS_SUCCESS);
    HOST_CHECK(Irp->CurrentLocation == Irp->StackCount + 1);
    HOST_CHECK(IofCallDriver(&Device, Irp) == STATUS_MORE_PROCESSING_REQUIRED);
    HOST_CHECK(HostCompletedIrps == Completed + 2);
    HOST_CHECK(Held == 1);
    IoFreeIrp(Irp);

    /* The largest packet the runtime can position: its finished position has to stay the representable one */
    Irp = IoAllocateIrp(126, FALSE);
    HOST_CHECK(Irp->CurrentLocation == Irp->StackCount + 1);
    CheckHeldAndCompleted(Irp);
    HOST_CHECK(Held == 2);
    HOST_CHECK(HostCompletedIrps == Completed + 3);
    IoReuseIrp(Irp, STATUS_SUCCESS);
    HOST_CHECK(Irp->CurrentLocation == Irp->StackCount + 1);
    HOST_CHECK(IofCallDriver(&Device, Irp) == STATUS_MORE_PROCESSING_REQUIRED);
    HOST_CHECK(HostCompletedIrps == Completed + 4);
    HOST_CHECK(Held == 2);
    HOST_CHECK(Irp->CurrentLocation == Irp->StackCount + 1);
    IoFreeIrp(Irp);

    return HOST_CHECK_DONE();
}
