/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Closing the pipes of a USB bulk endpoint that has static streams open
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbport/usbport.h"
#include "usbport_endpoint.h"
#include "drivers/usb/usbport/streams.c"
#include "drivers/usb/usbport/ttclear.c"
#include <hostrt.h>
#include <pseh/pseh2.h>
#undef ExAllocatePoolWithTag
#undef ExFreePoolWithTag

#define STREAMS 4

static DEVICE_OBJECT Fdo;
static USBPORT_DEVICE_EXTENSION Extension;
static USBPORT_MINIPORT_INTERFACE Miniport;
static USBPORT_DEVICE_HANDLE Device;
static PUSBPORT_PIPE_HANDLE Base;
static PUSBPORT_ENDPOINT Endpoint;
static USBD_STREAM_INFORMATION Streams[STREAMS];
static ULONG Signals, RemovedState, Waits;
static LIST_ENTRY Pending;

PVOID NTAPI USBPORT_AllocPoolWithTagDbg(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag, PCSTR File, ULONG Line)
{
    return ExAllocatePoolWithTag(PoolType, NumberOfBytes, Tag);
}

VOID NTAPI USBPORT_FreePoolWithTagDbg(PVOID P, ULONG Tag, PCSTR File, ULONG Line)
{
    ExFreePoolWithTag(P, Tag);
}

VOID NTAPI USBPORT_DetachDumpEndpoint(PUSBPORT_DUMP_CONTEXT Context, PUSBPORT_ENDPOINT DumpEndpoint) { }
VOID NTAPI USBPORT_SignalWorkerThread(PDEVICE_OBJECT FdoDevice) { Signals++; }

NTSTATUS NTAPI USBPORT_USBDStatusToNtStatus(PURB Urb, USBD_STATUS USBDStatus)
{
    return USBD_SUCCESS(USBDStatus) ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
}

static VOID NTAPI SetState(PVOID MiniportExtension, PVOID MiniportEndpoint, ULONG State)
{
    HOST_CHECK(MiniportEndpoint == Endpoint + 1);
    RemovedState = State;
}

static MPSTATUS NTAPI Reopen(PVOID MiniportExtension, PUSBPORT_ENDPOINT_PROPERTIES Properties, PVOID MiniportEndpoint)
{
    return MP_STATUS_SUCCESS;
}

static ULONG NTAPI GetFrame(PVOID MiniportExtension) { return 1; }
static VOID NTAPI InterruptNextFrame(PVOID MiniportExtension) { }

static ULONG CountPipes(VOID)
{
    PLIST_ENTRY Entry;
    ULONG Count = 0;

    for (Entry = Device.PipeHandleList.Flink; Entry != &Device.PipeHandleList; Entry = Entry->Flink)
        Count++;
    return Count;
}

static ULONG CountStreams(VOID)
{
    PLIST_ENTRY Entry;
    ULONG Count = 0;

    for (Entry = Base->StreamList.Flink; Entry != &Base->StreamList; Entry = Entry->Flink)
        Count++;
    return Count;
}

NTSTATUS NTAPI USBPORT_Wait(PVOID MiniPortExtension, ULONG Milliseconds)
{
    Waits++;
    HOST_CHECK_MSG(CountPipes() == 0, "%u pipes could still be used while the pipe waited for its transfers", CountPipes());
    HOST_CHECK(!RemovedState);
    RemoveEntryList(&Pending);
    return STATUS_SUCCESS;
}

static NTSTATUS Open(LONG Failing)
{
    URB Urb = { 0 };
    NTSTATUS Status;

    memset(&Device, 0, sizeof(Device));
    InitializeListHead(&Device.PipeHandleList);

    Endpoint = calloc(1, sizeof(*Endpoint));
    Endpoint->EndpointProperties.TransferType = USBPORT_TRANSFER_TYPE_BULK;
    Endpoint->EndpointProperties.DeviceSpeed = UsbSuperSpeed;
    Endpoint->StateLast = Endpoint->StateNext = USBPORT_ENDPOINT_ACTIVE;
    Endpoint->FdoDevice = &Fdo;
    Endpoint->LockCounter = -1;
    InitializeListHead(&Endpoint->PendingTransferList);
    InitializeListHead(&Endpoint->MappingTransferList);
    InitializeListHead(&Endpoint->TransferList);
    InitializeListHead(&Endpoint->CancelList);
    InitializeListHead(&Endpoint->AbortList);

    Base = calloc(1, sizeof(*Base));
    Base->Endpoint = Endpoint;
    InitializeListHead(&Base->StreamList);
    USBPORT_AddPipeHandle(&Device, Base);

    Urb.UrbHeader.UsbdDeviceHandle = &Device;
    Urb.UrbOpenStaticStreams.PipeHandle = Base;
    Urb.UrbOpenStaticStreams.NumberOfStreams = STREAMS;
    Urb.UrbOpenStaticStreams.StreamInfoVersion = URB_OPEN_STATIC_STREAMS_VERSION_100;
    Urb.UrbOpenStaticStreams.StreamInfoSize = sizeof(USBD_STREAM_INFORMATION);
    Urb.UrbOpenStaticStreams.Streams = Streams;
    Signals = RemovedState = Waits = 0;
    HostPoolFailAfter = Failing;
    Status = USBPORT_HandleOpenStreams(&Fdo, NULL, &Urb);
    HostPoolFailAfter = -1;
    return Status;
}

