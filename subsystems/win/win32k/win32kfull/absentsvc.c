/*
 * PROJECT:     LiberNT Win32k
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     User services of components that are not written yet
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/*
 * TODO: each service below fails explicitly: the component behind it is not
 * written yet, and its arguments are taken once their shape is measured.
 */

#include "userp.h"


BOOL
APIENTRY
NtUserAcquireIAMKey(VOID)
{
    /* TODO: measure the shape; IME and input locale support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserAcquireInteractiveControlBackgroundAccess(VOID)
{
    /* TODO: measure the shape; interactive control devices is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserAddVisualIdentifier(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserAutoPromoteMouseInPointer(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserAutoRotateScreen(VOID)
{
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserBeginLayoutUpdate(VOID)
{
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserBitBltSysBmp(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserBroadcastThemeChangeEvent(VOID)
{
    /* TODO: measure the shape; app container capabilities and session policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserCancelQueueEventCompletionPacket(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserCheckImeShowStatusInThread(VOID)
{
    /* TODO: measure the shape; IME and input locale support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserCheckProcessForClipboardAccess(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; app container capabilities and session policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserCitSetInfo(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserCompositionInputSinkLuidFromPoint(VOID)
{
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserCompositionInputSinkViewInstanceIdFromPoint(VOID)
{
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserConfigureActivationObject(VOID)
{
    /* TODO: measure the shape; packaged app activation and brokering is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserConfirmResizeCommit(VOID)
{
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserConvertMemHandle(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserCreateActivationObject(VOID)
{
    /* TODO: measure the shape; packaged app activation and brokering is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserCreateBaseWindow(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserCreateDCompositionHwndTarget(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserCreateLocalMemHandle(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserCreatePalmRejectionDelayZone(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserCreateSyntheticPointerDevice2(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserCreateWindowStationEx(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserCsDdeUninitialize(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserCtxDisplayIOCtl(VOID)
{
    /* TODO: measure the shape; remote session support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

NTSTATUS
APIENTRY
NtUserDWP_GetEnabledPopupOffset(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    return STATUS_NOT_SUPPORTED;
}

BOOL
APIENTRY
NtUserDdeInitialize(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserDefSetText(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserDeferredDesktopRotation(VOID)
{
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserDelegateCapturePointers(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserDelegateInput(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserDestroyActivationObject(VOID)
{
    /* TODO: measure the shape; packaged app activation and brokering is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserDestroyDCompositionHwndTarget(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserDestroyPalmRejectionDelayZone(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserDisableImmersiveOwner(VOID)
{
    /* TODO: measure the shape; IME and input locale support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserDisableProcessWindowFiltering(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserDoInitMessagePumpHook(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserDoUninitMessagePumpHook(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserDownlevelTouchpad(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserDwmGetRemoteSessionOcclusionEvent(VOID)
{
    /* TODO: measure the shape; remote session support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserDwmGetRemoteSessionOcclusionState(VOID)
{
    /* TODO: measure the shape; remote session support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserDwmKernelShutdown(VOID)
{
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserDwmKernelStartup(VOID)
{
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserDwmLockScreenUpdates(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserDwmValidateWindow(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserDwmWindowNotificationsEnabled(VOID)
{
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserEnableIAMAccess(VOID)
{
    /* TODO: measure the shape; IME and input locale support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserEnableMouseInputForCursorSuppression(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserEnableSessionForMMCSS(VOID)
{
    /* TODO: measure the shape; app container capabilities and session policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserEnableSoftwareCursorForScreenCapture(VOID)
{
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserEnableTouchPad(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserEnsureDpiDepSysMetCacheForPlateau(VOID)
{
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserEvent(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserForceEnableNumpadTranslation(VOID)
{
    /* TODO: measure the shape; IME and input locale support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserForceWindowToDpiForTest(VOID)
{
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserFrostCrashedWindow(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserFunctionalizeDisplayConfig(VOID)
{
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetActiveProcessesDpis(VOID)
{
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetAppImeLevel(VOID)
{
    /* TODO: measure the shape; IME and input locale support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetCPD(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetClipboardAccessToken(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; app container capabilities and session policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetCurrentDpiInfoForWindow(VOID)
{
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetDCompositionHwndBitmap(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetDManipHookInitFunction(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetDesktopVisualTransform(VOID)
{
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetDeviceChangeInfo(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetDwmCursorShape(VOID)
{
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetExtendedPointerDeviceProperty(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetHDevName(VOID)
{
    /* TODO: measure the shape; the display device naming is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetHimetricScaleFactorFromPixelLocation(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetImeInfoEx(VOID)
{
    /* TODO: measure the shape; IME and input locale support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetInputContainerId(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetInputEvent(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetInputLocaleInfo(VOID)
{
    /* TODO: measure the shape; IME and input locale support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetInteractiveControlDeviceInfo(VOID)
{
    /* TODO: measure the shape; interactive control devices is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetInteractiveControlInfo(VOID)
{
    /* TODO: measure the shape; interactive control devices is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetInteractiveCtrlSupportedWaveforms(VOID)
{
    /* TODO: measure the shape; interactive control devices is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetLatestInputMessageData(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetMinuserIdForBaseWindow(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetModernAppWindow(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetOemBitmapSize(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetOwnerTransformedMonitorRect(VOID)
{
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetPhysicalDeviceRect(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetPointerDeviceInputSpace(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetPointerDeviceOrientation(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetPointerFrameTimes(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetPointerIdForPromotion(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetPointerProprietaryId(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetProcessUIContextInformation(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetProp2(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetRequiredCursorSizes(VOID)
{
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetResizeDCompositionSynchronizationObject(VOID)
{
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetSharedWindowData(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetSysMenuOffset(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetSystemContentRects(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetTouchValidationStatus(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetUniformSpaceMapping(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetWOWClass(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetWinStationInfo(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; remote session support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetWindowCompositionInfo(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserGetWindowTrackInfoAsync(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserHandleDelegatedInput(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserHandleSystemThreadCreationFailure(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserHardErrorControl(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserHideCursorNoCapture(VOID)
{
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserHidePointerContactVisualization(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserHwndQueryRedirectionInfo(VOID)
{
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserHwndSetRedirectionInfo(VOID)
{
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserInitAnsiOem(VOID)
{
    /* TODO: measure the shape; IME and input locale support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserInitializeGenericHidInjection(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserInitializeInputDeviceInjection(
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
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserInjectDeviceInput(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserInjectGenericHidInput(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserInjectGesture(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserInjectKeyboardInput(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserInjectMouseInput(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserInjectPointerInput(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserInjectTouchpadAction(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserInteractiveControlQueryUsage(VOID)
{
    /* TODO: measure the shape; interactive control devices is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserInternalToUnicode(VOID)
{
    /* TODO: measure the shape; IME and input locale support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

NTSTATUS
APIENTRY
NtUserLW_LoadFonts(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    return STATUS_NOT_SUPPORTED;
}

BOOL
APIENTRY
NtUserLayoutCompleted(VOID)
{
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserLinkDpiCursor(VOID)
{
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserLoadCursorsAndIcons(VOID)
{
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserLoadUserApiHook(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserLockCursor(VOID)
{
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserMNDragLeave(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserMNDragOver(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserMagControl(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; the magnifier is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserMagGetContextInformation(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    /* TODO: measure the shape; the magnifier is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserMagSetContextInformation(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3,
    _In_ ULONG_PTR Argument4)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    UNREFERENCED_PARAMETER(Argument4);
    /* TODO: measure the shape; the magnifier is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserMapDesktopObject(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserMapPointsByVisualIdentifier(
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
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserMinInitialize(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserNavigateFocus(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserNlsKbdSendIMENotification(VOID)
{
    /* TODO: measure the shape; IME and input locale support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserNotifyOverlayWindow(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserNotifyProcessCreate(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserPaintMonitor(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserPostKeyboardInputMessage(VOID)
{
    /* TODO: measure the shape; IME and input locale support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserPrepareForLogoff(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserProcessInkFeedbackCommand(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserPromoteMouseInPointer(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserPromotePointer(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserPromotePrimaryPointerToDrag(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserQueryBSDRWindow(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserQueryInformationThread(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRaiseLowerShellWindow(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserReassociateQueueEventCompletionPacket(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRegisterBSDRWindow(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRegisterCoreMessagingEndPoint(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRegisterDManipHook(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRegisterEdgy(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRegisterErrorReportingDialog(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRegisterForCustomDockTargets(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRegisterLPK(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRegisterManipulationThread(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRegisterSessionPort(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; remote session support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRegisterSiblingFrostWindow(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRegisterUserApiHook(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRegisterWindowArrangementCallout(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserReleaseDwmHitTestWaiters(VOID)
{
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRemoteConnect(VOID)
{
    /* TODO: measure the shape; remote session support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRemoteConnectState(VOID)
{
    /* TODO: measure the shape; remote session support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRemoteConsoleShadowStop(VOID)
{
    /* TODO: measure the shape; remote session support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRemoteDisconnect(VOID)
{
    /* TODO: measure the shape; remote session support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRemoteNotify(VOID)
{
    /* TODO: measure the shape; remote session support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRemotePassthruDisable(VOID)
{
    /* TODO: measure the shape; remote session support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRemotePassthruEnable(VOID)
{
    /* TODO: measure the shape; remote session support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRemoteReconnect(VOID)
{
    /* TODO: measure the shape; remote session support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRemoteRedrawRectangle(VOID)
{
    /* TODO: measure the shape; remote session support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRemoteRedrawScreen(VOID)
{
    /* TODO: measure the shape; remote session support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRemoteShadowCleanup(VOID)
{
    /* TODO: measure the shape; remote session support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRemoteShadowSetup(VOID)
{
    /* TODO: measure the shape; remote session support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRemoteShadowStart(VOID)
{
    /* TODO: measure the shape; remote session support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRemoteShadowStop(VOID)
{
    /* TODO: measure the shape; remote session support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRemoteStopScreenUpdates(VOID)
{
    /* TODO: measure the shape; remote session support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRemoteThinwireStats(VOID)
{
    /* TODO: measure the shape; remote session support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRemoveInjectionDevice(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserRemoveVisualIdentifier(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserReportInertia(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserResolveDesktopForWOW(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSBGetParms(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserScaleSystemMetricForDPIWithoutCache(VOID)
{
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSendEventMessage(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSendInteractiveControlHapticsReport(VOID)
{
    /* TODO: measure the shape; interactive control devices is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetActivationFilter(VOID)
{
    /* TODO: measure the shape; packaged app activation and brokering is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetActiveProcessForMonitor(VOID)
{
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetAdditionalPowerThrottlingProcess(VOID)
{
    /* TODO: measure the shape; packaged app activation and brokering is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetAppImeLevel(VOID)
{
    /* TODO: measure the shape; IME and input locale support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetAutoRotation(VOID)
{
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetBridgeWindowChild(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetBrokeredForeground(VOID)
{
    /* TODO: measure the shape; packaged app activation and brokering is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetCalibrationData(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetCancelRotationDelayHintWindow(VOID)
{
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetCoreWindow(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetCoreWindowPartner(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetCoveredWindowStates(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetCursorIconDataEx(VOID)
{
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetDesktopColorTransform(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetDesktopVisualInputSink(VOID)
{
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetDisplayMapping(VOID)
{
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetDpiForWindow(VOID)
{
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetFeatureReportResponse(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetForegroundRedirectionForActivationObject(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetForegroundWindowForApplication(VOID)
{
    /* TODO: measure the shape; packaged app activation and brokering is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetFullscreenMagnifierOffsetsDWMUpdated(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2,
    _In_ ULONG_PTR Argument3)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    UNREFERENCED_PARAMETER(Argument3);
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetImeInfoEx(VOID)
{
    /* TODO: measure the shape; IME and input locale support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetImeOwnerWindow(VOID)
{
    /* TODO: measure the shape; IME and input locale support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetInformationThread(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetInputServiceState(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetInteractiveControlFocus(VOID)
{
    /* TODO: measure the shape; interactive control devices is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetInteractiveCtrlRotationAngle(VOID)
{
    /* TODO: measure the shape; interactive control devices is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetMagnificationDesktopMagnifierOffsetsDWMUpdated(
    _In_ ULONG_PTR Argument1)
{
    UNREFERENCED_PARAMETER(Argument1);
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetManipulationInputTarget(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetMirrorRendering(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetModernAppWindow(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetMonitorWorkArea(VOID)
{
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetProcessUIAccessZorder(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetProcessWin32Capabilities(VOID)
{
    /* TODO: measure the shape; app container capabilities and session policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetProp2(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetSensorPresence(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetSharedWindowData(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetShellSpecialWindow(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetSystemContentRects(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetTSFEventState(VOID)
{
    /* TODO: measure the shape; IME and input locale support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetTargetForResourceBrokering(VOID)
{
    /* TODO: measure the shape; packaged app activation and brokering is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetThreadInputBlocked(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; app container capabilities and session policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetThreadLayoutHandles(VOID)
{
    /* TODO: measure the shape; IME and input locale support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetThreadQueueMergeSetting(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetUserObjectCapability(VOID)
{
    /* TODO: measure the shape; app container capabilities and session policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetWaitForQueueAttach(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetWatermarkStrings(VOID)
{
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetWindowCompositionAttribute(VOID)
{
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetWindowCompositionTransition(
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
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetWindowMessageCapability(VOID)
{
    /* TODO: measure the shape; app container capabilities and session policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSetWindowShowState(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserShellForegroundBoostProcess(VOID)
{
    /* TODO: measure the shape; packaged app activation and brokering is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserShellHandwritingDelegateInput(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserShellHandwritingHandleDelegatedInput(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserShellHandwritingUndelegateInput(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserShellMigrateWindow(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserShellRegisterHotKey(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserShellSetWindowPos(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserShowStartGlass(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserShowSystemCursor(VOID)
{
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSignalRedirectionStartComplete(VOID)
{
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserSlicerControl(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserStopAndEndInertia(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserTransformPoint(VOID)
{
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserTransformRect(VOID)
{
    /* TODO: measure the shape; display rotation, per-window DPI and cursor policy is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserUndelegateInput(VOID)
{
    /* TODO: measure the shape; pointer, injection and manipulation input is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserUnregisterSessionPort(VOID)
{
    /* TODO: measure the shape; remote session support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserUnregisterUserApiHook(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserUpdateDefaultDesktopThumbnail(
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
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserUpdateInstance(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserUpdatePerUserImmEnabling(VOID)
{
    /* TODO: measure the shape; IME and input locale support is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserUpdateWindowInputSinkHints(
    _In_ ULONG_PTR Argument1,
    _In_ ULONG_PTR Argument2)
{
    UNREFERENCED_PARAMETER(Argument1);
    UNREFERENCED_PARAMETER(Argument2);
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserUpdateWindowTrackingInfo(VOID)
{
    /* TODO: measure the shape; modern shell and core window integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserUpdateWindows(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserUserPowerCalloutWorker(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserValidateTimerCallback(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserWaitForRedirectionStartComplete(VOID)
{
    /* TODO: measure the shape; DWM and DirectComposition integration is not written */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserWakeRITForShutdown(VOID)
{
    /* TODO: measure the shape and the Windows 11 contract */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

BOOL
APIENTRY
NtUserLockWorkStation(VOID)
{
    /* TODO: lock through the logon notify window of winlogon, which no service registers yet */
    W32kSetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}

DWORD
APIENTRY
NtUserDragObject(
    _In_ HWND Parent,
    _In_ HWND Window,
    _In_ UINT Format,
    _In_ ULONG_PTR Data,
    _In_opt_ HCURSOR Cursor)
{
    BOOLEAN Valid;

    PAGED_CODE();

    /* TODO: the WM_QUERYDROPOBJECT and WM_DRAGLOOP loop; the object is never dropped */
    UNREFERENCED_PARAMETER(Format);
    UNREFERENCED_PARAMETER(Data);
    UNREFERENCED_PARAMETER(Cursor);
    W32kEnterUserShared();
    Valid = W32kValidateWindow(Parent) != NULL && W32kValidateWindow(Window) != NULL;
    W32kLeaveUser();
    if (!Valid)
        W32kSetLastError(ERROR_INVALID_WINDOW_HANDLE);
    return 0;
}

/* TODO: event sounds and beeps are not played; each request succeeds silently */
BOOL
APIENTRY
NtUserMessageBeep(
    _In_ UINT Type)
{
    UNREFERENCED_PARAMETER(Type);
    return TRUE;
}

BOOL
APIENTRY
NtUserPlayEventSound(VOID)
{
    return TRUE;
}

BOOL
APIENTRY
NtUserDoSoundConnect(VOID)
{
    return TRUE;
}

BOOL
APIENTRY
NtUserDoSoundDisconnect(VOID)
{
    return TRUE;
}

BOOL
APIENTRY
NtUserTraceLoggingSendMixedModeTelemetry(VOID)
{
    /* TODO: telemetry is not collected */
    return TRUE;
}
