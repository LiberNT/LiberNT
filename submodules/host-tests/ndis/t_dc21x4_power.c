/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A DC21x4 adapter ends a power request when its work is done, and asks only for the wake-up events it was told
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#ifdef TEST_NETKVM_POWER
#include "drivers/network/dd/netkvm/Common/ParaNdis-Oid.c"
#include "drivers/network/dd/netkvm/ndis6/ParaNdis6-Oid.c"
#include <hostrt.h>

#define MINIPORT ((NDIS_HANDLE)(ULONG_PTR)0x4000)
#define WORK_ITEM ((NDIS_HANDLE)(ULONG_PTR)0x3000)

static PARANDIS_ADAPTER Adapter;
static NDIS_OID_REQUEST Request;
static NDIS_IO_WORKITEM_ROUTINE Worker;
static PVOID WorkerContext;
static BOOLEAN Declared;
static NDIS_PNP_CAPABILITIES Capabilities;
static ULONG PowerOffs, PowerOns, Completions, WorkItems, Blocks;
static NDIS_STATUS PowerOnStatus, CompletionStatus;

NDIS_STATUS NTAPI NdisMSetMiniportAttributes(NDIS_HANDLE Miniport, PNDIS_MINIPORT_ADAPTER_ATTRIBUTES Attributes)
{
    PNDIS_PNP_CAPABILITIES Given = Attributes->GeneralAttributes.PowerManagementCapabilities;

    HOST_CHECK(Miniport == MINIPORT);
    HOST_CHECK(Attributes->GeneralAttributes.Header.Type == NDIS_OBJECT_TYPE_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES);
    Declared = Given != NULL;
    if (Given != NULL)
        Capabilities = *Given;
    return NDIS_STATUS_SUCCESS;
}

NDIS_HANDLE NTAPI NdisAllocateIoWorkItem(NDIS_HANDLE Miniport)
{
    HOST_CHECK(Miniport == MINIPORT);
    WorkItems++;
    return WORK_ITEM;
}

VOID NTAPI NdisFreeIoWorkItem(NDIS_HANDLE WorkItem)
{
    HOST_CHECK(WorkItem == WORK_ITEM && WorkItems == 1);
    WorkItems--;
}

VOID NTAPI NdisQueueIoWorkItem(NDIS_HANDLE WorkItem, NDIS_IO_WORKITEM_ROUTINE Routine, PVOID Context)
{
    HOST_CHECK(WorkItem == WORK_ITEM && Worker == NULL);
    Worker = Routine;
    WorkerContext = Context;
}

VOID NTAPI NdisMOidRequestComplete(NDIS_HANDLE Miniport, PNDIS_OID_REQUEST OidRequest, NDIS_STATUS Status)
{
    HOST_CHECK(Miniport == MINIPORT && OidRequest == &Request);
    Completions++;
    CompletionStatus = Status;
}

PVOID ParaNdis_AllocateMemory(PARANDIS_ADAPTER *Context, ULONG Size)
{
    HOST_CHECK(Context == &Adapter);
    Blocks++;
    return calloc(1, Size);
}

VOID NTAPI NdisFreeMemory(PVOID Block, UINT Size, UINT Flags)
{
    UNREFERENCED_PARAMETER(Size);
    UNREFERENCED_PARAMETER(Flags);
    Blocks--;
    free(Block);
}

VOID ParaNdis_PowerOff(PARANDIS_ADAPTER *Context)
{
    HOST_CHECK(Context == &Adapter && Completions == 0);
    PowerOffs++;
}

NDIS_STATUS ParaNdis_PowerOn(PARANDIS_ADAPTER *Context)
{
    HOST_CHECK(Context == &Adapter && Completions == 0);
    PowerOns++;
    return PowerOnStatus;
}

