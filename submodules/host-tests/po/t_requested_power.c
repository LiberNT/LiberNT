/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A device stack gets one requested power change at a time, and the next one when the driver is done with it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/po/podevice.c"
#include <hostrt.h>

#define STACKS   2
#define REQUESTS 8

typedef struct _TEST_REQUEST
{
    ULONG Number;
    ULONG Answered;
    UCHAR Minor;
    POWER_STATE State;
    PDEVICE_OBJECT Device;
    NTSTATUS Status;
    PIRP Irp;
    ULONG QueuedBefore;
} TEST_REQUEST;

POP_POWER_ACTION PopAction;

static DRIVER_OBJECT Driver;
static DEVICE_OBJECT Lower[STACKS], Upper[STACKS];
static TEST_REQUEST Requests[REQUESTS];
static PWORK_QUEUE_ITEM Items[REQUESTS];
static PIRP Held[REQUESTS], Seen[REQUESTS];
static ULONG RequestCount, ItemCount, ItemsRun, SeenCount, HeldCount;
static BOOLEAN Hold, InDriver, InCallback;
static LONG References;

BOOLEAN NTAPI PsWin32CalloutsEstablished(VOID) { return FALSE; }

VOID NTAPI
ExQueueWorkItem(PWORK_QUEUE_ITEM Item, WORK_QUEUE_TYPE Type)
{
    HOST_CHECK(Type == CriticalWorkQueue && ItemCount < REQUESTS);
    HOST_CHECK(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    Items[ItemCount++] = Item;
}

PDEVICE_OBJECT NTAPI
IoGetAttachedDeviceReference(PDEVICE_OBJECT Device)
{
    References++;
    return Device->AttachedDevice ? Device->AttachedDevice : Device;
}

LONG_PTR FASTCALL ObfReferenceObject(PVOID Object) { (void)Object; return ++References; }
LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object) { (void)Object; return --References; }

static NTSTATUS NTAPI
Dispatch(PDEVICE_OBJECT Device, PIRP Irp)
{
    HOST_CHECK(!InDriver && !InCallback);
    HOST_CHECK(KeGetCurrentIrql() == PASSIVE_LEVEL && Device->AttachedDevice == NULL && SeenCount < REQUESTS);
    Seen[SeenCount++] = Irp;
    if (Hold || IoGetCurrentIrpStackLocation(Irp)->MinorFunction == IRP_MN_WAIT_WAKE)
    {
        IoMarkIrpPending(Irp);
        Held[HeldCount++] = Irp;
        return STATUS_PENDING;
    }
    InDriver = TRUE;
    Irp->IoStatus.Status = STATUS_SUCCESS;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    InDriver = FALSE;
    return STATUS_SUCCESS;
}

static VOID NTAPI
Answer(PDEVICE_OBJECT Device, UCHAR Minor, POWER_STATE State, PVOID Context, PIO_STATUS_BLOCK Status)
{
    TEST_REQUEST *Request = Context;
    ULONG Before = SeenCount;

    InCallback = TRUE;
    Request->Answered++;
    Request->Status = Status->Status;
    Request->QueuedBefore = ItemCount;
    HOST_CHECK(Device == Request->Device && Minor == Request->Minor && State.DeviceState == Request->State.DeviceState);
    HOST_CHECK(SeenCount == Before);
    InCallback = FALSE;
}

static void
Reset(BOOLEAN HoldRequests)
{
    ULONG i;

    HOST_CHECK_MSG(References == 0, "%d references are left", (int)References);
    HOST_CHECK(IsListEmpty(&PopPowerTurns));
    memset(Requests, 0, sizeof(Requests));
    RequestCount = ItemCount = ItemsRun = SeenCount = HeldCount = 0;
    Hold = HoldRequests;
    Driver.MajorFunction[IRP_MJ_POWER] = Dispatch;
    for (i = 0; i < STACKS; i++)
    {
        Lower[i].AttachedDevice = &Upper[i];
        Lower[i].DriverObject = Upper[i].DriverObject = &Driver;
        Lower[i].StackSize = 1;
        Upper[i].StackSize = 2;
    }
}

static TEST_REQUEST *
Ask(ULONG Stack, UCHAR Minor, ULONG State)
{
    TEST_REQUEST *Request = &Requests[RequestCount];

    Request->Number = RequestCount++;
    Request->Minor = Minor;
    Request->State.DeviceState = (DEVICE_POWER_STATE)State;
    Request->Device = &Lower[Stack];
    HOST_CHECK(PoRequestPowerIrp(&Lower[Stack], Minor, Request->State, Answer, Request, &Request->Irp) == STATUS_PENDING);
    return Request;
}

/* The worker threads of the system: whatever is queued runs, in any case not inside of the caller */
static void
RunWork(void)
{
    while (ItemsRun < ItemCount)
    {
        PWORK_QUEUE_ITEM Item = Items[ItemsRun++];
        Item->WorkerRoutine(Item->Parameter);
    }
}

static void
Complete(ULONG Index, KIRQL Irql, NTSTATUS Status)
{
    PIRP Irp = Held[Index];
    KIRQL Old;

    KeRaiseIrql(Irql, &Old);
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    KeLowerIrql(Old);
}

