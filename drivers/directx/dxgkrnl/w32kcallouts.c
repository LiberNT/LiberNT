/*
 * PROJECT:     LiberNT WDDM DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The callouts the graphics kernel hands the window manager
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "dxgkrnl_private.h"
#include "pnp.h"
#include "vidpn.h"
#include "w32kcallouts.h"

static LONG DxgkpUnmeasuredLogged[(98 + 31) / 32];
static volatile LONG DxgkpGlobalRawmode;

static
LONG
DxgkpHandOverUnmeasured(
    _In_ ULONG Slot,
    _In_z_ PCSTR Name)
{
    ASSERT(Slot < 98);
    ASSERT(Name != NULL);

    if (!InterlockedBitTestAndSet(&DxgkpUnmeasuredLogged[Slot / 32], Slot % 32))
        DXGKRNL_WARN("win32k hand-over callout %lu %s has no measured argument list\n", Slot, Name);
    return STATUS_NOT_SUPPORTED;
}

/* FIXME: the argument lists of these callouts are unmeasured; they answer STATUS_NOT_SUPPORTED until they are */
#define DXGKP_HANDOVER_UNMEASURED(Slot, Name, WindowsName) \
    LONG __cdecl DxgkpHandOver##Name(VOID) \
    { \
        return DxgkpHandOverUnmeasured(Slot, WindowsName); \
    }

DXGKP_HANDOVER_UNMEASURED(21, AugmentCdsj, "DxgkAugmentCdsj")
DXGKP_HANDOVER_UNMEASURED(22, GetPresentHistoryReadyEvent, "DxgkGetPresentHistoryReadyEvent")
DXGKP_HANDOVER_UNMEASURED(23, GetDisplayConfigBufferSizes, "DxgkGetDisplayConfigBufferSizes")
DXGKP_HANDOVER_UNMEASURED(24, QueryDisplayConfig, "DxgkQueryDisplayConfig")
DXGKP_HANDOVER_UNMEASURED(28, DisplayConfigDeviceInfo, "DxgkDisplayConfigDeviceInfo")
DXGKP_HANDOVER_UNMEASURED(29, GetAdapterDeviceDesc, "DxgkGetAdapterDeviceDesc")
DXGKP_HANDOVER_UNMEASURED(30, GetMonitorInternalInfo, "DxgkGetMonitorInternalInfo")
DXGKP_HANDOVER_UNMEASURED(36, GetAdapterDefaultScaling, "DxgkGetAdapterDefaultScaling")
DXGKP_HANDOVER_UNMEASURED(37, ConvertDisplayConfigCScalingToDdiScaling, "DxgkConvertDisplayConfigCScalingToDdiScaling")
DXGKP_HANDOVER_UNMEASURED(40, QueryModeListCacheLuid, "DxgkQueryModeListCacheLuid")
DXGKP_HANDOVER_UNMEASURED(46, GetAdapter, "DxgkGetAdapter")
DXGKP_HANDOVER_UNMEASURED(47, ReleaseAdapter, "DxgkReleaseAdapter")
DXGKP_HANDOVER_UNMEASURED(51, CddVerifyCddDevMode, "DxgkCddVerifyCddDevMode")
DXGKP_HANDOVER_UNMEASURED(60, GetProcessInterferenceCount, "DxgkGetProcessInterferenceCount")
DXGKP_HANDOVER_UNMEASURED(61, GetGpuUsageStatistics, "DxgkGetGpuUsageStatistics")
DXGKP_HANDOVER_UNMEASURED(62, UpdateGdiInfo, "DxgkUpdateGdiInfo")
DXGKP_HANDOVER_UNMEASURED(63, SetPresenterViewMode, "DxgkSetPresenterViewMode")
DXGKP_HANDOVER_UNMEASURED(64, GetPresenterViewMode, "DxgkGetPresenterViewMode")
DXGKP_HANDOVER_UNMEASURED(66, ConvertLegacyQDCAdapterAndIdToActual, "DxgkConvertLegacyQDCAdapterAndIdToActual")
DXGKP_HANDOVER_UNMEASURED(67, DisplayOnOff, "DxgkDisplayOnOff")
DXGKP_HANDOVER_UNMEASURED(71, CopyPathsModality, "DxgkCopyPathsModality")
DXGKP_HANDOVER_UNMEASURED(72, ApplyCdsjToPathsModality, "DxgkApplyCdsjToPathsModality")
DXGKP_HANDOVER_UNMEASURED(75, GetDpiOverrideForSource, "DxgkGetDpiOverrideForSource")
DXGKP_HANDOVER_UNMEASURED(76, GetLegacyDpiInfo, "DxgkGetLegacyDpiInfo")
DXGKP_HANDOVER_UNMEASURED(77, Win32kSetPointerPosition, "DxgkWin32kSetPointerPosition")
DXGKP_HANDOVER_UNMEASURED(78, Win32kSetPointerShape, "DxgkWin32kSetPointerShape")
DXGKP_HANDOVER_UNMEASURED(81, GetMonitorEdid, "DxgkGetMonitorEdid")
DXGKP_HANDOVER_UNMEASURED(82, ConvertPathsModalityToDisplayConfig, "DxgkConvertPathsModalityToDisplayConfig")
DXGKP_HANDOVER_UNMEASURED(83, ConvertDisplayConfigToDevMode, "DxgkConvertDisplayConfigToDevMode")
DXGKP_HANDOVER_UNMEASURED(84, DDisplayEnumInternal, "DxgkDDisplayEnumInternal")
DXGKP_HANDOVER_UNMEASURED(85, GetMonitorDisplayId, "DxgkGetMonitorDisplayId")
DXGKP_HANDOVER_UNMEASURED(86, EnumerateModesForPathsModality, "DxgkEnumerateModesForPathsModality")
DXGKP_HANDOVER_UNMEASURED(93, GetWddmRemoteSessionGdiViewRange, "DxgkGetWddmRemoteSessionGdiViewRange")
DXGKP_HANDOVER_UNMEASURED(94, GetVirtualRefreshRateInfo, "DxgkGetVirtualRefreshRateInfo")

