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
NtBindCompositionSurface(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtCompositionSetDropTarget(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtCompositorNotifyExitWindows(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtConfigureInputSpace(VOID)
{
    /* TODO: measure the shape; composition input sinks and input spaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtConfirmCompositionSurfaceIndependentFlipEntry(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtCreateImplicitCompositionInputSink(VOID)
{
    /* TODO: measure the shape; composition input sinks and input spaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionAddCrossDeviceVisualChild(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionBeginFrame(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionBoostCompositorClock(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionCommitSynchronizationObject(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionConfirmFrame(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionConnectPipe(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionCreateAndBindSharedSection(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionCreateBufferCollection(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionCreateSharedResourceHandle(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionCreateSynchronizationObject(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionDuplicateHandleToProcess(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionDuplicateSwapchainHandleToDwm(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionEnableMMCSS(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionGetBatchId(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionGetChannels(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionGetConnectionBatch(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionGetDeletedResources(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionGetFrameId(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionGetFrameIdFromBatchId(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionGetFrameLegacyTokens(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionGetFrameStatistics(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionGetFrameSurfaceUpdates(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionGetStatistics(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionGetTargetStatistics(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionNotifySuperWetInkWork(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionRegisterThumbnailVisual(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionRegisterVirtualDesktopVisual(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionReleaseAllResources(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionRemoveCrossDeviceVisualChild(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionSendDwmLpcMessage(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionSetBlurredWallpaperSurface(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionSetChannelCommitCompletionEvent(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionSetChannelConnectionId(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionSetChildRootVisual(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionSetDebugCounter(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionSuspendAnimations(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionSyncWait(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionSynchronize(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionTelemetrySetApplicationId(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionUpdatePointerCapture(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionWaitForChannel(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDCompositionWaitForCompositorClock(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDesktopCaptureBits(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDuplicateCompositionInputSink(VOID)
{
    /* TODO: measure the shape; composition input sinks and input spaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkCheckSinglePlaneForMultiPlaneOverlaySupport(VOID)
{
    /* TODO: measure the shape; this dxgkrnl service is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkCreateTrackedWorkload(VOID)
{
    /* TODO: measure the shape; dxgkrnl tracked workloads are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkDestroyTrackedWorkload(VOID)
{
    /* TODO: measure the shape; dxgkrnl tracked workloads are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkDispMgrOperation(VOID)
{
    /* TODO: measure the shape; the display manager is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkDisplayMuxSwitchExecute(VOID)
{
    /* TODO: measure the shape; display mux switching is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkDisplayMuxSwitchFinish(VOID)
{
    /* TODO: measure the shape; display mux switching is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkDisplayMuxSwitchPrepare(VOID)
{
    /* TODO: measure the shape; display mux switching is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkDisplayPortOperation(VOID)
{
    /* TODO: measure the shape; the display manager is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkDuplicateHandle(VOID)
{
    /* TODO: measure the shape; this dxgkrnl service is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkEnumProcesses(VOID)
{
    /* TODO: measure the shape; this dxgkrnl service is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkGetAvailableTrackedWorkloadIndex(VOID)
{
    /* TODO: measure the shape; dxgkrnl tracked workloads are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkGetProcessList(VOID)
{
    /* TODO: measure the shape; this dxgkrnl service is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkGetProperties(VOID)
{
    /* TODO: measure the shape; this dxgkrnl service is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkGetTrackedWorkloadStatistics(VOID)
{
    /* TODO: measure the shape; dxgkrnl tracked workloads are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkPinResources(VOID)
{
    /* TODO: measure the shape; this dxgkrnl service is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkResetTrackedWorkloadStatistics(VOID)
{
    /* TODO: measure the shape; dxgkrnl tracked workloads are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkSetProperties(VOID)
{
    /* TODO: measure the shape; this dxgkrnl service is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkUnpinResources(VOID)
{
    /* TODO: measure the shape; this dxgkrnl service is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtDxgkUpdateTrackedWorkload(VOID)
{
    /* TODO: measure the shape; dxgkrnl tracked workloads are not written */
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
NtDxgkVailPromoteCompositionSurface(VOID)
{
    /* TODO: measure the shape; VAIL is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtEnableOneCoreTransformMode(VOID)
{
    /* TODO: measure the shape; composition input sinks and input spaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectAddContent(VOID)
{
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectAddPoolBuffer(VOID)
{
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectConsumerAcquirePresent(VOID)
{
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectConsumerAdjustUsageReference(VOID)
{
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectConsumerBeginProcessPresent(VOID)
{
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectConsumerEndProcessPresent(VOID)
{
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectConsumerPostMessage(VOID)
{
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectConsumerQueryBufferInfo(VOID)
{
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectCreate(VOID)
{
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectDisconnectEndpoint(VOID)
{
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectEnablePresentStatisticsType(VOID)
{
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectOpen(VOID)
{
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectPresentCancel(VOID)
{
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectQueryBufferAvailableEvent(VOID)
{
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectQueryEndpointConnected(VOID)
{
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectQueryLostEvent(VOID)
{
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectQueryNextMessageToProducer(VOID)
{
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectReadNextMessageToProducer(VOID)
{
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectRemoveContent(VOID)
{
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectRemovePoolBuffer(VOID)
{
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtFlipObjectSetContent(VOID)
{
    /* TODO: measure the shape; flip objects are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtHWCursorUpdatePointer(VOID)
{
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
NtIsOneCoreTransformMode(VOID)
{
    /* TODO: measure the shape; composition input sinks and input spaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtKSTInitialize(VOID)
{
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
NtMITAccessibilityTimerNotification(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITActivateInputProcessing(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITConfigureVirtualTouchpad(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITCoreMsgKOpenConnectionTo(VOID)
{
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
NtMITDispatchCompletion(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITEnableMouseIntercept(VOID)
{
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
NtMITInitMinuserThread(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITMinuserSetInputTransformOffset(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITMinuserWindowDestroyed(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITPostMouseInputMessage(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITPostThreadEventMessage(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITPostWindowEventMessage(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITPrepareReceiveInputMessage(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITPrepareSendInputMessage(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITProcessDelegateCapturedPointers(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITSetInputCallbacks(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITSetInputDelegationMode(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITSetInputObservationState(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITSetKeyboardInputRoutingPolicy(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITSetKeyboardOverriderState(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITSetLastInputRecipient(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITSynthesizeKeyboardInput(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITSynthesizeMouseInput(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMITSynthesizeTouchInput(VOID)
{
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
NtMITUpdateInputGlobals(VOID)
{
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
NtMinGetInputTransform(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMinInteropCoreMessagingWithInput(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMinQPeekForInput(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMinQSuspendInputProcessing(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtMinQUpdateWakeMask(VOID)
{
    /* TODO: measure the shape; the modern input thread is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtModerncoreBeginLayoutUpdate(VOID)
{
    /* TODO: measure the shape; Moderncore window targets are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtModerncoreCreateDCompositionHwndTarget(VOID)
{
    /* TODO: measure the shape; Moderncore window targets are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtModerncoreCreateGDIHwndTarget(VOID)
{
    /* TODO: measure the shape; Moderncore window targets are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtModerncoreDestroyDCompositionHwndTarget(VOID)
{
    /* TODO: measure the shape; Moderncore window targets are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtModerncoreDestroyGDIHwndTarget(VOID)
{
    /* TODO: measure the shape; Moderncore window targets are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtModerncoreEnableResizeLayoutSynchronization(VOID)
{
    /* TODO: measure the shape; Moderncore window targets are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtModerncoreGetNavigationWindowVisual(VOID)
{
    /* TODO: measure the shape; Moderncore window targets are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtModerncoreGetResizeDCompositionSynchronizationObject(VOID)
{
    /* TODO: measure the shape; Moderncore window targets are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtModerncoreGetWindowContentVisual(VOID)
{
    /* TODO: measure the shape; Moderncore window targets are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtModerncoreIdleTimerThread(VOID)
{
    /* TODO: measure the shape; Moderncore window targets are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtModerncoreIsResizeLayoutSynchronizationEnabled(VOID)
{
    /* TODO: measure the shape; Moderncore window targets are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtModerncoreProcessConnect(VOID)
{
    /* TODO: measure the shape; Moderncore window targets are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtModerncoreRegisterEnhancedNavigationWindowHandle(VOID)
{
    /* TODO: measure the shape; Moderncore window targets are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtModerncoreRegisterNavigationWindowHandle(VOID)
{
    /* TODO: measure the shape; Moderncore window targets are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtModerncoreSetNavigationServiceSid(VOID)
{
    /* TODO: measure the shape; Moderncore window targets are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtModerncoreUnregisterNavigationWindowHandle(VOID)
{
    /* TODO: measure the shape; Moderncore window targets are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtNotifyPresentToCompositionSurface(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtOpenCompositionSurfaceDirtyRegion(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtOpenCompositionSurfaceRealizationInfo(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtOpenCompositionSurfaceSectionInfo(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtQueryCompositionInputIsImplicit(VOID)
{
    /* TODO: measure the shape; composition input sinks and input spaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtQueryCompositionInputQueueAndTransform(VOID)
{
    /* TODO: measure the shape; composition input sinks and input spaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtQueryCompositionInputSink(VOID)
{
    /* TODO: measure the shape; composition input sinks and input spaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtQueryCompositionInputSinkLuid(VOID)
{
    /* TODO: measure the shape; composition input sinks and input spaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtQueryCompositionInputSinkViewId(VOID)
{
    /* TODO: measure the shape; composition input sinks and input spaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtQueryCompositionSurfaceBinding(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtQueryCompositionSurfaceFrameRate(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtQueryCompositionSurfaceHDRMetaData(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtQueryCompositionSurfaceRenderingRealization(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtQueryCompositionSurfaceStatistics(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtRIMAddInputObserver(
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
    /* TODO: measure the shape; the raw input manager interface is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtRIMAreSiblingDevices(VOID)
{
    /* TODO: measure the shape; the raw input manager interface is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtRIMDeviceIoControl(VOID)
{
    /* TODO: measure the shape; the raw input manager interface is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtRIMEnableMonitorMappingForDevice(VOID)
{
    /* TODO: measure the shape; the raw input manager interface is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtRIMFreeInputBuffer(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; the raw input manager interface is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtRIMGetDevicePreparsedData(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    /* TODO: measure the shape; the raw input manager interface is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtRIMGetDevicePreparsedDataLockfree(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; the raw input manager interface is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtRIMGetDeviceProperties(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; the raw input manager interface is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtRIMGetDevicePropertiesLockfree(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; the raw input manager interface is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtRIMGetPhysicalDeviceRect(VOID)
{
    /* TODO: measure the shape; the raw input manager interface is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtRIMGetSourceProcessId(VOID)
{
    /* TODO: measure the shape; the raw input manager interface is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtRIMObserveNextInput(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the raw input manager interface is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtRIMOnAsyncPnpWorkNotification(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the raw input manager interface is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtRIMOnPnpNotification(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the raw input manager interface is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtRIMOnTimerNotification(VOID)
{
    /* TODO: measure the shape; the raw input manager interface is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtRIMQueryDevicePath(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; the raw input manager interface is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtRIMReadInput(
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
    /* TODO: measure the shape; the raw input manager interface is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtRIMRegisterForInputEx(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4,
    _In_ ULONG_PTR Argument5,
    _In_ ULONG_PTR Argument6,
    _In_ ULONG_PTR Argument7,
    _In_ ULONG_PTR Argument8,
    _In_ ULONG_PTR Argument9,
    _In_ ULONG_PTR Argument10)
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
    UNREFERENCED_PARAMETER(Argument10);
    /* TODO: measure the shape; the raw input manager interface is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtRIMRemoveInputObserver(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the raw input manager interface is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtRIMSetDeadzoneRotation(VOID)
{
    /* TODO: measure the shape; the raw input manager interface is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtRIMSetExtendedDeviceProperty(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; the raw input manager interface is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtRIMSetTestModeStatus(VOID)
{
    /* TODO: measure the shape; the raw input manager interface is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtRIMUnregisterForInput(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; the raw input manager interface is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtRIMUpdateInputObserverRegistration(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    /* TODO: measure the shape; the raw input manager interface is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtSetCompositionSurfaceAnalogExclusive(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtSetCompositionSurfaceBufferUsage(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtSetCompositionSurfaceDirectFlipState(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtSetCompositionSurfaceIndependentFlipInfo(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtSetCompositionSurfaceStatistics(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtSetCursorInputSpace(VOID)
{
    /* TODO: measure the shape; composition input sinks and input spaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtSetPointerDeviceInputSpace(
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
NtSetShellCursorState(VOID)
{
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
NtTokenManagerCreateCompositionTokenHandle(VOID)
{
    /* TODO: measure the shape; the composition token manager is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtTokenManagerCreateFlipObjectReturnTokenHandle(VOID)
{
    /* TODO: measure the shape; the composition token manager is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtTokenManagerCreateFlipObjectTokenHandle(VOID)
{
    /* TODO: measure the shape; the composition token manager is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtTokenManagerGetAnalogExclusiveSurfaceUpdates(VOID)
{
    /* TODO: measure the shape; the composition token manager is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtTokenManagerGetAnalogExclusiveTokenEvent(VOID)
{
    /* TODO: measure the shape; the composition token manager is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtTokenManagerOpenSectionAndEvents(VOID)
{
    /* TODO: measure the shape; the composition token manager is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtTokenManagerThread(VOID)
{
    /* TODO: measure the shape; the composition token manager is not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtUnBindCompositionSurface(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtUpdateInputSinkTransforms(VOID)
{
    /* TODO: measure the shape; composition input sinks and input spaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtValidateCompositionSurfaceHandle(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}

NTSTATUS
APIENTRY
NtVisualCaptureBits(VOID)
{
    /* TODO: measure the shape; DirectComposition and composition surfaces are not written */
    return STATUS_NOT_SUPPORTED;
}
