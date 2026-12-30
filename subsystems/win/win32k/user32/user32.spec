@ stdcall _UserTestTokenForInteractive(ptr ptr)
@ stdcall ActivateKeyboardLayout(long long) NtUserActivateKeyboardLayout
@ stdcall AddClipboardFormatListener(long) NtUserAddClipboardFormatListener
@ stdcall AddVisualIdentifier(ptr ptr) NtUserAddVisualIdentifier
@ stdcall AdjustWindowRect(ptr long long)
@ stdcall AdjustWindowRectEx(ptr long long long)
@ stdcall AdjustWindowRectExForDpi(ptr long long long long)
@ stdcall AllowForegroundActivation()
@ stdcall AllowSetForegroundWindow(long) NtUserAllowSetForegroundWindow
@ stdcall AnimateWindow(long long long)
@ stdcall AnyPopup()
@ stdcall AppendMenuA(long long long ptr)
@ stdcall AppendMenuW(long long long ptr)
@ stdcall AreDpiAwarenessContextsEqual(long long)
@ stdcall ArrangeIconicWindows(long) NtUserArrangeIconicWindows
@ stdcall AttachThreadInput(long long long) NtUserAttachThreadInput
@ stdcall BeginDeferWindowPos(long) NtUserBeginDeferWindowPos
@ stdcall BeginPaint(long ptr) NtUserBeginPaint
@ stdcall BlockInput(long) NtUserBlockInput
@ stdcall BringWindowToTop(long)
@ stdcall BroadcastSystemMessage(long ptr long long long) BroadcastSystemMessageA
@ stdcall BroadcastSystemMessageA(long ptr long long long)
@ stdcall BroadcastSystemMessageExA(long ptr long long long ptr)
@ stdcall BroadcastSystemMessageExW(long ptr long long long ptr)
@ stdcall BroadcastSystemMessageW(long ptr long long long)
@ stdcall BuildReasonArray(ptr ptr ptr)
@ stdcall CalculatePopupWindowPosition(ptr ptr long ptr ptr) NtUserCalculatePopupWindowPosition
@ stdcall CallMsgFilter(ptr long) NtUserCallMsgFilter
@ stdcall CallMsgFilterA(ptr long) NtUserCallMsgFilter
@ stdcall CallMsgFilterW(ptr long) NtUserCallMsgFilter
@ stdcall CallNextHookEx(long long long long) NtUserCallNextHookEx
@ stdcall CallWindowProcA(ptr long long long long)
@ stdcall CallWindowProcW(ptr long long long long)
@ stdcall CancelShutdown()
@ stdcall CascadeChildWindows(long long)
@ stdcall CascadeWindows(long long ptr long ptr)
@ stdcall ChangeClipboardChain(long long) NtUserChangeClipboardChain
@ stdcall ChangeDisplaySettingsA(ptr long)
@ stdcall ChangeDisplaySettingsExA(str ptr long long ptr)
@ stdcall ChangeDisplaySettingsExW(wstr ptr long long ptr)
@ stdcall ChangeDisplaySettingsW(ptr long)
@ stdcall ChangeMenuA(long long ptr long long)
@ stdcall ChangeMenuW(long long ptr long long)
@ stdcall ChangeWindowMessageFilter(long long) NtUserChangeWindowMessageFilter
@ stdcall ChangeWindowMessageFilterEx(long long long ptr) NtUserChangeWindowMessageFilterEx
@ stdcall CharLowerA(str)
@ stdcall CharLowerBuffA(str long)
@ stdcall CharLowerBuffW(wstr long)
@ stdcall CharLowerW(wstr)
@ stdcall CharNextA(str)
@ stdcall CharNextExA(long str long)
@ stdcall CharNextW(wstr)
@ stdcall CharPrevA(str str)
@ stdcall CharPrevExA(long str str long)
@ stdcall CharPrevW(wstr wstr)
@ stdcall CharToOemA(str ptr)
@ stdcall CharToOemBuffA(str ptr long)
@ stdcall CharToOemBuffW(wstr ptr long)
@ stdcall CharToOemW(wstr ptr)
@ stdcall CharUpperA(str)
@ stdcall CharUpperBuffA(str long)
@ stdcall CharUpperBuffW(wstr long)
@ stdcall CharUpperW(wstr)
@ stdcall CheckBannedOneCoreTransformApi(ptr)
@ stdcall CheckDBCSEnabledExt()
@ stdcall CheckDlgButton(long long long)
@ stdcall CheckMenuItem(long long long) NtUserCheckMenuItem
@ stdcall CheckMenuRadioItem(long long long long long)
@ stdcall CheckProcessForClipboardAccess(ptr ptr) NtUserCheckProcessForClipboardAccess
@ stdcall CheckProcessSession(ptr) NtUserCheckProcessSession
@ stdcall CheckRadioButton(long long long long)
@ stdcall CheckWindowThreadDesktop(ptr ptr) NtUserCheckWindowThreadDesktop
@ stdcall ChildWindowFromPoint(long int64)
@ stdcall ChildWindowFromPointEx(long int64 long)
@ stdcall ClientToScreen(long ptr)
@ stdcall ClipCursor(ptr) NtUserClipCursor
@ stdcall CloseClipboard() NtUserCloseClipboard
@ stdcall CloseDesktop(long) NtUserCloseDesktop
@ stdcall CloseGestureInfoHandle(long)
@ stdcall CloseTouchInputHandle(long)
@ stdcall CloseWindow(long)
@ stdcall CloseWindowStation(long) NtUserCloseWindowStation
@ stdcall ConsoleControl(long ptr long)
@ stdcall ControlMagnification(ptr ptr) NtUserMagControl
@ stdcall ConvertPrimaryPointerToMouseDrag()
@ stdcall CopyAcceleratorTableA(long ptr long)
@ stdcall CopyAcceleratorTableW(long ptr long) NtUserCopyAcceleratorTable
@ stdcall CopyIcon(long)
@ stdcall CopyImage(long long long long long)
@ stdcall CopyRect(ptr ptr)
@ stdcall CountClipboardFormats() NtUserCountClipboardFormats
@ stdcall CreateAcceleratorTableA(ptr long)
@ stdcall CreateAcceleratorTableW(ptr long) NtUserCreateAcceleratorTable
@ stdcall CreateCaret(long long long long) NtUserCreateCaret
@ stdcall CreateCursor(long long long long long ptr ptr)
@ stdcall CreateDCompositionHwndTarget(ptr ptr ptr) NtUserCreateDCompositionHwndTarget
@ stdcall CreateDesktopA(str str ptr long long ptr)
@ stdcall CreateDesktopExA(ptr ptr ptr ptr ptr ptr ptr ptr)
@ stdcall CreateDesktopExW(ptr ptr ptr ptr ptr ptr ptr ptr)
@ stdcall CreateDesktopW(wstr wstr ptr long long ptr)
@ stdcall CreateDialogIndirectParamA(long ptr long ptr long)
@ stdcall CreateDialogIndirectParamW(long ptr long ptr long)
@ stdcall CreateDialogParamA(long str long ptr long)
@ stdcall CreateDialogParamW(long wstr long ptr long)
@ stdcall CreateIcon(long long long long long ptr ptr)
@ stdcall CreateIconFromResource(ptr long long long)
@ stdcall CreateIconFromResourceEx(ptr long long long long long long)
@ stdcall CreateIconIndirect(ptr)
@ stdcall CreateMDIWindowA(str str long long long long long long long long)
@ stdcall CreateMDIWindowW(wstr wstr long long long long long long long long)
@ stdcall CreateMenu() NtUserCreateMenu
@ stdcall CreatePopupMenu() NtUserCreatePopupMenu
@ stdcall CreateSyntheticPointerDevice(long long long)
@ stdcall CreateSystemThreads(ptr)
@ stdcall CreateWindowExA(long str str long long long long long long long long ptr)
@ stdcall CreateWindowExW(long wstr wstr long long long long long long long long ptr)
@ stdcall CreateWindowInBand(long wstr wstr long long long long long long long long ptr long)
@ stdcall CreateWindowInBandEx(ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr)
@ stdcall CreateWindowIndirect(ptr)
@ stdcall CreateWindowStationA(str long long ptr)
@ stdcall CreateWindowStationW(wstr long long ptr)
@ stdcall CsrBroadcastSystemMessageExW(ptr ptr ptr ptr ptr ptr)
@ stdcall CtxInitUser32()
@ stdcall DdeAbandonTransaction(long long long)
@ stdcall DdeAccessData(long ptr)
@ stdcall DdeAddData(long ptr long long)
@ stdcall DdeClientTransaction(ptr long long long long long long ptr)
@ stdcall DdeCmpStringHandles(long long)
@ stdcall DdeConnect(long long long ptr)
@ stdcall DdeConnectList(long long long long ptr)
@ stdcall DdeCreateDataHandle(long ptr long long long long long)
@ stdcall DdeCreateStringHandleA(long str long)
@ stdcall DdeCreateStringHandleW(long wstr long)
@ stdcall DdeDisconnect(long)
@ stdcall DdeDisconnectList(long)
@ stdcall DdeEnableCallback(long long long)
@ stdcall DdeFreeDataHandle(long)
@ stdcall DdeFreeStringHandle(long long)
@ stdcall DdeGetData(long ptr long long)
@ stdcall DdeGetLastError(long)
@ stdcall DdeImpersonateClient(long)
@ stdcall DdeInitializeA(ptr ptr long long)
@ stdcall DdeInitializeW(ptr ptr long long)
@ stdcall DdeKeepStringHandle(long long)
@ stdcall DdeNameService(long long long long)
@ stdcall DdePostAdvise(long long long)
@ stdcall DdeQueryConvInfo(long long ptr)
@ stdcall DdeQueryNextServer(long long)
@ stdcall DdeQueryStringA(long long ptr long long)
@ stdcall DdeQueryStringW(long long ptr long long)
@ stdcall DdeReconnect(long)
@ stdcall DdeSetQualityOfService(long ptr ptr)
@ stdcall DdeSetUserHandle(long long long)
@ stdcall DdeUnaccessData(long)
@ stdcall DdeUninitialize(long)
@ stdcall DefDlgProcA(long long long long) NTDLL.NtdllDialogWndProc_A
@ stdcall DefDlgProcW(long long long long) NTDLL.NtdllDialogWndProc_W
@ stdcall DeferWindowPos(long long long long long long long long)
@ stdcall DeferWindowPosAndBand(ptr ptr ptr ptr ptr ptr ptr ptr ptr)
@ stdcall DefFrameProcA(long long long long long)
@ stdcall DefFrameProcW(long long long long long)
@ stdcall DefMDIChildProcA(long long long long)
@ stdcall DefMDIChildProcW(long long long long)
@ stdcall DefRawInputProc(ptr long long)
@ stdcall DefWindowProcA(long long long long) NTDLL.NtdllDefWindowProc_A
@ stdcall DefWindowProcW(long long long long) NTDLL.NtdllDefWindowProc_W
@ stdcall DeleteMenu(long long long) NtUserDeleteMenu
@ stdcall DeregisterShellHookWindow(long) NtUserDeregisterShellHookWindow
@ stdcall DestroyAcceleratorTable(long) NtUserDestroyAcceleratorTable
@ stdcall DestroyCaret() NtUserDestroyCaret
@ stdcall DestroyCursor(long)
@ stdcall DestroyDCompositionHwndTarget(ptr ptr) NtUserDestroyDCompositionHwndTarget
@ stdcall DestroyIcon(long)
@ stdcall DestroyMenu(long) NtUserDestroyMenu
@ stdcall DestroyReasons(ptr)
@ stdcall DestroySyntheticPointerDevice(ptr) NtUserRemoveInjectionDevice
@ stdcall DestroyWindow(long) NtUserDestroyWindow
@ stdcall DialogBoxIndirectParamA(long ptr long ptr long)
@ stdcall DialogBoxIndirectParamW(long ptr long ptr long)
@ stdcall DialogBoxParamA(long str long ptr long)
@ stdcall DialogBoxParamW(long wstr long ptr long)
@ stdcall DisableProcessWindowsGhosting() NtUserDisableProcessWindowsGhosting
@ stdcall DispatchMessageA(ptr)
@ stdcall DispatchMessageW(ptr)
@ stdcall DisplayConfigGetDeviceInfo(ptr)
@ stdcall DisplayConfigSetDeviceInfo(ptr)
@ stdcall DisplayExitWindowsWarnings(ptr)
@ stdcall DlgDirListA(long str long long long)
@ stdcall DlgDirListComboBoxA(long ptr long long long)
@ stdcall DlgDirListComboBoxW(long ptr long long long)
@ stdcall DlgDirListW(long wstr long long long)
@ stdcall DlgDirSelectComboBoxExA(long ptr long long)
@ stdcall DlgDirSelectComboBoxExW(long ptr long long)
@ stdcall DlgDirSelectExA(long ptr long long)
@ stdcall DlgDirSelectExW(long ptr long long)
@ stdcall DoSoundConnect() NtUserDoSoundConnect
@ stdcall DoSoundDisconnect() NtUserDoSoundDisconnect
@ stdcall DragDetect(long int64)
@ stdcall DragObject(long long long long long) NtUserDragObject
@ stdcall DrawAnimatedRects(ptr long ptr ptr) NtUserDrawAnimatedRects
@ stdcall DrawCaption(long long ptr long)
@ stdcall DrawEdge(long ptr long long)
@ stdcall DrawFocusRect(long ptr)
@ stdcall DrawFrame(ptr ptr ptr ptr)
@ stdcall DrawFrameControl(long ptr long long)
@ stdcall DrawIcon(long long long long)
@ stdcall DrawIconEx(long long long long long long long long long)
@ stdcall DrawMenuBar(long) NtUserDrawMenuBar
@ stdcall DrawStateA(long long ptr long long long long long long long)
@ stdcall DrawStateW(long long ptr long long long long long long long)
@ stdcall DrawTextA(long str long ptr long)
@ stdcall DrawTextExA(long str long ptr long ptr)
@ stdcall DrawTextExW(long wstr long ptr long ptr)
@ stdcall DrawTextW(long wstr long ptr long)
@ stdcall DwmGetDxSharedSurface(ptr ptr ptr ptr ptr ptr)
@ stdcall DwmGetRemoteSessionOcclusionEvent() NtUserDwmGetRemoteSessionOcclusionEvent
@ stdcall DwmGetRemoteSessionOcclusionState() NtUserDwmGetRemoteSessionOcclusionState
@ stdcall DwmKernelShutdown() NtUserDwmKernelShutdown
@ stdcall DwmKernelStartup() NtUserDwmKernelStartup
@ stdcall DwmLockScreenUpdates(long)
@ stdcall DwmValidateWindow(ptr ptr) NtUserDwmValidateWindow
@ stdcall EditWndProc(long long long long) EditWndProcA
@ stdcall EmptyClipboard() NtUserEmptyClipboard
@ stdcall EnableMenuItem(long long long) NtUserEnableMenuItem
@ stdcall EnableMouseInPointer(long) NtUserEnableMouseInPointer
@ stdcall EnableNonClientDpiScaling(long) NtUserEnableNonClientDpiScaling
@ stdcall EnableOneCoreTransformMode() NtEnableOneCoreTransformMode
@ stdcall EnableScrollBar(long long long)
@ stdcall EnableSessionForMMCSS(ptr)
@ stdcall EnableWindow(long long) NtUserEnableWindow
@ stdcall EndDeferWindowPos(long)
@ stdcall EndDeferWindowPosEx(ptr ptr) NtUserEndDeferWindowPosEx
@ stdcall EndDialog(long long)
@ stdcall EndMenu() NtUserEndMenu
@ stdcall EndPaint(long ptr) NtUserEndPaint
@ stdcall EndTask(long long long)
@ stdcall EnterReaderModeHelper(ptr)
@ stdcall EnumChildWindows(long ptr long)
@ stdcall EnumClipboardFormats(long) NtUserEnumClipboardFormats
@ stdcall EnumDesktopsA(ptr ptr long)
@ stdcall EnumDesktopsW(ptr ptr long)
@ stdcall EnumDesktopWindows(long ptr ptr)
@ stdcall EnumDisplayDevicesA(str long ptr long)
@ stdcall EnumDisplayDevicesW(wstr long ptr long)
@ stdcall EnumDisplayMonitors(long ptr ptr long) NtUserEnumDisplayMonitors
@ stdcall EnumDisplaySettingsA(str long ptr)
@ stdcall EnumDisplaySettingsExA(str long ptr long)
@ stdcall EnumDisplaySettingsExW(wstr long ptr long)
@ stdcall EnumDisplaySettingsW(wstr long ptr )
@ stdcall EnumPropsA(long ptr)
@ stdcall EnumPropsExA(long ptr long)
@ stdcall EnumPropsExW(long ptr long)
@ stdcall EnumPropsW(long ptr)
@ stdcall EnumThreadWindows(long ptr long)
@ stdcall EnumWindows(ptr long)
@ stdcall EnumWindowStationsA(ptr long)
@ stdcall EnumWindowStationsW(ptr long)
@ stdcall EqualRect(ptr ptr)
@ stdcall EvaluateProximityToPolygon(long ptr ptr ptr)
@ stdcall EvaluateProximityToRect(ptr ptr ptr)
@ stdcall ExcludeUpdateRgn(long long) NtUserExcludeUpdateRgn
@ stdcall ExitWindowsEx(long long)
@ stdcall FillRect(long ptr long)
@ stdcall FindWindowA(str str)
@ stdcall FindWindowExA(long long str str)
@ stdcall FindWindowExW(long long wstr wstr)
@ stdcall FindWindowW(wstr wstr)
@ stdcall FlashWindow(long long)
@ stdcall FlashWindowEx(ptr) NtUserFlashWindowEx
@ stdcall FrameRect(long ptr long)
@ stdcall FreeDDElParam(long long)
@ stdcall FrostCrashedWindow(ptr ptr) NtUserFrostCrashedWindow
@ extern gapfnScSendMessage User32ScSendMessage
@ stdcall GetActiveWindow()
@ stdcall GetAltTabInfo(long long ptr ptr long) GetAltTabInfoA
@ stdcall GetAltTabInfoA(long long ptr ptr long)
@ stdcall GetAltTabInfoW(long long ptr ptr long)
@ stdcall GetAncestor(long long) NtUserGetAncestor
@ stdcall GetAsyncKeyState(long) NtUserGetAsyncKeyState
@ stdcall GetAutoRotationState(ptr) NtUserGetAutoRotationState
@ stdcall GetAwarenessFromDpiAwarenessContext(long)
@ stdcall GetCapture()
@ stdcall GetCaretBlinkTime() NtUserGetCaretBlinkTime
@ stdcall GetCaretPos(ptr) NtUserGetCaretPos
@ stdcall GetCIMSSM(ptr) NtUserGetCIMSSM
@ stdcall GetClassInfoA(long str ptr)
@ stdcall GetClassInfoExA(long str ptr)
@ stdcall GetClassInfoExW(long wstr ptr)
@ stdcall GetClassInfoW(long wstr ptr)
@ stdcall GetClassLongA(long long)
@ stdcall -arch=win64 GetClassLongPtrA(long long)
@ stdcall -arch=win64 GetClassLongPtrW(long long)
@ stdcall GetClassLongW(long long)
@ stdcall GetClassNameA(long ptr long)
@ stdcall GetClassNameW(long ptr long)
@ stdcall GetClassWord(long long)
@ stdcall GetClientRect(long long)
@ stdcall GetClipboardAccessToken(ptr ptr) NtUserGetClipboardAccessToken
@ stdcall GetClipboardData(long)
@ stdcall GetClipboardFormatNameA(long ptr long)
@ stdcall GetClipboardFormatNameW(long ptr long) NtUserGetClipboardFormatName
@ stdcall GetClipboardOwner() NtUserGetClipboardOwner
@ stdcall GetClipboardSequenceNumber() NtUserGetClipboardSequenceNumber
@ stdcall GetClipboardViewer() NtUserGetClipboardViewer
@ stdcall GetClipCursor(ptr) NtUserGetClipCursor
@ stdcall GetComboBoxInfo(long ptr) NtUserGetComboBoxInfo
@ stdcall GetCurrentInputMessageSource(ptr) NtUserGetCurrentInputMessageSource
@ stdcall GetCursor() NtUserGetCursor
@ stdcall GetCursorInfo(ptr) NtUserGetCursorInfo
@ stdcall GetCursorPos(ptr)
@ stdcall GetDC(long) NtUserGetDC
@ stdcall GetDCEx(long long long) NtUserGetDCEx
@ stdcall GetDCompositionHwndBitmap(ptr ptr) NtUserGetDCompositionHwndBitmap
@ stdcall GetDesktopID(ptr ptr) NtUserGetDesktopID
@ stdcall GetDesktopWindow()
@ stdcall GetDialogBaseUnits()
@ stdcall GetDialogControlDpiChangeBehavior(ptr)
@ stdcall GetDialogDpiChangeBehavior(ptr)
@ stdcall GetDisplayAutoRotationPreferences(ptr) NtUserGetDisplayAutoRotationPreferences
@ stdcall GetDisplayConfigBufferSizes(long ptr ptr) NtUserGetDisplayConfigBufferSizes
@ stdcall GetDlgCtrlID(long)
@ stdcall GetDlgItem(long long)
@ stdcall GetDlgItemInt(long long ptr long)
@ stdcall GetDlgItemTextA(long long ptr long)
@ stdcall GetDlgItemTextW(long long ptr long)
@ stdcall GetDoubleClickTime() NtUserGetDoubleClickTime
@ stdcall GetDpiAwarenessContextForProcess(ptr)
@ stdcall GetDpiForSystem()
@ stdcall GetDpiForWindow(long)
@ stdcall GetDpiFromDpiAwarenessContext(long)
@ stdcall GetExtendedPointerDeviceProperty(ptr ptr)
@ stdcall GetFocus()
@ stdcall GetForegroundWindow() NtUserGetForegroundWindow
@ stdcall GetGestureConfig(long long long ptr ptr long) NtUserGetGestureConfig
@ stdcall GetGestureExtraArgs(long long ptr) NtUserGetGestureExtArgs
@ stdcall GetGestureInfo(long ptr) NtUserGetGestureInfo
@ stdcall GetGuiResources(long long) NtUserGetGuiResources
@ stdcall GetGUIThreadInfo(long ptr) NtUserGetGUIThreadInfo
@ stdcall GetIconInfo(long ptr)
@ stdcall GetIconInfoExA(long ptr)
@ stdcall GetIconInfoExW(long ptr)
@ stdcall GetInputDesktop()
@ stdcall GetInputLocaleInfo(ptr ptr)
@ stdcall GetInputState()
@ stdcall GetKBCodePage()
@ stdcall GetKeyboardLayout(long) NtUserGetKeyboardLayout
@ stdcall GetKeyboardLayoutList(long ptr) NtUserGetKeyboardLayoutList
@ stdcall GetKeyboardLayoutNameA(ptr)
@ stdcall GetKeyboardLayoutNameW(ptr)
@ stdcall GetKeyboardState(ptr) NtUserGetKeyboardState
@ stdcall GetKeyboardType(long) NtUserGetKeyboardType
@ stdcall GetKeyNameTextA(long ptr long)
@ stdcall GetKeyNameTextW(long ptr long) NtUserGetKeyNameText
@ stdcall GetKeyState(long) NtUserGetKeyState
@ stdcall GetLastActivePopup(long)
@ stdcall GetLastInputInfo(ptr)
@ stdcall GetLayeredWindowAttributes(long ptr ptr ptr) NtUserGetLayeredWindowAttributes
@ stdcall GetListBoxInfo(long) NtUserGetListBoxInfo
@ stdcall GetMagnificationDesktopColorEffect(ptr)
@ stdcall GetMagnificationDesktopMagnification(ptr ptr ptr)
@ stdcall GetMagnificationDesktopSamplingMode(ptr)
@ stdcall GetMagnificationLensCtxInformation(ptr ptr ptr ptr) NtUserMagGetContextInformation
@ stdcall GetMenu(long)
@ stdcall GetMenuBarInfo(long long long ptr) NtUserGetMenuBarInfo
@ stdcall GetMenuCheckMarkDimensions()
@ stdcall GetMenuContextHelpId(long)
@ stdcall GetMenuDefaultItem(long long long)
@ stdcall GetMenuInfo(long ptr)
@ stdcall GetMenuItemCount(long)
@ stdcall GetMenuItemID(long long)
@ stdcall GetMenuItemInfoA(long long long ptr)
@ stdcall GetMenuItemInfoW(long long long ptr)
@ stdcall GetMenuItemRect(long long long ptr) NtUserGetMenuItemRect
@ stdcall GetMenuState(long long long)
@ stdcall GetMenuStringA(long long ptr long long)
@ stdcall GetMenuStringW(long long ptr long long)
@ stdcall GetMessageA(ptr long long long)
@ stdcall GetMessageExtraInfo()
@ stdcall GetMessagePos()
@ stdcall GetMessageTime()
@ stdcall GetMessageW(ptr long long long)
@ stdcall GetMonitorInfoA(long ptr)
@ stdcall GetMonitorInfoW(long ptr)
@ stdcall GetMouseMovePointsEx(long ptr ptr long long) NtUserGetMouseMovePointsEx
@ stdcall GetNextDlgGroupItem(long long long)
@ stdcall GetNextDlgTabItem(long long long)
@ stdcall GetOpenClipboardWindow() NtUserGetOpenClipboardWindow
@ stdcall GetParent(long)
@ stdcall GetPhysicalCursorPos(ptr)
@ stdcall GetPointerCursorId(long ptr) NtUserGetPointerCursorId
@ stdcall GetPointerDevice(ptr ptr) NtUserGetPointerDevice
@ stdcall GetPointerDeviceCursors(ptr ptr ptr) NtUserGetPointerDeviceCursors
@ stdcall GetPointerDeviceInputSpace(ptr ptr) NtUserGetPointerDeviceInputSpace
@ stdcall GetPointerDeviceOrientation(ptr ptr) NtUserGetPointerDeviceOrientation
@ stdcall GetPointerDeviceProperties(ptr ptr ptr) NtUserGetPointerDeviceProperties
@ stdcall GetPointerDeviceRects(ptr ptr ptr) NtUserGetPointerDeviceRects
@ stdcall GetPointerDevices(ptr ptr) NtUserGetPointerDevices
@ stdcall GetPointerFrameInfo(long ptr ptr)
@ stdcall GetPointerFrameInfoHistory(long ptr ptr ptr)
@ stdcall GetPointerFramePenInfo(long ptr ptr)
@ stdcall GetPointerFramePenInfoHistory(long ptr ptr ptr)
@ stdcall GetPointerFrameTimes(ptr ptr ptr) NtUserGetPointerFrameTimes
@ stdcall GetPointerFrameTouchInfo(long ptr ptr)
@ stdcall GetPointerFrameTouchInfoHistory(long ptr ptr ptr)
@ stdcall GetPointerInfo(long ptr)
@ stdcall GetPointerInfoHistory(long ptr ptr)
@ stdcall GetPointerInputTransform(long long ptr) NtUserGetPointerInputTransform
@ stdcall GetPointerPenInfo(long ptr)
@ stdcall GetPointerPenInfoHistory(long ptr ptr)
@ stdcall GetPointerTouchInfo(long ptr)
@ stdcall GetPointerTouchInfoHistory(long ptr ptr)
@ stdcall GetPointerType(long ptr) NtUserGetPointerType
@ stdcall GetPriorityClipboardFormat(ptr long) NtUserGetPriorityClipboardFormat
@ stdcall GetProcessDefaultLayout(ptr)
@ stdcall GetProcessWindowStation() NtUserGetProcessWindowStation
@ stdcall GetPropA(long str)
@ stdcall GetPropW(long wstr)
@ stdcall GetQueueStatus(long) NtUserGetQueueStatus
@ stdcall GetRawInputBuffer(ptr ptr long) NtUserGetRawInputBuffer
@ stdcall GetRawInputData(ptr long ptr ptr long) NtUserGetRawInputData
@ stdcall GetRawInputDeviceInfoA(ptr long ptr ptr)
@ stdcall GetRawInputDeviceInfoW(ptr long ptr ptr) NtUserGetRawInputDeviceInfo
@ stdcall GetRawInputDeviceList(ptr ptr long) NtUserGetRawInputDeviceList
@ stdcall GetRawPointerDeviceData(long long long ptr ptr) NtUserGetRawPointerDeviceData
@ stdcall GetReasonTitleFromReasonCode(ptr ptr ptr)
@ stdcall GetRegisteredRawInputDevices(ptr ptr long) NtUserGetRegisteredRawInputDevices
@ stdcall GetScrollBarInfo(long long ptr) NtUserGetScrollBarInfo
@ stdcall GetScrollInfo(long long ptr)
@ stdcall GetScrollPos(long long)
@ stdcall GetScrollRange(long long ptr ptr)
@ stdcall GetSendMessageReceiver(ptr)
@ stdcall GetShellWindow()
@ stdcall GetSubMenu(long long)
@ stdcall GetSysColor(long)
@ stdcall GetSysColorBrush(long)
@ stdcall GetSystemDpiForProcess(long) NtUserGetSystemDpiForProcess
@ stdcall GetSystemMenu(long long) NtUserGetSystemMenu
@ stdcall GetSystemMetrics(long)
@ stdcall GetSystemMetricsForDpi(long long)
@ stdcall GetTabbedTextExtentA(long str long long ptr)
@ stdcall GetTabbedTextExtentW(long wstr long long ptr)
@ stdcall GetThreadDesktop(long) NtUserGetThreadDesktop
@ stdcall GetThreadDpiAwarenessContext()
@ stdcall GetThreadDpiHostingBehavior()
@ stdcall GetTitleBarInfo(long ptr) NtUserGetTitleBarInfo
@ stdcall GetTopLevelWindow(ptr) NtUserGetTopLevelWindow
@ stdcall GetTopWindow(long)
@ stdcall GetTouchInputInfo(long long ptr long) NtUserGetTouchInputInfo
@ stdcall GetUnpredictedMessagePos() NtUserGetUnpredictedMessagePos
@ stdcall GetUpdatedClipboardFormats(ptr long ptr) NtUserGetUpdatedClipboardFormats
@ stdcall GetUpdateRect(long ptr long) NtUserGetUpdateRect
@ stdcall GetUpdateRgn(long long long) NtUserGetUpdateRgn
@ stdcall GetUserObjectInformationA(long long ptr long ptr)
@ stdcall GetUserObjectInformationW(long long ptr long ptr) NtUserGetObjectInformation
@ stdcall GetUserObjectSecurity(long ptr ptr long ptr)
@ stdcall GetWindow(long long)
@ stdcall GetWindowBand(ptr ptr) NtUserGetWindowBand
@ stdcall GetWindowCompositionAttribute(ptr ptr) NtUserGetWindowCompositionAttribute
@ stdcall GetWindowCompositionInfo(ptr ptr) NtUserGetWindowCompositionInfo
@ stdcall GetWindowContextHelpId(long) NtUserGetWindowContextHelpId
@ stdcall GetWindowDC(long) NtUserGetWindowDC
@ stdcall GetWindowDisplayAffinity(long ptr) NtUserGetWindowDisplayAffinity
@ stdcall GetWindowDpiAwarenessContext(long)
@ stdcall GetWindowDpiHostingBehavior(long)
@ stdcall GetWindowFeedbackSetting(ptr long long ptr ptr) NtUserGetWindowFeedbackSetting
@ stdcall GetWindowInfo(long ptr)
@ stdcall GetWindowLongA(long long)
@ stdcall -arch=win64 GetWindowLongPtrA(long long)
@ stdcall -arch=win64 GetWindowLongPtrW(long long)
@ stdcall GetWindowLongW(long long)
@ stdcall GetWindowMinimizeRect(ptr ptr) NtUserGetWindowMinimizeRect
@ stdcall GetWindowModuleFileName(long ptr long) GetWindowModuleFileNameA
@ stdcall GetWindowModuleFileNameA(long ptr long)
@ stdcall GetWindowModuleFileNameW(long ptr long)
@ stdcall GetWindowPlacement(long ptr) NtUserGetWindowPlacement
@ stdcall GetWindowProcessHandle(ptr ptr) NtUserGetWindowProcessHandle
@ stdcall GetWindowRect(long ptr)
@ stdcall GetWindowRgn(long long)
@ stdcall GetWindowRgnBox(long ptr)
@ stdcall GetWindowRgnEx(ptr ptr ptr) NtUserGetWindowRgnEx
@ stdcall GetWindowTextA(long ptr long)
@ stdcall GetWindowTextLengthA(long)
@ stdcall GetWindowTextLengthW(long)
@ stdcall GetWindowTextW(long ptr long)
@ stdcall GetWindowThreadProcessId(long ptr)
@ stdcall GetWindowWord(long long)
@ stdcall GetWinStationInfo(ptr)
@ stdcall GhostWindowFromHungWindow(ptr) NtUserGhostWindowFromHungWindow
@ stdcall GrayStringA(long long ptr long long long long long long)
@ stdcall GrayStringW(long long ptr long long long long long long)
@ extern gSharedInfo User32SharedInfo
@ stdcall HideCaret(long) NtUserHideCaret
@ stdcall HiliteMenuItem(long long long long) NtUserHiliteMenuItem
@ stdcall HungWindowFromGhostWindow(ptr) NtUserHungWindowFromGhostWindow
@ stdcall ImpersonateDdeClientWindow(ptr ptr)
@ stdcall IMPGetIMEA(ptr ptr)
@ stdcall IMPGetIMEW(ptr ptr)
@ stdcall IMPQueryIMEA(ptr)
@ stdcall IMPQueryIMEW(ptr)
@ stdcall IMPSetIMEA(ptr ptr)
@ stdcall IMPSetIMEW(ptr ptr)
@ stdcall InflateRect(ptr long long)
@ stdcall InheritWindowMonitor(ptr ptr) NtUserInheritWindowMonitor
@ stdcall InitDManipHook()
@ stdcall InitializeGenericHidInjection(ptr ptr) NtUserInitializeGenericHidInjection
@ stdcall InitializeInputDeviceInjection(long long ptr long ptr long ptr) NtUserInitializeInputDeviceInjection
@ stdcall InitializeLpkHooks(ptr)
@ stdcall InitializePointerDeviceInjection(ptr ptr ptr ptr ptr) NtUserInitializePointerDeviceInjection
@ stdcall InitializePointerDeviceInjectionEx(ptr ptr ptr ptr ptr ptr) NtUserInitializePointerDeviceInjectionEx
@ stdcall InitializeTouchInjection(long long) NtUserInitializeTouchInjection
@ stdcall InjectDeviceInput(ptr ptr long) NtUserInjectDeviceInput
@ stdcall InjectGenericHidInput(ptr ptr long) NtUserInjectGenericHidInput
@ stdcall InjectKeyboardInput(ptr long) NtUserInjectKeyboardInput
@ stdcall InjectMouseInput(ptr long) NtUserInjectMouseInput
@ stdcall InjectPointerInput(ptr ptr ptr) NtUserInjectPointerInput
@ stdcall InjectSyntheticPointerInput(ptr ptr long) NtUserInjectPointerInput
@ stdcall InjectTouchInput(long ptr) NtUserInjectTouchInput
@ stdcall InjectTouchpadAction(ptr long) NtUserInjectTouchpadAction
@ stdcall InputSpaceRegionFromPoint(ptr ptr ptr ptr ptr) NtInputSpaceRegionFromPoint
@ stdcall InSendMessage()
@ stdcall InSendMessageEx(ptr)
@ stdcall InsertMenuA(long long long long ptr)
@ stdcall InsertMenuItemA(long long long ptr)
@ stdcall InsertMenuItemW(long long long ptr)
@ stdcall InsertMenuW(long long long long ptr)
@ stdcall InternalGetWindowText(long ptr long) NtUserInternalGetWindowText
@ stdcall IntersectRect(ptr ptr ptr)
@ stdcall InvalidateRect(long ptr long) NtUserInvalidateRect
@ stdcall InvalidateRgn(long long long) NtUserInvalidateRgn
@ stdcall InvertRect(long ptr)
@ stdcall IsCharAlphaA(long)
@ stdcall IsCharAlphaNumericA(long)
@ stdcall IsCharAlphaNumericW(long)
@ stdcall IsCharAlphaW(long)
@ stdcall IsCharLowerA(long)
@ stdcall IsCharLowerW(long)
@ stdcall IsCharUpperA(long)
@ stdcall IsCharUpperW(long)
@ stdcall IsChild(long long)
@ stdcall IsClipboardFormatAvailable(long) NtUserIsClipboardFormatAvailable
@ stdcall IsDialogMessage(long ptr) IsDialogMessageA
@ stdcall IsDialogMessageA(long ptr)
@ stdcall IsDialogMessageW(long ptr)
@ stdcall IsDlgButtonChecked(long long)
@ stdcall IsGUIThread(long)
@ stdcall IsHungAppWindow(long)
@ stdcall IsIconic(long)
@ stdcall IsImmersiveProcess(ptr)
@ stdcall IsInDesktopWindowBand(ptr)
@ stdcall IsMenu(long)
@ stdcall IsMouseInPointerEnabled() NtUserIsMouseInPointerEnabled
@ stdcall IsOneCoreTransformMode() NtIsOneCoreTransformMode
@ stdcall IsProcessDPIAware()
@ stdcall IsRectEmpty(ptr)
@ stdcall IsServerSideWindow(long)
@ stdcall IsSETEnabled()
@ stdcall IsThreadDesktopComposited()
@ stdcall IsThreadTSFEventAware(ptr)
@ stdcall IsTopLevelWindow(ptr) NtUserIsTopLevelWindow
@ stdcall IsTouchWindow(long ptr) NtUserIsTouchWindow
@ stdcall IsValidDpiAwarenessContext(long)
@ stdcall IsWindow(long)
@ stdcall IsWindowArranged(long)
@ stdcall IsWindowEnabled(long)
@ stdcall IsWindowInDestroy(ptr)
@ stdcall IsWindowUnicode(long)
@ stdcall IsWindowVisible(long)
@ stdcall IsWinEventHookInstalled(long)
@ stdcall IsWow64Message()
@ stdcall IsZoomed(long)
@ stdcall keybd_event(long long long long)
@ stdcall KillTimer(long long) NtUserKillTimer
@ stdcall LoadAcceleratorsA(long str)
@ stdcall LoadAcceleratorsW(long wstr)
@ stdcall LoadBitmapA(long str)
@ stdcall LoadBitmapW(long wstr)
@ stdcall LoadCursorA(long str)
@ stdcall LoadCursorFromFileA(str)
@ stdcall LoadCursorFromFileW(wstr)
@ stdcall LoadCursorW(long wstr)
@ stdcall LoadIconA(long str)
@ stdcall LoadIconW(long wstr)
@ stdcall LoadImageA(long str long long long long)
@ stdcall LoadImageW(long wstr long long long long)
@ stdcall LoadKeyboardLayoutA(str long)
@ stdcall LoadKeyboardLayoutW(wstr long)
@ stdcall LoadMenuA(long str)
@ stdcall LoadMenuIndirectA(ptr)
@ stdcall LoadMenuIndirectW(ptr)
@ stdcall LoadMenuW(long wstr)
@ stdcall LoadStringA(long long ptr long)
@ stdcall LoadStringW(long long ptr long)
@ stdcall LockSetForegroundWindow(long) NtUserLockSetForegroundWindow
@ stdcall LockWindowUpdate(long) NtUserLockWindowUpdate
@ stdcall LockWorkStation()
@ stdcall LogicalToPhysicalPoint(long ptr) NtUserLogicalToPhysicalPoint
@ stdcall LogicalToPhysicalPointForPerMonitorDPI(long ptr) NtUserLogicalToPerMonitorDPIPhysicalPoint
@ stdcall LookupIconIdFromDirectory(ptr long)
@ stdcall LookupIconIdFromDirectoryEx(ptr long long long long)
@ stdcall MakeThreadTSFEventAware(ptr)
@ stdcall MapDialogRect(long ptr)
@ stdcall MapPointsByVisualIdentifier(ptr ptr ptr ptr ptr) NtUserMapPointsByVisualIdentifier
@ stdcall MapVirtualKeyA(long long)
@ stdcall MapVirtualKeyExA(long long long)
@ stdcall MapVirtualKeyExW(long long long)
@ stdcall MapVirtualKeyW(long long)
@ stdcall MapVisualRelativePoints(ptr ptr ptr ptr ptr ptr ptr) NtMapVisualRelativePoints
@ stdcall MapWindowPoints(long long ptr long)
@ stdcall MB_GetString(ptr)
@ stdcall MBToWCSExt(ptr ptr ptr ptr ptr)
@ stdcall MenuItemFromPoint(long long int64)
@ stdcall MessageBeep(long) NtUserMessageBeep
@ stdcall MessageBoxA(long str str long)
@ stdcall MessageBoxExA(long str str long long)
@ stdcall MessageBoxExW(long wstr wstr long long)
@ stdcall MessageBoxIndirectA(ptr)
@ stdcall MessageBoxIndirectW(ptr)
@ stdcall MessageBoxTimeoutA(long str str long long long)
@ stdcall MessageBoxTimeoutW(long wstr wstr long long long)
@ stdcall MessageBoxW(long wstr wstr long)
@ stdcall MITGetCursorUpdateHandle()
@ stdcall MITSetLastInputRecipient(ptr)
@ stdcall MITSynthesizeTouchInput(ptr)
@ stdcall ModifyMenuA(long long long long ptr)
@ stdcall ModifyMenuW(long long long long ptr)
@ stdcall MonitorFromPoint(int64 long)
@ stdcall MonitorFromRect(ptr long)
@ stdcall MonitorFromWindow(long long)
@ stdcall mouse_event(long long long long long)
@ stdcall MoveWindow(long long long long long long) NtUserMoveWindow
@ stdcall MsgWaitForMultipleObjects(long ptr long long long)
@ stdcall MsgWaitForMultipleObjectsEx(long ptr long long long) NtUserMsgWaitForMultipleObjectsEx
@ stdcall NotifyOverlayWindow(ptr ptr)
@ stdcall NotifyWinEvent(long long long long) NtUserNotifyWinEvent
@ stdcall OemKeyScan(long)
@ stdcall OemToCharA(str ptr)
@ stdcall OemToCharBuffA(ptr ptr long)
@ stdcall OemToCharBuffW(ptr ptr long)
@ stdcall OemToCharW(str ptr)
@ stdcall OffsetRect(ptr long long)
@ stdcall OpenClipboard(long)
@ stdcall OpenDesktopA(str long long long)
@ stdcall OpenDesktopW(wstr long long long)
@ stdcall OpenIcon(long)
@ stdcall OpenInputDesktop(long long long) NtUserOpenInputDesktop
@ stdcall OpenThreadDesktop(ptr ptr ptr ptr) NtUserOpenThreadDesktop
@ stdcall OpenWindowStationA(str long long)
@ stdcall OpenWindowStationW(wstr long long)
@ stdcall PackDDElParam(long long long)
@ stdcall PackTouchHitTestingProximityEvaluation(ptr ptr)
@ stdcall PaintDesktop(long) NtUserPaintDesktop
@ stdcall PaintMenuBar(ptr ptr ptr ptr ptr ptr) NtUserPaintMenuBar
@ stdcall PaintMonitor(ptr ptr ptr) NtUserPaintMonitor
@ stdcall PeekMessageA(ptr long long long long)
@ stdcall PeekMessageW(ptr long long long long)
@ stdcall PhysicalToLogicalPoint(long ptr) NtUserPhysicalToLogicalPoint
@ stdcall PhysicalToLogicalPointForPerMonitorDPI(long ptr) NtUserPerMonitorDPIPhysicalToLogicalPoint
@ stdcall PostMessageA(long long long long)
@ stdcall PostMessageW(long long long long)
@ stdcall PostQuitMessage(long) NtUserPostQuitMessage
@ stdcall PostThreadMessageA(long long long long)
@ stdcall PostThreadMessageW(long long long long) NtUserPostThreadMessage
@ stdcall PrintWindow(long long long) NtUserPrintWindow
@ stdcall PrivateExtractIconsA(str long long long ptr ptr long long)
@ stdcall PrivateExtractIconsW(wstr long long long ptr ptr long long)
@ stdcall PrivateRegisterICSProc(ptr)
@ stdcall PtInRect(ptr int64)
@ stdcall QueryBSDRWindow() NtUserQueryBSDRWindow
@ stdcall QueryDisplayConfig(long ptr ptr ptr ptr ptr) NtUserQueryDisplayConfig
@ stdcall RealChildWindowFromPoint(long int64)
@ stdcall RealGetWindowClass(long ptr long) RealGetWindowClassA
@ stdcall RealGetWindowClassA(long ptr long)
@ stdcall RealGetWindowClassW(long ptr long)
@ stdcall ReasonCodeNeedsBugID(ptr)
@ stdcall ReasonCodeNeedsComment(ptr)
@ stdcall RecordShutdownReason(ptr)
@ stdcall RedrawWindow(long ptr long long) NtUserRedrawWindow
@ stdcall RegisterBSDRWindow(ptr ptr) NtUserRegisterBSDRWindow
@ stdcall RegisterClassA(ptr)
@ stdcall RegisterClassExA(ptr)
@ stdcall RegisterClassExW(ptr)
@ stdcall RegisterClassW(ptr)
@ stdcall RegisterClipboardFormatA(str)
@ stdcall RegisterClipboardFormatW(wstr)
@ stdcall RegisterDeviceNotificationA(long ptr long)
@ stdcall RegisterDeviceNotificationW(long ptr long)
@ stdcall RegisterDManipHook() NtUserRegisterDManipHook
@ stdcall RegisterErrorReportingDialog(ptr long) NtUserRegisterErrorReportingDialog
@ stdcall RegisterFrostWindow(ptr ptr)
@ stdcall RegisterGhostWindow(ptr ptr)
@ stdcall RegisterHotKey(long long long long) NtUserRegisterHotKey
@ stdcall RegisterMessagePumpHook(ptr)
@ stdcall RegisterPointerDeviceNotifications(ptr long) NtUserRegisterPointerDeviceNotifications
@ stdcall RegisterPointerInputTarget(ptr long)
@ stdcall RegisterPointerInputTargetEx(ptr long long)
@ stdcall RegisterPowerSettingNotification(long ptr long)
# FIXME: the x86 argument count is not measured; the x64 body is the one GetPointerFrameTouchpadInfo has
@ stdcall RegisterPrecisionTouchpadThread(ptr ptr ptr) GetPointerFrameTouchpadInfo
@ stdcall RegisterRawInputDevices(ptr long long) NtUserRegisterRawInputDevices
@ stdcall RegisterSessionPort(ptr) NtUserRegisterSessionPort
@ stdcall RegisterShellHookWindow(long) NtUserRegisterShellHookWindow
@ stdcall RegisterSuspendResumeNotification(long long)
@ stdcall RegisterTouchHitTestingWindow(long long) NtUserRegisterTouchHitTestingWindow
@ stdcall RegisterTouchWindow(long long)
@ stdcall RegisterWindowMessageA(str)
@ stdcall RegisterWindowMessageW(wstr)
@ stdcall ReleaseCapture() NtUserReleaseCapture
@ stdcall ReleaseDC(long long)
@ stdcall ReleaseDwmHitTestWaiters()
@ stdcall RemoveClipboardFormatListener(long) NtUserRemoveClipboardFormatListener
@ stdcall RemoveInjectionDevice(ptr) NtUserRemoveInjectionDevice
@ stdcall RemoveMenu(long long long) NtUserRemoveMenu
@ stdcall RemovePropA(long str)
@ stdcall RemovePropW(long wstr)
@ stdcall RemoveThreadTSFEventAwareness(ptr)
@ stdcall RemoveVisualIdentifier(ptr) NtUserRemoveVisualIdentifier
@ stdcall ReplyMessage(long) NtUserReplyMessage
# FIXME: the x86 argument count is not measured; the x64 body is the one GetPointerFrameTouchpadInfo has
@ stdcall ReportPointerDeviceInertia(ptr ptr ptr ptr) GetPointerFrameTouchpadInfoHistory
@ stdcall ReportWindowContentInertia(ptr ptr)
@ stdcall ResolveDesktopForWOW(ptr) NtUserResolveDesktopForWOW
@ stdcall ReuseDDElParam(long long long long long)
@ stdcall RIMAddInputObserver(ptr long ptr long long long long ptr) NtRIMAddInputObserver
@ stdcall RIMAreSiblingDevices(ptr ptr ptr) NtRIMAreSiblingDevices
@ stdcall RIMDeviceIoControl(ptr ptr long ptr long ptr long ptr long) NtRIMDeviceIoControl
@ stdcall RIMEnableMonitorMappingForDevice(ptr ptr ptr) NtRIMEnableMonitorMappingForDevice
@ stdcall RIMFreeInputBuffer(ptr ptr) NtRIMFreeInputBuffer
@ stdcall RIMGetDevicePreparsedData(ptr ptr ptr ptr) NtRIMGetDevicePreparsedData
@ stdcall RIMGetDevicePreparsedDataLockfree(ptr ptr ptr) NtRIMGetDevicePreparsedDataLockfree
@ stdcall RIMGetDeviceProperties(ptr ptr ptr) NtRIMGetDeviceProperties
@ stdcall RIMGetDevicePropertiesLockfree(ptr ptr) NtRIMGetDevicePropertiesLockfree
@ stdcall RIMGetPhysicalDeviceRect(ptr ptr ptr) NtRIMGetPhysicalDeviceRect
@ stdcall RIMGetSourceProcessId(ptr ptr ptr) NtRIMGetSourceProcessId
@ stdcall RIMObserveNextInput(ptr) NtRIMObserveNextInput
@ stdcall RIMOnPnpNotification(ptr) NtRIMOnPnpNotification
@ stdcall RIMOnTimerNotification(ptr) NtRIMOnTimerNotification
@ stdcall RIMQueryDevicePath(ptr ptr) NtRIMQueryDevicePath
@ stdcall RIMReadInput(ptr ptr long ptr ptr ptr ptr) NtRIMReadInput
@ stdcall RIMRegisterForInput(long ptr long ptr ptr ptr ptr ptr ptr)
@ stdcall RIMRemoveInputObserver(ptr) NtRIMRemoveInputObserver
@ stdcall RIMSetExtendedDeviceProperty(ptr ptr long) NtRIMSetExtendedDeviceProperty
@ stdcall RIMSetTestModeStatus(long) NtRIMSetTestModeStatus
@ stdcall RIMUnregisterForInput(ptr) NtRIMUnregisterForInput
@ stdcall RIMUpdateInputObserverRegistration(ptr long ptr long) NtRIMUpdateInputObserverRegistration
@ stdcall ScreenToClient(long ptr)
@ stdcall ScrollDC(long long long ptr ptr long ptr) NtUserScrollDC
@ stdcall ScrollWindow(long long long ptr ptr)
@ stdcall ScrollWindowEx(long long long ptr ptr long ptr long) NtUserScrollWindowEx
@ stdcall SendDlgItemMessageA(long long long long long)
@ stdcall SendDlgItemMessageW(long long long long long)
@ stdcall SendIMEMessageExA(long long)
@ stdcall SendIMEMessageExW(long long)
@ stdcall SendInput(long ptr long) NtUserSendInput
@ stdcall SendMessageA(long long long long)
@ stdcall SendMessageCallbackA(long long long long ptr long)
@ stdcall SendMessageCallbackW(long long long long ptr long)
@ stdcall SendMessageTimeoutA(long long long long long long ptr)
@ stdcall SendMessageTimeoutW(long long long long long long ptr)
@ stdcall SendMessageW(long long long long)
@ stdcall SendNotifyMessageA(long long long long)
@ stdcall SendNotifyMessageW(long long long long)
@ stdcall SetActiveWindow(long) NtUserSetActiveWindow
@ stdcall SetCapture(long) NtUserSetCapture
@ stdcall SetCaretBlinkTime(long) NtUserSetCaretBlinkTime
@ stdcall SetCaretPos(long long) NtUserSetCaretPos
@ stdcall SetClassLongA(long long long)
@ stdcall -arch=win64 SetClassLongPtrA(long long long)
@ stdcall -arch=win64 SetClassLongPtrW(long long long)
@ stdcall SetClassLongW(long long long)
@ stdcall SetClassWord(long long long) NtUserSetClassWord
@ stdcall SetClipboardData(long long)
@ stdcall SetClipboardViewer(long) NtUserSetClipboardViewer
@ stdcall SetCoalescableTimer(long long long ptr long) NtUserSetTimer
@ stdcall SetCursor(long) NtUserSetCursor
@ stdcall SetCursorPos(long long) NtUserSetCursorPos
@ stdcall SetDebugErrorLevel(long)
@ stdcall SetDesktopColorTransform(ptr) NtUserSetDesktopColorTransform
@ stdcall SetDeskWallpaper(str)
@ stdcall SetDialogControlDpiChangeBehavior(ptr long long) NtUserSetDialogControlDpiChangeBehavior
@ stdcall SetDialogDpiChangeBehavior(ptr ptr ptr)
@ stdcall SetDisplayAutoRotationPreferences(long) NtUserSetDisplayAutoRotationPreferences
@ stdcall SetDisplayConfig(long ptr long ptr long) NtUserSetDisplayConfig
@ stdcall SetDlgItemInt(long long long long)
@ stdcall SetDlgItemTextA(long long str)
@ stdcall SetDlgItemTextW(long long wstr)
@ stdcall SetDoubleClickTime(long) NtUserSetDoubleClickTime
@ stdcall SetFeatureReportResponse(ptr ptr long) NtUserSetFeatureReportResponse
@ stdcall SetFocus(long) NtUserSetFocus
@ stdcall SetForegroundRedirectionForActivationObject(ptr ptr) NtUserSetForegroundRedirectionForActivationObject
@ stdcall SetForegroundWindow(long) NtUserSetForegroundWindow
@ stdcall SetFullscreenMagnifierOffsetsDWMUpdated(ptr ptr ptr) NtUserSetFullscreenMagnifierOffsetsDWMUpdated
@ stdcall SetGestureConfig(ptr long long ptr long) NtUserSetGestureConfig
@ stdcall SetKeyboardState(ptr) NtUserSetKeyboardState
@ stdcall SetLastErrorEx(long long)
@ stdcall SetLayeredWindowAttributes(ptr long long long) NtUserSetLayeredWindowAttributes
@ stdcall SetMagnificationDesktopColorEffect(ptr)
@ stdcall SetMagnificationDesktopMagnification(ptr ptr ptr ptr)
@ stdcall SetMagnificationDesktopMagnifierOffsetsDWMUpdated(ptr) NtUserSetMagnificationDesktopMagnifierOffsetsDWMUpdated
@ stdcall SetMagnificationDesktopSamplingMode(ptr)
@ stdcall SetMagnificationLensCtxInformation(ptr ptr ptr ptr) NtUserMagSetContextInformation
@ stdcall SetMenu(long long)
@ stdcall SetMenuContextHelpId(long long) NtUserSetMenuContextHelpId
@ stdcall SetMenuDefaultItem(long long long) NtUserSetMenuDefaultItem
@ stdcall SetMenuInfo(long ptr)
@ stdcall SetMenuItemBitmaps(long long long long long)
@ stdcall SetMenuItemInfoA(long long long ptr)
@ stdcall SetMenuItemInfoW(long long long ptr)
@ stdcall SetMessageExtraInfo(long)
@ stdcall SetMessageQueue(long)
@ stdcall SetMirrorRendering(ptr ptr) NtUserSetMirrorRendering
@ stdcall SetParent(long long) NtUserSetParent
@ stdcall SetPhysicalCursorPos(long long)
@ stdcall SetPointerDeviceInputSpace(ptr ptr ptr) NtSetPointerDeviceInputSpace
@ stdcall SetProcessDefaultLayout(long) NtUserSetProcessDefaultLayout
@ stdcall SetProcessDPIAware()
@ stdcall SetProcessDpiAwarenessContext(long)
@ stdcall SetProcessLaunchForegroundPolicy(long long) NtUserSetProcessLaunchForegroundPolicy
@ stdcall SetProcessRestrictionExemption(long) NtUserSetProcessRestrictionExemption
@ stdcall SetProcessWindowStation(long) NtUserSetProcessWindowStation
@ stdcall SetPropA(long str long)
@ stdcall SetPropW(long wstr long)
@ stdcall SetRect(ptr long long long long)
@ stdcall SetRectEmpty(ptr)
@ stdcall SetScrollInfo(long long ptr long)
@ stdcall SetScrollPos(long long long long)
@ stdcall SetScrollRange(long long long long long)
@ stdcall SetShellWindow(long)
@ stdcall SetSysColors(long ptr ptr)
@ stdcall SetSystemCursor(long long) NtUserSetSystemCursor
@ stdcall SetThreadCursorCreationScaling(long) User32SetThreadCursorCreationScaling
@ stdcall SetThreadDesktop(long) NtUserSetThreadDesktop
@ stdcall SetThreadDpiAwarenessContext(ptr)
@ stdcall SetThreadDpiHostingBehavior(long)
@ stdcall SetThreadInputBlocked(ptr ptr) NtUserSetThreadInputBlocked
@ stdcall SetTimer(long long long ptr)
@ stdcall SetUserObjectInformationA(long long ptr long)
@ stdcall SetUserObjectInformationW(long long ptr long)
@ stdcall SetUserObjectSecurity(long ptr ptr)
@ stdcall SetWindowBand(ptr ptr ptr) NtUserSetWindowBand
@ stdcall SetWindowCompositionTransition(ptr ptr ptr ptr ptr ptr ptr) NtUserSetWindowCompositionTransition
@ stdcall SetWindowContextHelpId(long long) NtUserSetWindowContextHelpId
@ stdcall SetWindowDisplayAffinity(long long) NtUserSetWindowDisplayAffinity
@ stdcall SetWindowFeedbackSetting(ptr long long long ptr) NtUserSetWindowFeedbackSetting
@ stdcall SetWindowLongA(long long long)
@ stdcall -arch=win64 SetWindowLongPtrA(long long long)
@ stdcall -arch=win64 SetWindowLongPtrW(long long long)
@ stdcall SetWindowLongW(long long long)
@ stdcall SetWindowPlacement(long ptr) NtUserSetWindowPlacement
@ stdcall SetWindowPos(long long long long long long long) NtUserSetWindowPos
@ stdcall SetWindowRgn(long long long)
@ stdcall SetWindowRgnEx(ptr ptr ptr)
@ stdcall SetWindowsHookA(long ptr)
@ stdcall SetWindowsHookExA(long long long long)
@ stdcall SetWindowsHookExAW(ptr ptr ptr ptr ptr)
@ stdcall SetWindowsHookExW(long long long long)
@ stdcall SetWindowsHookW(long ptr)
@ stdcall SetWindowTextA(long str)
@ stdcall SetWindowTextW(long wstr)
@ stdcall SetWindowWord(long long long) NtUserSetWindowWord
@ stdcall SetWinEventHook(long long long ptr long long long)
@ stdcall ShellSetWindowPos(ptr ptr ptr ptr ptr ptr)
@ stdcall ShowCaret(long) NtUserShowCaret
@ stdcall ShowCursor(long) NtUserShowCursor
@ stdcall ShowOwnedPopups(long long) NtUserShowOwnedPopups
@ stdcall ShowScrollBar(long long long) NtUserShowScrollBar
@ stdcall ShowSystemCursor(long) NtUserShowSystemCursor
@ stdcall ShowWindow(long long) NtUserShowWindow
@ stdcall ShowWindowAsync(long long) NtUserShowWindowAsync
@ stdcall ShutdownBlockReasonCreate(long wstr)
@ stdcall ShutdownBlockReasonDestroy(ptr) NtUserShutdownReasonDestroy
@ stdcall ShutdownBlockReasonQuery(ptr ptr ptr) NtUserShutdownBlockReasonQuery
@ stdcall SignalRedirectionStartComplete() NtUserSignalRedirectionStartComplete
@ stdcall SkipPointerFrameMessages(long) NtUserDiscardPointerFrameMessages
@ stdcall SoftModalMessageBox(ptr)
@ stdcall SoundSentry() NtUserSoundSentry
@ stdcall SubtractRect(ptr ptr ptr)
@ stdcall SwapMouseButton(long) NtUserSwapMouseButton
@ stdcall SwitchDesktop(long)
@ stdcall SwitchDesktopWithFade(ptr ptr ptr)
@ stdcall SwitchToThisWindow(long long) NtUserSwitchToThisWindow
@ stdcall SystemParametersInfoA(long long ptr long)
@ stdcall SystemParametersInfoForDpi(long long ptr long long)
@ stdcall SystemParametersInfoW(long long ptr long)
@ stdcall TabbedTextOutA(long long long str long long ptr long)
@ stdcall TabbedTextOutW(long long long wstr long long ptr long)
@ stdcall TileChildWindows(long long)
@ stdcall TileWindows(long long ptr long ptr)
@ stdcall ToAscii(long long ptr ptr long)
@ stdcall ToAsciiEx(long long ptr ptr long long)
@ stdcall ToUnicode(long long ptr ptr long long)
@ stdcall ToUnicodeEx(long long ptr ptr long long long) NtUserToUnicodeEx
@ stdcall TrackMouseEvent(ptr) NtUserTrackMouseEvent
@ stdcall TrackPopupMenu(long long long long long long ptr)
@ stdcall TrackPopupMenuEx(long long long long long ptr) NtUserTrackPopupMenuEx
@ stdcall TranslateAccelerator(long long ptr) TranslateAcceleratorA
@ stdcall TranslateAcceleratorA(long long ptr)
@ stdcall TranslateAcceleratorW(long long ptr) NtUserTranslateAccelerator
@ stdcall TranslateMDISysAccel(long ptr)
@ stdcall TranslateMessage(ptr)
@ stdcall TranslateMessageEx(ptr ptr)
@ stdcall UnhookWindowsHook(long ptr) NtUserUnhookWindowsHook
@ stdcall UnhookWindowsHookEx(long) NtUserUnhookWindowsHookEx
@ stdcall UnhookWinEvent(long) NtUserUnhookWinEvent
@ stdcall UnionRect(ptr ptr ptr)
@ stdcall UnloadKeyboardLayout(long)
@ stdcall UnpackDDElParam(long long ptr ptr)
@ stdcall UnregisterClassA(str long)
@ stdcall UnregisterClassW(wstr long)
@ stdcall UnregisterDeviceNotification(long)
@ stdcall UnregisterHotKey(long long) NtUserUnregisterHotKey
@ stdcall UnregisterMessagePumpHook()
@ stdcall UnregisterPointerInputTarget(ptr long)
@ stdcall UnregisterPointerInputTargetEx(ptr long)
@ stdcall UnregisterPowerSettingNotification(ptr)
@ stdcall UnregisterSessionPort() NtUserUnregisterSessionPort
@ stdcall UnregisterSuspendResumeNotification(ptr)
@ stdcall UnregisterTouchWindow(long)
@ stdcall UpdateDefaultDesktopThumbnail(ptr ptr ptr ptr ptr) NtUserUpdateDefaultDesktopThumbnail
@ stdcall UpdateLayeredWindow(long long ptr ptr long ptr long ptr long)
@ stdcall UpdateLayeredWindowIndirect(long ptr)
@ stdcall UpdateWindow(long)
@ stdcall UpdateWindowInputSinkHints(ptr ptr) NtUserUpdateWindowInputSinkHints
@ stdcall UserHandleGrantAccess(ptr ptr long) NtUserUserHandleGrantAccess
@ stdcall UserLpkPSMTextOut(ptr ptr ptr ptr ptr ptr)
@ stdcall UserLpkTabbedTextOut(ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr)
@ stdcall ValidateRect(long ptr) NtUserValidateRect
@ stdcall ValidateRgn(long long) NtUserValidateRgn
@ stdcall VkKeyScanA(long)
@ stdcall VkKeyScanExA(long long)
@ stdcall VkKeyScanExW(long long)
@ stdcall VkKeyScanW(long)
@ varargs VRipOutput() User32CheckedOutput
@ varargs VTagOutput() User32CheckedOutput
@ stdcall WaitForInputIdle(long long)
@ stdcall WaitForRedirectionStartComplete() NtUserWaitForRedirectionStartComplete
@ stdcall WaitMessage() NtUserWaitMessage
@ stdcall WindowFromDC(long) NtUserWindowFromDC
@ stdcall WindowFromPhysicalPoint(int64)
@ stdcall WindowFromPoint(int64)
@ stdcall WinHelpA(long str long long)
@ stdcall WinHelpW(long wstr long long)
@ stdcall WINNLSEnableIME(long long)
@ stdcall WINNLSGetEnableStatus(long)
@ stdcall WINNLSGetIMEHotkey(long)
@ varargs wsprintfA(str str)
@ varargs wsprintfW(wstr wstr)
@ stdcall wvsprintfA(ptr str ptr)
@ stdcall wvsprintfW(ptr wstr ptr)
1502 stdcall -noname SendTouchFrame(long ptr long)
1503 stdcall GetPointerFrameArrivalTimes(long long ptr)
1550 stdcall -noname DwmGetRedirSurfaceUpdateId(ptr ptr ptr)
1551 stdcall -noname DwmSetRedirSurfacePresentFlags(ptr long)
1552 stdcall -noname DwmGetRedirSurfacePresentFlags(ptr ptr)
1553 stdcall DwmGetDxRgn(ptr ptr ptr)
1554 stdcall -noname DwmHintDxUpdate(ptr long)
2001 stdcall -noname SetMagnificationInputTransform(ptr)
2002 stdcall -noname GetMagnificationInputTransform(ptr)
2005 stdcall -noname SetChildWindowNoActivate(ptr) NtUserSetChildWindowNoActivate
2010 stdcall -noname SlicerControl(long ptr long long) NtUserSlicerControl
2503 stdcall DelegateInput(long ptr ptr ptr long long) NtUserDelegateInput
2504 stdcall UndelegateInput(ptr long) NtUserUndelegateInput
2505 stdcall HandleDelegatedInput(ptr long) NtUserHandleDelegatedInput
2506 stdcall -noname SendGesture(ptr ptr ptr)
2507 stdcall -noname SetAutoRotation(long) NtUserSetAutoRotation
2508 stdcall -noname PromotePointer(long long) NtUserPromotePointer
2509 stdcall -noname AcquireIAMKey(ptr) NtUserAcquireIAMKey
2510 stdcall -noname EnableIAMAccess(ptr ptr long)
2511 stdcall -noname SetFallbackForeground(ptr long) NtUserSetFallbackForeground
2512 stdcall -noname GetDisplayAutoRotationPreferencesByProcessId(long ptr ptr) NtUserGetDisplayAutoRotationPreferencesByProcessId
2513 stdcall -noname SetActiveProcessForMonitor(ptr long) NtUserSetActiveProcessForMonitor
2514 stdcall -noname RegisterEdgy(ptr ptr)
2515 stdcall -noname UnregisterEdgy(ptr ptr)
2516 stdcall -noname DelegateCapturePointers(ptr ptr long) NtUserDelegateCapturePointers
2517 stdcall -noname GetTouchValidationStatus(ptr) NtUserGetTouchValidationStatus
2518 stdcall -noname RegisterNaturalInputHandler()
2519 stdcall -noname EnableMouseInputForCursorSuppression(long) NtUserEnableMouseInputForCursorSuppression
2520 stdcall -noname IsMouseInputEnabled() NtUserIsMouseInputEnabled
2521 stdcall GetProcessUIContextInformation(ptr ptr)
2522 stdcall -noname SetBrokeredForeground(ptr) NtUserSetBrokeredForeground
2523 stdcall -noname InternalGetWindow(ptr long) GetWindow
2524 stdcall -noname InternalEnumWindows(ptr ptr) EnumWindows
2525 stdcall -noname InternalEnumChildWindows(ptr ptr ptr) EnumChildWindows
2526 stdcall -noname InternalEnumThreadWindows(long ptr ptr) EnumThreadWindows
2527 stdcall -noname InternalEnumDesktopWindows(ptr ptr ptr) EnumDesktopWindows
2528 stdcall IsThreadMessageQueueAttached(long) NtUserThreadMessageQueueAttached
2529 stdcall -noname DisableImmersiveOwner(ptr) NtUserDisableImmersiveOwner
2530 stdcall -noname WaitAvailableMessageEx(long long) NtUserWaitAvailableMessageEx
2531 stdcall -noname SetCalibrationData(ptr ptr long ptr) NtUserSetCalibrationData
2532 stdcall -noname SetDisplayMapping(ptr ptr) NtUserSetDisplayMapping
2533 stdcall -noname CanBrokerForceForeground(long) NtUserCanBrokerForceForeground
2534 stdcall -noname InternalClipCursor(ptr ptr ptr)
2535 stdcall -noname DeferredDesktopRotation()
2536 stdcall -noname SetWindowServicesDestroyCallback(ptr ptr)
2537 stdcall -noname SendEventMessage(ptr long ptr ptr) NtUserSendEventMessage
2538 stdcall -noname LayoutCompleted(ptr) NtUserLayoutCompleted
2539 stdcall -noname HidePointerContactVisualization(long) NtUserHidePointerContactVisualization
2540 stdcall -noname SetCancelRotationDelayHintWindow(ptr)
2541 stdcall -noname GetQueueStatusReadonly(long) NtUserGetQueueStatusReadonly
2542 stdcall SetCoveredWindowStates(ptr long ptr) NtUserSetCoveredWindowStates
2544 stdcall -noname EnableTouchPad(long) NtUserEnableTouchPad
2545 stdcall -noname GetPhysicalDeviceRect(ptr ptr) NtUserGetPhysicalDeviceRect
2546 stdcall -noname RegisterTouchPadCapable(long) NtUserRegisterTouchPadCapable
2548 stdcall -noname GetPrecisionTouchPadConfiguration(ptr)
2549 stdcall -noname SetPrecisionTouchPadConfiguration(ptr)
2550 stdcall -noname CompositionInputSinkLuidFromPoint(ptr long long long ptr) NtUserCompositionInputSinkLuidFromPoint
2551 stdcall ReportInertia(ptr ptr ptr ptr ptr)
2552 stdcall -noname RegisterKeyboardCorrectionCallout(ptr ptr)
2553 stdcall -noname ToUnicodeExNonDestructive(ptr ptr ptr ptr ptr ptr ptr ptr)
2554 stdcall -noname PostUIActions(ptr ptr ptr)
2555 stdcall -noname GetPrefixCount(wstr long ptr long)
2556 stdcall -noname SetActivationFilter(long long) NtUserSetActivationFilter
2557 stdcall -noname TransformPoint(ptr long long)
2558 stdcall -noname TransformRect(ptr ptr ptr)
2559 stdcall -noname GetOwnerTransformedMonitorRect(ptr ptr long ptr) NtUserGetOwnerTransformedMonitorRect
2560 stdcall -noname GetHimetricScaleFactorFromPixelLocation(int64 ptr ptr ptr)
2561 stdcall -noname EnableMouseInPointerForThread() NtUserEnableMouseInPointerForThread
2563 stdcall -noname ClearForeground() NtUserClearForeground
2564 stdcall -noname RegisterWindowArrangementCallout(ptr ptr)
2565 stdcall -noname IsCurrentProcessGdiScaledX()
2566 stdcall -noname SetWindowArrangement(ptr ptr ptr ptr)
2567 stdcall -noname EnableShellWindowManagementBehavior(ptr long) NtUserEnableShellWindowManagementBehavior
2568 stdcall -noname SetModernAppWindow(ptr ptr)
2569 stdcall -noname GetModernAppWindow(ptr)
2570 stdcall -noname SetThreadQueueMergeSetting(long long)
2571 stdcall SetCoreWindow(ptr long) NtUserSetCoreWindow
2572 stdcall -noname IsCoreWindow(ptr)
2573 stdcall -noname IsShellFrameWindow(ptr)
2574 stdcall -noname IsShellManagedWindow(ptr)
2575 stdcall -noname ForceFocusBasedMouseWheelRouting(long)
2576 stdcall -noname SetCoreWindowPartner(ptr ptr long) NtUserSetCoreWindowPartner
2578 stdcall -noname NavigateFocus(ptr long) NtUserNavigateFocus
2579 stdcall -noname SetWindowShowState(ptr long ptr long) NtUserSetWindowShowState
2581 stdcall -noname GetWindowTrackInfoAsync(ptr)
2582 stdcall -noname ScheduleDispatchNotification(ptr) NtUserScheduleDispatchNotification
2584 stdcall -noname EnableModernAppWindowKeyboardIntercept(ptr long)
2585 stdcall -noname UpdateWindowTrackingInfo(ptr long ptr) NtUserUpdateWindowTrackingInfo
2586 stdcall -noname SetInputServiceState(long long) NtUserSetInputServiceState
2587 stdcall -noname InitDManipHookEx(ptr ptr ptr)
2588 stdcall -noname AcquireInteractiveControlBackgroundAccess(long long ptr) NtUserAcquireInteractiveControlBackgroundAccess
2589 stdcall -noname GetInteractiveControlInfo(long ptr) NtUserGetInteractiveControlInfo
2590 stdcall -noname GetInteractiveControlDeviceInfo(long ptr) NtUserGetInteractiveControlDeviceInfo
2591 stdcall -noname SendInteractiveControlHapticsReport(long ptr long) NtUserSendInteractiveControlHapticsReport
2592 stdcall -noname SetInteractiveControlFocus(long long ptr) NtUserSetInteractiveControlFocus
2593 stdcall -noname InteractiveControlQueryUsage(long long long long ptr) NtUserInteractiveControlQueryUsage
2594 stdcall -noname SetInteractiveCtrlRotationAngle(long long long long ptr) NtUserSetInteractiveCtrlRotationAngle
2595 stdcall -noname SetProcessInteractionFlags(long long)
2597 stdcall -noname SetCITInfo(ptr long)
2598 stdcall -noname DisableDpiCursorScalingForProcess()
2599 stdcall -noname HasDeferredKeyboardInput()
2600 stdcall -noname ForceEnableNumpadTranslation(long)
2606 stdcall -noname EnableSoftwareCursorForScreenCapture(long) NtUserEnableSoftwareCursorForScreenCapture
2608 stdcall -noname ProcessInkFeedbackCommand(long ptr long) NtUserProcessInkFeedbackCommand
2609 stdcall -noname GetInteractiveCtrlSupportedWaveforms(long ptr ptr) NtUserGetInteractiveCtrlSupportedWaveforms
2610 stdcall -noname CompositionInputSinkViewInstanceIdFromPoint(ptr ptr) NtUserCompositionInputSinkViewInstanceIdFromPoint
2611 stdcall -noname EnableWindowResizeOptimization(ptr long ptr) NtUserEnableWindowResizeOptimization
2612 stdcall -noname InitThreadCoreMessagingIocp(ptr)
2613 stdcall -noname DrainThreadCoreMessagingCompletions() NtUserDrainThreadCoreMessagingCompletions
2614 stdcall -noname GetResizeDCompositionSynchronizationObject(ptr ptr) NtUserGetResizeDCompositionSynchronizationObject
2615 stdcall -noname EnableResizeLayoutSynchronization(ptr long) NtUserEnableResizeLayoutSynchronization
2616 stdcall -noname BeginLayoutUpdate(ptr) NtUserBeginLayoutUpdate
2617 stdcall -noname IsResizeLayoutSynchronizationEnabled(ptr) NtUserIsResizeLayoutSynchronizationEnabled
2618 stdcall -noname SetDisplayConfig2(ptr ptr ptr ptr ptr)
2619 stdcall -noname QueryDisplayConfig2(ptr ptr ptr ptr ptr)
2620 stdcall -noname FunctionalizeDisplayConfig(ptr ptr ptr ptr ptr ptr)
2621 stdcall -noname ConfirmResizeCommit(ptr) NtUserConfirmResizeCommit
2622 stdcall -noname SetTargetForResourceBrokering(ptr long) NtUserSetTargetForResourceBrokering
2627 stdcall -noname SetBridgeWindowChild(ptr ptr) NtUserSetBridgeWindowChild
2633 stdcall -noname CreateActivationObject(ptr long ptr) NtUserCreateActivationObject
2634 stdcall -noname SetTSFEventState(long)
2635 stdcall -noname IsWindowGdiScaledX(ptr)
2636 stdcall -noname GetCurrentDpiInfoForWindow(ptr ptr)
2637 stdcall -noname SetShellCursorState(ptr ptr ptr) NtSetShellCursorState
2638 stdcall -noname ConfigureInputSpace(ptr ptr ptr) NtConfigureInputSpace
2639 stdcall -noname SetCursorInputSpace(ptr ptr) NtSetCursorInputSpace
2640 stdcall -noname CreatePalmRejectionDelayZone(ptr ptr ptr ptr)
2641 stdcall -noname CreatePalmRejectionDelayZoneWithViewportClipping(ptr ptr ptr ptr ptr ptr)
2642 stdcall -noname ForceWindowToDpiForTest(ptr long) NtUserForceWindowToDpiForTest
2643 stdcall -noname RestoreWindowDpiChanges(ptr) NtUserRestoreWindowDpiChanges
2644 stdcall -noname DeferWindowDpiChanges(ptr) NtUserDeferWindowDpiChanges
2645 stdcall -noname DestroyPalmRejectionDelayZone(ptr)
2647 stdcall -noname ConfigureActivationObject(ptr long ptr long long) NtUserConfigureActivationObject
2648 stdcall -noname DestroyActivationObject(ptr) NtUserDestroyActivationObject
2649 stdcall -noname SetForegroundWindowForApplication(ptr) NtUserSetForegroundWindowForApplication
2650 stdcall -noname GetInputContainerId(ptr ptr long long) NtUserGetInputContainerId
2651 stdcall -noname DownlevelTouchpad(long ptr) NtUserDownlevelTouchpad
2652 stdcall -noname GetUniformSpaceMapping(ptr ptr) NtUserGetUniformSpaceMapping
2653 stdcall -noname GetPointerProprietaryId(long ptr) NtUserGetPointerProprietaryId
2656 stdcall -noname EnableMouseInPointerForWindow(ptr long) NtUserEnableMouseInPointerForWindow
2657 stdcall -noname SetProcessMousewheelRoutingMode(long) NtUserSetProcessMousewheelRoutingMode
2658 stdcall -noname SetDesktopVisualInputSink(ptr ptr) NtUserSetDesktopVisualInputSink
2659 stdcall -noname SetOCTBannedApiExemption(long)
2661 stdcall -noname SetDpiForWindow(ptr long) NtUserSetDpiForWindow
2662 stdcall RIMRegisterForInputEx(long ptr long ptr ptr ptr ptr ptr ptr ptr) NtRIMRegisterForInputEx
2663 stdcall RIMOnAsyncPnpWorkNotification(ptr) NtRIMOnAsyncPnpWorkNotification
2664 stdcall ShellMigrateWindow(ptr ptr ptr)
2665 stdcall SetAdditionalForegroundBoostProcesses(ptr long ptr) NtUserSetAdditionalForegroundBoostProcesses
2666 stdcall RegisterForTooltipDismissNotification(ptr long) NtUserRegisterForTooltipDismissNotification
2667 stdcall RegisterForCustomDockTargets(ptr) NtUserRegisterForCustomDockTargets
2668 stdcall GetClipboardMetadata(long ptr) NtUserGetClipboardMetadata
2669 stdcall -noname InitThreadCoreMessagingIocp2(ptr ptr) NtUserInitThreadCoreMessagingIocp2
2670 stdcall -noname DrainThreadCoreMessagingCompletions2(ptr) NtUserDrainThreadCoreMessagingCompletions2
2671 stdcall ShellRegisterHotKey(ptr long long long long) NtUserShellRegisterHotKey
2672 stdcall SetUserObjectCapability(ptr long long ptr) NtUserSetUserObjectCapability
2673 stdcall SetWindowMessageCapability(ptr long long ptr) NtUserSetWindowMessageCapability
2674 stdcall ShellForegroundBoostProcess(ptr long) NtUserShellForegroundBoostProcess
2675 stdcall ConvertToInterceptWindow(ptr) NtUserConvertToInterceptWindow
2676 stdcall IsInterceptWindow(ptr ptr) NtUserIsInterceptWindow
2680 stdcall DwmWindowNotificationsEnabled(ptr) NtUserDwmWindowNotificationsEnabled
2681 stdcall ApplyWindowAction(ptr ptr) NtUserApplyWindowAction
2682 stdcall RegisterCloakedNotification(ptr long) NtUserRegisterCloakedNotification
2683 stdcall GetCurrentMonitorTopologyId()
2684 stdcall SuppressWindowDisplayChange(ptr long) NtUserSuppressWindowDisplayChange
2685 stdcall IsWindowDisplayChangeSuppressed(ptr) NtUserIsWindowDisplayChangeSuppressed
2686 stdcall EnterMoveSizeLoop(ptr int64 long)
2687 stdcall RaiseLowerShellWindow(ptr long) NtUserRaiseLowerShellWindow
2688 stdcall RegisterTouchpadCapableThread(long) NtUserRegisterTouchPadCapable
2689 stdcall RegisterTouchpadCapableWindow(ptr long) NtUserRegisterTouchpadCapableWindow
2690 stdcall CreateSyntheticPointerDevice2(ptr)
2691 stdcall GetPointerTouchpadInfo(ptr ptr)
2692 stdcall GetPointerTouchpadInfoHistory(ptr ptr ptr)
2693 stdcall GetPointerFrameTouchpadInfo(ptr ptr ptr)
2694 stdcall GetPointerFrameTouchpadInfoHistory(ptr ptr ptr ptr)
2700 stdcall -noname GetDialogBaseUnits96()
2703 stdcall -noname IsNonClientDpiScalingEnabled(ptr) NtUserIsNonClientDpiScalingEnabled
2704 stdcall -noname EnableChildWindowDpiMessage(ptr long) NtUserEnableChildWindowDpiMessage
2705 stdcall -noname IsChildWindowDpiMessageEnabled(ptr) NtUserIsChildWindowDpiMessageEnabled
2706 stdcall -noname IsWindowBroadcastingDpiToChildren(ptr) NtUserIsWindowBroadcastingDpiToChildren
2707 stdcall -noname GetWindowDPI(ptr)
2708 stdcall -noname BroadcastThemeChangeEvent(long long) NtUserBroadcastThemeChangeEvent
2709 stdcall -noname EnableWindowGDIScaledDpiMessage(ptr long) NtUserEnableWindowGDIScaledDpiMessage
2710 stdcall -noname IsWindowGDIScaledDpiMessageEnabled(ptr) NtUserIsWindowGDIScaledDpiMessageEnabled
2711 stdcall -noname GetActiveProcessesDpis() NtUserGetActiveProcessesDpis
2712 stdcall -noname GetRealWindowOwner(ptr)
2713 stdcall -noname GetDpiForSession()
2714 stdcall -noname GetOemCheckboxSize()
2715 stdcall -noname LogicalToPhysicalDpiPointForWindow(long ptr) NtUserLogicalToPhysicalDpiPointForWindow
2716 stdcall -noname PhysicalToLogicalDpiPointForWindow(long ptr) NtUserPhysicalToLogicalDpiPointForWindow
2800 stdcall ShellHandwritingDelegateInput(ptr ptr long) NtUserShellHandwritingDelegateInput
2801 stdcall ShellHandwritingUndelegateInput(ptr long) NtUserShellHandwritingUndelegateInput
2802 stdcall ShellHandwritingHandleDelegatedInput(long ptr) NtUserShellHandwritingHandleDelegatedInput
2804 stdcall EnableWindowShellWindowManagementBehavior(ptr long ptr) NtUserEnableWindowShellWindowManagementBehavior
2805 stdcall -noname SetAdditionalPowerThrottlingProcess(ptr long ptr) NtUserSetAdditionalPowerThrottlingProcess
2806 stdcall SetMaxTouchpadSensitivity(long) NtUserSetMaxTouchpadSensitivity
@ stdcall AlignRects(ptr long long long)
@ stdcall CalcMenuBar(long long long long ptr) CalcMenuBar
@ stdcall CliImmSetHotKey(long long long ptr)
@ stdcall ClientThreadSetup()
@ stdcall CreateDialogIndirectParamAorW(long ptr long ptr long long)
@ stdcall DdeGetQualityOfService(ptr ptr ptr)
@ stdcall DialogBoxIndirectParamAorW(long ptr long ptr long long)
@ stdcall DrawCaptionTempA(long long ptr long long str long)
@ stdcall DrawCaptionTempW(long long ptr long long wstr long) NtUserDrawCaptionTemp
@ stdcall DrawMenuBarTemp(long long ptr long long) NtUserDrawMenuBarTemp
@ stdcall GetAppCompatFlags(long)
@ stdcall GetAppCompatFlags2(long)
@ stdcall GetCursorFrameInfo(long long long ptr ptr)
@ stdcall GetDpiForMonitorInternal(long long ptr ptr) NtUserGetDpiForMonitor
@ stdcall GetInternalWindowPos(ptr ptr ptr)
@ stdcall GetProcessDpiAwarenessInternal(long ptr)
@ stdcall GetProgmanWindow()
@ stdcall GetTaskmanWindow()
@ stdcall GetShellChangeNotifyWindow()
@ stdcall InternalGetWindowIcon(ptr long) NtUserInternalGetWindowIcon
@ stdcall IsWindowRedirectedForPrint(long)
@ stdcall LoadKeyboardLayoutEx(long wstr long)
@ stdcall LoadLocalFonts()
@ stdcall LoadRemoteFonts()
@ stdcall LockWindowStation(ptr) NtUserLockWindowStation
@ stdcall MBToWCSEx(long str long ptr long long)
@ stdcall MenuWindowProcA(ptr ptr long ptr ptr)
@ stdcall MenuWindowProcW(ptr ptr long ptr ptr)
@ stdcall PrivateExtractIconExA(str long ptr ptr long)
@ stdcall PrivateExtractIconExW(wstr long ptr ptr long)
@ stdcall QuerySendMessage(ptr) NtUserQuerySendMessage
@ stdcall RegisterLogonProcess(long long)
@ stdcall RegisterServicesProcess(long)
@ stdcall RegisterSystemThread(long long)
@ stdcall RegisterTasklist(long)
@ stdcall RegisterUserApiHook(ptr)
@ stdcall ScrollChildren(long long long long)
@ stdcall SetCursorContents(ptr ptr)
@ stdcall SetInternalWindowPos(long long ptr ptr) NtUserSetInternalWindowPos
# TODO: winlogon registers its SAS window through this name until its logon notifications have their own channel
@ stdcall SetProcessDpiAwarenessInternal(long)
@ stdcall SetProgmanWindow(long) NtUserSetProgmanWindow
@ stdcall SetShellChangeNotifyWindow(long) NtUserSetShellChangeNotifyHWND
@ stdcall SetShellWindowEx(long long) NtUserSetShellWindowEx
@ stdcall SetSysColorsTemp(ptr ptr long)
@ stdcall SetSystemMenu(long long) NtUserSetSystemMenu
@ stdcall SetTaskmanWindow(long) NtUserSetTaskmanWindow
@ stdcall SetWindowCompositionAttribute(ptr ptr) NtUserSetWindowCompositionAttribute
@ stdcall SetWindowStationUser(ptr ptr ptr long) NtUserSetWindowStationUser
@ stdcall ShowStartGlass(long) NtUserShowStartGlass
@ stdcall UnlockWindowStation(ptr) NtUserUnlockWindowStation
@ stdcall UnregisterUserApiHook()
@ stdcall UpdatePerUserSystemParameters(long long)
@ stdcall User32InitializeImmEntryTable(ptr)
@ stdcall UserClientDllInitialize(long long ptr) DllMain
@ stdcall UserGetSysColorTable(long long ptr)
@ stdcall UserRealizePalette(long) NtUserRealizePalette
@ stdcall UserRegisterWowHandlers(ptr ptr)
@ stdcall UserSetLightColorScheme(long)
@ stdcall UserSetSysColorTable(long long ptr ptr)
@ stdcall UserUsesLightColors()
@ stdcall WCSToMBEx(long wstr long ptr long long)