/* TODO: the GPU work of a frozen process is not held back while it is frozen */
VOID
__cdecl
DxgkpHandOverNotifyProcessFreezeCallout(
    _In_ PEPROCESS Process)
{
    ASSERT(Process != NULL);
}

VOID
__cdecl
DxgkpHandOverNotifyProcessThawCallout(
    _In_ PEPROCESS Process)
{
    ASSERT(Process != NULL);
}

LONG
__cdecl
DxgkpHandOverOpenAdapter(
    _Inout_ PDXGKP_WIN32K_OPEN_ADAPTER Open)
{
    D3DDDI_VIDEO_PRESENT_SOURCE_ID SourceId;
    PDXGKRNL_ADAPTER Adapter;
    D3DKMT_HANDLE Handle = 0;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Open != NULL);

    Open->hAdapter = 0;
    RtlZeroMemory(&Open->AdapterLuid, sizeof(Open->AdapterLuid));
    Open->VidPnSourceId = D3DDDI_ID_UNINITIALIZED;
    if (Open->DisplayDevice == NULL)
        return STATUS_INVALID_PARAMETER;

    Status = DxgkDisplayResolveDeviceObject(Open->DisplayDevice, &Adapter, &SourceId);
    if (!NT_SUCCESS(Status))
        return Status;
    ASSERT(Adapter != NULL);

    Status = DxgkCreateAdapterHandle(Adapter, PsGetCurrentProcess(), &Handle);
    if (NT_SUCCESS(Status))
    {
        ASSERT(Handle != 0);
        Open->hAdapter = Handle;
        Open->AdapterLuid = Adapter->AdapterLuid;
        Open->VidPnSourceId = SourceId;
    }
    DxgkDereferenceAdapter(Adapter);
    return Status;
}

