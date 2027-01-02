/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A started graphics adapter on a bus driver, for the power tests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include "drivers/directx/dxgkrnl/adapter.c"
#include "drivers/directx/dxgkrnl/submit_reservation_core.c"
#include "drivers/directx/dxgkrnl/dma_core.c"
#include <hostrt.h>

VOID NTAPI InbvSetRestoreDisplayRoutine(PINBV_RESTORE_DISPLAY_ROUTINE Routine) { }

KSPIN_LOCK DxgkAdapterGlobalListLock;
LIST_ENTRY DxgkAdapterGlobalListHead;
PDEVICE_OBJECT GDxgControlDeviceObject;
TDR_CONFIG g_TdrConfig;
static DXGKRNL_MINIPORT_CONTEXT Miniport;
static DRIVER_OBJECT GraphicsDriver, BusDriver;
static DEVICE_OBJECT Pdo;
static PDEVICE_OBJECT Fdo;
static PDXGKRNL_ADAPTER Adapter;
static NTSTATUS LowerStatus, KmdStatus, SuspendStatus, ResumeStatus, PrepareStatus;
static ULONG LowerCalls, KmdCalls, Invalidations, Completions;
static ULONG RunningRequests, FailedCommits, CommitDelays;
static NTSTATUS CommitStatus;
static char Steps[32];
static BOOLEAN RenderingHeld;
static NTSTATUS HoldStatus;

/* 3 and 0 the miniport's DxgkDdiSetPowerState, h hide the sources, e empty video memory, a CPU windows, p paging tables, t process tables,
 * q programs wait, b back up what only the hardware reads, g programs go on, i interrupts, m memory that kept its place, s scheduler, l links, c commit the mode, r repaint, w the compositor draws the whole desktop */
static VOID Step(char Letter)
{
    size_t Length = strlen(Steps);

    if (Length < sizeof(Steps) - 1)
        Steps[Length] = Letter;
}

