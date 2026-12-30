/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Forwarded I/O completed at DISPATCH_LEVEL is finished in an I/O work item that holds the MUP device
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/filesystems/mup/mup.c"
#include <hostrt.h>

struct _IO_WORKITEM
{
    PDEVICE_OBJECT Device;
};

static DEVICE_OBJECT MupDevice;
static LONG MupReferences;
static int Completions, ReferencedDuringCompletion = -1;
static PIRP CompletedIrp;
static PWORK_QUEUE_ITEM ExQueued;
static PIO_WORKITEM IoQueued;
static PIO_WORKITEM_ROUTINE IoRoutine;
static PVOID IoContext;

VOID NTAPI IoFreeIrp(PIRP Irp)
{
    Completions++;
    CompletedIrp = Irp;
    ReferencedDuringCompletion = MupReferences;
}

VOID NTAPI IoFreeWorkItem(PIO_WORKITEM IoWorkItem)
{
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
}

VOID NTAPI ExQueueWorkItem(PWORK_QUEUE_ITEM WorkItem, WORK_QUEUE_TYPE QueueType)
{
    ExQueued = WorkItem;
}

/* An I/O work item holds its device object until its routine has run */
VOID NTAPI IoQueueWorkItem(PIO_WORKITEM IoWorkItem, PIO_WORKITEM_ROUTINE WorkerRoutine, WORK_QUEUE_TYPE QueueType,
                           PVOID Context)
{
    if (IoWorkItem->Device == &MupDevice)
        MupReferences++;
    IoQueued = IoWorkItem;
    IoRoutine = WorkerRoutine;
    IoContext = Context;
}

static VOID RunWorker(VOID)
{
    if (ExQueued)
        ExQueued->WorkerRoutine(ExQueued->Parameter);
    if (IoQueued)
    {
        IoRoutine(IoQueued->Device, IoContext);
        if (IoQueued->Device == &MupDevice)
            MupReferences--;
    }
}

int main(void)
{
    static DEVICE_OBJECT Lower;
    static IRP Irp;
    static MUP_CCB Ccb;
    static MUP_MIC Mic;
    static struct _IO_WORKITEM WorkItem = { &MupDevice };
    static FORWARDED_IO_CONTEXT Context;

    Ccb.NodeReferences = 2;
    Mic.NodeReferences = 2;
    Context.Ccb = &Ccb;
    Context.MasterIoContext = &Mic;
    Context.WorkItem = &WorkItem;
    HostIrql = DISPATCH_LEVEL;
    HOST_CHECK(ForwardedIoCompletionRoutine(&Lower, &Irp, &Context) == STATUS_MORE_PROCESSING_REQUIRED);
    HOST_CHECK_MSG(Completions == 0, "forwarded I/O was finished at DISPATCH_LEVEL");
    HostIrql = PASSIVE_LEVEL;
    RunWorker();
    HOST_CHECK_MSG(Completions == 1 && CompletedIrp == &Irp, "the work item did not finish the forwarded I/O");
    HOST_CHECK_MSG(ReferencedDuringCompletion == 1 && MupReferences == 0,
                   "the forwarded I/O was finished without the MUP device held");
    return HOST_CHECK_DONE();
}
