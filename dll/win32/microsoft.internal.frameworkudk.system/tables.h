/*
 * PROJECT:     LiberNT Framework UDK system functions
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Order of the functions in each table, from the Windows 11 public symbols
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define FUNCTION_TABLE_0(FUNCTION, MISSING) \
    MISSING(AudioGraphSettingsExtension_SetUseSpatialAudioApi) \
    MISSING(BackButtonIntegration_RegisterListener) \
    MISSING(BackButtonIntegration_UnregisterListener) \
    MISSING(BackButtonIntegration_InjectBackButtonPress) \
    MISSING(WindowPositionChanged_RegisterListener) \
    MISSING(WindowPositionChanged_UnregisterListener) \
    FUNCTION(FinalUnhandledErrorDetected_RegisterHandler) \
    FUNCTION(FinalUnhandledErrorDetected_UnregisterHandler) \
    MISSING(TextInputProxy_putInputSettings) \
    MISSING(MediaCaptureExtension_GetPreviewSource) \
    MISSING(MediaPlaybackListExtension_AddCurrentItemChanged) \
    MISSING(MediaPlaybackListExtension_RemoveCurrentItemChanged) \
    MISSING(MediaPlaybackListExtension_AddAutoRepeatChanged) \
    MISSING(MediaPlaybackListExtension_RemoveAutoRepeatChanged) \
    MISSING(MediaPlaybackDataSourceExtension_SendMediaPlaybackCommand) \
    MISSING(MediaPlaybackDataSourceExtension_SendRepeatModeChangeRequest) \
    MISSING(MediaPlaybackDataSourceExtension_SendPlaybackRateChangeRequest) \
    MISSING(MediaPlaybackDataSourceExtension_SendPlaybackPositionChangeRequest) \
    MISSING(MediaPlaybackSessionExtension_IsPlaybackRateSupported) \
    MISSING(MediaPlayerExtension_GetCurrentMediaPlaybackItem_Deprecated) \
    MISSING(MediaPlayerExtension_GetMediaPlayerCastingRenderLocation) \
    MISSING(MediaPlayerExtension_GetVideoSwapchainHandle) \
    MISSING(MediaPlayerExtension_DisableVisibilityHandling) \
    MISSING(MediaPlayerExtension_AddCastingRenderLocationChanged) \
    MISSING(MediaPlayerExtension_RemoveCastingRenderLocationChanged) \
    MISSING(MediaPlayerExtension_AddIsLoopingEnabledChanged) \
    MISSING(MediaPlayerExtension_RemoveIsLoopingEnabledChanged) \
    MISSING(MFMediaEngineExtension_SetSourceFromMediaSource) \
    MISSING(MFMediaEngineExtension_GetCurrentMediaPlaybackItem) \
    MISSING(MFMediaEngineExtension_DisableVisibilityHandling) \
    FUNCTION(Mui_PropagateApplicationLanguages) \
    FUNCTION(Mui_GetFontFallbackLanguageList) \
    MISSING(TimedMetadataTrackExtension_AddCueEntered) \
    MISSING(TimedMetadataTrackExtension_RemoveCueEntered) \
    FUNCTION(TextAnalysis_SetLocaleNameList) \
    FUNCTION(TextAnalysis_GetContentReadingDirection) \
    FUNCTION(TextAnalysis_CreateDWritePrivateTextAnalysisSourceProxy) \
    MISSING(InputPaneFramework_RegisterListener) \
    MISSING(InputPaneFramework_UnregisterListener) \
    MISSING(InputPaneFramework_Advise) \
    MISSING(CoreDragOperationFunctions_StartAsync) \
    MISSING(InitializeXamlDiagnosticsEx) \
    FUNCTION(VisualDiagnosticsPort_Register) \
    FUNCTION(VisualDiagnosticsPort_Unregister) \
    FUNCTION(DxPrivates_PartnerDeviceFromDevice) \
    FUNCTION(TextInput_SetTextPrediction) \
    FUNCTION(TextInput_SetKeyboardSkin) \
    FUNCTION(Windowing_GetWindowIdFromWindow) \
    FUNCTION(Windowing_GetWindowFromWindowId) \
    FUNCTION(Windowing_GetDisplayIdFromMonitor) \
    FUNCTION(Windowing_GetMonitorFromDisplayId) \
    MISSING(FrameworkInputView_RegisterListener) \
    MISSING(FrameworkInputView_UnregisterListener) \
    MISSING(FrameworkUdk_Diagnostic) \
    FUNCTION(ResourceManager_GetDefaultResourcePathForPackageFullName) \
    MISSING(DxPrivates_WarpPrivateAPIFromDevice) \
    MISSING(DCompPrivates_CreateColorContent)

#define FUNCTION_TABLE_1(FUNCTION, MISSING) \
    MISSING(DCompPrivates_OpenAndAttachSharedTarget)

#define FUNCTION_TABLE_2(FUNCTION, MISSING) \
    MISSING(PowerNotifications_GetCompositeBatteryStatus) \
    MISSING(PowerNotifications_RegisterCompositeBatteryStatusChangedListener) \
    MISSING(PowerNotifications_UnregisterCompositeBatteryStatusChangedListener) \
    MISSING(PowerNotifications_GetDischargeTime) \
    MISSING(PowerNotifications_RegisterDischargeTimeChangedListener) \
    MISSING(PowerNotifications_UnregisterDischargeTimeChangedListener) \
    MISSING(PowerNotifications_GetEnergySaverStatus) \
    MISSING(PowerNotifications_RegisterEnergySaverStatusChangedListener) \
    MISSING(PowerNotifications_UnregisterEnergySaverStatusChangedListener) \
    MISSING(PowerNotifications_GetPowerCondition) \
    MISSING(PowerNotifications_RegisterPowerConditionChangedListener) \
    MISSING(PowerNotifications_UnregisterPowerConditionChangedListener) \
    MISSING(PowerNotifications_GetDisplayStatus) \
    MISSING(PowerNotifications_RegisterDisplayStatusChangedListener) \
    MISSING(PowerNotifications_UnregisterDisplayStatusChangedListener) \
    MISSING(PowerNotifications_RegisterSystemIdleStatusChangedListener) \
    MISSING(PowerNotifications_UnregisterSystemIdleStatusChangedListener) \
    MISSING(PowerNotifications_GetPowerSchemePersonality) \
    MISSING(PowerNotifications_RegisterPowerSchemePersonalityChangedListener) \
    MISSING(PowerNotifications_UnregisterPowerSchemePersonalityChangedListener) \
    MISSING(PowerNotifications_GetUserPresenceStatus) \
    MISSING(PowerNotifications_RegisterUserPresenceStatusChangedListener) \
    MISSING(PowerNotifications_UnregisterUserPresenceStatusChangedListener) \
    FUNCTION(DCompPrivates_CreateCompositionBatchQuery)

#define FUNCTION_TABLE_3(FUNCTION, MISSING) \
    FUNCTION(DCompPrivates_CreateSharedVisualHandle) \
    FUNCTION(DCompPrivates_OpenSharedDCompositionObject) \
    MISSING(DxPrivates_SwapChainPartnerFromDxgiSwapChain) \
    FUNCTION(DCompPrivates_ResizeDCompositionSurface)

#define FUNCTION_TABLE_4(FUNCTION, MISSING) \
    MISSING(PushNotifications_RegisterFullTrustApplication) \
    MISSING(PushNotifications_UnregisterFullTrustApplication) \
    MISSING(PushNotifications_RegisterNotificationSinkForFullTrustApplication) \
    MISSING(PushNotifications_UnregisterNotificationSinkForFullTrustApplication) \
    MISSING(PushNotifications_GetFullTrustApplicationsWithChannels) \
    MISSING(PushNotifications_CreateChannelWithRemoteIdentifier) \
    MISSING(PushNotifications_CloseChannel) \
    MISSING(Windowing_DeletedFunctionTable4Entry8) \
    MISSING(Windowing_DeletedFunctionTable4Entry9) \
    FUNCTION(Windowing_GetIconIdFromIcon) \
    FUNCTION(Windowing_GetIconFromIconId)

#define FUNCTION_TABLE_5(FUNCTION, MISSING) \
    MISSING(ToastNotifications_PostToast) \
    MISSING(ToastNotifications_RemoveToast) \
    MISSING(ToastNotifications_QuerySettings) \
    MISSING(ToastNotifications_GetHistory) \
    MISSING(ToastNotifications_RemoveToastsWithTagAndGroup) \
    MISSING(ToastNotifications_RemoveAllToastsForApp) \
    MISSING(ToastNotifications_UpdateNotificationData)

#define FUNCTION_TABLE_6(FUNCTION, MISSING) \
    MISSING(ToastNotifications_RetrieveAssets) \
    MISSING(DCompPrivates_CreateSharedVisual) \
    MISSING(DCompPrivates_OpenSharedResourceHandle)

#define FUNCTION_TABLE_7(FUNCTION, MISSING) \
    FUNCTION(DCompPrivates_SetVisualRelativeSize) \
    FUNCTION(InputPrivates_InputSite_GetForInputSink) \
    FUNCTION(InputPrivates_GetActivationConfiguration) \
    MISSING(DisplayPrivates_DisplayConfigGetAdvancedColorInfo) \
    MISSING(DisplayPrivates_GetCurrentColorProfilePath) \
    MISSING(DisplayPrivates_RegisterStereoChangedListener) \
    MISSING(DisplayPrivates_UnregisterStereoChangedListener) \
    MISSING(DisplayPrivates_CreateDisplayEvents)

#define FUNCTION_TABLE_8(FUNCTION, MISSING) \
    MISSING(MediaPlayerExtension_GetCurrentMediaPlaybackItem)

#define FUNCTION_TABLE_9(FUNCTION, MISSING) \
    FUNCTION(DCompPrivates_SetVisualSize) \
    FUNCTION(DxPrivates_WarpPalGetDeviceCaps) \
    FUNCTION(DxPrivates_WarpPalCreateExtensionFactory)

#define FUNCTION_TABLE_10(FUNCTION, MISSING) \
    MISSING(AppModelApi_GetProgIdAndACIDForInputs) \
    MISSING(Uup_SRAddOrUpdateUupProduct)

#define FUNCTION_TABLE_11(FUNCTION, MISSING) \
    MISSING(AppxPackageVolumeReset_CheckDeviceForAppReset) \
    MISSING(AppxPackageVolumeReset_RepairDeviceWithAppReset) \
    FUNCTION(AutomationExtension_IsUiaEndpointsSupported) \
    MISSING(DCompPrivates_SetCommitCompletionEvent) \
    FUNCTION(InputPrivates_IsShellManagedHwnd) \
    MISSING(Uup_SRGetAllPackageFullNamesInUupProducts) \
    MISSING(Uup_SRGetAllUupProductsForPackageFullName) \
    MISSING(Workloads_FindIds) \
    MISSING(Workloads_GetWorkload) \
    MISSING(PackageManagement_IsPackageRegistrationPending) \
    MISSING(PackageManagement_ResetPackageAsync) \
    MISSING(PackageManagement_RepairPackageAsync)