/* FIXME: the third argument is unmeasured and ignored */
LONG
__cdecl
DxgkpHandOverEnumAdapters2Impl(
    _Inout_ D3DKMT_ENUMADAPTERS2 *Enum,
    _In_ KPROCESSOR_MODE BufferMode,
    _In_ UCHAR Unmeasured,
    _In_ KWAIT_REASON WaitReason)
{
    PAGED_CODE();
    UNREFERENCED_PARAMETER(Unmeasured);
    UNREFERENCED_PARAMETER(WaitReason);

    if (Enum == NULL)
        return STATUS_INVALID_PARAMETER;
    return DxgkW32kEnumAdapters2(Enum, BufferMode);
}

LONG
__cdecl
DxgkpHandOverCloseAdapterImpl(
    _In_ CONST D3DKMT_CLOSEADAPTER *Close,
    _In_ KPROCESSOR_MODE Mode)
{
    PAGED_CODE();
    UNREFERENCED_PARAMETER(Mode);

    if (Close == NULL)
        return STATUS_INVALID_PARAMETER;
    return DxgkCloseAdapter(Close);
}

LONG
__cdecl
DxgkpHandOverDestroyDevice(
    _In_ CONST D3DKMT_DESTROYDEVICE *Destroy)
{
    D3DKMT_DESTROYDEVICE Request;

    PAGED_CODE();

    if (Destroy == NULL)
        return STATUS_INVALID_PARAMETER;
    Request = *Destroy;
    return DxgkDestroyDevice(&Request);
}

LONG
__cdecl
DxgkpHandOverEscape(
    _In_ CONST D3DKMT_ESCAPE *Escape)
{
    PAGED_CODE();

    if (Escape == NULL)
        return STATUS_INVALID_PARAMETER;
    return DxgkEscape(Escape);
}

/* TODO: the present history of a process is not reclaimed through the window manager */
LONG
__cdecl
DxgkpHandOverCleanupPresentHistoryInternal(VOID)
{
    return STATUS_SUCCESS;
}

/* FIXME: the arguments are unmeasured; the owners the current process holds are released */
LONG
__cdecl
DxgkpHandOverReleaseProcessVidPnSourceOwners(VOID)
{
    PAGED_CODE();
    return DxgkVidPnReleaseProcessOwners(PsGetCurrentProcess());
}

LONG
__cdecl
DxgkpHandOverPollDisplayChildrenInternal(
    _In_ CONST D3DKMT_POLLDISPLAYCHILDREN *Poll)
{
    PAGED_CODE();

    if (Poll == NULL)
        return STATUS_INVALID_PARAMETER;
    return DxgkW32kPollDisplayChildren(Poll);
}

/* TODO: present history is not queued, so there is nothing to flush */
LONG
__cdecl
DxgkpHandOverFlushPresentHistory(VOID)
{
    return STATUS_SUCCESS;
}

static
ULONG
DxgkpCountActivePaths(VOID)
{
    PDXGKRNL_ADAPTER Started[MAX_ENUM_ADAPTERS];
    ULONG Count;
    ULONG Index;
    ULONG Paths = 0;

    PAGED_CODE();

    Count = DxgkReferenceStartedAdapters(Started, RTL_NUMBER_OF(Started));
    ASSERT(Count <= RTL_NUMBER_OF(Started));
    for (Index = 0; Index < Count; Index++)
    {
        Paths += DxgkVidPnSnapshotActivePaths(Started[Index], NULL, 0);
        DxgkDereferenceAdapter(Started[Index]);
    }
    return Paths;
}