static VOID SetPower(NDIS_DEVICE_POWER_STATE State, NDIS_STATUS Expected)
{
    NDIS_STATUS Status;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.RequestType = NdisRequestSetInformation;
    Request.DATA.SET_INFORMATION.Oid = OID_PNP_SET_POWER;
    Request.DATA.SET_INFORMATION.InformationBuffer = &State;
    Request.DATA.SET_INFORMATION.InformationBufferLength = sizeof(State);
    PowerOffs = PowerOns = Completions = 0;
    PowerOnStatus = Expected;
    Worker = NULL;
    Status = ParaNdis6_OidRequest(&Adapter, &Request);
    HOST_CHECK_MSG(Status == NDIS_STATUS_PENDING, "D%d: 0x%lx", State - NdisDeviceStateD0, (unsigned long)Status);
    HOST_CHECK(Worker != NULL && Completions == 0 && PowerOffs + PowerOns == 0);
    if (Worker != NULL)
        Worker(WorkerContext, WORK_ITEM);
    HOST_CHECK(PowerOffs == (State != NdisDeviceStateD0) && PowerOns == (State == NdisDeviceStateD0));
    HOST_CHECK(Completions == 1 && CompletionStatus == Expected);
    HOST_CHECK(Adapter.PendingOidRequest == NULL && WorkItems == 0 && Blocks == 0);
}

/* NDIS stops an adapter for sleep, and with it every connection, unless the driver says that it handles the power itself */
int main(void)
{
    Adapter.MiniportHandle = MINIPORT;
    HOST_CHECK(ParaNdis6_SetGeneralAttributes(&Adapter) == NDIS_STATUS_SUCCESS);
    HOST_CHECK_MSG(Declared, "the driver does not declare that it handles power requests");
    HOST_CHECK(Capabilities.WakeUpCapabilities.MinMagicPacketWakeUp == NdisDeviceStateUnspecified);
    HOST_CHECK(Capabilities.WakeUpCapabilities.MinPatternWakeUp == NdisDeviceStateUnspecified);
    HOST_CHECK(Capabilities.WakeUpCapabilities.MinLinkChangeWakeUp == NdisDeviceStateUnspecified);
    SetPower(NdisDeviceStateD3, NDIS_STATUS_SUCCESS);
    SetPower(NdisDeviceStateD0, NDIS_STATUS_SUCCESS);
    SetPower(NdisDeviceStateD3, NDIS_STATUS_SUCCESS);
    SetPower(NdisDeviceStateD0, NDIS_STATUS_HARD_ERRORS);
    return HOST_CHECK_DONE();
}
#elif defined(TEST_BASICNET_POWER)
#include "drivers/network/dd/basicnet/basicnet.c"
#include <hostrt.h>

#define MINIPORT ((NDIS_HANDLE)(ULONG_PTR)0x4000)

const BASICNET_PLATFORM BasicNetPlatform;
static BASICNET_ADAPTER Adapter;
static NET_BUFFER_LIST ReceiveList;
static ULONG Memory[16];
static BOOLEAN On, Declared;
static NDIS_PM_CAPABILITIES Capabilities;
static ULONG Starts, Stops, Timers;
static NTSTATUS StartStatus;

VOID BasicNetPlatformInitialize(VOID) { }
VOID BasicNetPlatformService(VOID) { }
VOID BasicNetPlatformReset(PBASICNET_ADAPTER Reset) { HOST_CHECK(Reset == &Adapter && !On); }
VOID NTAPI KeFlushQueuedDpcs(VOID) { HOST_CHECK(On); }
BOOLEAN NTAPI ExSetTimer(PEX_TIMER Timer, LONGLONG DueTime, LONGLONG Period, PEXT_SET_PARAMETERS Parameters)
{
    HOST_CHECK(DueTime < 0 && Period == 0 && Parameters == NULL);
    Timers++;
    return FALSE;
}

NDIS_STATUS NTAPI NdisMSetMiniportAttributes(NDIS_HANDLE Miniport, PNDIS_MINIPORT_ADAPTER_ATTRIBUTES Attributes)
{
    PNDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES General = &Attributes->GeneralAttributes;

    HOST_CHECK(Miniport == MINIPORT && General->Header.Type == NDIS_OBJECT_TYPE_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES);
    Declared = General->Header.Revision >= NDIS_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES_REVISION_2 &&
               General->Header.Size >= NDIS_SIZEOF_MINIPORT_ADAPTER_GENERAL_ATTRIBUTES_REVISION_2 &&
               General->PowerManagementCapabilitiesEx != NULL;
    if (Declared)
        Capabilities = *General->PowerManagementCapabilitiesEx;
    return NDIS_STATUS_SUCCESS;
}

