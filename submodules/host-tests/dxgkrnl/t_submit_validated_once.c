/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A submission that waits for room is validated by the driver once and keeps the validated data
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#define __MINGW_ATTRIB_UNUSED __attribute__((unused))
#include "drivers/directx/dxgkrnl/d3dkmt.c"
#include <hostrt.h>

#define CONTEXT_HANDLE 0x40000001
#define COMMANDS 0x100000
#define USER_BYTES 16
#define DRIVER_BYTES 32
#define DRIVER_MARK 0x5A

DPT_BANK g_DxgPresentTrace;
volatile LONG64 DxgkDiagGlobalSequence;
static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static VIDSCH_CONTEXT Scheduler;
static VIDSCH_ENGINE Engine;
static DXGKRNL_PROCESS Process;
static DXGKRNL_DEVICE Device;
static DXGKRNL_CONTEXT Context;
static LONG ContextReferences, DeviceReferences, Transactions, DriverCalls;
static ULONG Validations, FullPasses, Reservations, Admissions;
static NTSTATUS ValidationStatus;
static UCHAR AdmittedData[DRIVER_BYTES];
static ULONG AdmittedSize, AdmittedUserSize;

NTSTATUS NTAPI
DxgkReferenceVirtualContextByHandle(_In_ D3DKMT_HANDLE Handle, _In_ PEPROCESS OwnerProcess, _Outptr_ PDXGKRNL_ADAPTER *OutAdapter, _Outptr_ PDXGKRNL_DEVICE *OutDevice, _Outptr_ PDXGKRNL_CONTEXT *OutContext)
{
    (void)OwnerProcess;
    HOST_CHECK(Handle == CONTEXT_HANDLE);
    ContextReferences++;
    *OutAdapter = &Adapter;
    *OutDevice = &Device;
    *OutContext = &Context;
    return STATUS_SUCCESS;
}

BOOLEAN NTAPI DxgkReferenceContext(_In_ PDXGKRNL_CONTEXT Referenced) { HOST_CHECK(Referenced == &Context); ContextReferences++; return TRUE; }
VOID NTAPI DxgkDereferenceContext(_In_ PDXGKRNL_CONTEXT Dereferenced) { HOST_CHECK(Dereferenced == &Context); ContextReferences--; }
BOOLEAN NTAPI DxgkReferenceDevice(_In_ PDXGKRNL_DEVICE Referenced) { HOST_CHECK(Referenced == &Device); DeviceReferences++; return TRUE; }
VOID NTAPI DxgkDereferenceDevice(_In_ PDXGKRNL_DEVICE Dereferenced) { HOST_CHECK(Dereferenced == &Device); DeviceReferences--; }
BOOLEAN DxgkDeviceMemoryAvailable(_In_ PDXGKRNL_DEVICE Queried) { (void)Queried; return TRUE; }
BOOLEAN DxgkCapsCoreInterfaceVersionAtLeast(_In_ ULONG InterfaceVersion, _In_ ULONG MinimumLevel) { (void)InterfaceVersion; (void)MinimumLevel; return TRUE; }
BOOLEAN DxgkGpuVaPageTableReady(_In_ PDXGKRNL_ADAPTER CallAdapter, _In_ PDXGKRNL_PROCESS CallProcess) { (void)CallAdapter; (void)CallProcess; return TRUE; }
BOOLEAN DxgkBeginKmdTransactionAcrossReset(_In_ PDXGKRNL_ADAPTER CallAdapter, _In_opt_ PDXGKRNL_DEVICE CallDevice) { (void)CallAdapter; (void)CallDevice; Transactions++; return TRUE; }
VOID NTAPI DxgkEndKmdTransaction(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; Transactions--; }
BOOLEAN NTAPI DxgkAcquireKmdCall(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; DriverCalls++; return TRUE; }
VOID NTAPI DxgkReleaseKmdCall(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; DriverCalls--; }
NTSTATUS DxgkDeviceWorkCreate(_In_ PDXGKRNL_DEVICE CallDevice, _In_ BOOLEAN MemoryWork, _Outptr_ PDXGKRNL_DEVICE_WORK *OutWork) { (void)CallDevice; (void)MemoryWork; *OutWork = NULL; return STATUS_SUCCESS; }
BOOLEAN NTAPI PsIsThreadTerminating(_In_ PETHREAD Thread) { (void)Thread; return FALSE; }
VOID DxgkDeviceWorkDestroy(_Inout_opt_ PDXGKRNL_DEVICE_WORK Work) { (void)Work; }
NTSTATUS DxgkDeviceWorkActivate(_Inout_ PDXGKRNL_DEVICE_WORK Work) { (void)Work; return STATUS_SUCCESS; }
NTSTATUS DxgkContextOrderAdmitPacket(_Inout_ PDXGKRNL_CONTEXT CallContext, _Inout_ PVIDSCH_DMA_PACKET Packet) { (void)CallContext; (void)Packet; return STATUS_SUCCESS; }
VOID DxgkContextOrderKickContext(_In_ PDXGKRNL_CONTEXT CallContext) { (void)CallContext; }
ULONG NTAPI DxgkAllocateSubmissionFenceId(_In_ PDXGKRNL_ADAPTER CallAdapter) { (void)CallAdapter; return 41; }
BOOLEAN NTAPI DxgkReserveSubmissionFenceIdentity(_In_ PDXGKRNL_ADAPTER CallAdapter, _In_ ULONG Node, _In_ ULONG Fence, _Out_ PULONG Epoch) { (void)CallAdapter; (void)Node; (void)Fence; *Epoch = 1; return TRUE; }