/* FIXME: the path records and the context and fourth arguments are unmeasured; each active path takes a record left zero */
LONG
__cdecl
DxgkpHandOverGetPathsModality(
    _In_ ULONG Flags,
    _Inout_ PDXGKP_PATHS_MODALITY Paths,
    _Inout_opt_ PVOID Context,
    _In_ ULONG_PTR Argument4,
    _In_ ULONG_PTR Argument5)
{
    ULONG Active;
    USHORT Count;

    PAGED_CODE();
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Argument4);
    UNREFERENCED_PARAMETER(Argument5);

    if (Paths == NULL)
        return STATUS_INVALID_PARAMETER;
    ASSERT(Paths->Count <= Paths->Capacity);

    if ((Flags & DXGKP_PATHS_MODALITY_QUERY_PERSISTED) != 0)
    {
        /* TODO: no topology is persisted, so a query of the persisted topology finds none */
        Paths->Count = 0;
        return STATUS_UNSUCCESSFUL;
    }

    Active = DxgkpCountActivePaths();
    Count = (USHORT)min(Active, (ULONG)Paths->Capacity);
    RtlZeroMemory((PUCHAR)Paths + DXGKP_PATHS_MODALITY_HEADER_SIZE, (SIZE_T)Paths->Capacity * DXGKP_PATH_MODALITY_SIZE);
    Paths->Count = Count;
    ASSERT(Paths->Count <= Paths->Capacity);
    return (Active <= Paths->Capacity) ? STATUS_SUCCESS : STATUS_BUFFER_TOO_SMALL;
}

/* FIXME: the path records are unmeasured, so a path set is taken as functional as it is */
LONG
__cdecl
DxgkpHandOverFunctionalizePathsModality(
    _In_ ULONG Flags,
    _Inout_ PDXGKP_PATHS_MODALITY Paths,
    _In_opt_ PVOID Context,
    _In_opt_ PVOID Result)
{
    PAGED_CODE();
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Result);

    if (Paths == NULL)
        return STATUS_INVALID_PARAMETER;
    ASSERT(Paths->Count <= Paths->Capacity);
    return STATUS_SUCCESS;
}

/* FIXME: the path records are unmeasured, so applying a path set keeps the committed topology */
LONG
__cdecl
DxgkpHandOverApplyPathsModality(
    _In_ ULONG Flags,
    _In_ PDXGKP_PATHS_MODALITY Paths,
    _In_opt_ PVOID Context,
    _In_ ULONG_PTR Argument4,
    _In_ ULONG_PTR Argument5,
    _In_ ULONG_PTR Argument6,
    _In_ ULONG_PTR Argument7,
    _In_opt_ PVOID Argument8,
    _In_ ULONG_PTR Argument9)
{
    PAGED_CODE();
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Argument4);
    UNREFERENCED_PARAMETER(Argument5);
    UNREFERENCED_PARAMETER(Argument6);
    UNREFERENCED_PARAMETER(Argument7);
    UNREFERENCED_PARAMETER(Argument8);
    UNREFERENCED_PARAMETER(Argument9);

    if (Paths == NULL)
        return STATUS_INVALID_PARAMETER;
    ASSERT(Paths->Count <= Paths->Capacity);
    return STATUS_SUCCESS;
}

LONG
__cdecl
DxgkpHandOverFinalizePathsModality(
    _In_ PDXGKP_PATHS_MODALITY Paths,
    _In_opt_ PVOID Context,
    _In_opt_ PVOID Result)
{
    PAGED_CODE();
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Result);

    if (Paths == NULL)
        return STATUS_INVALID_PARAMETER;
    ASSERT(Paths->Count <= Paths->Capacity);
    return STATUS_SUCCESS;
}

/* TODO: no display database keeps a persisted path set */
LONG
__cdecl
DxgkpHandOverPersistPathsModality(
    _In_ ULONG Flags,
    _In_ PDXGKP_PATHS_MODALITY Paths,
    _In_opt_ PVOID Context,
    _In_ ULONG_PTR Argument4)
{
    PAGED_CODE();
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Context);
    UNREFERENCED_PARAMETER(Argument4);

    if (Paths == NULL)
        return STATUS_INVALID_PARAMETER;
    ASSERT(Paths->Count <= Paths->Capacity);
    return STATUS_SUCCESS;
}

ULONG
__cdecl
DxgkpHandOverFreePathsModality(
    _In_opt_ PDXGKP_PATHS_MODALITY Paths)
{
    PAGED_CODE();

    if (Paths != NULL)
        ASSERT(Paths->Count <= Paths->Capacity);
    return 0;
}

/* TODO: no projection monitor is forced */
LONG
__cdecl
DxgkpHandOverHandleForceProjectionMonitor(VOID)
{
    return STATUS_SUCCESS;
}

