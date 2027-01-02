add_subdirectory(makeimg)

list(APPEND SOURCE
    ChildFramePaint.c
    CompositionInputSink.c
    DefaultInputLanguage.c
    DelegateInput.c
    FrameChangeUpdateRegion.c
    FrameworkExports.c
    UserExports.c
    BackgroundOrder.c
    LateActivation.c
    LayeredHitTest.c
    LayeredNoAttributes.c
    LayeredWindowAlpha.c
    ClipboardStations.c
    LowerIntegrity.c
    MenuItemsWhileOpen.c
    OtherProcess.c
    PointerMessages.c
    PasswordText.c
    PointerData.c
    PointerDeviceRects.c
    ScrollBarTracking.c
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
    BlockScreenText.c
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
    CallbackException.c
    CallbackNesting.c
    ChangeDisplaySettingsReset.c
    CaptionMetrics.c
    CharFuncs.c
    ChildThreadClickActivate.c
    ClassicHiDpi.c
    ClassicRadioButton.c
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
    CopyDataHook.c
    CopyImage.c
    CopyImage_Icon.c
    CopyImage_DataFile.c
    ControlExtraBytes.c
    CursorDisplayChange.c
    CursorFileFrames.c
    CursorPresentation.c
    CursorState.c
    CreateDialog.c
    CreateStructHook.c
    DesktopClassClone.c
    DesktopCloseWindows.c
    DialogBaseUnits.c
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
    DefaultInputLang.c
    DefaultWindowMonitor.c
    DeferWindowPos.c
    DefFrameProc.c
    DefWindowProcForward.c
    DefWindowProcNull.c
    DefWindowProcRoot.c
    DeskWallpaper.c
    DestroyCursorIcon.c
    DestroyActiveWindow.c
    DestroyWindow.c
    DialogAccelerator.c
    DialogDpiChangeBehavior.c
    DialogPlacement.c
    DialogShellFont.c
    DialogOwnerDestroyed.c
    DestroyedSubMenu.c
    DisplayConfigTarget.c
    DM_REPOSITION.c
    Dpi.c
    DpiHostingBehavior.c
    DpiAwareness.c
    DpiScaling.c
    DpiVirtualization.c
    DrawCaptionFont.c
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
    FrameChangedErase.c
    SiblingUpdateRegion.c
    EnumDisplaySettings.c
    FocusInputLanguage.c
    FocusActivation.c
    ForegroundAfterClick.c
    ForegroundLockClick.c
    ForegroundAfterHide.c
    ForegroundClickActive.c
    ForegroundDyingWindow.c
    FindWindowExBadName.c
    FontSmoothingSettings.c
    ForegroundConsoleMessageBox.c
    ForegroundHideLaunch.c
    ForegroundLaunchTime.c
    ForegroundLaunch.c
    ForegroundPending.c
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
    MouseCapture.c
    MovePendingPress.c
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
    KeyStateRepeat.c
    KeyboardInput.c
    KeyboardLayout.c
    WindowEnumeration.c
    EnableWindowState.c
    MessageBoxDialog.c
    MessageBoxLayout.c
    MouseInput.c
    MouseLeaveOtherThread.c
    ForegroundRightInput.c
    ForegroundSwitch.c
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
    LowColorModes.c
    LowLevelHooks.c
    MainDisplaySettings.c
    MaximizedCaptionClick.c
    MaximizedCaptionDrag.c
    MaximizedMonitor.c
    MaximizedMonitorClip.c
    MenuKeyboardCues.c
    MenuOutsideClick.c
    MenuTrackingMessages.c
    MenuUI.c
    MenuItemData.c
    MenuAfterEndedThread.c
    MenuDestroyedWhileOpen.c
    MenuOfEndedThread.c
    MenuBarBackground.c
    MenuWindowBarInfo.c
    SystemMenuBarInfo.c
    MessageRange.c
    MessageWaitEnds.c
    MessageWaitMasks.c
    LithuanianUserMenus.c
    MessageStateAnalyzer.c
    MonitorArrange.c
    MonitorDpi.c
    MultiMonitor.c
    DisconnectedDisplay.c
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
    PeekSentMessages.c
    BackgroundActivation.c
    RebuiltMenuBar.c
    EmptyFocusActivation.c
    ForegroundInputSender.c
    PeekWakeBits.c
    OwnWindowCalls.c
    OwnerDestroy.c
    OwnerReparented.c
    OwnerDrawButtonCues.c
    PersianLayout.c
    ArabicText.c
    AsyncWindowOrder.c
    WindowMirroring.c
    PhysicalPoint.c
    PhysicalToLogicalPoint.c
    LogicalToPhysicalPoint.c
    PrintScreenCapture.c
    PrintNonClient.c
    PrintWindowContent.c
    PrivateExports.c
    PrivateExtractIcons.c
    ProcessExitThreads.c
    RawInput.c
    RealGetWindowClass.c
    RedrawWindow.c
    RedrawChildren.c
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
    ServiceDisplay.c
    SendMessageTimeoutBuffer.c
    SendMessageBadPointer.c
    SendMessageInvalidNestedPointer.c
    SendMessageNoStructure.c
    ServiceAccountDesktop.c
    ServiceNotification.c
    SendMessageTimeoutHung.c
    SentWhilePeeking.c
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
    ShowMoved.c
    SnapArranged.c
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
    StaticBackground.c
    SwitchDesktopActivate.c
    StartMenuKeys.c
    SwitchToThisWindow.c
    SystemMenu.c
    ThreadHooks.c
    SystemMenuDestroy.c
    TopmostBand.c
    SystemCursorSize.c
    SystemParametersInfo.c
    SystemTimerDispatch.c
    SystemTimerExports.c
    TimerProcException.c
    WindowStateStyle.c
    WorkAreaMaximized.c
    TrackMouseEvent.c
    TrackPopupMenuEx.c
    TrackPopupMenuPlacement.c
    TransformPoint.c
    UiStateDefault.c
    UncoveredWindow.c
    UnpumpedWindow.c
    UpdateRectMapping.c
    UpdateRegion.c
    UserHandleCount.c
    UserExportTable.c
    UndrawnWindow.c
    UserHandleGrantAccess.c
    UserObjectQuota.c
    VirtualKey.c
    WaitForInputIdle.c
    WaitMessage.c
    WaitWinEvent.c
    WindowBand.c
    WindowDcBitmap.c
    WindowStationErrors.c
    WindowStationNull.c
    WindowStationAttributes.c
    WindowStationSecurity.c
    WindowPlacementWorkArea.c
    WindowPosPaintOrder.c
    WindowPosInsertAfter.c
    WindowProcCallbackFailure.c
    WindowProcRegisters.c
    WindowCreateTerminate.c
    WindowOrderEvents.c
    WndProc.c
    WindowLimits.c
    wsprintf.c)

list(APPEND PCH_SKIP_SOURCE
    RegisterTouchWindow.c
    testlist.c)

add_executable(user32_apitest
    ${SOURCE}
    ${PCH_SKIP_SOURCE}
    user32_apitest.rc
    user32_apitest_1bpp.rc)
target_include_directories(user32_apitest PRIVATE ${LIBERNT_SOURCE_DIR}/subsystems/win/win32k/include)

target_link_libraries(user32_apitest wine ${PSEH_LIB})
set_module_type(user32_apitest win32cui)
add_importlibs(user32_apitest usp10 advapi32 imm32 gdi32 gdiplus user32 comctl32 setupapi msvcrt kernel32 ntdll)
add_importlibs(user32_apitest usp10 advapi32 cfgmgr32 imm32 gdi32 gdiplus user32 msvcrt kernel32 ntdll)
add_delay_importlibs(user32_apitest dwmapi uxtheme)
add_pch(user32_apitest precomp.h "${PCH_SKIP_SOURCE}")
add_rostests_file(TARGET user32_apitest)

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