NTSTATUS DxgkContextInit(VOID) { return STATUS_SUCCESS; }
VOID DxgkDebugInit(VOID) { }
VOID DxgkDisplayInitializeGlobals(VOID) { }
VOID DxgkpInitializeCoreInterface(VOID) { }
NTSTATUS DxgkpMms2Initialize(VOID) { return STATUS_SUCCESS; }
BOOLEAN DxgkDisplayDispatchPnp(PDEVICE_OBJECT DeviceObject, PIRP Irp, PNTSTATUS Status) { return FALSE; }
BOOLEAN DxgkIsDisplayBridgeDevice(PDEVICE_OBJECT DeviceObject) { return FALSE; }
VOID DxgkPeriodicInterruptCoreInitialize(PDXGK_PERIODIC_INTERRUPT_CORE Core) { }
VOID DxgkPresentBeginStop(PDXGKRNL_ADAPTER Adapter) { InterlockedExchange(&Adapter->PresentQueueStopping, 1); }
VOID DxgkPresentCancelAllStopped(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkPresentResume(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkPresentReturnGivenUpSources(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkPresentSubmissionsOpened(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkVidMmKickDeferredDestroyBatches(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkVidMmQuiesceAdapter(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkVidMmResumeAdapter(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkVidPnInitializeHotPlugWorker(PDXGKRNL_ADAPTER Adapter) { }
NTSTATUS DxgkpMms2CreateAdapter(PDXGKRNL_ADAPTER Adapter, ULONG AdapterFlags, DXGMMS2_ADAPTER_HANDLE *Mms2Adapter)
{
    *Mms2Adapter = (DXGMMS2_ADAPTER_HANDLE)&Miniport;
    return STATUS_SUCCESS;
}
VOID DxgkpQueryDriverWddmDeviceCaps(PDXGKRNL_ADAPTER Adapter) { }
NTSTATUS NTAPI ExUuidCreate(UUID *Uuid) { return STATUS_SUCCESS; }
PIRP NTAPI IoBuildSynchronousFsdRequest(ULONG MajorFunction, PDEVICE_OBJECT DeviceObject, PVOID Buffer, ULONG Length,
                                        PLARGE_INTEGER StartingOffset, PKEVENT Event, PIO_STATUS_BLOCK IoStatusBlock)
{
    return NULL;
}
NTSTATUS NTAPI IoRegisterDeviceInterface(PDEVICE_OBJECT PhysicalDeviceObject, const GUID *InterfaceClassGuid, PUNICODE_STRING
                                         ReferenceString, PUNICODE_STRING SymbolicLinkName)
{
    return STATUS_SUCCESS;
}
NTSTATUS NTAPI ZwAllocateLocallyUniqueId(PLUID Luid) { return STATUS_SUCCESS; }
NTSTATUS NTAPI ZwClose(HANDLE Handle) { return STATUS_SUCCESS; }

NTSTATUS NTAPI IoOpenDeviceRegistryKey(PDEVICE_OBJECT DeviceObject, ULONG DevInstKeyType, ACCESS_MASK DesiredAccess, PHANDLE Key)
{
    *Key = (HANDLE)1;
    return DevInstKeyType == PLUGPLAY_REGKEY_DRIVER ? STATUS_SUCCESS : STATUS_OBJECT_NAME_NOT_FOUND;
}

NTSTATUS NTAPI ZwQueryKey(HANDLE Key, KEY_INFORMATION_CLASS Class, PVOID Information, ULONG Length, PULONG ResultLength)
{
    static const WCHAR Name[] = L"\\Registry\\Machine";
    PKEY_NAME_INFORMATION KeyName = Information;

    *ResultLength = FIELD_OFFSET(KEY_NAME_INFORMATION, Name) + sizeof(Name) - sizeof(WCHAR);
    if (Length < *ResultLength)
        return STATUS_BUFFER_TOO_SMALL;
    KeyName->NameLength = sizeof(Name) - sizeof(WCHAR);
    memcpy(KeyName->Name, Name, KeyName->NameLength);
    return STATUS_SUCCESS;
}

BOOLEAN DxgkCapsCoreInterfaceVersionAtLeast(ULONG InterfaceVersion, ULONG MinimumLevel) { return TRUE; }
VOID NTAPI ExInitializeRundownProtection(PEX_RUNDOWN_REF RunRef) { RunRef->Count = 0; }
PVOID NTAPI IoGetDriverObjectExtension(PDRIVER_OBJECT DriverObject, PVOID ClientId) { return &Miniport; }

VOID NTAPI IoInvalidateDeviceState(PDEVICE_OBJECT PhysicalDeviceObject)
{
    HOST_CHECK(PhysicalDeviceObject == &Pdo);
    Invalidations++;
}

VOID DxgkBlockInterruptCallbacks(PDXGKRNL_ADAPTER Target) { InterlockedExchange(&Target->InterruptCallbacksBlocked, 1); }
VOID DxgkUnblockInterruptCallbacks(PDXGKRNL_ADAPTER Target) { InterlockedExchange(&Target->InterruptCallbacksBlocked, 0); Step('i'); }
NTSTATUS VidSchSuspendScheduler(PDXGKRNL_ADAPTER Target) { return SuspendStatus; }
NTSTATUS VidSchResumeScheduler(PDXGKRNL_ADAPTER Target) { Step('s'); return ResumeStatus; }
NTSTATUS VidSchHoldRendering(PDXGKRNL_ADAPTER Target, ULONG TimeoutMs)
{
    HOST_CHECK(TimeoutMs != 0 && Target->KmtRequestsHeld);
    RenderingHeld = TRUE;
    return HoldStatus;
}
VOID VidSchReleaseRendering(PDXGKRNL_ADAPTER Target) { RenderingHeld = FALSE; }
NTSTATUS DxgkVidMmPrepareForIdle(PDXGKRNL_ADAPTER Target) { return PrepareStatus; }
NTSTATUS DxgkVidMmPrepareForPowerDown(PDXGKRNL_ADAPTER Target) { Step('e'); return PrepareStatus; }
NTSTATUS DxgkVidMmRestoreAfterPowerUp(PDXGKRNL_ADAPTER Target)
{
    HOST_CHECK_MSG(RenderingHeld || !Target->KmtRequestsHeld, "rendering reaches the hardware before its memory is back");
    Step('m');
    return STATUS_SUCCESS;
}
NTSTATUS DxgkVidMmRestoreHostApertures(PDXGKRNL_ADAPTER Target) { Step('a'); return STATUS_SUCCESS; }
NTSTATUS DxgkGpuVaRestorePagingProcess(PDXGKRNL_ADAPTER Target) { Step('p'); return STATUS_SUCCESS; }
VOID DxgkMarkAdapterProcessTablesLost(PDXGKRNL_ADAPTER Target) { Step('t'); }
VOID DxgkPresentStopScanout(PDXGKRNL_ADAPTER Target)
{
    HOST_CHECK_MSG(Target->PresentQueueStopping && Target->PresentQueueActiveCalls == 0, "new frames reach the display after its frames were given up");
    Step('h');
}
VOID DxgkKmtInitializeHold(VOID) { }
VOID DxgkKmtHoldRequests(PDXGKRNL_ADAPTER Target, BOOLEAN Hold)
{
    HOST_CHECK_MSG(!RenderingHeld || Hold || Target->KmdCallsBlocked, "programs go on while their rendering is still held");
    if (Target->KmtRequestsHeld != Hold)
        Step(Hold ? 'q' : 'g');
    Target->KmtRequestsHeld = Hold;
}
BOOLEAN DxgkKmtIoctlsInFlight(VOID) { return RunningRequests != 0 && --RunningRequests != 0; }
VOID DxgkVidMmSaveBeforeSleep(PDXGKRNL_ADAPTER Target, ULONG TimeoutMs)
{
    HOST_CHECK(TimeoutMs != 0 && !Target->KmdExclusiveOwnerThread && !Target->KmdCallsBlocked && !Target->Level3TransitionOwnerThread);
    HOST_CHECK(Target->KmtRequestsHeld && !Target->KmdMonitorPowerWindow);
    HOST_CHECK_MSG(RenderingHeld && NT_SUCCESS(HoldStatus), "rendering can change the memory after it was copied");
    Step('b');
}
VOID DxgkDisplayMarkLinksLost(PDXGKRNL_ADAPTER Target) { Step('l'); }

NTSTATUS DxgkDisplayCommitVidPn(PDXGKRNL_ADAPTER Target)
{
    HOST_CHECK(!Target->KmdExclusiveOwnerThread && !Target->KmdCallsBlocked);
    Step('c');
    Target->DisplayCommitFailed = FailedCommits != 0;
    if (FailedCommits == 0)
        return STATUS_SUCCESS;
    FailedCommits--;
    return CommitStatus;
}

NTSTATUS DxgkDisplayPresentRect(PDXGKRNL_ADAPTER Target, const RECT *Rect) { Step('r'); return STATUS_SUCCESS; }
VOID DxgkRequestCompositionRefresh(VOID) { Step('w'); }

static NTSTATUS APIENTRY AddMiniport(const PDEVICE_OBJECT PhysicalDeviceObject, PVOID *Context)
{
    *Context = &Miniport;
    RenderingHeld = FALSE;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY SetPowerState(const HANDLE Context, ULONG DeviceUid, DEVICE_POWER_STATE State, POWER_ACTION Action)
{
    HOST_CHECK(DeviceUid == DISPLAY_ADAPTER_HW_ID);
    Step('0' + State - PowerDeviceD0);
    KmdCalls++;
    return KmdStatus;
}

static NTSTATUS NTAPI BusDispatch(PDEVICE_OBJECT DeviceObject, PIRP Irp)
{
    NTSTATUS Status = IoGetCurrentIrpStackLocation(Irp)->MajorFunction == IRP_MJ_POWER ? LowerStatus : Irp->IoStatus.Status;

    LowerCalls++;
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static NTSTATUS NTAPI Completed(PDEVICE_OBJECT DeviceObject, PIRP Irp, PVOID Context)
{
    Completions++;
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static PIRP NewIrp(UCHAR MajorFunction, UCHAR MinorFunction)
{
    PIRP Irp = HostAllocateIrp(3);
    PIO_STACK_LOCATION Stack;

    IoSetCompletionRoutine(Irp, Completed, NULL, TRUE, TRUE, TRUE);
    IoSetNextIrpStackLocation(Irp);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Stack->MajorFunction = MajorFunction;
    Stack->MinorFunction = MinorFunction;
    Stack->DeviceObject = Fdo;
    return Irp;
}

static ULONG ExpectedLowerCalls = 1;

static PIRP NewPowerIrp(DEVICE_POWER_STATE State)
{
    PIRP Irp = NewIrp(IRP_MJ_POWER, IRP_MN_SET_POWER);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);

    Stack->Parameters.Power.Type = DevicePowerState;
    Stack->Parameters.Power.State.DeviceState = State;
    LowerCalls = KmdCalls = Invalidations = Completions = 0;
    memset(Steps, 0, sizeof(Steps));
    if (Adapter->DevicePowerState == PowerDeviceD0)
        Adapter->PresentQueueStopping = 0;
    return Irp;
}

static NTSTATUS SetPower(DEVICE_POWER_STATE State)
{
    PIRP Irp = NewPowerIrp(State);
    NTSTATUS Status = DxgkpMiniportPowerDispatch(Fdo, Irp);

    HOST_CHECK_MSG(Completions == 1 && LowerCalls == ExpectedLowerCalls, "completed %u times, %u calls to the bus driver", (unsigned)Completions,
                   (unsigned)LowerCalls);
    HOST_CHECK_MSG(Status == Irp->IoStatus.Status, "returned 0x%08x, completed 0x%08x", (unsigned)Status, (unsigned)Irp->IoStatus.Status);
    HOST_CHECK(!Adapter->Level3TransitionOwnerThread && !Adapter->KmdExclusiveOwnerThread);
    free(Irp);
    return Status;
}

static BOOLEAN PnpFailed(VOID)
{
    PIRP Irp = NewIrp(IRP_MJ_PNP, IRP_MN_QUERY_PNP_DEVICE_STATE);
    BOOLEAN Failed;

    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    DxgkpMiniportPnpDispatch(Fdo, Irp);
    Failed = (Irp->IoStatus.Information & PNP_DEVICE_FAILED) != 0;
    free(Irp);
    return Failed;
}

static BOOLEAN Open(VOID)
{
    return !Adapter->KmdCallsBlocked && !Adapter->InterruptCallbacksBlocked && !Adapter->SubmitDmaStopping;
}

static BOOLEAN Closed(VOID)
{
    return Adapter->KmdCallsBlocked && Adapter->InterruptCallbacksBlocked && Adapter->SubmitDmaStopping;
}

/* Leaves a new adapter in D0, as DxgkAdapterStart does */
static VOID Start(VOID)
{
    LowerStatus = KmdStatus = SuspendStatus = ResumeStatus = PrepareStatus = STATUS_SUCCESS;
    BusDriver.MajorFunction[IRP_MJ_POWER] = BusDriver.MajorFunction[IRP_MJ_PNP] = BusDispatch;
    memset(&Pdo, 0, sizeof(Pdo));
    Pdo.DriverObject = &BusDriver;
    Pdo.StackSize = 1;
    Miniport.Signature = DXGKP_MINIPORT_CONTEXT_SIGNATURE;
    Miniport.RegistrationState = DxgkMiniportRegistrationRegistered;
    Miniport.InitData.s.Version = DXGKDDI_INTERFACE_VERSION;
    Miniport.InitData.s.DxgkDdiAddDevice = AddMiniport;
    Miniport.InitData.s.DxgkDdiSetPowerState = SetPowerState;
    InitializeListHead(&Miniport.AdapterListHead);
    HOST_CHECK(DxgkpEnsureGlobalInitialization() == STATUS_SUCCESS);
    HOST_CHECK(DxgkpAddDevice(&GraphicsDriver, &Pdo) == STATUS_SUCCESS);
    Fdo = Pdo.AttachedDevice;
    Adapter = DXGKRNL_ADAPTER_FROM_DEVOBJ(Fdo);
    Adapter->State = DxgkAdapterStateStarted;
    Adapter->NumberOfVideoPresentSources = 1;
    Adapter->SubmitDmaStopping = 0;
    Adapter->PresentQueueStopping = 0;
    Adapter->VidSchStopping = 0;
    Adapter->InterruptCallbacksBlocked = 0;
    HOST_CHECK(Open() && !PnpFailed());
}