/* TODO: the private mode data of the canonical display driver is not kept */
LONG
__cdecl
DxgkpHandOverUpdateCddDevmodeExtraData(VOID)
{
    return STATUS_SUCCESS;
}

/* TODO: display callouts are not batched */
LONG
__cdecl
DxgkpHandOverProcessDisplayCalloutBatch(VOID)
{
    return STATUS_SUCCESS;
}

/* TODO: a topology change is not bracketed as a transition */
LONG
__cdecl
DxgkpHandOverBeginTopologyTransition(VOID)
{
    return STATUS_SUCCESS;
}

LONG
__cdecl
DxgkpHandOverCompleteTopologyTransition(VOID)
{
    return STATUS_SUCCESS;
}

/* FIXME: the arguments are unmeasured; the primary is wanted while any adapter has a committed VidPN */
BOOLEAN
__cdecl
DxgkpHandOverNeedToEnableCddPrimary(VOID)
{
    PDXGKRNL_ADAPTER Started[MAX_ENUM_ADAPTERS];
    BOOLEAN Need = FALSE;
    ULONG Count;
    ULONG Index;

    PAGED_CODE();

    Count = DxgkReferenceStartedAdapters(Started, RTL_NUMBER_OF(Started));
    ASSERT(Count <= RTL_NUMBER_OF(Started));
    for (Index = 0; Index < Count; Index++)
    {
        if (Started[Index]->VidPnCommitted)
            Need = TRUE;
        DxgkDereferenceAdapter(Started[Index]);
    }
    return Need;
}

/* TODO: monitor connections are re-read only when a child reports a change */
LONG
__cdecl
DxgkpHandOverInvalidateMonitorConnections(VOID)
{
    return STATUS_SUCCESS;
}

/* Diagnostic entries are not recorded */
LONG
__cdecl
DxgkpHandOverWriteDiagEntry(
    _In_ struct _DXGK_DIAG_HEADER *Entry,
    _In_ ULONG64 Size)
{
    UNREFERENCED_PARAMETER(Entry);
    UNREFERENCED_PARAMETER(Size);
    return STATUS_SUCCESS;
}

BOOLEAN
__cdecl
DxgkpHandOverGetGlobalRawmodeFlag(VOID)
{
    return (BOOLEAN)(ReadAcquire(&DxgkpGlobalRawmode) != 0);
}

/* FIXME: the argument is unmeasured; it is taken as the flag itself */
LONG
__cdecl
DxgkpHandOverSetGlobalRawmodeFlag(
    _In_ BOOLEAN Rawmode)
{
    WriteRelease(&DxgkpGlobalRawmode, Rawmode ? 1 : 0);
    return STATUS_SUCCESS;
}

/* TODO: a session connecting or disconnecting does not move the displays it uses */
LONG
__cdecl
DxgkpHandOverSessionConnected(VOID)
{
    return STATUS_SUCCESS;
}

LONG
__cdecl
DxgkpHandOverPreSessionDisconnected(VOID)
{
    return STATUS_SUCCESS;
}

LONG
__cdecl
DxgkpHandOverSessionDisconnected(VOID)
{
    return STATUS_SUCCESS;
}

LONG
__cdecl
DxgkpHandOverSessionReconnected(VOID)
{
    return STATUS_SUCCESS;
}

/* TODO: a desktop switch does not change what the graphics kernel presents */
LONG
__cdecl
DxgkpHandOverDesktopSwitch(VOID)
{
    return STATUS_SUCCESS;
}

/* TODO: display status changes the window manager reports are not acted on */
LONG
__cdecl
DxgkpHandOverStatusChangeNotify(VOID)
{
    return STATUS_SUCCESS;
}

/* TODO: waits of a device are always ordered */
LONG
__cdecl
DxgkpHandOverEnableUnorderedWaitsForDevice(VOID)
{
    return STATUS_SUCCESS;
}

/* FIXME: the arguments are unmeasured; no source is taken to be owned by the compositor */
BOOLEAN
__cdecl
DxgkpHandOverIsVidPnSourceOwnerDwm(VOID)
{
    return FALSE;
}