static VOID OpenAll(VOID)
{
    HOST_CHECK(Open(-1) == STATUS_SUCCESS);
    HOST_CHECK(CountPipes() == STREAMS + 1 && CountStreams() == STREAMS && Base->StreamCount == STREAMS);
}

static NTSTATUS Close(PUSBPORT_PIPE_HANDLE Pipe)
{
    NTSTATUS Status = STATUS_SUCCESS;

    _SEH2_TRY
    {
        USBPORT_ClosePipe(&Device, &Fdo, Pipe);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;
    return Status;
}

static VOID TestFailedOpen(VOID)
{
    ULONG Used = HostPoolAllocations - HostPoolFrees;
    LONG i;

    for (i = 0; i < STREAMS; i++)
    {
        HOST_CHECK(Open(i) == STATUS_UNSUCCESSFUL);
        HOST_CHECK_MSG(CountPipes() == 1 && !CountStreams() && !Base->StreamCount, "stream %d failed: %u pipes, %u streams, count %u",
                       (int)i + 1, CountPipes(), CountStreams(), Base->StreamCount);
        HOST_CHECK(HostPoolAllocations - HostPoolFrees == Used);
        HOST_CHECK(Close(Base) == STATUS_SUCCESS && CountPipes() == 0 && RemovedState == USBPORT_ENDPOINT_REMOVE);
    }
}

static VOID TestCloseBase(VOID)
{
    ULONG Freed;

    OpenAll();
    InsertTailList(&Endpoint->TransferList, &Pending);
    Freed = HostPoolFrees;
    HOST_CHECK(Close(Base) == STATUS_SUCCESS && Signals == 1 && Waits == 1 && RemovedState == USBPORT_ENDPOINT_REMOVE);
    HOST_CHECK_MSG(CountPipes() == 0, "%u stream pipes of the closed pipe stayed on the device's list", CountPipes());
    HOST_CHECK_MSG(HostPoolFrees == Freed + STREAMS, "%u of %u stream pipes were freed with the pipe", HostPoolFrees - Freed, STREAMS);
}

static VOID TestCloseStreams(VOID)
{
    static const UCHAR Order[STREAMS] = { 1, 0, 3, 2 };
    ULONG Freed, i;
    NTSTATUS Status;

    OpenAll();
    for (i = 0; i < STREAMS; i++)
    {
        Freed = HostPoolFrees;
        Status = Close(Streams[Order[i]].PipeHandle);
        HOST_CHECK_MSG(NT_SUCCESS(Status), "closing the pipe of stream %u raised 0x%x", Order[i] + 1, (unsigned)Status);
        if (!NT_SUCCESS(Status))
            return;
        HOST_CHECK(HostPoolFrees == Freed + 1 && CountPipes() == STREAMS - i && CountStreams() == STREAMS - i - 1);
        HOST_CHECK(Base->StreamCount == STREAMS - i - 1);
    }
}

int main(void)
{
    Fdo.DeviceExtension = &Extension;
    Extension.MiniPortInterface = &Miniport;
    Miniport.Packet.SetEndpointState = SetState;
    Miniport.Packet.ReopenEndpoint = Reopen;
    Miniport.Packet.Get32BitFrameNumber = GetFrame;
    Miniport.Packet.InterruptNextSOF = InterruptNextFrame;
    InitializeListHead(&Extension.EndpointClosedList);
    InitializeListHead(&Extension.EpStateChangeList);
    TestFailedOpen();
    TestCloseBase();
    TestCloseStreams();
    return HOST_CHECK_DONE();
}
