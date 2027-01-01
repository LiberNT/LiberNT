add_subdirectory(makeimg)

list(APPEND SOURCE
    CompositionInputSink.c
    DelegateInput.c
    FrameChangeUpdateRegion.c
    FrameworkExports.c
    LayeredHitTest.c
    LayeredNoAttributes.c
    LayeredWindowAlpha.c
    PointerData.c
    ThreadCompletions.c
    TouchProximity.c
    AcceleratorAlignment.c
    ForeignObjectOwner.c
    PositionListOwner.c
    AltTabHook.c
    AnimatedCursor.c
    AttachThreadInput.c
    AttachedInputLanguage.c
    AttachedQueueMouseMove.c
    BoolReturnValues.c
    ../include/msgtrace.c
    CalculatePopupWindowPosition.c
    CharLowerUpper.c
    CallWndProcHookThread.c
    MinimizeSizeMessage.c
    MaximizedFrameChange.c
    MinimizeZOrder.c
    CallWindowProc.c
    CallbackCallerRegisters.c
    CallbackNesting.c
    ChangeDisplaySettingsReset.c
    CaptionMetrics.c
    CharFuncs.c
    ClassicHiDpi.c
    ClipCursor.c
    ClipCursorForeground.c
    CompositorWindows.c
    CloseWindow.c
    ConsoleControl.c
    ClipboardAccess.c
    ClipboardData.c
    DeleteItemMessage.c
    FrameMetrics.c
    ComboBox.c
    ControlColorOtherThread.c
    CopyImage.c
    CopyImage_Icon.c
    CopyImage_DataFile.c
    CursorDisplayChange.c
    CursorPresentation.c
    CreateDialog.c
    CreateStructHook.c
    DesktopClassClone.c
    DesktopCloseWindows.c
    DisplayChangeBroadcast.c
    DisplayChangeDesktops.c
    DisplayChangeMaximized.c
    DisplayDcAfterShrink.c
    DisplayDeviceAttach.c
    DisplayDeviceRemoval.c
    DisplayReturn.c
    DisplayOrientation.c
    DisplayTopology.c
    ForegroundLastInput.c
    RemoteDisplayAdapter.c
    RemoteDisplayModeRemoval.c
    RemoteDisplayContent.c
    RemoteDisplayResize.c
    CreateIconFromResourceEx.c
    CoveredWindow.c
    CreateWindowEx.c
    CreateWindowThreadExit.c
    CrossThreadChildDestroy.c
    ChildPosParentMove.c
    CrossThreadWindowPos.c
    DefaultWindowMonitor.c
    DeferWindowPos.c
    DefFrameProc.c
    DefWindowProcNull.c
    DefWindowProcRoot.c
    DeskWallpaper.c
    DestroyCursorIcon.c
    DestroyActiveWindow.c
    DestroyWindow.c
    DialogAccelerator.c
    DialogDpiChangeBehavior.c
    DialogShellFont.c
    DialogOwnerDestroyed.c
    DisplayConfigTarget.c
    DM_REPOSITION.c
    Dpi.c
    DpiHostingBehavior.c
    DpiAwareness.c
    DpiScaling.c
    DpiVirtualization.c
    DrawIconEx.c
    DrawText.c
    desktop.c
    EditCompositionForm.c
    EmptyClipboard.c
    EditCreationTitle.c
    EditMirroring.c
    MirroredScrollLook.c
    MirroredScrollBar.c
    EnableScrollBar.c
    EnumDisplaySettings.c
    FocusInputLanguage.c
    ForegroundAfterClick.c
    ForegroundLockClick.c
    ForegroundAfterHide.c
    ForegroundClickActive.c
    FindWindowExBadName.c
    FontSmoothingSettings.c
    ForegroundConsoleMessageBox.c
    ForegroundEventWake.c
    ForegroundHideLaunch.c
    ForegroundRetake.c
    ForegroundRight.c
    ForegroundStartup.c
    FrenchLayouts.c
    GetClassInfo.c
    GetDCEx.c
    GetProp.c
    SetWindowPlacementMaximized.c
    MdiCreateDelivery.c
    RetainedDCResize.c
    ScreenDcShrink.c
    WindowRegionDC.c
    GetIconInfo.c
    GetKeyboardLayoutName.c
    GetKeyState.c
    MouseLLNoMotion.c
    MouseMoveExtraInfo.c
    MouseMoveOnWindowChange.c
    MoveSizeCapture.c
    GuiThreadConversion.c
    KeyboardTypeAhead.c
    GetMessageTime.c
    GetPeekMessage.c
    GetPointerDevices.c
    GetSetWindowInt.c
    GetPropRace.c
    GetSystemMetrics.c
    GetTitleBarInfo.c
    GetTitleBarInfoEx.c
    GetUserObjectInformation.c
    GetWindowPlacement.c
    GhostWindow.c
    GW_ENABLEDPOPUP.c
    HardErrorTerminate.c
    HiddenChildWindowPos.c
    HiddenTopmostActivation.c
    ImeWindow.c
    ImeWindowZOrder.c
    HookChainNested.c
    HookChainRemoval.c
    HookThreadEnds.c
    HookEntry.c
    InitializeLpkHooks.c
    KeyboardAttachedThread.c
    InjectTouchInput.c
    InputMessageSource.c
    InvalidHandles.c
    IsThreadDesktopComposited.c
    IsTopLevelWindow.c
    IsServerSideWindow.c
    JapaneseKeyboard.c
    JobUiWindowAccess.c
    KbdLayout.c
    KeepLastError.c
    LargeMessageBuffers.c
    keybd_event.c
    ListBoxSort.c
    ListTextReply.c
    LntMenuMetrics.c
    LntScrollMetrics.c
    LoadImage.c
    LoadImage_SharedSize.c
    LoadImageGCC.c
    LookupIconIdFromDirectoryEx.c
    MainDisplaySettings.c
    MaximizedCaptionClick.c
    MaximizedCaptionDrag.c
    MaximizedMonitor.c
    MaximizedMonitorClip.c
    MenuKeyboardCues.c
    MenuUI.c
    MenuItemData.c
    MenuAfterEndedThread.c
    MenuDestroyedWhileOpen.c
    MenuOfEndedThread.c
    MenuBarBackground.c
    MenuWindowBarInfo.c
    SystemMenuBarInfo.c
    MessageRange.c
    LithuanianUserMenus.c
    MessageStateAnalyzer.c
    MonitorArrange.c
    MonitorDpi.c
    MultiMonitor.c
    SnapRestore.c
    SnapZones.c
    PointerRect.c
    MinimizedPosition.c
    ModeChangePicture.c
    ModernUser32.c
    MonitorFromRect.c
    MonitorMany.c
    MonitorSequence.c
    NestedActivation.c
    NestedWindowPos.c
    NcMetricsNoWait.c
    NcMetricsSize.c
    NcPaintNoForeground.c
    NcPaintRgn.c
    NestedDialogKeys.c
    NextDlgItem.c
    NonClientPaint.c
    NonClientUpdate.c
    OccludedPageSwitch.c
    OwnedWindowAttach.c
    OwnedZOrder.c
    OwnerDestroy.c
    OwnerDrawButtonCues.c
    PersianLayout.c
    ArabicText.c
    AsyncWindowOrder.c
    WindowMirroring.c
    PhysicalPoint.c
    PhysicalToLogicalPoint.c
    LogicalToPhysicalPoint.c
    PrintScreenCapture.c
    PrintWindowContent.c
    PrivateExtractIcons.c
    RealGetWindowClass.c
    RedrawWindow.c
    RemoveSubMenu.c
    RemoveTwice.c
    RegisterClassEx.c
    RegisterDeviceNotification.c
    RegisterHotKey.c
    ScrollBarRedraw.c
    ScrollBarWndExtra.c
    ScrollWidthChildren.c
    ScrollDC.c
    ScrollBarValueRedraw.c
    ScrollRangeDefault.c
    ScrollWindowEx.c
    UnhookWinEvent.c
    SendMessageTimeout.c
    SendMessageTimeoutBuffer.c
    SendMessageInvalidNestedPointer.c
    SendMessageNoStructure.c
    ServiceAccountDesktop.c
    ServiceNotification.c
    SendMessageTimeoutHung.c
    SetActiveWindow.c
    SetCursorDestroy.c
    SetCursorNoForeground.c
    SetCursorPos.c
    SetFocus.c
    SetParent.c
    SetProp.c
    SetScrollInfo.c
    SetScrollRange.c
    SetWorkAreaBuffer.c
    SnapOtherDisplay.c
    StructPadding.c
    SetWindowPlacement.c
    SharedInputLanguage.c
    ShellHookDestroy.c
    ShellHookFullScreen.c
    SizeMoveTrack.c
    ShellHookShowActive.c
    SetWindowPosOwnerTree.c
    SetWindowPosZOrder.c
    ShellDisplayChange.c
    WindowDisplayAffinity.c
    WindowRegionFrame.c
    ShellWindowQueries.c
    ShellWindowZOrder.c
    ShortIconFile.c
    ShowWindow.c
    SwitchDesktopActivate.c
    SwitchToThisWindow.c
    SystemMenu.c
    SystemMenuDestroy.c
    TopmostBand.c
    SystemParametersInfo.c
    SystemTimerDispatch.c
    WorkAreaMaximized.c
    TrackMouseEvent.c
    TrackPopupMenuEx.c
    TrackPopupMenuPlacement.c
    TransformPoint.c
    UiStateDefault.c
    UipiHooks.c
    UipiLowIntegrity.c
    UncoveredWindow.c
    UnpumpedWindow.c
    UpdateRegion.c
    UserHandleCount.c
    UserHandleGrantAccess.c
    UserObjectQuota.c
    VirtualKey.c
    WaitForInputIdle.c
    WaitMessage.c
    WaitWinEvent.c
    WindowBand.c
    WindowStationErrors.c
    WindowStationNull.c
    WindowStationAttributes.c
    WindowStationSecurity.c
    WindowPlacementWorkArea.c
    WindowPosInsertAfter.c
    WindowProcCallbackFailure.c
    WindowProcRegisters.c
    WindowCreateTerminate.c
    WindowOrderEvents.c
    WndProc.c
    wsprintf.c)