BOOLEAN
DxgkGpuVaPinCommandStart(_In_ PDXGKRNL_ADAPTER CallAdapter, _In_ PDXGKRNL_PROCESS CallProcess, _In_ D3DGPU_VIRTUAL_ADDRESS Address, _Out_ PBOOLEAN Pinned)
{
    (void)CallAdapter; (void)CallProcess;
    HOST_CHECK(Address == COMMANDS);
    *Pinned = FALSE;
    return TRUE;
}

static NTSTATUS APIENTRY
ValidateSubmitCommand(_In_ CONST HANDLE hContext, _Inout_ DXGKARG_VALIDATESUBMITCOMMAND *Args)
{
    PUCHAR Data = Args->pPrivateDriverData;

    (void)hContext;
    HOST_CHECK(Args->Commands == COMMANDS && Args->PrivateDriverDataSize == DRIVER_BYTES && Args->UmdPrivateDataSize == USER_BYTES);
    HOST_CHECK(Data[0] == 1 && Data[USER_BYTES - 1] == USER_BYTES);
    Validations++;
    if (NT_SUCCESS(ValidationStatus))
        Data[USER_BYTES] = (UCHAR)(DRIVER_MARK + Validations);
    return ValidationStatus;
}

static NTSTATUS APIENTRY SubmitCommandVirtual(_In_ CONST HANDLE hAdapter, _In_ CONST DXGKARG_SUBMITCOMMANDVIRTUAL *Args) { (void)hAdapter; (void)Args; return STATUS_SUCCESS; }

static NTSTATUS NTAPI
ReserveSlot(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal)
{
    (void)Handle; (void)EngineOrdinal;
    Reservations++;
    if (Reservations <= FullPasses)
    {
        KeSetEvent(&Adapter.FenceProgressEvent, IO_NO_INCREMENT, FALSE);
        return STATUS_DEVICE_BUSY;
    }
    return STATUS_SUCCESS;
}

static ULONG NTAPI ReadEngineState(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal) { (void)Handle; (void)EngineOrdinal; return VidSchEngineIdle; }
static NTSTATUS NTAPI QueryEngineStatus(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal, DXGMMS2_SCHEDULER_ENGINE_STATUS_V1 *Status) { (void)Handle; (void)EngineOrdinal; Status->State = VidSchEngineIdle; return STATUS_SUCCESS; }
static VOID NTAPI ReleaseSlot(DXGMMS2_SCHEDULER_HANDLE Handle, ULONG EngineOrdinal) { (void)Handle; (void)EngineOrdinal; }

static NTSTATUS NTAPI
AdmitPacket(DXGMMS2_SCHEDULER_HANDLE Handle, CONST DXGMMS2_SCHEDULER_ADMIT_INFO_V1 *Info, PULONG FenceId)
{
    PVIDSCH_DMA_PACKET Packet = (PVIDSCH_DMA_PACKET)(ULONG_PTR)Info->PacketCookie;

    (void)Handle;
    Admissions++;
    AdmittedSize = Packet->DriverPrivateDataSize;
    AdmittedUserSize = Packet->UmdPrivateDataSize;
    HOST_CHECK(AdmittedSize == sizeof(AdmittedData));
    RtlCopyMemory(AdmittedData, Packet->DriverPrivateData, sizeof(AdmittedData));
    *FenceId = Packet->SubmissionFenceId;
    return STATUS_SUCCESS;
}

