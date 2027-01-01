/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A Bluetooth COM port that is closed and opened again ends the old connection before the new open
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/bluetooth/bthmini/comport.c"
#include <hostrt.h>
#include <hostwdf.h>

typedef struct
{
    WDF_REQUEST_TYPE Type;
    BOOLEAN CloseFirst;
} STEP;

static BTHMINI_DEVICE Dev;
static BTHMINI_COMPORT Port;
static BTHMINI_COMPORT_CONTEXT PortContext;
static BTHMINI_DLC Dlc;
static const STEP *Steps;
static ULONG StepCount, Step, Completed, Disconnects, DisconnectsAtOpen, BytesAtOpen, Sends;
static NTSTATUS Result;
static UCHAR Written[4];

VOID BthRfcommDisconnect(PBTHMINI_DEVICE Device, PBTHMINI_DLC Closed)
{
    HOST_CHECK(Device == &Dev && Closed == &Dlc);
    Disconnects++;
}

NTSTATUS BthRfcommSend(PBTHMINI_DEVICE Device, PBTHMINI_DLC To, const UCHAR *Data, ULONG Length)
{
    HOST_CHECK(To == &Dlc && Data == Written && Length == sizeof(Written) && Disconnects == 0);
    Sends++;
    return STATUS_SUCCESS;
}

static WDFDEVICE FileDevice(PWDF_DRIVER_GLOBALS Globals, WDFFILEOBJECT FileObject)
{
    return (WDFDEVICE)&Port;
}

static PVOID TypedContext(PWDF_DRIVER_GLOBALS Globals, WDFOBJECT Handle, PCWDF_OBJECT_CONTEXT_TYPE_INFO Info)
{
    return &PortContext;
}

/* The program closes its handle and opens the port again while the worker is between two requests */
static NTSTATUS Retrieve(PWDF_DRIVER_GLOBALS Globals, WDFQUEUE Queue, WDFREQUEST *Request)
{
    HOST_CHECK(Queue == Port.Queue);
    if (Step == StepCount)
        return STATUS_NO_MORE_ENTRIES;
    if (Steps[Step].CloseFirst)
        BthComEvtFileCleanup(NULL);
    *Request = (WDFREQUEST)&Steps[Step++];
    return STATUS_SUCCESS;
}

static VOID Parameters(PWDF_DRIVER_GLOBALS Globals, WDFREQUEST Request, PWDF_REQUEST_PARAMETERS Out)
{
    Out->Type = ((const STEP *)Request)->Type;
}

static NTSTATUS Input(PWDF_DRIVER_GLOBALS Globals, WDFREQUEST Request, size_t Minimum, PVOID *Buffer, size_t *Length)
{
    *Buffer = Written;
    *Length = sizeof(Written);
    return STATUS_SUCCESS;
}

static VOID CompleteInformation(PWDF_DRIVER_GLOBALS Globals, WDFREQUEST Request, NTSTATUS Status, ULONG_PTR Information)
{
    Completed++;
    Result = Status;
    if (((const STEP *)Request)->Type == WdfRequestTypeCreate)
    {
        DisconnectsAtOpen = Disconnects;
        BytesAtOpen = Port.RxCount;
    }
}

static VOID Run(const STEP *List, ULONG Count, BOOLEAN Connected)
{
    RtlZeroMemory(&Dev, sizeof(Dev));
    RtlZeroMemory(&Port, sizeof(Port));
    InitializeListHead(&Dev.ComPorts);
    KeInitializeEvent(&Dev.WorkEvent, SynchronizationEvent, FALSE);
    InsertTailList(&Dev.ComPorts, &Port.Link);
    PortContext.Port = &Port;
    Port.Dev = &Dev;
    Port.Incoming = TRUE;
    Port.Queue = (WDFQUEUE)&Port.Queue;
    if (Connected)
    {
        Port.Dlc = &Dlc;
        Port.Open = TRUE;
        Port.RxCount = 5;
    }
    Steps = List;
    StepCount = Count;
    Step = Completed = Disconnects = Sends = 0;
    DisconnectsAtOpen = BytesAtOpen = MAXULONG;
    BthComProcess(&Dev);
    HOST_CHECK(Step == StepCount && Completed == StepCount);
}

int main(void)
{
    static const STEP Open[] = { { WdfRequestTypeCreate, FALSE } };
    static const STEP Reopen[] = { { WdfRequestTypeCreate, TRUE } };
    static const STEP WriteReopen[] = { { WdfRequestTypeWrite, FALSE }, { WdfRequestTypeCreate, TRUE } };

    HostWdfSet(WdfFileObjectGetDevice, FileDevice);
    HostWdfSet(WdfObjectGetTypedContextWorker, TypedContext);
    HostWdfSet(WdfIoQueueRetrieveNextRequest, Retrieve);
    HostWdfSet(WdfRequestGetParameters, Parameters);
    HostWdfSet(WdfRequestRetrieveInputBuffer, Input);
    HostWdfSet(WdfRequestCompleteWithInformation, CompleteInformation);

    /* A peer that connected before the port was opened stays connected, and its data waits for the program */
    Run(Open, RTL_NUMBER_OF(Open), TRUE);
    HOST_CHECK(Result == STATUS_SUCCESS && Disconnects == 0 && Port.Open && BytesAtOpen == 5);

    /* Closing alone ends the connection */
    Run(NULL, 0, TRUE);
    BthComEvtFileCleanup(NULL);
    HOST_CHECK(KeReadStateEvent(&Dev.WorkEvent) != 0);
    BthComProcess(&Dev);
    HOST_CHECK(Disconnects == 1 && !Port.Open && Port.RxCount == 0);
    BthComProcess(&Dev);
    HOST_CHECK(Disconnects == 1);

    Run(Reopen, RTL_NUMBER_OF(Reopen), TRUE);
    HOST_CHECK(Result == STATUS_SUCCESS);
    HOST_CHECK_MSG(DisconnectsAtOpen == 1, "the new open got the connection of the old one");
    HOST_CHECK_MSG(BytesAtOpen == 0, "the new open got %u bytes of the old connection", BytesAtOpen);
    HOST_CHECK(!Port.Open);
    BthComProcess(&Dev);
    HOST_CHECK_MSG(Disconnects == 1, "the old connection was ended %u times", Disconnects);

    Run(WriteReopen, RTL_NUMBER_OF(WriteReopen), TRUE);
    HOST_CHECK(Result == STATUS_SUCCESS && Sends == 1);
    HOST_CHECK_MSG(DisconnectsAtOpen == 1 && BytesAtOpen == 0, "the open after a write got the connection of the old one");

    Run(Reopen, RTL_NUMBER_OF(Reopen), FALSE);
    HOST_CHECK(Result == STATUS_SUCCESS && Disconnects == 0 && !Port.Open);
    return HOST_CHECK_DONE();
}