list(APPEND PCH_SKIP_SOURCE
    RegisterTouchWindow.c
    testlist.c)

add_executable(user32_apitest
    ${SOURCE}
    ${PCH_SKIP_SOURCE}
    user32_apitest.rc
    user32_apitest_1bpp.rc)
target_include_directories(user32_apitest PRIVATE ${LIBERNT_SOURCE_DIR}/subsystems/win/win32k)

target_link_libraries(user32_apitest wine win32ksys ${PSEH_LIB})
set_module_type(user32_apitest win32cui)
add_importlibs(user32_apitest usp10 advapi32 imm32 gdi32 gdiplus user32 comctl32 setupapi msvcrt kernel32 ntdll)
add_importlibs(user32_apitest usp10 advapi32 cfgmgr32 imm32 gdi32 gdiplus user32 msvcrt kernel32 ntdll)
add_delay_importlibs(user32_apitest uxtheme)
add_pch(user32_apitest precomp.h "${PCH_SKIP_SOURCE}")
add_rostests_file(TARGET user32_apitest)

spec2def(user32_apitest_uipihook.dll user32_apitest_uipihook.spec)
add_library(user32_apitest_uipihook MODULE
    user32_apitest_uipihook.c
    ${CMAKE_CURRENT_BINARY_DIR}/user32_apitest_uipihook.def)