/* FIXME: the arguments are unmeasured; the answer is for any source of any adapter */
BOOLEAN
__cdecl
DxgkpHandOverIsVidPnSourceOwnerExclusive(VOID)
{
    PAGED_CODE();
    return DxgkVidPnAnySourceExclusivelyOwned();
}

static
PDEVICE_OBJECT
DxgkpReferenceTargetMonitor(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId)
{
    PDEVICE_OBJECT Monitor = NULL;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    ASSERT(Adapter != NULL);

    KeAcquireSpinLock(&Adapter->ChildListLock, &OldIrql);
    for (Entry = Adapter->ChildListHead.Flink; Entry != &Adapter->ChildListHead; Entry = Entry->Flink)
    {
        PDXGK_CHILD_PDO_EXTENSION Child = CONTAINING_RECORD(Entry, DXGK_CHILD_PDO_EXTENSION, ListEntry);

        if (!Child->Present || Child->Descriptor.ChildUid != TargetId || Child->DeviceObject == NULL)
            continue;
        Monitor = Child->DeviceObject;
        ObReferenceObject(Monitor);
        break;
    }
    KeReleaseSpinLock(&Adapter->ChildListLock, OldIrql);
    return Monitor;
}

static
PDXGKRNL_ADAPTER
DxgkpReferenceAdapterByLuid(
    _In_ CONST LUID *AdapterLuid)
{
    PDXGKRNL_ADAPTER Started[MAX_ENUM_ADAPTERS];
    PDXGKRNL_ADAPTER Found = NULL;
    ULONG Count;
    ULONG Index;

    PAGED_CODE();
    ASSERT(AdapterLuid != NULL);

    Count = DxgkReferenceStartedAdapters(Started, RTL_NUMBER_OF(Started));
    ASSERT(Count <= RTL_NUMBER_OF(Started));
    for (Index = 0; Index < Count; Index++)
    {
        if (Found == NULL &&
            Started[Index]->AdapterLuid.LowPart == AdapterLuid->LowPart &&
            Started[Index]->AdapterLuid.HighPart == AdapterLuid->HighPart)
        {
            Found = Started[Index];
            continue;
        }
        DxgkDereferenceAdapter(Started[Index]);
    }
    return Found;
}

