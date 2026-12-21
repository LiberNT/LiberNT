/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The names and ordinals user32 and win32u export
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

typedef struct _ORDINAL_EXPORT
{
    WORD Ordinal;
    PCSTR Name;
} ORDINAL_EXPORT;

START_TEST(UserExportTable)
{
    static const PCSTR Named[] =
    {
        "AddVisualIdentifier", "AllowForegroundActivation", "BuildReasonArray", "CheckBannedOneCoreTransformApi",
        "CheckDBCSEnabledExt", "CheckProcessForClipboardAccess", "CheckProcessSession", "CheckWindowThreadDesktop",
        "ControlMagnification", "CreateDCompositionHwndTarget", "CreateSystemThreads", "CreateWindowInBandEx",
        "CreateWindowIndirect", "CsrBroadcastSystemMessageExW", "CtxInitUser32", "DeferWindowPosAndBand",
        "DestroyDCompositionHwndTarget", "DestroyReasons", "DisplayExitWindowsWarnings", "DoSoundConnect",
        "DoSoundDisconnect", "DwmGetDxRgn", "DwmGetDxSharedSurface", "DwmGetRemoteSessionOcclusionEvent",
        "DwmGetRemoteSessionOcclusionState", "DwmKernelShutdown", "DwmKernelStartup", "DwmLockScreenUpdates",
        "DwmValidateWindow", "EnableOneCoreTransformMode", "EndDeferWindowPosEx", "EnterReaderModeHelper",
        "FrostCrashedWindow", "GetClipboardAccessToken", "GetDCompositionHwndBitmap", "GetDesktopID",
        "GetMagnificationDesktopColorEffect", "GetMagnificationDesktopMagnification",
        "GetMagnificationDesktopSamplingMode", "GetMagnificationLensCtxInformation", "GetPointerDeviceInputSpace",
        "GetPointerDeviceOrientation", "GetPointerFrameArrivalTimes", "GetPointerFrameTimes",
        "GetReasonTitleFromReasonCode", "GetSendMessageReceiver", "GetTopLevelWindow", "GetWinStationInfo",
        "GetWindowCompositionInfo", "GetWindowMinimizeRect", "GetWindowProcessHandle", "GetWindowRgnEx",
        "InitDManipHook", "InitializeGenericHidInjection", "InitializeInputDeviceInjection",
        "InitializePointerDeviceInjection", "InitializePointerDeviceInjectionEx", "InjectDeviceInput",
        "InjectGenericHidInput", "InjectKeyboardInput", "InjectMouseInput", "InjectPointerInput",
        "InputSpaceRegionFromPoint", "IsOneCoreTransformMode", "IsSETEnabled", "IsThreadTSFEventAware",
        "IsWindowInDestroy", "MBToWCSExt", "MB_GetString", "MITGetCursorUpdateHandle", "MITSetLastInputRecipient",
        "MITSynthesizeTouchInput", "MakeThreadTSFEventAware", "MapPointsByVisualIdentifier",
        "MapVisualRelativePoints", "NotifyOverlayWindow", "OpenThreadDesktop", "PaintMenuBar", "PaintMonitor",
        "PrivateRegisterICSProc", "QueryBSDRWindow", "RIMAddInputObserver", "RIMFreeInputBuffer",
        "RIMGetDevicePreparsedData", "RIMGetDevicePreparsedDataLockfree", "RIMGetDeviceProperties",
        "RIMGetDevicePropertiesLockfree", "RIMObserveNextInput", "RIMOnAsyncPnpWorkNotification",
        "RIMOnPnpNotification", "RIMQueryDevicePath", "RIMReadInput", "RIMRegisterForInput",
        "RIMRegisterForInputEx", "RIMRemoveInputObserver", "RIMSetExtendedDeviceProperty", "RIMUnregisterForInput",
        "RIMUpdateInputObserverRegistration", "ReasonCodeNeedsBugID", "ReasonCodeNeedsComment",
        "RecordShutdownReason", "RegisterBSDRWindow", "RegisterDManipHook", "RegisterErrorReportingDialog",
        "RegisterFrostWindow", "RegisterGhostWindow", "RegisterMessagePumpHook", "RegisterPrecisionTouchpadThread",
        "RegisterSessionPort", "RemoveInjectionDevice", "RemoveThreadTSFEventAwareness", "RemoveVisualIdentifier",
        "ReportInertia", "ReportPointerDeviceInertia", "ResolveDesktopForWOW", "SetDesktopColorTransform",
        "SetFeatureReportResponse", "SetForegroundRedirectionForActivationObject",
        "SetFullscreenMagnifierOffsetsDWMUpdated", "SetMagnificationDesktopColorEffect",
        "SetMagnificationDesktopMagnification", "SetMagnificationDesktopMagnifierOffsetsDWMUpdated",
        "SetMagnificationDesktopSamplingMode", "SetMagnificationLensCtxInformation", "SetMirrorRendering",
        "SetPointerDeviceInputSpace", "SetThreadCursorCreationScaling", "SetThreadInputBlocked", "SetWindowBand",
        "SetWindowCompositionTransition", "SetWindowRgnEx", "SetWindowsHookExAW", "SignalRedirectionStartComplete",
        "SoftModalMessageBox", "SwitchDesktopWithFade", "TranslateMessageEx", "UnregisterMessagePumpHook",
        "UnregisterSessionPort", "UpdateDefaultDesktopThumbnail", "UpdateWindowInputSinkHints",
        "UserLpkPSMTextOut", "UserLpkTabbedTextOut", "VRipOutput", "VTagOutput", "WaitForRedirectionStartComplete",
        "_UserTestTokenForInteractive", "gSharedInfo", "gapfnScSendMessage"
    };
    static const ORDINAL_EXPORT Unnamed[] =
    {
        { 2005, "SetChildWindowNoActivate" },
        { 2010, "SlicerControl" },
        { 2507, "SetAutoRotation" },
        { 2508, "PromotePointer" },
        { 2509, "AcquireIAMKey" },
        { 2511, "SetFallbackForeground" },
        { 2512, "GetDisplayAutoRotationPreferencesByProcessId" },
        { 2513, "SetActiveProcessForMonitor" },
        { 2516, "DelegateCapturePointers" },
        { 2517, "GetTouchValidationStatus" },
        { 2519, "EnableMouseInputForCursorSuppression" },
        { 2520, "IsMouseInputEnabled" },
        { 2522, "SetBrokeredForeground" },
        { 2529, "DisableImmersiveOwner" },
        { 2530, "WaitAvailableMessageEx" },
        { 2531, "SetCalibrationData" },
        { 2532, "SetDisplayMapping" },
        { 2533, "CanBrokerForceForeground" },
        { 2537, "SendEventMessage" },
        { 2538, "LayoutCompleted" },
        { 2539, "HidePointerContactVisualization" },
        { 2540, "SetCancelRotationDelayHintWindow" },
        { 2541, "GetQueueStatusReadonly" },
        { 2544, "EnableTouchPad" },
        { 2545, "GetPhysicalDeviceRect" },
        { 2546, "RegisterTouchPadCapable" },
        { 2548, "GetPrecisionTouchPadConfiguration" },
        { 2549, "SetPrecisionTouchPadConfiguration" },
        { 2550, "CompositionInputSinkLuidFromPoint" },
        { 2556, "SetActivationFilter" },
        { 2559, "GetOwnerTransformedMonitorRect" },
        { 2561, "EnableMouseInPointerForThread" },
        { 2563, "ClearForeground" },
        { 2564, "RegisterWindowArrangementCallout" },
        { 2567, "EnableShellWindowManagementBehavior" },
        { 2568, "SetModernAppWindow" },
        { 2569, "GetModernAppWindow" },
        { 2573, "IsShellFrameWindow" },
        { 2574, "IsShellManagedWindow" },
        { 2576, "SetCoreWindowPartner" },
        { 2578, "NavigateFocus" },
        { 2579, "SetWindowShowState" },
        { 2581, "GetWindowTrackInfoAsync" },
        { 2582, "ScheduleDispatchNotification" },
        { 2584, "EnableModernAppWindowKeyboardIntercept" },
        { 2585, "UpdateWindowTrackingInfo" },
        { 2586, "SetInputServiceState" },
        { 2588, "AcquireInteractiveControlBackgroundAccess" },
        { 2589, "GetInteractiveControlInfo" },
        { 2590, "GetInteractiveControlDeviceInfo" },
        { 2591, "SendInteractiveControlHapticsReport" },
        { 2592, "SetInteractiveControlFocus" },
        { 2593, "InteractiveControlQueryUsage" },
        { 2594, "SetInteractiveCtrlRotationAngle" },
        { 2595, "SetProcessInteractionFlags" },
        { 2597, "CitSetInfo" },
        { 2600, "ForceEnableNumpadTranslation" },
        { 2606, "EnableSoftwareCursorForScreenCapture" },
        { 2608, "ProcessInkFeedbackCommand" },
        { 2609, "GetInteractiveCtrlSupportedWaveforms" },
        { 2610, "CompositionInputSinkViewInstanceIdFromPoint" },
        { 2611, "EnableWindowResizeOptimization" },
        { 2612, "InitThreadCoreMessagingIocp" },
        { 2613, "DrainThreadCoreMessagingCompletions" },
        { 2614, "GetResizeDCompositionSynchronizationObject" },
        { 2615, "EnableResizeLayoutSynchronization" },
        { 2616, "BeginLayoutUpdate" },
        { 2617, "IsResizeLayoutSynchronizationEnabled" },
        { 2621, "ConfirmResizeCommit" },
        { 2622, "SetTargetForResourceBrokering" },
        { 2627, "SetBridgeWindowChild" },
        { 2633, "CreateActivationObject" },
        { 2634, "SetTSFEventState" },
        { 2642, "ForceWindowToDpiForTest" },
        { 2643, "RestoreWindowDpiChanges" },
        { 2644, "DeferWindowDpiChanges" },
        { 2647, "ConfigureActivationObject" },
        { 2648, "DestroyActivationObject" },
        { 2649, "SetForegroundWindowForApplication" },
        { 2650, "GetInputContainerId" },
        { 2651, "DownlevelTouchpad" },
        { 2652, "GetUniformSpaceMapping" },
        { 2653, "GetPointerProprietaryId" },
        { 2656, "EnableMouseInPointerForWindow" },
        { 2657, "SetProcessMousewheelRoutingMode" },
        { 2658, "SetDesktopVisualInputSink" },
        { 2661, "SetDpiForWindow" },
        { 2669, "InitThreadCoreMessagingIocp2" },
        { 2670, "DrainThreadCoreMessagingCompletions2" },
        { 2703, "IsNonClientDpiScalingEnabled" },
        { 2704, "EnableChildWindowDpiMessage" },
        { 2705, "IsChildWindowDpiMessageEnabled" },
        { 2706, "IsWindowBroadcastingDpiToChildren" },
        { 2708, "BroadcastThemeChangeEvent" },
        { 2709, "EnableWindowGDIScaledDpiMessage" },
        { 2710, "IsWindowGDIScaledDpiMessageEnabled" },
        { 2711, "GetActiveProcessesDpis" },
        { 2715, "LogicalToPhysicalDpiPointForWindow" },
        { 2716, "PhysicalToLogicalDpiPointForWindow" }
    };
    static const PCSTR Absent[] =
    {
        "CalcChildScroll", "CharNextExW", "CharPrevExW", "ClientThreadConnect", "EnumDisplayDeviceModesA",
        "EnumDisplayDeviceModesW", "GetMenuIndex", "PlaySoundEvent", "RegisterNetworkCapabilities", "ResetDisplay",
        "ServerSetFunctionPointers", "UserSignalProc", "WNDPROC_CALLBACK",
        "?SetThreadCursorCreationScaling@@YAKK@Z"
    };
    static const PCSTR Data[] = { "gSharedInfo", "gapfnScSendMessage" };
    static const PCSTR Win32u[] =
    {
        "ABI_Get_apfnClientWorkerNtDll", "ABI_Get_currentMonitorTopologyId", "ABI_Get_tooltipStrings",
        "NtDCompositionGetMaterialProperty", "NtDCompositionSetMaterialProperty", "NtRIMRegisterForInput",
        "NtUserAllowForegroundActivation", "NtUserCallHwnd", "NtUserCallHwndLock", "NtUserCallHwndLockSafe",
        "NtUserCallHwndOpt", "NtUserCallHwndParam", "NtUserCallHwndParamLock", "NtUserCallHwndParamLockSafe",
        "NtUserCallHwndSafe", "NtUserCallNoParam", "NtUserCallOneParam", "NtUserCallTwoParam",
        "NtUserDirectedYield", "NtUserEnablePerMonitorMenuScaling", "NtUserGetInternalWindowPos",
        "NtUserGetPrecisionTouchPadConfiguration", "NtUserInitTask", "NtUserInitializePointerDeviceInjection",
        "NtUserInitializePointerDeviceInjectionEx", "NtUserIsQueueAttached", "NtUserRegisterShellPTPListener",
        "NtUserRegisterUserHungAppHandlers", "NtUserSetCursorContents", "NtUserSetPrecisionTouchPadConfiguration",
        "NtUserSetWindowArrangement", "NtUserWOWCleanup", "NtUserWOWModuleUnload", "NtUserWaitForMsgAndEvent",
        "NtUserYieldTask", "gDispatchTableValues"
    };
    HMODULE User32 = LoadLibraryW(L"user32.dll");
    HMODULE Win32uModule = LoadLibraryW(L"win32u.dll");
    UINT Index;

    ok(User32 != NULL, "user32 does not load: %lu\n", GetLastError());
    ok(Win32uModule != NULL, "win32u does not load: %lu\n", GetLastError());
    if (!User32 || !Win32uModule)
        return;

    for (Index = 0; Index < ARRAYSIZE(Named); Index++)
        ok(GetProcAddress(User32, Named[Index]) != NULL, "user32 does not export %s\n", Named[Index]);
    for (Index = 0; Index < ARRAYSIZE(Unnamed); Index++)
    {
        ok(GetProcAddress(User32, Unnamed[Index].Name) == NULL, "user32 exports %s by name\n", Unnamed[Index].Name);
        ok(GetProcAddress(User32, MAKEINTRESOURCEA(Unnamed[Index].Ordinal)) != NULL,
           "user32 has no export at ordinal %u (%s)\n", Unnamed[Index].Ordinal, Unnamed[Index].Name);
    }
    for (Index = 0; Index < ARRAYSIZE(Absent); Index++)
        ok(GetProcAddress(User32, Absent[Index]) == NULL, "user32 exports %s\n", Absent[Index]);
    for (Index = 0; Index < ARRAYSIZE(Data); Index++)
        ok(GetProcAddress(User32, Data[Index]) != NULL, "user32 does not export %s\n", Data[Index]);
    for (Index = 0; Index < ARRAYSIZE(Win32u); Index++)
        ok(GetProcAddress(Win32uModule, Win32u[Index]) != NULL, "win32u does not export %s\n", Win32u[Index]);
}
