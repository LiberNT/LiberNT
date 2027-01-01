/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A starting adapter accepts completion reports before it gives the miniport its first work
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "adapter_power.h"
#include "drivers/directx/dxgkrnl/adapter_start_core.c"

static ULONG PoolsPrepared, IdentityResets, Links, Removals;
static NTSTATUS LinkStatus;

VOID DxgkPnpDisableHotPlugDetection(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkPresentRetireScanout(struct _DXGKRNL_ADAPTER *Adapter) { }
VOID DxgkPresentTeardown(PDXGKRNL_ADAPTER Adapter) { }
NTSTATUS DxgkVidMmPrepareForStop(PDXGKRNL_ADAPTER Adapter) { return STATUS_SUCCESS; }
VOID DxgkpSharedPowerShutdown(PDXGKRNL_ADAPTER Adapter) { }
VOID VidSchPrepareForStop(struct _DXGKRNL_ADAPTER *Adapter) { }
VOID DxgkAcquireKmdFeatureInterface(PDXGKRNL_ADAPTER Adapter) { }
VOID DxgkPeriodicInterruptCoreDisableLocked(PDXGK_PERIODIC_INTERRUPT_CORE Core) { }
VOID DxgkPnpBeginChildEnumerationEpoch(PDXGKRNL_ADAPTER Adapter) { }
BOOLEAN DxgkpScreenLogRequested(VOID) { return FALSE; }
BOOLEAN InbvHasValidGopFrameBuffer(VOID) { return FALSE; }
VOID InbvNotifyDisplayOwnershipLost(INBV_RESET_DISPLAY_PARAMETERS Callback) { }
NTSTATUS NTAPI IoSetDeviceInterfaceState(PUNICODE_STRING SymbolicLinkName, BOOLEAN Enable) { return STATUS_SUCCESS; }
VOID DxgkpSharedPowerArmInterfaceLocked(PDXGKRNL_ADAPTER Target) { }
NTSTATUS DxgkPnpEnumerateStartedAdapter(PDXGKRNL_ADAPTER Target) { return STATUS_SUCCESS; }
BOOLEAN DxgkVidPnHasHotPlugWork(PDXGKRNL_ADAPTER Target) { return FALSE; }
VOID DxgkpSharedPowerEnableInterface(PDXGKRNL_ADAPTER Target) { }
NTSTATUS DxgkPnpCacheInitialChildRelations(PDXGKRNL_ADAPTER Target) { return STATUS_SUCCESS; }

static NTSTATUS APIENTRY StartMiniport(const PVOID Context, PDXGK_START_INFO StartInfo, PDXGKRNL_INTERFACE Interface,
                                       PULONG Sources, PULONG Children)
{
    HOST_CHECK_MSG(Links == 1, "the miniport starts after %u calls of its DxgkDdiLinkDevice", (unsigned)Links);
    *Sources = 0;
    *Children = 0;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY StopMiniport(const PVOID Context) { return STATUS_SUCCESS; }

static NTSTATUS APIENTRY LinkMiniport(const PDEVICE_OBJECT PhysicalDeviceObject, const PVOID Context, PLINKED_DEVICE LinkedDevice)
{
    HOST_CHECK(PhysicalDeviceObject == &Pdo && Context == &Miniport);
    HOST_CHECK(!LinkedDevice->ChainUid && !LinkedDevice->NumberOfLinksInChain && !LinkedDevice->LeadLink);
    Links++;
    return LinkStatus;
}

static NTSTATUS APIENTRY RemoveMiniport(const PVOID Context)
{
    HOST_CHECK(Context == &Miniport);
    Removals++;
    return STATUS_SUCCESS;
}

NTSTATUS DxgkpMms2DestroyAdapter(DXGMMS2_ADAPTER_HANDLE Mms2Adapter) { return STATUS_SUCCESS; }

NTSTATUS DxgkPnpEnableHotPlugDetection(PDXGKRNL_ADAPTER Target) { return STATUS_SUCCESS; }
NTSTATUS DxgkVidMmInitializeAdapter(PDXGKRNL_ADAPTER Target) { return STATUS_SUCCESS; }
NTSTATUS VidSchInitialize(PDXGKRNL_ADAPTER Target) { return STATUS_SUCCESS; }
NTSTATUS DxgkCreatePagingSystemContext(PDXGKRNL_ADAPTER Target) { return STATUS_SUCCESS; }
VOID DxgkAcpiEventsStart(PDXGKRNL_ADAPTER Target) { }
ULONG DxgkCapsCoreDriverCapsSize(ULONG InterfaceVersion) { return sizeof(DXGK_DRIVERCAPS); }
ULONG DxgkCapsCorePhysicalAdapterCapsSize(ULONG InterfaceVersion) { return sizeof(DXGK_PHYSICALADAPTERCAPS); }
VOID DxgkReinitializeAdapterRundown(PDXGKRNL_ADAPTER Target) { }
NTSTATUS DxgkpInitializeBlockList(PDXGKRNL_ADAPTER Target, ULONG WddmVersion) { return STATUS_SUCCESS; }

NTSTATUS DxgkpMms2StartAdapter(DXGMMS2_ADAPTER_HANDLE Mms2Adapter, ULONG MiniportDdiVersion, ULONG RequestedWddmVersion, ULONG NodeCount,
                               ULONG SegmentCount, ULONG AdapterFlags, ULONG SchedulingCaps, PULONGLONG EnabledSubsystems,
                               PULONG HighestCompleteWddmVersion, PBOOLEAN ProviderStarted)
{
    *EnabledSubsystems = DXGMMS2_SUBSYSTEM_SCHEDULER | DXGMMS2_SUBSYSTEM_VIDMM;
    *HighestCompleteWddmVersion = RequestedWddmVersion;
    *ProviderStarted = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS DxgkpMms2QueryVidMmInterface(DXGMMS2_ADAPTER_HANDLE Mms2Adapter, DXGMMS2_VIDMM_INTERFACE_V1 *VidMm) { return STATUS_SUCCESS; }
NTSTATUS DxgkpMms2QuerySchedulerInterface(DXGMMS2_ADAPTER_HANDLE Mms2Adapter, DXGMMS2_SCHEDULER_INTERFACE_V1 *Scheduler) { return STATUS_SUCCESS; }
NTSTATUS DxgkpMms2QueryContextStreamInterface(DXGMMS2_ADAPTER_HANDLE Mms2Adapter, DXGMMS2_CONTEXT_STREAM_INTERFACE_V1 *Stream) { return STATUS_SUCCESS; }
NTSTATUS DxgkVidMmPublishSegments(PDXGKRNL_ADAPTER Target) { return STATUS_SUCCESS; }

static NTSTATUS NTAPI ResetFenceIdentities(DXGMMS2_SCHEDULER_TIMELINE_HANDLE Handle, ULONG Generation)
{
    IdentityResets++;
    HOST_CHECK_MSG(PoolsPrepared == 0, "the start forgets the paging work it already submitted");
    return STATUS_SUCCESS;
}

NTSTATUS DxgkpMms2QuerySchedulerTimeline(DXGMMS2_ADAPTER_HANDLE Mms2Adapter, DXGMMS2_SCHEDULER_TIMELINE_INTERFACE_V1 *Timeline)
{
    Timeline->NodeCount = 1;
    Timeline->ResetFenceIdentities = ResetFenceIdentities;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY QueryAdapterInfo(const HANDLE Context, const DXGKARG_QUERYADAPTERINFO *Query)
{
    PDXGK_DRIVERCAPS Caps = Query->pOutputData;

    if (Query->Type != DXGKQAITYPE_DRIVERCAPS)
        return STATUS_NOT_SUPPORTED;
    Caps->WDDMVersion = DXGKDDI_WDDMv2;
    Caps->HighestAcceptableAddress.QuadPart = -1;
    return STATUS_SUCCESS;
}

NTSTATUS DxgkGpuVaInitializePageTablePool(PDXGKRNL_ADAPTER Started)
{
    PoolsPrepared++;
    HOST_CHECK_MSG(Started->TdrCompletionNotificationsEnabled != 0, "the miniport gets paging work while its completion reports stop the system");
    return STATUS_SUCCESS;
}

int main(void)
{
    NTSTATUS Status;

    PsInitialSystemProcess = PsGetCurrentProcess();
    Miniport.InitData.s.DxgkDdiStartDevice = StartMiniport;
    Miniport.InitData.s.DxgkDdiStopDevice = StopMiniport;
    Miniport.InitData.s.DxgkDdiLinkDevice = LinkMiniport;
    Miniport.InitData.s.DxgkDdiRemoveDevice = RemoveMiniport;
    Miniport.InitData.s.DxgkDdiQueryAdapterInfo = QueryAdapterInfo;
    Start();
    Adapter->State = DxgkAdapterStateStopped;
    Adapter->MiniportDeviceStopped = FALSE;
    Adapter->TdrCompletionNotificationsEnabled = 0;
    RtlInitUnicodeString(&Adapter->DeviceInterfaceName, L"\\\\?\\Adapter");
    Status = DxgkAdapterStart(Adapter, NULL, NULL);
    HOST_CHECK_MSG(IdentityResets == 1, "the start reset the submission identities %u times", (unsigned)IdentityResets);
    HOST_CHECK_MSG(Status == STATUS_SUCCESS && Adapter->State == DxgkAdapterStateStarted, "the adapter did not start, 0x%08x", (unsigned)Status);
    HOST_CHECK_MSG(PoolsPrepared == 1, "the start prepared the page tables %u times", (unsigned)PoolsPrepared);

    LinkStatus = STATUS_UNSUCCESSFUL;
    Status = DxgkpAddDevice(&GraphicsDriver, &Pdo);
    HOST_CHECK_MSG(Status == STATUS_UNSUCCESSFUL && Miniport.AdapterCount == 1, "a failed DxgkDdiLinkDevice left the adapter, 0x%08x",
                   (unsigned)Status);
    HOST_CHECK_MSG(Links == 2 && Removals == 1, "a failed DxgkDdiLinkDevice removed the device %u times", (unsigned)Removals);
    return HOST_CHECK_DONE();
}