LONG
__cdecl
DxgkpHandOverGetMonitorDeviceObject(
    _In_ CONST LUID *AdapterLuid,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId,
    _Outptr_ PFILE_OBJECT *FileObject,
    _Outptr_ PDEVICE_OBJECT *DeviceObject)
{
    POBJECT_NAME_INFORMATION Name;
    PDXGKRNL_ADAPTER Adapter;
    PDEVICE_OBJECT Monitor;
    ULONG NameLength = 0;
    NTSTATUS Status;

    PAGED_CODE();

    if (AdapterLuid == NULL || FileObject == NULL || DeviceObject == NULL)
        return STATUS_INVALID_PARAMETER;
    *FileObject = NULL;
    *DeviceObject = NULL;

    Adapter = DxgkpReferenceAdapterByLuid(AdapterLuid);
    if (Adapter == NULL)
        return STATUS_INVALID_PARAMETER;
    Monitor = DxgkpReferenceTargetMonitor(Adapter, TargetId);
    DxgkDereferenceAdapter(Adapter);
    /* FIXME: the status for a target without a monitor is unmeasured */
    if (Monitor == NULL)
        return STATUS_GRAPHICS_INVALID_VIDEO_PRESENT_TARGET;

    Status = ObQueryNameString(Monitor, NULL, 0, &NameLength);
    if (Status != STATUS_INFO_LENGTH_MISMATCH || NameLength == 0)
    {
        ObDereferenceObject(Monitor);
        return NT_SUCCESS(Status) ? STATUS_OBJECT_NAME_NOT_FOUND : Status;
    }
    Name = ExAllocatePoolZero(PagedPool, NameLength, TAG_DXGK_DISPLAY);
    if (Name == NULL)
    {
        ObDereferenceObject(Monitor);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Status = ObQueryNameString(Monitor, Name, NameLength, &NameLength);
    ObDereferenceObject(Monitor);
    if (NT_SUCCESS(Status))
        Status = IoGetDeviceObjectPointer(&Name->Name, FILE_READ_ATTRIBUTES, FileObject, DeviceObject);
    ExFreePoolWithTag(Name, TAG_DXGK_DISPLAY);
    ASSERT(NT_SUCCESS(Status) || (*FileObject == NULL && *DeviceObject == NULL));
    return Status;
}

/* FIXME: the arguments are unmeasured; the current process is registered as its session's compositor */
LONG
__cdecl
DxgkpHandOverRegisterDwmProcess(VOID)
{
    PAGED_CODE();
    return DxgkW32kRegisterDwmProcess();
}

LONG
__cdecl
DxgkpHandOverGetSharedResourceAdapterLuid(
    _Inout_ D3DKMT_GETSHAREDRESOURCEADAPTERLUID *Query)
{
    PAGED_CODE();

    if (Query == NULL)
        return STATUS_INVALID_PARAMETER;
    return DxgkW32kGetSharedResourceAdapterLuid(Query);
}

/* FIXME: the getters are unmeasured; the object type comes back as the value */
POBJECT_TYPE
__cdecl
DxgkpHandOverGetSharedAllocationObjectType(VOID)
{
    return DxgkSharedResourceType();
}

POBJECT_TYPE
__cdecl
DxgkpHandOverGetSharedSyncObjectType(VOID)
{
    return DxgkSyncSharedObjectType();
}

/* TODO: there is no display manager, so it has no object type */
POBJECT_TYPE
__cdecl
DxgkpHandOverGetDisplayManagerObjectType(VOID)
{
    return NULL;
}

/* TODO: process status changes are not tracked */
VOID
__cdecl
DxgkpHandOverSetProcessStatus(
    _In_ struct _D3DKMT_PROCESS_STATUS_INTERNAL *Status)
{
    ASSERT(Status != NULL);
}

BOOLEAN
__cdecl
DxgkpHandOverIsVirtualizationDisabledForTarget(VOID)
{
    return FALSE;
}

/* FIXME: the arguments are unmeasured; no source is taken to be in a hardware clone */
BOOLEAN
__cdecl
DxgkpHandOverIsSourceInHardwareClone(VOID)
{
    return FALSE;
}

/* TODO: the lock screen does not change what the graphics kernel presents */
LONG
__cdecl
DxgkpHandOverProcessLockScreen(VOID)
{
    return STATUS_SUCCESS;
}

/* TODO: no per-monitor DPI override is kept */
LONG
__cdecl
DxgkpHandOverUpdateDpiInfoForNewOverride(VOID)
{
    return STATUS_SUCCESS;
}

LONG
__cdecl
DxgkpHandOverInitializeDpi(VOID)
{
    return STATUS_SUCCESS;
}

BOOLEAN
__cdecl
DxgkpHandOverGetUseHWGPUInRemoteSession(VOID)
{
    return FALSE;
}

/* TODO: D3 requests of the adapters are not held back */
LONG
__cdecl
DxgkpHandOverChangeD3RequestsState(VOID)
{
    return STATUS_SUCCESS;
}

/* Live dumps are not taken */
LONG
__cdecl
DxgkpHandOverCreateLiveDumpWithWdLogs(
    _In_ ULONG BugCheckCode,
    _In_ ULONG_PTR Parameter1,
    _In_ ULONG_PTR Parameter2,
    _In_ ULONG_PTR Parameter3,
    _In_ ULONG_PTR Parameter4,
    _In_ ULONG Flags)
{
    UNREFERENCED_PARAMETER(BugCheckCode);
    UNREFERENCED_PARAMETER(Parameter1);
    UNREFERENCED_PARAMETER(Parameter2);
    UNREFERENCED_PARAMETER(Parameter3);
    UNREFERENCED_PARAMETER(Parameter4);
    UNREFERENCED_PARAMETER(Flags);
    return STATUS_SUCCESS;
}

/* TODO: there is no display manager, so no handle names one of its objects */
LONG
__cdecl
DxgkpHandOverDispMgrReferenceObjectByHandle(VOID)
{
    return STATUS_INVALID_HANDLE;
}

BOOLEAN
__cdecl
DxgkpHandOverDispMgrIsTargetOwned(VOID)
{
    return FALSE;
}

/* TODO: the display state is not checked against the window manager's */
LONG
__cdecl
DxgkpHandOverCheckDisplayState(VOID)
{
    return STATUS_SUCCESS;
}

/* TODO: kernel display policies are accepted and not kept */
LONG
__cdecl
DxgkpHandOverSetKernelDisplayPolicy(
    _In_ ULONG Policy,
    _In_ LONG Enable)
{
    UNREFERENCED_PARAMETER(Policy);
    UNREFERENCED_PARAMETER(Enable);
    return STATUS_SUCCESS;
}

/* TODO: there is no display broker to take the message */
LONG
__cdecl
DxgkpHandOverSendDisplayBrokerMessage(
    _In_ ULONG Flags,
    _In_ struct _PORT_MESSAGE *Message,
    _In_opt_ struct _ALPC_MESSAGE_ATTRIBUTES *SendAttributes,
    _Out_opt_ struct _PORT_MESSAGE *Reply,
    _Inout_opt_ PULONG64 ReplyLength,
    _Out_opt_ struct _ALPC_MESSAGE_ATTRIBUTES *ReplyAttributes,
    _In_opt_ PLARGE_INTEGER Timeout)
{
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Message);
    UNREFERENCED_PARAMETER(SendAttributes);
    UNREFERENCED_PARAMETER(Reply);
    UNREFERENCED_PARAMETER(ReplyLength);
    UNREFERENCED_PARAMETER(ReplyAttributes);
    UNREFERENCED_PARAMETER(Timeout);
    return STATUS_NOT_SUPPORTED;
}

