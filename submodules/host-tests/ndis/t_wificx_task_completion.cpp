/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     WiFiCx ends a task on its own completion indication, not on the number of the task
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/network/wificx/wificx.cpp"
#include <hostrt.h>

#define TEST_DEVICE ((WDFDEVICE)&Dev)

extern "C" const WDFFUNC *WdfFunctions = NULL;
extern "C" PWDF_DRIVER_GLOBALS WdfDriverGlobals = NULL;
extern "C" BOOLEAN WdfClientVersionHigherThanFramework = FALSE;

static WX_DEVICE Dev;
static WX_REQUEST TestRequest;
static WDI_MESSAGE_HEADER Completion;
static UINT16 IndicatedId;
static UINT32 TransactionOffset;
static NDIS_STATUS IndicatedStatus;
static ULONG Commands, Tasks, Unfinished;

static PVOID NTAPI TestGetTypedContext(PWDF_DRIVER_GLOBALS Globals, WDFOBJECT Handle, PCWDF_OBJECT_CONTEXT_TYPE_INFO TypeInfo)
{
    return Handle == (WDFOBJECT)TEST_DEVICE ? (PVOID)&Dev : (PVOID)&TestRequest;
}

static NTSTATUS NTAPI TestObjectCreate(PWDF_DRIVER_GLOBALS Globals, PWDF_OBJECT_ATTRIBUTES Attributes, WDFOBJECT *Object)
{
    RtlZeroMemory(&TestRequest, sizeof(TestRequest));
    *Object = (WDFOBJECT)&TestRequest;
    return STATUS_SUCCESS;
}

static VOID NTAPI TestObjectDelete(PWDF_DRIVER_GLOBALS Globals, WDFOBJECT Object)
{
    HOST_CHECK(Object == (WDFOBJECT)&TestRequest);
}

static PVOID NTAPI TestMemoryGetBuffer(PWDF_DRIVER_GLOBALS Globals, WDFMEMORY Memory, size_t *Size)
{
    *Size = sizeof(Completion);
    return &Completion;
}

extern "C" NTSTATUS NTAPI KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    if (((PKEVENT)Object)->Header.SignalState != 0)
        return STATUS_SUCCESS;
    HOST_CHECK(Timeout != NULL);
    Unfinished++;
    return STATUS_TIMEOUT;
}

extern "C" NTSTATUS NTAPI NdisConvertNdisStatusToNtStatus(NDIS_STATUS Status)
{
    return (NTSTATUS)Status;
}

static VOID TestSendCommand(WDFDEVICE Device, WIFIREQUEST Request)
{
    WDI_MESSAGE_HEADER *Header = (WDI_MESSAGE_HEADER *)TestRequest.Buffer;

    HOST_CHECK(Device == TEST_DEVICE);
    Commands++;
    Header->Status = NDIS_STATUS_SUCCESS;
    TestRequest.Status = STATUS_SUCCESS;
    TestRequest.BytesWritten = sizeof(*Header);
    KeSetEvent(&TestRequest.Done, IO_NO_INCREMENT, FALSE);
    if (TestRequest.MessageId != WDI_TASK_SET_RADIO_STATE)
        return;

    Tasks++;
    Completion.PortId = Header->PortId;
    Completion.TransactionId = Header->TransactionId + TransactionOffset;
    Completion.Status = IndicatedStatus;
    WxDeviceReceiveIndication(NULL, Device, IndicatedId, (WDFMEMORY)&Completion);
}

static NTSTATUS Start(UINT16 MessageId, UINT32 Offset, NDIS_STATUS Status)
{
    NTSTATUS Result;

    IndicatedId = MessageId;
    TransactionOffset = Offset;
    IndicatedStatus = Status;
    Commands = Tasks = Unfinished = 0;
    Result = WxInitializeAdapterState(&Dev);
    HOST_CHECK(Commands == 2 && Tasks == 1);
    HOST_CHECK(IsListEmpty(&Dev.Tasks));
    return Result;
}

int main()
{
    static WDFFUNC Functions[WdfFunctionTableNumEntries];
    NTSTATUS Status;

    Functions[WdfObjectGetTypedContextWorkerTableIndex] = (WDFFUNC)TestGetTypedContext;
    Functions[WdfObjectCreateTableIndex] = (WDFFUNC)TestObjectCreate;
    Functions[WdfObjectDeleteTableIndex] = (WDFFUNC)TestObjectDelete;
    Functions[WdfMemoryGetBufferTableIndex] = (WDFFUNC)TestMemoryGetBuffer;
    WdfFunctions = Functions;

    Dev.Device = TEST_DEVICE;
    Dev.Config.SendCommand = TestSendCommand;
    KeInitializeSpinLock(&Dev.TaskLock);
    InitializeListHead(&Dev.Tasks);
    ExInitializeRundownProtection(&Dev.EngineRundown);

    Status = Start(WDI_INDICATION_SET_RADIO_STATE_COMPLETE, 0, NDIS_STATUS_SUCCESS);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Unfinished == 0, "the completed task was not recognized, 0x%08x", (unsigned)Status);

    Status = Start(WDI_INDICATION_SET_RADIO_STATE_COMPLETE, 0, NDIS_STATUS_FAILURE);
    HOST_CHECK_MSG(Status == (NTSTATUS)NDIS_STATUS_FAILURE && Unfinished == 0, "the task failure was not returned, 0x%08x", (unsigned)Status);

    Status = Start(WDI_TASK_SET_RADIO_STATE, 0, NDIS_STATUS_SUCCESS);
    HOST_CHECK_MSG(Status == STATUS_IO_TIMEOUT && Unfinished == 1, "the number of the task ended it, 0x%08x", (unsigned)Status);

    Status = Start(WDI_INDICATION_SET_RADIO_STATE_COMPLETE, 1, NDIS_STATUS_SUCCESS);
    HOST_CHECK_MSG(Status == STATUS_IO_TIMEOUT && Unfinished == 1, "another transaction ended the task, 0x%08x", (unsigned)Status);

    return HOST_CHECK_DONE();
}