set_module_type(user32_apitest_uipihook win32dll)
add_importlibs(user32_apitest_uipihook user32 msvcrt kernel32)
add_dependencies(user32_apitest user32_apitest_uipihook)
add_rostests_file(TARGET user32_apitest_uipihook)

add_executable(user32_apitest_layeredchild user32_apitest_layeredchild.c user32_apitest_layeredchild.rc)
target_link_libraries(user32_apitest_layeredchild wine ${PSEH_LIB})
set_module_type(user32_apitest_layeredchild win32cui)
add_importlibs(user32_apitest_layeredchild gdi32 user32 msvcrt kernel32 ntdll)
add_rostests_file(TARGET user32_apitest_layeredchild)

add_executable(user32_apitest_menuui user32_apitest_menuui.c)
set_module_type(user32_apitest_menuui win32gui UNICODE)
add_importlibs(user32_apitest_menuui user32 msvcrt kernel32)
add_rostests_file(TARGET user32_apitest_menuui)
add_dependencies(user32_apitest user32_apitest_menuui)

add_executable(user32_apitest_fghide user32_apitest_fghide.c)
set_module_type(user32_apitest_fghide win32gui UNICODE)
add_importlibs(user32_apitest_fghide user32 msvcrt kernel32)
add_rostests_file(TARGET user32_apitest_fghide)
add_dependencies(user32_apitest user32_apitest_fghide)

add_executable(user32_apitest_fglaunch user32_apitest_fglaunch.c)
set_module_type(user32_apitest_fglaunch win32gui UNICODE)
add_importlibs(user32_apitest_fglaunch user32 msvcrt kernel32)
add_rostests_file(TARGET user32_apitest_fglaunch)
add_dependencies(user32_apitest user32_apitest_fglaunch)

add_executable(user32_apitest_defwindow user32_apitest_defwindow.c)
set_module_type(user32_apitest_defwindow win32gui UNICODE)
add_importlibs(user32_apitest_defwindow user32 msvcrt kernel32)
add_rostests_file(TARGET user32_apitest_defwindow)
add_dependencies(user32_apitest user32_apitest_defwindow)

add_executable(user32_apitest_waitidle user32_apitest_waitidle.c)
set_module_type(user32_apitest_waitidle win32gui UNICODE)
add_importlibs(user32_apitest_waitidle user32 msvcrt kernel32)
add_rostests_file(TARGET user32_apitest_waitidle)
add_dependencies(user32_apitest user32_apitest_waitidle)

add_rostests_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/verclasstest1.manifest")
add_rostests_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/verclasstest2.manifest")
