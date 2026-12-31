/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Full (non-DOD) WDDM test miniport declaring the 0xF000 family
 *              base and driving it through the real DxgkInitialize against the
 *              live dxgkrnl, to prove the miniport allow-list admits the base
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <windef.h>
#include <dispmprt.h>
#include <debug.h>

DRIVER_INITIALIZE DriverEntry;

/* No DXGKDDI_INTERFACE_VERSION_* KMD constant names this value; it is the
 * published WDDM 3.0 family base (psdk/d3dukmdt.h:139-140, on the UMD side)
 * that nvlddmkm writes into DRIVER_INITIALIZATION_DATA.Version on Windows 11
 * (issue #3639) and that dxgkrnl already maps to 3.0 (object_core.c:204). The
 * fix under test is the matching case in sdk/lib/drivers/displib/displib.c. */
#define T007_DECLARED_INTERFACE_VERSION 0xF000u

#define STATUS_REVISION_MISMATCH_LITERAL ((NTSTATUS)0xC0000028L)

static WCHAR ServicePath[260];
static ULONG MiniportContext;
static volatile LONG DriverCapsQueries;
static volatile LONG SubmitCount;
static volatile LONG PresentCount;

/* Local video-memory segment advertised through QUERYSEGMENT4 so the live
 * dxgmms2 finishes DxgkVidMmInitializeAdapter instead of rolling the adapter
 * start back (vidmm.c:5992-5995, adapter.c:15856-15862). Backed by a single
 * contiguous, physically-addressable block; the fixture never DMA into it, it
 * only needs the placement facts the kernel validates at vidmm.c:6169-6188. */
#define T007_SEGMENT_SIZE (2u * 1024u * 1024u)
static PVOID SegVirtualAddress;
static PHYSICAL_ADDRESS SegPhysicalAddress;

static VOID RecordValue(PCWSTR Name, ULONG Value)
{
    RtlWriteRegistryValue(RTL_REGISTRY_ABSOLUTE, ServicePath, Name, REG_DWORD, &Value, sizeof(Value));
}

static VOID SaveServicePath(PUNICODE_STRING RegistryPath)
{
    if (RegistryPath->Length >= sizeof(ServicePath))
        return;
    RtlCopyMemory(ServicePath, RegistryPath->Buffer, RegistryPath->Length);
    ServicePath[RegistryPath->Length / sizeof(WCHAR)] = UNICODE_NULL;
}

static NTSTATUS APIENTRY MpAddDevice(_In_ PDEVICE_OBJECT PhysicalDeviceObject, _Out_ PVOID *MiniportDeviceContext)
{
    UNREFERENCED_PARAMETER(PhysicalDeviceObject);

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(MiniportDeviceContext != NULL);
    *MiniportDeviceContext = &MiniportContext;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpStartDevice(_In_ PVOID MiniportDeviceContext, _In_ PDXGK_START_INFO DxgkStartInfo,
                                       _In_ PDXGKRNL_INTERFACE DxgkInterface, _Out_ PULONG NumberOfVideoPresentSources,
                                       _Out_ PULONG NumberOfChildren)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(DxgkStartInfo);

    /* StartDevice runs at PASSIVE_LEVEL and is where the miniport reports its
     * topology; reaching it at all already proves the real DxgkInitialize
     * accepted 0xF000 and registered this driver with the live dxgkrnl. */
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(DxgkInterface != NULL);
    ASSERT(DxgkInterface->DxgkCbAcquirePostDisplayOwnership != NULL);

    InterlockedExchange(&DriverCapsQueries, 0);
    InterlockedExchange(&SubmitCount, 0);
    InterlockedExchange(&PresentCount, 0);

    /* A non-DOD miniport takes over the post framebuffer here, which is what
     * lets dxgmms2 treat the adapter as a real display owner. Record only the
     * status: a synthetic fixture has no firmware framebuffer to read. */
    if (DxgkInterface->DxgkCbAcquirePostDisplayOwnership != NULL &&
        DxgkInterface->DeviceHandle != NULL)
    {
        DXGK_DISPLAY_INFORMATION DisplayInfo;
        NTSTATUS OwnershipStatus;
        RtlZeroMemory(&DisplayInfo, sizeof(DisplayInfo));
        OwnershipStatus = DxgkInterface->DxgkCbAcquirePostDisplayOwnership(
                              DxgkInterface->DeviceHandle, &DisplayInfo);
        DPRINT1("T007 StartDevice: DxgkCbAcquirePostDisplayOwnership -> 0x%08lx\n",
                (ULONG)OwnershipStatus);
        RecordValue(L"AcquirePostStatus", (ULONG)OwnershipStatus);
    }

    *NumberOfVideoPresentSources = 1;
    *NumberOfChildren = 1;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpStopDevice(_In_ PVOID MiniportDeviceContext)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpRemoveDevice(_In_ PVOID MiniportDeviceContext)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpDispatchIoRequest(_In_ PVOID MiniportDeviceContext, _In_ ULONG VidPnSourceId,
                                             _In_ PVIDEO_REQUEST_PACKET VideoRequestPacket)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(VidPnSourceId);

    ASSERT(VideoRequestPacket != NULL);
    if (VideoRequestPacket->StatusBlock != NULL)
    {
        VideoRequestPacket->StatusBlock->Status = STATUS_NOT_SUPPORTED;
        VideoRequestPacket->StatusBlock->Information = 0;
    }
    return STATUS_NOT_SUPPORTED;
}