static NTSTATUS
Submit(ULONG BusyPasses, NTSTATUS Verdict)
{
    D3DKMT_SUBMITCOMMAND Command;
    UCHAR Data[USER_BYTES];
    ULONG Index;

    for (Index = 0; Index < sizeof(Data); Index++)
        Data[Index] = (UCHAR)(Index + 1);
    ContextReferences = DeviceReferences = Transactions = DriverCalls = 0;
    Validations = Reservations = Admissions = 0;
    FullPasses = BusyPasses;
    ValidationStatus = Verdict;
    RtlZeroMemory(AdmittedData, sizeof(AdmittedData));
    RtlZeroMemory(&Command, sizeof(Command));
    Command.Commands = COMMANDS;
    Command.CommandLength = 0x8000;
    Command.BroadcastContextCount = 1;
    Command.BroadcastContext[0] = CONTEXT_HANDLE;
    Command.pPrivateDriverData = Data;
    Command.PrivateDriverDataSize = sizeof(Data);
    return DxgkSubmitCommand(&Command);
}

static VOID
CheckAdmitted(PCSTR Case, NTSTATUS Status)
{
    HOST_CHECK_MSG(Status == STATUS_SUCCESS, "%s: the submission succeeds (0x%08lX)", Case, (unsigned long)Status);
    HOST_CHECK_MSG(Validations == 1, "%s: the driver validates it once, not %lu times", Case, (unsigned long)Validations);
    HOST_CHECK_MSG(Admissions == 1, "%s: it is queued once", Case);
    HOST_CHECK_MSG(AdmittedData[0] == 1 && AdmittedData[USER_BYTES - 1] == USER_BYTES, "%s: the program's data is queued", Case);
    HOST_CHECK_MSG(AdmittedData[USER_BYTES] == DRIVER_MARK + 1, "%s: what the driver stored while validating is queued", Case);
    HOST_CHECK_MSG(AdmittedUserSize == USER_BYTES, "%s: the size of the program's data is kept", Case);
    HOST_CHECK_MSG(Transactions == 0 && DriverCalls == 0, "%s: no driver call is left open", Case);
}

int main(void)
{
    Miniport.InitData.s.DxgkDdiSubmitCommandVirtual = SubmitCommandVirtual;
    Miniport.InitData.s.DxgkDdiValidateSubmitCommand = ValidateSubmitCommand;
    Adapter.MiniportContext = &Miniport;
    Adapter.State = DxgkAdapterStateStarted;
    Adapter.MiniportCallbacksValid = 1;
    Adapter.VidSchContext = &Scheduler;
    Adapter.Mms2SchedulerValid = 1;
    Adapter.Mms2SchedulerInterface.ReserveSlot = ReserveSlot;
    Adapter.Mms2SchedulerInterface.ReleaseSlot = ReleaseSlot;
    Adapter.Mms2SchedulerInterface.ReadEngineState = ReadEngineState;
    Adapter.Mms2SchedulerInterface.QueryEngineStatus = QueryEngineStatus;
    Adapter.Mms2SchedulerInterface.AdmitPacket = AdmitPacket;
    KeInitializeMutex(&Adapter.SubmissionOrderMutex, 0);
    KeInitializeEvent(&Adapter.FenceProgressEvent, NotificationEvent, FALSE);
    Engine.Adapter = &Adapter;
    Engine.Scheduler = &Scheduler;
    KeInitializeSpinLock(&Engine.QueueLock);
    InitializeListHead(&Engine.ActivePacketList);
    Scheduler.Engines = &Engine;
    Scheduler.EngineCount = 1;
    Scheduler.Initialized = TRUE;
    Scheduler.LifecycleState = VidSchSchedulerRunning;
    ExInitializeFastMutex(&Scheduler.LifecycleMutex);
    Process.Adapter = &Adapter;
    Device.Adapter = &Adapter;
    Device.ProcessRecord = &Process;
    Device.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    Context.Device = &Device;
    Context.VirtualAddressing = TRUE;
    Context.EngineAffinity = 1;
    Context.ReferenceCount = 1;
    Context.ContextInfo.DmaBufferPrivateDataSize = DRIVER_BYTES;
    ExInitializeRundownProtection(&Context.StreamAdmissionRundown);

    CheckAdmitted("a queue with room", Submit(0, STATUS_SUCCESS));
    CheckAdmitted("a queue that is full once", Submit(1, STATUS_SUCCESS));
    CheckAdmitted("a queue that is full three times", Submit(3, STATUS_SUCCESS));

    HOST_CHECK_MSG(Submit(0, STATUS_INVALID_PARAMETER) == STATUS_INVALID_PARAMETER, "the driver's refusal is returned");
    HOST_CHECK_MSG(Validations == 1 && Admissions == 0, "refused work is not queued");
    HOST_CHECK_MSG(ContextReferences == 0 && DeviceReferences == 0 && Transactions == 0, "refused work leaves nothing behind");
    return HOST_CHECK_DONE();
}
