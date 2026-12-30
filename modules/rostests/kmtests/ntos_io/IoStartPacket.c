/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the order and the nesting of StartIo calls made from a device's own queue
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

#define PACKETS 4

typedef struct _START_STATE
{
    PIRP Irps[PACKETS];
    PIRP Started[PACKETS * 2];
    BOOLEAN KeptCancel[PACKETS * 2];
    ULONG Count;
    ULONG Depth;
    ULONG MaxDepth;
    BOOLEAN AskInside;
    BOOLEAN WrongCurrent;
} START_STATE, *PSTART_STATE;

static
VOID
NTAPI
TestCancel(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);
}

static
VOID
NTAPI
TestStartIo(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PSTART_STATE State = DeviceObject->DeviceExtension;
    ULONG Index = State->Count++;

    if (Index >= RTL_NUMBER_OF(State->Started))
        return;
    State->Started[Index] = Irp;
    State->KeptCancel[Index] = Irp->CancelRoutine == TestCancel;
    if (DeviceObject->CurrentIrp != Irp)
        State->WrongCurrent = TRUE;
    if (++State->Depth > State->MaxDepth)
        State->MaxDepth = State->Depth;
    if (Index == 0 && State->AskInside)
    {
        IoStartPacket(DeviceObject, State->Irps[1], NULL, TestCancel);
        IoStartPacket(DeviceObject, State->Irps[2], NULL, TestCancel);
        IoStartPacket(DeviceObject, State->Irps[3], NULL, TestCancel);
    }
    if (State->AskInside)
        IoStartNextPacket(DeviceObject, TRUE);
    State->Depth--;
}

static
VOID
Reset(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ BOOLEAN AskInside)
{
    PSTART_STATE State = DeviceObject->DeviceExtension;
    ULONG Index;

    KeInitializeDeviceQueue(&DeviceObject->DeviceQueue);
    for (Index = 0; Index < PACKETS; Index++)
        IoSetCancelRoutine(State->Irps[Index], NULL);
    RtlZeroMemory(State->Started, sizeof(State->Started));
    State->Count = State->Depth = State->MaxDepth = 0;
    State->AskInside = AskInside;
    State->WrongCurrent = FALSE;
}

static
VOID
CheckStarted(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG Expected)
{
    PSTART_STATE State = DeviceObject->DeviceExtension;
    ULONG Index;

    ok_eq_ulong(State->Count, Expected);
    for (Index = 0; Index < Expected; Index++)
        ok(State->Started[Index] == State->Irps[Index], "Packet %lu was not started in its turn\n", Index);
    ok(!State->WrongCurrent, "CurrentIrp was not the packet being started\n");
}

/* StartIo asks for the next packet itself; deferred, only the call IoStartPacket made is entered again, once */
static
VOID
TestInside(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ ULONG Depth)
{
    PSTART_STATE State = DeviceObject->DeviceExtension;
    KIRQL Irql;

    Reset(DeviceObject, TRUE);
    KeRaiseIrql(DISPATCH_LEVEL, &Irql);
    IoStartPacket(DeviceObject, State->Irps[0], NULL, TestCancel);
    KeLowerIrql(Irql);
    CheckStarted(DeviceObject, PACKETS);
    ok_eq_ulong(State->MaxDepth, Depth);
    ok(!DeviceObject->DeviceQueue.Busy, "The queue is still busy\n");
    ok(DeviceObject->CurrentIrp == NULL, "CurrentIrp is %p\n", DeviceObject->CurrentIrp);
}

/* The next packet is asked for after StartIo has returned, as a DPC does */
static
VOID
TestLater(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ BOOLEAN Cancelable,
    _In_ BOOLEAN FirstKeeps,
    _In_ BOOLEAN NextKeep)
{
    PSTART_STATE State = DeviceObject->DeviceExtension;
    ULONG Index;
    KIRQL Irql;

    Reset(DeviceObject, FALSE);
    KeRaiseIrql(DISPATCH_LEVEL, &Irql);
    for (Index = 0; Index < PACKETS; Index++)
        IoStartPacket(DeviceObject, State->Irps[Index], NULL, TestCancel);
    CheckStarted(DeviceObject, 1);
    for (Index = 1; Index < PACKETS; Index++)
    {
        IoStartNextPacket(DeviceObject, Cancelable);
        CheckStarted(DeviceObject, Index + 1);
        ok(DeviceObject->DeviceQueue.Busy, "The queue is idle with packet %lu started\n", Index);
    }
    IoStartNextPacket(DeviceObject, Cancelable);
    KeLowerIrql(Irql);
    CheckStarted(DeviceObject, PACKETS);
    ok(!DeviceObject->DeviceQueue.Busy, "The queue is still busy\n");
    ok(State->KeptCancel[0] == FirstKeeps, "Packet 0 has %s cancel routine in StartIo\n", FirstKeeps ? "no" : "a");
    for (Index = 1; Index < PACKETS; Index++)
        ok(State->KeptCancel[Index] == NextKeep, "Packet %lu has %s cancel routine in StartIo\n", Index,
           NextKeep ? "no" : "a");
}

static
BOOLEAN
AllocatePackets(
    _Inout_ PSTART_STATE State)
{
    ULONG Index;

    for (Index = 0; Index < PACKETS; Index++)
    {
        State->Irps[Index] = IoAllocateIrp(1, FALSE);
        ok(State->Irps[Index] != NULL, "No memory for a packet\n");
        if (!State->Irps[Index])
            return FALSE;
    }
    return TRUE;
}

START_TEST(IoStartPacket)
{
    PDRIVER_STARTIO OldStartIo = KmtDriverObject->DriverStartIo;
    PDEVICE_OBJECT DeviceObject = NULL;
    PSTART_STATE State;
    NTSTATUS Status;
    ULONG Index;

    Status = IoCreateDevice(KmtDriverObject, sizeof(START_STATE), NULL, FILE_DEVICE_UNKNOWN, 0, FALSE, &DeviceObject);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    KmtDriverObject->DriverStartIo = TestStartIo;
    State = DeviceObject->DeviceExtension;
    if (AllocatePackets(State))
    {
        TestInside(DeviceObject, PACKETS);
        TestLater(DeviceObject, TRUE, TRUE, TRUE);
        TestLater(DeviceObject, FALSE, TRUE, TRUE);

        /* The attribute lasts: every round of packets is deferred, not the first one only */
        IoSetStartIoAttributes(DeviceObject, TRUE, FALSE);
        TestLater(DeviceObject, TRUE, TRUE, TRUE);
        TestInside(DeviceObject, 2);
        TestInside(DeviceObject, 2);
        TestLater(DeviceObject, TRUE, TRUE, TRUE);
        IoSetStartIoAttributes(DeviceObject, TRUE, TRUE);
        TestLater(DeviceObject, TRUE, FALSE, FALSE);
        TestLater(DeviceObject, FALSE, FALSE, TRUE);
        IoSetStartIoAttributes(DeviceObject, FALSE, TRUE);
        TestLater(DeviceObject, TRUE, FALSE, FALSE);
        TestLater(DeviceObject, FALSE, FALSE, TRUE);
    }

    for (Index = 0; Index < PACKETS; Index++)
    {
        if (State->Irps[Index])
            IoFreeIrp(State->Irps[Index]);
    }
    KmtDriverObject->DriverStartIo = OldStartIo;
    IoDeleteDevice(DeviceObject);
}