/* FIXME: the hash layout is unmeasured, so no monitor hash is given */
LONG
__cdecl
DxgkpHandOverGetMonitorHash(
    _In_ LUID AdapterLuid,
    _In_ D3DDDI_VIDEO_PRESENT_TARGET_ID TargetId,
    _Inout_ PULONG HashSize,
    _Out_opt_ struct D3DKMT_HASH *Hash)
{
    UNREFERENCED_PARAMETER(AdapterLuid);
    UNREFERENCED_PARAMETER(TargetId);
    UNREFERENCED_PARAMETER(HashSize);
    UNREFERENCED_PARAMETER(Hash);
    return DxgkpHandOverUnmeasured(95, "DxgkGetMonitorHash");
}

/* TODO: display configuration answers are not cached */
LONG
__cdecl
DxgkpHandOverLogAndUpdateQDCCacheForDatabaseQuery(
    _In_ ULONG Flags,
    _In_ LONG Status,
    _In_ ULONG Argument3,
    _In_ ULONG Argument4,
    _In_ ULONG PathCount,
    _In_opt_ struct DISPLAYCONFIG_PATH_INFO_INTERNAL *Paths,
    _In_ ULONG Topology,
    _In_ ULONG64 Argument8)
{
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Status);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    UNREFERENCED_PARAMETER(PathCount);
    UNREFERENCED_PARAMETER(Paths);
    UNREFERENCED_PARAMETER(Topology);
    UNREFERENCED_PARAMETER(Argument8);
    return STATUS_SUCCESS;
}

/* FIXME: the status of a cache miss is unmeasured; nothing is cached, so every query misses */
LONG
__cdecl
DxgkpHandOverQueryDatabaseFromQDCCache(
    _In_ ULONG Flags,
    _Inout_ PULONG PathCount,
    _Out_opt_ struct DISPLAYCONFIG_PATH_INFO_INTERNAL *Paths,
    _Out_opt_ PULONG Topology,
    _Out_opt_ PULONG Argument5)
{
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(PathCount);
    UNREFERENCED_PARAMETER(Paths);
    UNREFERENCED_PARAMETER(Topology);
    UNREFERENCED_PARAMETER(Argument5);
    return STATUS_NOT_FOUND;
}
