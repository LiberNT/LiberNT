/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A DC21x4 adapter ends a power request when its work is done, and asks only for the wake-up events it was told
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ndis.h>

static VOID WritePort(PULONG Port, ULONG Value);

#undef NdisRawReadPortUlong
#undef NdisRawWritePortUlong
#define NdisRawReadPortUlong(Port, Value) (*(Value) = 0)
#define NdisRawWritePortUlong(Port, Value) WritePort(Port, Value)
#include "drivers/network/dd/dc21x4/requests.c"
#include "drivers/network/dd/dc21x4/power.c"
#include <hostrt.h>

static DC21X4_ADAPTER Adapter;
static ULONG SetupFrame[DC_SETUP_FRAME_SIZE / sizeof(ULONG)], SetupFrameSaved[DC_SETUP_FRAME_SIZE / sizeof(ULONG)];
static NDIS_OID_REQUEST Request;
static NDIS_IO_WORKITEM_ROUTINE Worker;
static PVOID WorkerContext;
static ULONG Completions, WakeUpControl;
static NDIS_STATUS CompletionStatus;

static VOID WritePort(PULONG Port, ULONG Value)
{
    if (Port == (PULONG)(Adapter.IoBase + DcCsr2_WakeUpControl))
        WakeUpControl = Value;
}

VOID NTAPI NdisQueueIoWorkItem(NDIS_HANDLE WorkItem, NDIS_IO_WORKITEM_ROUTINE Routine, PVOID Context)
{
    HOST_CHECK(WorkItem == Adapter.PowerWorkItem && Worker == NULL);
    Worker = Routine;
    WorkerContext = Context;
}

VOID NTAPI NdisMOidRequestComplete(NDIS_HANDLE MiniportAdapterHandle, PNDIS_OID_REQUEST OidRequest, NDIS_STATUS Status)
{
    HOST_CHECK(MiniportAdapterHandle == Adapter.AdapterHandle && OidRequest == &Request);
    Completions++;
    CompletionStatus = Status;
}

VOID DcStopAdapter(PDC21X4_ADAPTER StopAdapter, BOOLEAN WaitForPackets) { (void)StopAdapter; (void)WaitForPackets; }
BOOLEAN DcSetupFrameDownload(PDC21X4_ADAPTER FrameAdapter, BOOLEAN WaitForCompletion) { (void)FrameAdapter; (void)WaitForCompletion; return TRUE; }
VOID DcStartAdapter(PDC21X4_ADAPTER StartAdapter) { (void)StartAdapter; }
NDIS_STATUS DcSetupAdapter(PDC21X4_ADAPTER SetupAdapter) { (void)SetupAdapter; return NDIS_STATUS_SUCCESS; }

static BOOLEAN Declared;
static NDIS_PNP_CAPABILITIES Capabilities;

NDIS_STATUS NTAPI NdisMSetMiniportAttributes(NDIS_HANDLE MiniportAdapterHandle, PNDIS_MINIPORT_ADAPTER_ATTRIBUTES Attributes)
{
    PNDIS_PNP_CAPABILITIES Given = Attributes->GeneralAttributes.PowerManagementCapabilities;

    HOST_CHECK(MiniportAdapterHandle == Adapter.AdapterHandle);
    Declared = Given != NULL;
    if (Given != NULL)
        Capabilities = *Given;
    return NDIS_STATUS_SUCCESS;
}

/* The driver has no pattern filter yet */
static VOID Declares(ULONG Features, BOOLEAN Expected)
{
    Adapter.Features = Features;
    HOST_CHECK(DcSetGeneralAttributes(&Adapter) == NDIS_STATUS_SUCCESS);
    HOST_CHECK_MSG(Declared == Expected, "features 0x%lx: wake-up declared %u", (unsigned long)Features, Declared);
    if (Declared)
    {
        HOST_CHECK(Capabilities.WakeUpCapabilities.MinMagicPacketWakeUp == NdisDeviceStateD3 &&
                   Capabilities.WakeUpCapabilities.MinLinkChangeWakeUp == NdisDeviceStateD3 &&
                   Capabilities.WakeUpCapabilities.MinPatternWakeUp == NdisDeviceStateUnspecified);
    }
}

static VOID SetPower(NDIS_DEVICE_POWER_STATE State)
{
    NDIS_STATUS Status;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.RequestType = NdisRequestSetInformation;
    Request.DATA.SET_INFORMATION.Oid = OID_PNP_SET_POWER;
    Request.DATA.SET_INFORMATION.InformationBuffer = &State;
    Request.DATA.SET_INFORMATION.InformationBufferLength = sizeof(State);
    Completions = 0;
    Worker = NULL;
    Status = DcOidRequest(&Adapter, &Request);
    HOST_CHECK_MSG(Status == NDIS_STATUS_PENDING, "D%d: 0x%lx before the adapter did anything", State - NdisDeviceStateD0, (unsigned long)Status);
    HOST_CHECK(Worker != NULL && Completions == 0);
    if (Worker != NULL)
        Worker(WorkerContext, Adapter.PowerWorkItem);
    HOST_CHECK_MSG(Completions == 1 && CompletionStatus == NDIS_STATUS_SUCCESS, "D%d: completed %lu times", State - NdisDeviceStateD0, (unsigned long)Completions);
    HOST_CHECK(Adapter.PendingOidRequest == NULL && Adapter.PrevPowerState == State);
}

int main(void)
{
    static const struct { ULONG Flags, Control; } Wakes[] =
    {
        { 0, 0 },
        { NDIS_PNP_WAKE_UP_MAGIC_PACKET, DC_WAKE_UP_CONTROL_MAGIC_PACKET },
        { NDIS_PNP_WAKE_UP_LINK_CHANGE, DC_WAKE_UP_CONTROL_LINK_CHANGE },
        { NDIS_PNP_WAKE_UP_MAGIC_PACKET | NDIS_PNP_WAKE_UP_LINK_CHANGE, DC_WAKE_UP_CONTROL_MAGIC_PACKET | DC_WAKE_UP_CONTROL_LINK_CHANGE },
    };
    ULONG Index;

    Adapter.IoBase = (PUCHAR)(ULONG_PTR)0x6000;
    Adapter.SetupFrame = SetupFrame;
    Adapter.SetupFrameSaved = SetupFrameSaved;
    Adapter.PowerWorkItem = (NDIS_HANDLE)(ULONG_PTR)0x3000;
    Adapter.AdapterHandle = (NDIS_HANDLE)(ULONG_PTR)0x4000;
    Declares(0, FALSE);
    Declares(DC_HAS_POWER_MANAGEMENT, TRUE);
    Adapter.PowerState = Adapter.PrevPowerState = NdisDeviceStateD0;
    for (Index = 0; Index < RTL_NUMBER_OF(Wakes); Index++)
    {
        Adapter.WakeUpFlags = Wakes[Index].Flags;
        SetPower(NdisDeviceStateD3);
        HOST_CHECK_MSG(WakeUpControl == (Wakes[Index].Control | DC_WAKE_UP_STATUS_LINK_CHANGE | DC_WAKE_UP_STATUS_MAGIC_PACKET | DC_WAKE_UP_STATUS_PATTERN_MATCH),
                       "wake-up control 0x%lx for 0x%lx", (unsigned long)WakeUpControl, (unsigned long)Wakes[Index].Flags);
        SetPower(NdisDeviceStateD0);
    }
    return HOST_CHECK_DONE();
}