/* The driver answers later: until then nothing else reaches it */
static void
TestHeld(KIRQL Irql, NTSTATUS Status)
{
    TEST_REQUEST *First, *Second, *Third;

    Reset(TRUE);
    First = Ask(0, IRP_MN_SET_POWER, PowerDeviceD3);
    Second = Ask(0, IRP_MN_SET_POWER, PowerDeviceD0);
    Third = Ask(0, IRP_MN_QUERY_POWER, PowerDeviceD3);
    RunWork();
    HOST_CHECK_MSG(SeenCount == 1, "the driver has %u requests at once", (unsigned)SeenCount);
    HOST_CHECK(Seen[0] == First->Irp && First->Answered == 0);

    Complete(0, Irql, Status);
    HOST_CHECK(First->Answered == 1 && First->Status == Status && Second->Answered == 0);
    HOST_CHECK_MSG(SeenCount == 1, "the next request came inside of the completion");
    HOST_CHECK_MSG(First->QueuedBefore == 1, "the next request is let go before the callback of the first");
    HOST_CHECK(ItemCount == 2);
    RunWork();
    HOST_CHECK_MSG(SeenCount == 2, "the driver has got %u requests, not 2", (unsigned)SeenCount);
    HOST_CHECK(Seen[1] == Second->Irp && Third->Answered == 0);

    Complete(1, Irql, STATUS_SUCCESS);
    RunWork();
    HOST_CHECK(SeenCount == 3 && Seen[2] == Third->Irp && Second->Answered == 1);
    Complete(2, Irql, STATUS_SUCCESS);
    RunWork();
    HOST_CHECK(Third->Answered == 1 && SeenCount == 3 && ItemCount == 3);
}

/* The driver answers at once */
static void
TestAtOnce(void)
{
    TEST_REQUEST *First, *Second;

    Reset(FALSE);
    First = Ask(0, IRP_MN_SET_POWER, PowerDeviceD3);
    Second = Ask(0, IRP_MN_SET_POWER, PowerDeviceD0);
    HOST_CHECK(SeenCount == 0 && ItemCount == 1);
    RunWork();
    HOST_CHECK(SeenCount == 2 && Seen[0] == First->Irp && Seen[1] == Second->Irp);
    HOST_CHECK(First->Answered == 1 && Second->Answered == 1 && Second->Status == STATUS_SUCCESS);
}

static void
TestTwoStacks(void)
{
    TEST_REQUEST *First, *Other, *Second;

    Reset(TRUE);
    First = Ask(0, IRP_MN_SET_POWER, PowerDeviceD0);
    Other = Ask(1, IRP_MN_SET_POWER, PowerDeviceD0);
    Second = Ask(1, IRP_MN_SET_POWER, PowerDeviceD3);
    RunWork();
    HOST_CHECK_MSG(SeenCount == 2, "%u requests for two devices", (unsigned)SeenCount);
    HOST_CHECK(Seen[0] == First->Irp && Seen[1] == Other->Irp);
    Complete(1, PASSIVE_LEVEL, STATUS_SUCCESS);
    RunWork();
    HOST_CHECK(SeenCount == 3 && Seen[2] == Second->Irp && First->Answered == 0);
    Complete(2, PASSIVE_LEVEL, STATUS_SUCCESS);
    Complete(0, PASSIVE_LEVEL, STATUS_SUCCESS);
    RunWork();
    HOST_CHECK(First->Answered == 1 && Other->Answered == 1 && Second->Answered == 1);
}

/* A device waits for its wake signal as long as it sleeps, and it has to change its power in the meantime */
static void
TestWaitWake(void)
{
    TEST_REQUEST *Wake, *Sleep, *Work;

    Reset(TRUE);
    Wake = Ask(0, IRP_MN_WAIT_WAKE, PowerSystemSleeping3);
    Sleep = Ask(0, IRP_MN_SET_POWER, PowerDeviceD2);
    Work = Ask(0, IRP_MN_SET_POWER, PowerDeviceD0);
    RunWork();
    HOST_CHECK_MSG(SeenCount == 2, "%u requests beside the one that waits for the wake signal", (unsigned)SeenCount - 1);
    HOST_CHECK(Seen[0] == Wake->Irp && Seen[1] == Sleep->Irp && Wake->Answered == 0);
    Complete(1, PASSIVE_LEVEL, STATUS_SUCCESS);
    Complete(0, DISPATCH_LEVEL, STATUS_SUCCESS);
    RunWork();
    HOST_CHECK(SeenCount == 3 && Seen[2] == Work->Irp && Wake->Answered == 1 && Sleep->Answered == 1);
    Complete(2, PASSIVE_LEVEL, STATUS_SUCCESS);
    RunWork();
    HOST_CHECK(Work->Answered == 1);
}

int
main(void)
{
    PopInitializeDevicePower();
    TestHeld(PASSIVE_LEVEL, STATUS_SUCCESS);
    TestHeld(DISPATCH_LEVEL, STATUS_SUCCESS);
    TestHeld(DISPATCH_LEVEL, STATUS_UNSUCCESSFUL);
    TestAtOnce();
    TestTwoStacks();
    TestWaitWake();
    Reset(FALSE);
    return HOST_CHECK_DONE();
}
