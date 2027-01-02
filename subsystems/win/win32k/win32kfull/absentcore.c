/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Composition, flip object, input thread and display core services that are not written yet
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/*
 * TODO: each service below fails explicitly: the component behind it is not
 * written yet, and its arguments are taken once their shape is measured.
 */

#include "userp.h"


NTSTATUS
APIENTRY
NtBindCompositionSurface(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4,
    _In_ ULONG_PTR Argument5,
    _In_ ULONG_PTR Argument6)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    UNREFERENCED_PARAMETER(Argument5);
    UNREFERENCED_PARAMETER(Argument6);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtCompositionInputThread(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; composition input is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtCompositionSetDropTarget(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtConfigureInputSpace(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; composition input sinks and input spaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtConfirmCompositionSurfaceIndependentFlipEntry(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4,
    _In_ ULONG_PTR Argument5)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    UNREFERENCED_PARAMETER(Argument5);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionAddCrossDeviceVisualChild(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4,
    _In_ ULONG_PTR Argument5,
    _In_ ULONG_PTR Argument6,
    _In_ ULONG_PTR Argument7)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    UNREFERENCED_PARAMETER(Argument5);
    UNREFERENCED_PARAMETER(Argument6);
    UNREFERENCED_PARAMETER(Argument7);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionBeginFrame(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionCommitSynchronizationObject(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionConfirmFrame(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionConnectPipe(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionCreateAndBindSharedSection(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionCreateBufferCollection(
    _In_opt_ PVOID Reserved1,
    _In_opt_ PVOID Reserved2,
    _In_opt_ PVOID Reserved3,
    _In_opt_ PVOID Reserved4,
    _In_opt_ PVOID Reserved5)
{
    UNREFERENCED_PARAMETER(Reserved1);
    UNREFERENCED_PARAMETER(Reserved2);
    UNREFERENCED_PARAMETER(Reserved3);
    UNREFERENCED_PARAMETER(Reserved4);
    UNREFERENCED_PARAMETER(Reserved5);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionCreateSharedResourceHandle(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionCreateSynchronizationObject(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionDuplicateHandleToProcess(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionDuplicateSwapchainHandleToDwm(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionGetBatchId(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionGetChannels(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionGetConnectionBatch(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionGetDeletedResources(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionGetFrameIdFromBatchId(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionGetFrameLegacyTokens(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionGetFrameStatistics(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionGetFrameSurfaceUpdates(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionNotifySuperWetInkWork(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionRegisterThumbnailVisual(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4,
    _In_ ULONG_PTR Argument5,
    _In_ ULONG_PTR Argument6,
    _In_ ULONG_PTR Argument7,
    _In_ ULONG_PTR Argument8,
    _In_ ULONG_PTR Argument9)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    UNREFERENCED_PARAMETER(Argument5);
    UNREFERENCED_PARAMETER(Argument6);
    UNREFERENCED_PARAMETER(Argument7);
    UNREFERENCED_PARAMETER(Argument8);
    UNREFERENCED_PARAMETER(Argument9);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionRegisterVirtualDesktopVisual(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionRemoveCrossDeviceVisualChild(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionSendDwmLpcMessage(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionSetBlurredWallpaperSurface(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionSetChannelConnectionId(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionSetChildRootVisual(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionSuspendAnimations(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionSyncWait(
    _In_opt_ PVOID Reserved1)
{
    UNREFERENCED_PARAMETER(Reserved1);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionSynchronize(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionUpdatePointerCapture(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDesktopCaptureBits(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4,
    _In_ ULONG_PTR Argument5,
    _In_ ULONG_PTR Argument6,
    _In_ ULONG_PTR Argument7,
    _In_ ULONG_PTR Argument8)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    UNREFERENCED_PARAMETER(Argument5);
    UNREFERENCED_PARAMETER(Argument6);
    UNREFERENCED_PARAMETER(Argument7);
    UNREFERENCED_PARAMETER(Argument8);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkCheckSinglePlaneForMultiPlaneOverlaySupport(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; this dxgkrnl service is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkDispMgrOperation(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the display manager is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkDisplayMuxSwitchExecute(
    _In_opt_ PVOID Reserved1)
{
    UNREFERENCED_PARAMETER(Reserved1);
    /* TODO: measure the shape; display mux switching is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkDisplayMuxSwitchFinish(
    _In_opt_ PVOID Reserved1)
{
    UNREFERENCED_PARAMETER(Reserved1);
    /* TODO: measure the shape; display mux switching is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkDisplayMuxSwitchPrepare(
    _In_opt_ PVOID Reserved1)
{
    UNREFERENCED_PARAMETER(Reserved1);
    /* TODO: measure the shape; display mux switching is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkDisplayPortOperation(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the display manager is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkDuplicateHandle(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; this dxgkrnl service is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkEnumProcesses(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; this dxgkrnl service is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkGetProcessList(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; this dxgkrnl service is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkGetProperties(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; this dxgkrnl service is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkSetProperties(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; this dxgkrnl service is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkVailConnect(VOID)
{
    /* TODO: measure the shape; VAIL is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkVailDisconnect(VOID)
{
    /* TODO: measure the shape; VAIL is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkVailPromoteCompositionSurface(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; VAIL is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectAddContent(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectAddPoolBuffer(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4,
    _In_ ULONG_PTR Argument5,
    _In_ ULONG_PTR Argument6)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    UNREFERENCED_PARAMETER(Argument5);
    UNREFERENCED_PARAMETER(Argument6);
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectConsumerAcquirePresent(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4,
    _In_ ULONG_PTR Argument5)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    UNREFERENCED_PARAMETER(Argument5);
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectConsumerAdjustUsageReference(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectConsumerBeginProcessPresent(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectConsumerEndProcessPresent(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectConsumerPostMessage(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectConsumerQueryBufferInfo(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectCreate(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectDisconnectEndpoint(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectEnablePresentStatisticsType(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectOpen(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectPresentCancel(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectQueryBufferAvailableEvent(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectQueryEndpointConnected(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectQueryLostEvent(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectQueryNextMessageToProducer(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectReadNextMessageToProducer(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectRemoveContent(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectRemovePoolBuffer(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectSetContent(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4,
    _In_ ULONG_PTR Argument5)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    UNREFERENCED_PARAMETER(Argument5);
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtHWCursorUpdatePointer(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; hardware and shell cursor state is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtInputSpaceRegionFromPoint(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4,
    _In_ ULONG_PTR Argument5)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    UNREFERENCED_PARAMETER(Argument5);
    /* TODO: measure the shape; composition input sinks and input spaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtKSTInitialize(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtKSTWait(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITAccessibilityTimerNotification(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITActivateInputProcessing(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITConfigureVirtualTouchpad(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITCoreMsgKOpenConnectionTo(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITDeactivateInputProcessing(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITDisableMouseIntercept(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITDispatchCompletion(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITEnableMouseIntercept(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITGetCursorUpdateHandle(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITInitMinuserThread(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITMinuserWindowDestroyed(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITPostMouseInputMessage(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITPostThreadEventMessage(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4,
    _In_ ULONG_PTR Argument5)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    UNREFERENCED_PARAMETER(Argument5);
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITPostWindowEventMessage(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4,
    _In_ ULONG_PTR Argument5)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    UNREFERENCED_PARAMETER(Argument5);
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITSetInputCallbacks(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITSetInputDelegationMode(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITSetInputObservationState(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITSetKeyboardInputRoutingPolicy(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITSetKeyboardOverriderState(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITSetLastInputRecipient(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITSynthesizeKeyboardInput(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITSynthesizeMouseInput(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITSynthesizeTouchInput(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITUninitMinuserThread(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITUpdateInputGlobals(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4,
    _In_ ULONG_PTR Argument5)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    UNREFERENCED_PARAMETER(Argument5);
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMapVisualRelativePoints(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4,
    _In_ ULONG_PTR Argument5,
    _In_ ULONG_PTR Argument6,
    _In_ ULONG_PTR Argument7)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    UNREFERENCED_PARAMETER(Argument5);
    UNREFERENCED_PARAMETER(Argument6);
    UNREFERENCED_PARAMETER(Argument7);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtNotifyPresentToCompositionSurface(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtOpenCompositionSurfaceDirtyRegion(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtOpenCompositionSurfaceRealizationInfo(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtOpenCompositionSurfaceSectionInfo(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtQueryCompositionInputQueueAndTransform(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    /* TODO: measure the shape; composition input sinks and input spaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtQueryCompositionSurfaceBinding(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtQueryCompositionSurfaceFrameRate(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtQueryCompositionSurfaceHDRMetaData(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4,
    _In_ ULONG_PTR Argument5)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    UNREFERENCED_PARAMETER(Argument5);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtQueryCompositionSurfaceRenderingRealization(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtQueryCompositionSurfaceStatistics(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtSetCompositionSurfaceAnalogExclusive(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtSetCompositionSurfaceBufferUsage(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4,
    _In_ ULONG_PTR Argument5)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    UNREFERENCED_PARAMETER(Argument5);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtSetCompositionSurfaceDirectFlipState(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtSetCompositionSurfaceIndependentFlipInfo(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4,
    _In_ ULONG_PTR Argument5,
    _In_ ULONG_PTR Argument6,
    _In_ ULONG_PTR Argument7,
    _In_ ULONG_PTR Argument8)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    UNREFERENCED_PARAMETER(Argument5);
    UNREFERENCED_PARAMETER(Argument6);
    UNREFERENCED_PARAMETER(Argument7);
    UNREFERENCED_PARAMETER(Argument8);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtSetCompositionSurfaceStatistics(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtSetCursorInputSpace(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; composition input sinks and input spaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtSetShellCursorState(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; hardware and shell cursor state is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtTokenManagerConfirmOutstandingAnalogToken(VOID)
{
    /* TODO: measure the shape; the composition token manager is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtTokenManagerCreateCompositionTokenHandle(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4,
    _In_ ULONG_PTR Argument5,
    _In_ ULONG_PTR Argument6)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    UNREFERENCED_PARAMETER(Argument5);
    UNREFERENCED_PARAMETER(Argument6);
    /* TODO: measure the shape; the composition token manager is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtTokenManagerCreateFlipObjectReturnTokenHandle(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; the composition token manager is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtTokenManagerCreateFlipObjectTokenHandle(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4,
    _In_ ULONG_PTR Argument5,
    _In_ ULONG_PTR Argument6,
    _In_ ULONG_PTR Argument7,
    _In_ ULONG_PTR Argument8,
    _In_ ULONG_PTR Argument9)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    UNREFERENCED_PARAMETER(Argument5);
    UNREFERENCED_PARAMETER(Argument6);
    UNREFERENCED_PARAMETER(Argument7);
    UNREFERENCED_PARAMETER(Argument8);
    UNREFERENCED_PARAMETER(Argument9);
    /* TODO: measure the shape; the composition token manager is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtTokenManagerGetAnalogExclusiveSurfaceUpdates(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4,
    _In_ ULONG_PTR Argument5)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    UNREFERENCED_PARAMETER(Argument5);
    /* TODO: measure the shape; the composition token manager is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtTokenManagerGetAnalogExclusiveTokenEvent(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the composition token manager is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtTokenManagerOpenSectionAndEvents(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    /* TODO: measure the shape; the composition token manager is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtTokenManagerThread(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the composition token manager is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtUnBindCompositionSurface(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtUpdateInputSinkTransforms(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; composition input sinks and input spaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtValidateCompositionSurfaceHandle(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtVisualCaptureBits(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4,
    _In_ ULONG_PTR Argument5,
    _In_ ULONG_PTR Argument6,
    _In_ ULONG_PTR Argument7,
    _In_ ULONG_PTR Argument8,
    _In_ ULONG_PTR Argument9)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    UNREFERENCED_PARAMETER(Argument5);
    UNREFERENCED_PARAMETER(Argument6);
    UNREFERENCED_PARAMETER(Argument7);
    UNREFERENCED_PARAMETER(Argument8);
    UNREFERENCED_PARAMETER(Argument9);
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}