static NTSTATUS APIENTRY MpSetPowerState(_In_ PVOID MiniportDeviceContext, _In_ ULONG DeviceUid,
                                         _In_ DEVICE_POWER_STATE DevicePowerState, _In_ POWER_ACTION ActionType)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(DeviceUid);
    UNREFERENCED_PARAMETER(DevicePowerState);
    UNREFERENCED_PARAMETER(ActionType);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpQueryChildRelations(_In_ PVOID MiniportDeviceContext,
                                               _Out_ PDXGK_CHILD_DESCRIPTOR ChildRelations,
                                               _In_ ULONG ChildRelationsSize)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);

    if (ChildRelationsSize < sizeof(DXGK_CHILD_DESCRIPTOR))
        return STATUS_BUFFER_TOO_SMALL;
    RtlZeroMemory(ChildRelations, sizeof(ChildRelations[0]));
    ChildRelations[0].ChildDeviceType = TypeVideoOutput;
    ChildRelations[0].ChildCapabilities.Type.VideoOutput.InterfaceTechnology = D3DKMDT_VOT_OTHER;
    ChildRelations[0].ChildCapabilities.Type.VideoOutput.MonitorOrientationAwareness = D3DKMDT_MOA_NONE;
    ChildRelations[0].ChildCapabilities.Type.VideoOutput.SupportsSdtvModes = FALSE;
    ChildRelations[0].ChildCapabilities.HpdAwareness = HpdAwarenessAlwaysConnected;
    ChildRelations[0].ChildUid = 0;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpQueryChildStatus(_In_ PVOID MiniportDeviceContext, _Inout_ PDXGK_CHILD_STATUS ChildStatus,
                                            _In_ BOOLEAN NonDestructiveOnly)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(NonDestructiveOnly);

    if (ChildStatus->ChildUid != 0)
        return STATUS_INVALID_PARAMETER;
    switch (ChildStatus->Type)
    {
        case StatusConnection:
            ChildStatus->HotPlug.Connected = TRUE;
            return STATUS_SUCCESS;
        case StatusRotation:
            ChildStatus->Rotation.Angle = 0;
            return STATUS_SUCCESS;
        default:
            return STATUS_NOT_SUPPORTED;
    }
}

static NTSTATUS APIENTRY MpQueryDeviceDescriptor(_In_ PVOID MiniportDeviceContext, _In_ ULONG ChildUid,
                                                 _Inout_ PDXGK_DEVICE_DESCRIPTOR DeviceDescriptor)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(ChildUid);
    UNREFERENCED_PARAMETER(DeviceDescriptor);
    return STATUS_MONITOR_NO_MORE_DESCRIPTOR_DATA;
}