static NTSTATUS NTAPI StartNic(PKDNET_SHARED_DATA Shared)
{
    HOST_CHECK(Shared == &Adapter.Shared && Shared->Hardware == Memory && !On);
    Starts++;
    On = NT_SUCCESS(StartStatus);
    return StartStatus;
}

static VOID NTAPI StopNic(PVOID Hardware)
{
    HOST_CHECK(Hardware == Memory && On);
    Stops++;
    On = FALSE;
}

static NTSTATUS NTAPI ReceiveNic(PVOID Hardware, PULONG Handle, PVOID *Packet, PULONG Length)
{
    HOST_CHECK_MSG(Hardware == Memory && On, "a card without power is asked for frames");
    return STATUS_IO_TIMEOUT;
}

static VOID SetPower(NDIS_DEVICE_POWER_STATE State, NDIS_STATUS Expected)
{
    NDIS_OID_REQUEST Request;
    KIRQL Irql;

    RtlZeroMemory(&Request, sizeof(Request));
    Request.RequestType = NdisRequestSetInformation;
    Request.DATA.SET_INFORMATION.Oid = OID_PNP_SET_POWER;
    Request.DATA.SET_INFORMATION.InformationBuffer = &State;
    Request.DATA.SET_INFORMATION.InformationBufferLength = sizeof(State);
    HOST_CHECK(BasicNetOidRequest(&Adapter, &Request) == Expected);
    HOST_CHECK(Adapter.Running == On && On == (State == NdisDeviceStateD0 && Expected == NDIS_STATUS_SUCCESS));
    Timers = 0;
    KeRaiseIrql(DISPATCH_LEVEL, &Irql);
    BasicNetPoll(NULL, &Adapter);
    KeLowerIrql(Irql);
    HOST_CHECK(Timers == 1);
}

/* NDIS stops an adapter for sleep, and with it every connection, unless the driver says that it handles the power itself */
int main(void)
{
    Adapter.MiniportHandle = MINIPORT;
    Adapter.Memory = Memory;
    Adapter.ReceiveList = &ReceiveList;
    Adapter.Nic.KdInitializeController = StartNic;
    Adapter.Nic.KdShutdownController = StopNic;
    Adapter.Nic.KdGetRxPacket = ReceiveNic;
    Adapter.LinkSpeed = NDIS_LINK_SPEED_UNKNOWN;
    Adapter.ConnectState = MediaConnectStateDisconnected;
    HOST_CHECK(BasicNetStart(&Adapter) == STATUS_SUCCESS && Starts == 1);
    HOST_CHECK(BasicNetSetGeneralAttributes(&Adapter) == NDIS_STATUS_SUCCESS);
    HOST_CHECK_MSG(Declared, "the driver does not declare that it handles power requests");
    if (Declared)
    {
        HOST_CHECK(Capabilities.Header.Type == NDIS_OBJECT_TYPE_DEFAULT && Capabilities.Header.Revision == NDIS_PM_CAPABILITIES_REVISION_1);
        HOST_CHECK(Capabilities.Header.Size == NDIS_SIZEOF_NDIS_PM_CAPABILITIES_REVISION_1);
        HOST_CHECK(Capabilities.Flags == 0 && Capabilities.SupportedWoLPacketPatterns == 0 && Capabilities.SupportedProtocolOffloads == 0);
        HOST_CHECK(Capabilities.MinMagicPacketWakeUp == NdisDeviceStateUnspecified);
        HOST_CHECK(Capabilities.MinPatternWakeUp == NdisDeviceStateUnspecified);
        HOST_CHECK(Capabilities.MinLinkChangeWakeUp == NdisDeviceStateUnspecified);
    }
    SetPower(NdisDeviceStateD3, NDIS_STATUS_SUCCESS);
    HOST_CHECK(Stops == 1 && Starts == 1);
    SetPower(NdisDeviceStateD0, NDIS_STATUS_SUCCESS);
    HOST_CHECK(Stops == 1 && Starts == 2);
    SetPower(NdisDeviceStateD3, NDIS_STATUS_SUCCESS);
    StartStatus = STATUS_IO_TIMEOUT;
    SetPower(NdisDeviceStateD0, NDIS_STATUS_HARD_ERRORS);
    HOST_CHECK(Stops == 2 && Starts == 3);
    return HOST_CHECK_DONE();
}
#else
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
#endif