static NTSTATUS APIENTRY MpQueryAdapterInfo(IN_CONST_HANDLE hAdapter,
                                            IN_CONST_PDXGKARG_QUERYADAPTERINFO pQueryAdapterInfo)
{
    DXGK_DRIVERCAPS *Caps;

    UNREFERENCED_PARAMETER(hAdapter);

    ASSERT(pQueryAdapterInfo != NULL);
    switch (pQueryAdapterInfo->Type)
    {
        case DXGKQAITYPE_DRIVERCAPS:
            /* Windows 11 sizes the caps buffer by the declared DDI version; for
             * a WDDM 3.0 selector (0xF000) that size is 0x250 (object_core.c
             * DxgkCapsCoreDriverCapsSize). Filling it is the "caps preenchidos"
             * half of the gate-6 contract. */
            if (pQueryAdapterInfo->OutputDataSize < FIELD_OFFSET(DXGK_DRIVERCAPS, HybridDiscrete))
                return STATUS_BUFFER_TOO_SMALL;
            ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
            Caps = pQueryAdapterInfo->pOutputData;
            ASSERT(Caps != NULL);
            {
                ULONG Fill = pQueryAdapterInfo->OutputDataSize;
                if (Fill > sizeof(*Caps))
                    Fill = (ULONG)sizeof(*Caps);
                RtlZeroMemory(Caps, Fill);
            }
            Caps->HighestAcceptableAddress.QuadPart = -1;
            Caps->MaxPointerWidth = 64;
            Caps->MaxPointerHeight = 64;
            Caps->PointerCaps.Monochrome = 1;
            Caps->PointerCaps.Color = 1;
            Caps->PointerCaps.MaskedColor = 1;
            Caps->SupportNonVGA = TRUE;
            Caps->SupportSmoothRotation = TRUE;
            Caps->WDDMVersion = DXGKDDI_WDDMv3_0;
            RecordValue(L"DriverCapsQueries", (ULONG)InterlockedIncrement(&DriverCapsQueries));
            return STATUS_SUCCESS;

        case DXGKQAITYPE_DISPLAY_DRIVERCAPS_EXTENSION:
            if (pQueryAdapterInfo->OutputDataSize < sizeof(DXGK_DISPLAY_DRIVERCAPS_EXTENSION))
                return STATUS_BUFFER_TOO_SMALL;
            RtlZeroMemory(pQueryAdapterInfo->pOutputData, sizeof(DXGK_DISPLAY_DRIVERCAPS_EXTENSION));
            return STATUS_SUCCESS;

        case DXGKQAITYPE_QUERYSEGMENT4: {
            /* WDDM 2.0+ drivers are queried with SEG4 (vidmm.c:5926 UsingSeg4).
             * Two passes, exactly as hdgfx_wddm.c:59-94 and powervr.c:414 do:
             * the discovery pass (pSegmentDescriptor == NULL) publishes the
             * count and stride, the fill pass writes one local segment. */
            PDXGK_QUERYSEGMENTOUT4 Out = pQueryAdapterInfo->pOutputData;
            PDXGK_SEGMENTDESCRIPTOR4 Desc;

            if (Out == NULL)
                return STATUS_INVALID_PARAMETER;
            if (pQueryAdapterInfo->OutputDataSize < sizeof(*Out))
                return STATUS_BUFFER_TOO_SMALL;
            if (SegVirtualAddress == NULL)
                return STATUS_INSUFFICIENT_RESOURCES;

            if (Out->pSegmentDescriptor == NULL)
            {
                DPRINT1("T007 QueryAdapterInfo: QUERYSEGMENT4 discovery pass\n");
                Out->NbSegment = 1;
                Out->PagingBufferSegmentId = 0; /* paging buffer lives in system memory */
                Out->PagingBufferSize = 64 * 1024;
                Out->PagingBufferPrivateDataSize = 0;
                Out->SegmentDescriptorStride = sizeof(DXGK_SEGMENTDESCRIPTOR4);
                return STATUS_SUCCESS;
            }
            if (Out->NbSegment < 1 || Out->SegmentDescriptorStride < sizeof(DXGK_SEGMENTDESCRIPTOR4))
                return STATUS_INVALID_PARAMETER;

            DPRINT1("T007 QueryAdapterInfo: QUERYSEGMENT4 fill pass\n");
            Desc = (PDXGK_SEGMENTDESCRIPTOR4)Out->pSegmentDescriptor;
            RtlZeroMemory(Desc, sizeof(*Desc));
            Desc->Flags.CpuVisible = 1;
            Desc->Flags.PopulatedFromSystemMemory = 1;
            Desc->Flags.LocalBudgetGroup = 1;
            Desc->BaseAddress = SegPhysicalAddress;
            Desc->CpuTranslatedAddress = SegPhysicalAddress;
            Desc->Size = T007_SEGMENT_SIZE;
            Desc->CommitLimit = T007_SEGMENT_SIZE;
            return STATUS_SUCCESS;
        }

        default:
            return STATUS_NOT_SUPPORTED;
    }
}

static NTSTATUS APIENTRY MpSetPointerPosition(IN_CONST_HANDLE hAdapter,
                                              IN_CONST_PDXGKARG_SETPOINTERPOSITION pSetPointerPosition)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pSetPointerPosition);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpSetPointerShape(IN_CONST_HANDLE hAdapter, IN_CONST_PDXGKARG_SETPOINTERSHAPE pSetPointerShape)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pSetPointerShape);
    return STATUS_NOT_SUPPORTED;
}

static NTSTATUS APIENTRY MpEscape(IN_CONST_HANDLE hAdapter, IN_CONST_PDXGKARG_ESCAPE pEscape)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pEscape);
    return STATUS_NOT_SUPPORTED;
}

static NTSTATUS APIENTRY MpCreateDevice(IN_CONST_HANDLE hAdapter, INOUT_PDXGKARG_CREATEDEVICE pCreateDevice)
{
    UNREFERENCED_PARAMETER(hAdapter);

    ASSERT(pCreateDevice != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    DPRINT1("T007: DxgkDdiCreateDevice reached\n");
    /* A render device is what the submit/present path is opened on. Hand back a
     * distinct, stable handle so dxgmms2 can address it. */
    pCreateDevice->hDevice = (HANDLE)&MiniportContext;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpDestroyDevice(IN_CONST_HANDLE hDevice)
{
    UNREFERENCED_PARAMETER(hDevice);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpCreateAllocation(IN_CONST_HANDLE hDevice, INOUT_PDXGKARG_CREATEALLOCATION pCreateAlloc)
{
    UNREFERENCED_PARAMETER(hDevice);

    ASSERT(pCreateAlloc != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    DPRINT1("T007: DxgkDdiCreateAllocation reached (Num=%lu)\n", (ULONG)pCreateAlloc->NumAllocations);
    /* Accept the test allocation and return a stable handle for it so the
     * present that follows can reference it. */
    if (pCreateAlloc->pAllocationInfo != NULL && pCreateAlloc->NumAllocations >= 1)
        pCreateAlloc->pAllocationInfo[0].hAllocation = (HANDLE)((ULONG_PTR)&MiniportContext + 1);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpDestroyAllocation(IN_CONST_HANDLE hDevice, IN_CONST_PDXGKARG_DESTROYALLOCATION pDestroyAlloc)
{
    UNREFERENCED_PARAMETER(hDevice);
    UNREFERENCED_PARAMETER(pDestroyAlloc);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpCreateContext(IN_CONST_HANDLE hDevice, INOUT_PDXGKARG_CREATECONTEXT pCreateContext)
{
    UNREFERENCED_PARAMETER(hDevice);

    ASSERT(pCreateContext != NULL);
    DPRINT1("T007: DxgkDdiCreateContext reached\n");
    pCreateContext->hContext = (HANDLE)((ULONG_PTR)&MiniportContext + 2);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpDestroyContext(IN_CONST_HANDLE hContext)
{
    UNREFERENCED_PARAMETER(hContext);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpSubmitCommand(IN_CONST_HANDLE hContext, IN_CONST_PDXGKARG_SUBMITCOMMAND pSubmitCommand)
{
    UNREFERENCED_PARAMETER(hContext);

    /* The classic submit DDI: reached only by the patch/render path, which a
     * KMD-only fixture never opens (no user-mode driver), so it is declared to
     * satisfy the render-support checks (d3dkmt.c:1039, 6297) but is not the
     * counter the gate uses. The D3DKMTSubmitCommand ioctl drives the virtual
     * handler below instead. */
    ASSERT(pSubmitCommand != NULL);
    DPRINT1("T007: DxgkDdiSubmitCommand reached (classic path)\n");
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpSubmitCommandVirtual(IN_CONST_HANDLE hAdapter,
                                               IN_CONST_PDXGKARG_SUBMITCOMMANDVIRTUAL pSubmitCommand)
{
    UNREFERENCED_PARAMETER(hAdapter);

    /* D3DKMTSubmitCommand routes here (DxgkSubmitCommand, d3dkmt.c:11917 ->
     * DxgkDdiSubmitCommandVirtual at :11966), the only real user-mode submit
     * route a synthetic KMD-only adapter can take in-guest: the virtual path
     * needs no user-mode driver, unlike the Render/Patch path that would reach
     * the classic DDI. Counting here is the SubmitCount>0 the gate pins. */
    ASSERT(pSubmitCommand != NULL);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    DPRINT1("T007: DxgkDdiSubmitCommandVirtual reached\n");
    InterlockedIncrement(&SubmitCount);
    RecordValue(L"SubmitCount", (ULONG)SubmitCount);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpPresent(IN_CONST_HANDLE hContext, INOUT_PDXGKARG_PRESENT pPresent)
{
    UNREFERENCED_PARAMETER(hContext);

    ASSERT(pPresent != NULL);
    DPRINT1("T007: DxgkDdiPresent reached\n");
    InterlockedIncrement(&PresentCount);
    RecordValue(L"PresentCount", (ULONG)PresentCount);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpRender(IN_CONST_HANDLE hContext, INOUT_PDXGKARG_RENDER pRender)
{
    UNREFERENCED_PARAMETER(hContext);
    UNREFERENCED_PARAMETER(pRender);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpBuildPagingBuffer(IN_CONST_HANDLE hDevice, IN_PDXGKARG_BUILDPAGINGBUFFER pBuildPaging)
{
    UNREFERENCED_PARAMETER(hDevice);
    UNREFERENCED_PARAMETER(pBuildPaging);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpPatch(IN_CONST_HANDLE hDevice, IN_CONST_PDXGKARG_PATCH pPatch)
{
    UNREFERENCED_PARAMETER(hDevice);
    UNREFERENCED_PARAMETER(pPatch);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpQueryCurrentFence(IN_CONST_HANDLE hContext, INOUT_PDXGKARG_QUERYCURRENTFENCE pFence)
{
    UNREFERENCED_PARAMETER(hContext);
    UNREFERENCED_PARAMETER(pFence);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpSetVidPnSourceVisibility(IN_CONST_HANDLE hAdapter,
                                                    IN_CONST_PDXGKARG_SETVIDPNSOURCEVISIBILITY pSetVidPnSourceVisibility)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pSetVidPnSourceVisibility);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpUpdateActiveVidPnPresentPath(
    IN_CONST_HANDLE hAdapter, IN_CONST_PDXGKARG_UPDATEACTIVEVIDPNPRESENTPATH_CONST pUpdateActiveVidPnPresentPath)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pUpdateActiveVidPnPresentPath);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpRecommendMonitorModes(IN_CONST_HANDLE hAdapter,
                                                 IN_CONST_PDXGKARG_RECOMMENDMONITORMODES_CONST pRecommendMonitorModes)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pRecommendMonitorModes);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpQueryVidPnHWCapability(IN_CONST_HANDLE hAdapter,
                                                  INOUT_PDXGKARG_QUERYVIDPNHWCAPABILITY pVidPnHWCaps)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pVidPnHWCaps);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpRecommendFunctionalVidPn(
    IN_CONST_HANDLE hAdapter, IN_CONST_PDXGKARG_RECOMMENDFUNCTIONALVIDPN_CONST pRecommendFunctionalVidPn)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pRecommendFunctionalVidPn);
    return STATUS_GRAPHICS_NO_RECOMMENDED_FUNCTIONAL_VIDPN;
}

static NTSTATUS APIENTRY MpRecommendVidPnTopology(
    IN_CONST_HANDLE hAdapter, IN_CONST_PDXGKARG_RECOMMENDVIDPNTOPOLOGY_CONST pRecommendVidPnTopology)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pRecommendVidPnTopology);
    return STATUS_GRAPHICS_NO_RECOMMENDED_FUNCTIONAL_VIDPN;
}

static NTSTATUS APIENTRY MpIsSupportedVidPn(IN_CONST_HANDLE hAdapter,
                                            INOUT_PDXGKARG_ISSUPPORTEDVIDPN pIsSupportedVidPn)
{
    UNREFERENCED_PARAMETER(hAdapter);

    pIsSupportedVidPn->IsVidPnSupported = FALSE;
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpEnumVidPnCofuncModality(IN_CONST_HANDLE hAdapter,
                                                   IN_CONST_PDXGKARG_ENUMVIDPNCOFUNCMODALITY_CONST pEnumCofuncModality)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pEnumCofuncModality);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpCommitVidPn(IN_CONST_HANDLE hAdapter, IN_CONST_PDXGKARG_COMMITVIDPN_CONST pCommitVidPn)
{
    UNREFERENCED_PARAMETER(hAdapter);
    UNREFERENCED_PARAMETER(pCommitVidPn);
    return STATUS_SUCCESS;
}

static VOID APIENTRY MpResetDevice(_In_ PVOID MiniportDeviceContext)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
}

static NTSTATUS APIENTRY MpResetFromTimeout(_In_ CONST HANDLE hAdapter)
{
    UNREFERENCED_PARAMETER(hAdapter);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpRestartFromTimeout(_In_ CONST HANDLE hAdapter)
{
    UNREFERENCED_PARAMETER(hAdapter);
    return STATUS_SUCCESS;
}

static VOID APIENTRY MpUnload(VOID)
{
}

static BOOLEAN APIENTRY MpInterruptRoutine(_In_ PVOID MiniportDeviceContext, _In_ ULONG MessageNumber)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
    UNREFERENCED_PARAMETER(MessageNumber);
    return FALSE;
}

static VOID APIENTRY MpDpcRoutine(_In_ PVOID MiniportDeviceContext)
{
    UNREFERENCED_PARAMETER(MiniportDeviceContext);
}

static NTSTATUS APIENTRY MpOpenAllocation(IN_CONST_HANDLE hDevice, IN_CONST_PDXGKARG_OPENALLOCATION pOpenAllocation)
{
    UNREFERENCED_PARAMETER(hDevice);
    UNREFERENCED_PARAMETER(pOpenAllocation);
    return STATUS_SUCCESS;
}

static NTSTATUS APIENTRY MpCloseAllocation(IN_CONST_HANDLE hDevice, IN_CONST_PDXGKARG_CLOSEALLOCATION pCloseAllocation)
{
    UNREFERENCED_PARAMETER(hDevice);
    UNREFERENCED_PARAMETER(pCloseAllocation);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    DRIVER_INITIALIZATION_DATA InitData;
    NTSTATUS Status;

    SaveServicePath(RegistryPath);

    /* Backing store for the one advertised local segment. A contiguous block
     * gives a real physical BaseAddress that passes vidmm.c placement checks;
     * the fixture never writes it. */
    {
        PHYSICAL_ADDRESS HighestAcceptable;
        HighestAcceptable.QuadPart = (LONGLONG)-1;
        SegVirtualAddress = MmAllocateContiguousMemory(T007_SEGMENT_SIZE, HighestAcceptable);
        if (SegVirtualAddress != NULL)
            SegPhysicalAddress = MmGetPhysicalAddress(SegVirtualAddress);
        DPRINT1("T007: segment backing %p phys 0x%I64x\n", SegVirtualAddress,
                SegVirtualAddress ? SegPhysicalAddress.QuadPart : 0LL);
    }

    RtlZeroMemory(&InitData, sizeof(InitData));
    /* The value under gate 6: a family base the kernel accepts (object_core.c)
     * but that the miniport library used to reject, yielding
     * STATUS_REVISION_MISMATCH here before the fix. */
    InitData.Version = T007_DECLARED_INTERFACE_VERSION;

    InitData.DxgkDdiAddDevice = MpAddDevice;
    InitData.DxgkDdiStartDevice = MpStartDevice;
    InitData.DxgkDdiStopDevice = MpStopDevice;
    InitData.DxgkDdiRemoveDevice = MpRemoveDevice;
    InitData.DxgkDdiDispatchIoRequest = MpDispatchIoRequest;
    InitData.DxgkDdiInterruptRoutine = MpInterruptRoutine;
    InitData.DxgkDdiDpcRoutine = MpDpcRoutine;
    InitData.DxgkDdiResetDevice = MpResetDevice;
    InitData.DxgkDdiUnload = MpUnload;
    InitData.DxgkDdiSetPowerState = MpSetPowerState;
    InitData.DxgkDdiQueryAdapterInfo = MpQueryAdapterInfo;
    InitData.DxgkDdiQueryChildRelations = MpQueryChildRelations;
    InitData.DxgkDdiQueryChildStatus = MpQueryChildStatus;
    InitData.DxgkDdiQueryDeviceDescriptor = MpQueryDeviceDescriptor;
    InitData.DxgkDdiSetPointerPosition = MpSetPointerPosition;
    InitData.DxgkDdiSetPointerShape = MpSetPointerShape;
    InitData.DxgkDdiEscape = MpEscape;
    InitData.DxgkDdiIsSupportedVidPn = MpIsSupportedVidPn;
    InitData.DxgkDdiRecommendFunctionalVidPn = MpRecommendFunctionalVidPn;
    InitData.DxgkDdiEnumVidPnCofuncModality = MpEnumVidPnCofuncModality;
    InitData.DxgkDdiSetVidPnSourceVisibility = MpSetVidPnSourceVisibility;
    InitData.DxgkDdiCommitVidPn = MpCommitVidPn;
    InitData.DxgkDdiUpdateActiveVidPnPresentPath = MpUpdateActiveVidPnPresentPath;
    InitData.DxgkDdiRecommendMonitorModes = MpRecommendMonitorModes;
    InitData.DxgkDdiRecommendVidPnTopology = MpRecommendVidPnTopology;
    InitData.DxgkDdiQueryVidPnHWCapability = MpQueryVidPnHWCapability;
    InitData.DxgkDdiPresent = MpPresent;
    InitData.DxgkDdiRender = MpRender;
    InitData.DxgkDdiSubmitCommand = MpSubmitCommand;
    InitData.DxgkDdiSubmitCommandVirtual = MpSubmitCommandVirtual;
    InitData.DxgkDdiBuildPagingBuffer = MpBuildPagingBuffer;
    InitData.DxgkDdiPatch = MpPatch;
    InitData.DxgkDdiCreateDevice = MpCreateDevice;
    InitData.DxgkDdiDestroyDevice = MpDestroyDevice;
    InitData.DxgkDdiCreateAllocation = MpCreateAllocation;
    InitData.DxgkDdiDestroyAllocation = MpDestroyAllocation;
    InitData.DxgkDdiOpenAllocation = MpOpenAllocation;
    InitData.DxgkDdiCloseAllocation = MpCloseAllocation;
    InitData.DxgkDdiCreateContext = MpCreateContext;
    InitData.DxgkDdiDestroyContext = MpDestroyContext;
    InitData.DxgkDdiQueryCurrentFence = MpQueryCurrentFence;
    InitData.DxgkDdiResetFromTimeout = MpResetFromTimeout;
    InitData.DxgkDdiRestartFromTimeout = MpRestartFromTimeout;

    /* The real handshake: this is the code path the allow-list fix governs. */
    Status = DxgkInitialize(DriverObject, RegistryPath, &InitData);
    RecordValue(L"InitStatus", (ULONG)Status);
    RecordValue(L"DeclaredVersion", T007_DECLARED_INTERFACE_VERSION);
    if (!NT_SUCCESS(Status))
        DPRINT1("T007: DxgkInitialize(0xF000) failed 0x%08lx\n", (ULONG)Status);
    return Status;
}
