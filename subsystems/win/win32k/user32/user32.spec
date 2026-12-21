@ stdcall ActivateKeyboardLayout(long long) NtUserActivateKeyboardLayout
@ stdcall AddClipboardFormatListener(long) NtUserAddClipboardFormatListener
@ stdcall AdjustWindowRect(ptr long long)
@ stdcall AdjustWindowRectEx(ptr long long long)
@ stdcall AdjustWindowRectExForDpi(ptr long long long long)
@ stdcall AllowSetForegroundWindow(long) NtUserAllowSetForegroundWindow
@ stdcall AnimateWindow(long long long)
@ stdcall AnyPopup()
@ stdcall AppendMenuA(long long long ptr)
@ stdcall AppendMenuW(long long long ptr)
@ stdcall ApplyWindowAction(ptr ptr) NtUserApplyWindowAction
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
@ stdcall CheckDlgButton(long long long)
@ stdcall CheckMenuItem(long long long) NtUserCheckMenuItem
@ stdcall CheckMenuRadioItem(long long long long long)
@ stdcall CheckRadioButton(long long long long)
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
@ stdcall ConvertPrimaryPointerToMouseDrag()
@ stdcall ConvertToInterceptWindow(ptr) NtUserConvertToInterceptWindow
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
@ stdcall CreateSyntheticPointerDevice2(ptr)
@ stdcall CreateWindowExA(long str str long long long long long long long long ptr)
@ stdcall CreateWindowExW(long wstr wstr long long long long long long long long ptr)
@ stdcall CreateWindowInBand(long wstr wstr long long long long long long long long ptr long)
@ stdcall CreateWindowStationA(str long long ptr)
@ stdcall CreateWindowStationW(wstr long long ptr)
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
@ stdcall DestroyIcon(long)
@ stdcall DestroyMenu(long) NtUserDestroyMenu
@ stdcall DestroySyntheticPointerDevice(ptr)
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
@ stdcall DlgDirListA(long str long long long)
@ stdcall DlgDirListComboBoxA(long ptr long long long)
@ stdcall DlgDirListComboBoxW(long ptr long long long)
@ stdcall DlgDirListW(long wstr long long long)
@ stdcall DlgDirSelectComboBoxExA(long ptr long long)
@ stdcall DlgDirSelectComboBoxExW(long ptr long long)
@ stdcall DlgDirSelectExA(long ptr long long)
@ stdcall DlgDirSelectExW(long ptr long long)
@ stdcall DragDetect(long int64)
@ stdcall DragObject(long long long long long) NtUserDragObject
@ stdcall DrawAnimatedRects(ptr long ptr ptr) NtUserDrawAnimatedRects
@ stdcall DrawCaption(long long ptr long) NtUserDrawCaption
@ stdcall DrawEdge(long ptr long long)
@ stdcall DrawFocusRect(long ptr)
@ stdcall DrawFrame(ptr ptr ptr ptr)
@ stdcall DrawFrameControl(long ptr long long)
@ stdcall DrawIcon(long long long long)
@ stdcall DrawIconEx(long long long long long long long long long) NtUserDrawIconEx
@ stdcall DrawMenuBar(long) NtUserDrawMenuBar
@ stdcall DrawStateA(long long ptr long long long long long long long)
@ stdcall DrawStateW(long long ptr long long long long long long long)
@ stdcall DrawTextA(long str long ptr long)
@ stdcall DrawTextExA(long str long ptr long ptr)
@ stdcall DrawTextExW(long wstr long ptr long ptr)
@ stdcall DrawTextW(long wstr long ptr long)
@ stdcall EditWndProc(long long long long) EditWndProcA
@ stdcall EmptyClipboard() NtUserEmptyClipboard
@ stdcall EnableMenuItem(long long long) NtUserEnableMenuItem
@ stdcall EnableMouseInPointer(long) NtUserEnableMouseInPointer
@ stdcall EnableNonClientDpiScaling(long) NtUserEnableNonClientDpiScaling
@ stdcall EnableScrollBar(long long long) NtUserEnableScrollBar
@ stdcall EnableSessionForMMCSS(ptr)
@ stdcall EnableWindow(long long) NtUserEnableWindow
@ stdcall EndDeferWindowPos(long)
@ stdcall EndDialog(long long)
@ stdcall EndMenu() NtUserEndMenu
@ stdcall EndPaint(long ptr) NtUserEndPaint
@ stdcall EndTask(ptr ptr ptr)
@ stdcall EnterMoveSizeLoop(ptr int64 long)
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
@ stdcall EvaluateProximityToPolygon(ptr ptr ptr ptr)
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
@ stdcall GetClipboardData(long)
@ stdcall GetClipboardFormatNameA(long ptr long)
@ stdcall GetClipboardFormatNameW(long ptr long) NtUserGetClipboardFormatName
@ stdcall GetClipboardOwner() NtUserGetClipboardOwner
@ stdcall GetClipboardSequenceNumber() NtUserGetClipboardSequenceNumber
@ stdcall GetClipboardViewer() NtUserGetClipboardViewer
@ stdcall GetClipCursor(ptr) NtUserGetClipCursor
@ stdcall GetComboBoxInfo(long ptr) NtUserGetComboBoxInfo
@ stdcall GetCurrentInputMessageSource(ptr) NtUserGetCurrentInputMessageSource
@ stdcall GetCurrentMonitorTopologyId()
@ stdcall GetCursor() NtUserGetCursor
@ stdcall GetCursorInfo(ptr) NtUserGetCursorInfo
@ stdcall GetCursorPos(ptr)
@ stdcall GetDC(long) NtUserGetDC
@ stdcall GetDCEx(long long long) NtUserGetDCEx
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
@ stdcall GetKeyboardLayoutNameW(ptr) NtUserGetKeyboardLayoutName
@ stdcall GetKeyboardState(ptr) NtUserGetKeyboardState
@ stdcall GetKeyboardType(long) NtUserGetKeyboardType
@ stdcall GetKeyNameTextA(long ptr long)
@ stdcall GetKeyNameTextW(long ptr long) NtUserGetKeyNameText
@ stdcall GetKeyState(long) NtUserGetKeyState
@ stdcall GetLastActivePopup(long)
@ stdcall GetLastInputInfo(ptr)
@ stdcall GetLayeredWindowAttributes(long ptr ptr ptr) NtUserGetLayeredWindowAttributes
@ stdcall GetListBoxInfo(long) NtUserGetListBoxInfo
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
@ stdcall GetPointerDeviceProperties(ptr ptr ptr) NtUserGetPointerDeviceProperties
@ stdcall GetPointerDeviceRects(ptr ptr ptr) NtUserGetPointerDeviceRects
@ stdcall GetPointerDevices(ptr ptr) NtUserGetPointerDevices
@ stdcall GetPointerFrameInfo(ptr ptr ptr)
@ stdcall GetPointerFrameInfoHistory(ptr ptr ptr ptr)
@ stdcall GetPointerFramePenInfo(ptr ptr ptr)
@ stdcall GetPointerFramePenInfoHistory(ptr ptr ptr ptr)
@ stdcall GetPointerFrameTouchInfo(ptr ptr ptr)
@ stdcall GetPointerFrameTouchInfoHistory(ptr ptr ptr ptr)
@ stdcall GetPointerFrameTouchpadInfo(ptr ptr ptr)
@ stdcall GetPointerFrameTouchpadInfoHistory(ptr ptr ptr ptr)
@ stdcall GetPointerInfo(long ptr)
@ stdcall GetPointerInfoHistory(ptr ptr ptr)
@ stdcall GetPointerInputTransform(long long ptr) NtUserGetPointerInputTransform
@ stdcall GetPointerPenInfo(long ptr)
@ stdcall GetPointerPenInfoHistory(ptr ptr ptr)
@ stdcall GetPointerTouchInfo(long ptr)
@ stdcall GetPointerTouchInfoHistory(long ptr ptr)
@ stdcall GetPointerTouchpadInfo(ptr ptr)
@ stdcall GetPointerTouchpadInfoHistory(ptr ptr ptr)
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
@ stdcall GetRegisteredRawInputDevices(ptr ptr long) NtUserGetRegisteredRawInputDevices
@ stdcall GetScrollBarInfo(long long ptr) NtUserGetScrollBarInfo
@ stdcall GetScrollInfo(long long ptr)
@ stdcall GetScrollPos(long long)
@ stdcall GetScrollRange(long long ptr ptr)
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
@ stdcall GetWindowModuleFileName(long ptr long) GetWindowModuleFileNameA
@ stdcall GetWindowModuleFileNameA(long ptr long)
@ stdcall GetWindowModuleFileNameW(long ptr long)
@ stdcall GetWindowPlacement(long ptr) NtUserGetWindowPlacement
@ stdcall GetWindowRect(long ptr)
@ stdcall GetWindowRgn(long long)
@ stdcall GetWindowRgnBox(long ptr)
@ stdcall GetWindowTextA(long ptr long)
@ stdcall GetWindowTextLengthA(long)
@ stdcall GetWindowTextLengthW(long)
@ stdcall GetWindowTextW(long ptr long)
@ stdcall GetWindowThreadProcessId(long ptr)
@ stdcall GetWindowWord(long long)
@ stdcall GhostWindowFromHungWindow(ptr) NtUserGhostWindowFromHungWindow
@ stdcall GrayStringA(long long ptr long long long long long long)
@ stdcall GrayStringW(long long ptr long long long long long long)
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
@ stdcall InitializeLpkHooks(ptr)
@ stdcall InitializeTouchInjection(long long) NtUserInitializeTouchInjection
@ stdcall InjectSyntheticPointerInput(ptr ptr ptr)
@ stdcall InjectTouchInput(long ptr) NtUserInjectTouchInput
@ stdcall InjectTouchpadAction(ptr ptr)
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
@ stdcall IsInterceptWindow(ptr ptr) NtUserIsInterceptWindow
@ stdcall IsMenu(long)
@ stdcall IsMouseInPointerEnabled() NtUserIsMouseInPointerEnabled
@ stdcall IsProcessDPIAware()
@ stdcall IsRectEmpty(ptr)
@ stdcall IsServerSideWindow(long)
@ stdcall IsThreadDesktopComposited()
@ stdcall IsTopLevelWindow(ptr) NtUserIsTopLevelWindow
@ stdcall IsTouchWindow(long ptr) NtUserIsTouchWindow
@ stdcall IsValidDpiAwarenessContext(long)
@ stdcall IsWindow(long)
@ stdcall IsWindowArranged(long)
@ stdcall IsWindowEnabled(long)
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
@ stdcall MapDialogRect(long ptr)
@ stdcall MapVirtualKeyA(long long)
@ stdcall MapVirtualKeyExA(long long long)
@ stdcall MapVirtualKeyExW(long long long) NtUserMapVirtualKeyEx
@ stdcall MapVirtualKeyW(long long)
@ stdcall MapWindowPoints(long long ptr long)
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
@ stdcall ModifyMenuA(long long long long ptr)
@ stdcall ModifyMenuW(long long long long ptr)
@ stdcall MonitorFromPoint(int64 long)
@ stdcall MonitorFromRect(ptr long)
@ stdcall MonitorFromWindow(long long)
@ stdcall mouse_event(long long long long long)
@ stdcall MoveWindow(long long long long long long) NtUserMoveWindow
@ stdcall MsgWaitForMultipleObjects(long ptr long long long)
@ stdcall MsgWaitForMultipleObjectsEx(long ptr long long long) NtUserMsgWaitForMultipleObjectsEx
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
@ stdcall OpenWindowStationA(str long long)
@ stdcall OpenWindowStationW(wstr long long)
@ stdcall PackDDElParam(long long long)
@ stdcall PackTouchHitTestingProximityEvaluation(ptr ptr)
@ stdcall PaintDesktop(long) NtUserPaintDesktop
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
@ stdcall PtInRect(ptr int64)
@ stdcall QueryDisplayConfig(long ptr ptr ptr ptr ptr) NtUserQueryDisplayConfig
@ stdcall RealChildWindowFromPoint(long int64)
@ stdcall RealGetWindowClass(long ptr long) RealGetWindowClassA
@ stdcall RealGetWindowClassA(long ptr long)
@ stdcall RealGetWindowClassW(long ptr long)
@ stdcall RedrawWindow(long ptr long long) NtUserRedrawWindow
@ stdcall RegisterClassA(ptr)
@ stdcall RegisterClassExA(ptr)
@ stdcall RegisterClassExW(ptr)
@ stdcall RegisterClassW(ptr)
@ stdcall RegisterClipboardFormatA(str)
@ stdcall RegisterClipboardFormatW(wstr)
@ stdcall RegisterCloakedNotification(ptr long) NtUserRegisterCloakedNotification
@ stdcall RegisterDeviceNotificationA(long ptr long)
@ stdcall RegisterDeviceNotificationW(long ptr long)
@ stdcall RegisterForTooltipDismissNotification(ptr long) NtUserRegisterForTooltipDismissNotification
@ stdcall RegisterHotKey(long long long long) NtUserRegisterHotKey
@ stdcall RegisterPointerDeviceNotifications(ptr long) NtUserRegisterPointerDeviceNotifications
@ stdcall RegisterPointerInputTarget(ptr long)
@ stdcall RegisterPointerInputTargetEx(ptr long long)
@ stdcall RegisterPowerSettingNotification(long ptr long)
@ stdcall RegisterRawInputDevices(ptr long long) NtUserRegisterRawInputDevices
@ stdcall RegisterShellHookWindow(long) NtUserRegisterShellHookWindow
@ stdcall RegisterSuspendResumeNotification(long long)
@ stdcall RegisterTouchHitTestingWindow(long long) NtUserRegisterTouchHitTestingWindow
@ stdcall RegisterTouchpadCapableThread(long) NtUserRegisterTouchPadCapable
@ stdcall RegisterTouchpadCapableWindow(ptr long) NtUserRegisterTouchpadCapableWindow
@ stdcall RegisterTouchWindow(long long)
@ stdcall RegisterWindowMessageA(str)
@ stdcall RegisterWindowMessageW(wstr)
@ stdcall ReleaseCapture() NtUserReleaseCapture
@ stdcall ReleaseDC(long long) NtUserReleaseDC
@ stdcall ReleaseDwmHitTestWaiters()
@ stdcall RemoveClipboardFormatListener(long) NtUserRemoveClipboardFormatListener
@ stdcall RemoveMenu(long long long) NtUserRemoveMenu
@ stdcall RemovePropA(long str)
@ stdcall RemovePropW(long wstr)
@ stdcall ReplyMessage(long) NtUserReplyMessage
@ stdcall ReportWindowContentInertia(ptr ptr)
@ stdcall ReuseDDElParam(long long long long long)
@ stdcall RIMAreSiblingDevices(ptr ptr ptr)
@ stdcall RIMDeviceIoControl(ptr ptr ptr ptr ptr ptr ptr ptr ptr)
@ stdcall RIMEnableMonitorMappingForDevice(ptr ptr ptr)
@ stdcall RIMGetPhysicalDeviceRect(ptr ptr ptr)
@ stdcall RIMGetSourceProcessId(ptr ptr ptr)
@ stdcall RIMOnTimerNotification(ptr)
@ stdcall RIMSetTestModeStatus(ptr)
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
2665 stdcall SetAdditionalForegroundBoostProcesses(ptr long ptr) NtUserSetAdditionalForegroundBoostProcesses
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
@ stdcall SetDeskWallpaper(str)
@ stdcall SetDialogControlDpiChangeBehavior(ptr long long) NtUserSetDialogControlDpiChangeBehavior
@ stdcall SetDialogDpiChangeBehavior(ptr ptr ptr)
@ stdcall SetDisplayAutoRotationPreferences(long) NtUserSetDisplayAutoRotationPreferences
@ stdcall SetDisplayConfig(long ptr long ptr long) NtUserSetDisplayConfig
@ stdcall SetDlgItemInt(long long long long)
@ stdcall SetDlgItemTextA(long long str)
@ stdcall SetDlgItemTextW(long long wstr)
@ stdcall SetDoubleClickTime(long) NtUserSetDoubleClickTime
@ stdcall SetFocus(long) NtUserSetFocus
@ stdcall SetForegroundWindow(long) NtUserSetForegroundWindow
@ stdcall SetGestureConfig(ptr long long ptr long) NtUserSetGestureConfig
@ stdcall SetKeyboardState(ptr) NtUserSetKeyboardState
@ stdcall SetLastErrorEx(long long)
@ stdcall SetLayeredWindowAttributes(ptr long long long) NtUserSetLayeredWindowAttributes
@ stdcall SetMaxTouchpadSensitivity(long) NtUserSetMaxTouchpadSensitivity
@ stdcall SetMenu(long long) NtUserSetMenu
@ stdcall SetMenuContextHelpId(long long) NtUserSetMenuContextHelpId
@ stdcall SetMenuDefaultItem(long long long) NtUserSetMenuDefaultItem
@ stdcall SetMenuInfo(long ptr)
@ stdcall SetMenuItemBitmaps(long long long long long)
@ stdcall SetMenuItemInfoA(long long long ptr)
@ stdcall SetMenuItemInfoW(long long long ptr)
@ stdcall SetMessageExtraInfo(long)
@ stdcall SetMessageQueue(long)
@ stdcall SetParent(long long) NtUserSetParent
@ stdcall SetPhysicalCursorPos(long long)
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
@ stdcall SetScrollInfo(long long ptr long) NtUserSetScrollInfo
@ stdcall SetScrollPos(long long long long)
@ stdcall SetScrollRange(long long long long long)
@ stdcall SetShellWindow(long)
@ stdcall SetSysColors(long ptr ptr) NtUserSetSysColors
@ stdcall SetSystemCursor(long long) NtUserSetSystemCursor
@ stdcall SetThreadDesktop(long) NtUserSetThreadDesktop
@ stdcall SetThreadDpiAwarenessContext(ptr)
@ stdcall SetThreadDpiHostingBehavior(long)
@ stdcall SetTimer(long long long ptr)
@ stdcall SetUserObjectInformationA(long long ptr long)
@ stdcall SetUserObjectInformationW(long long ptr long) NtUserSetObjectInformation
@ stdcall SetUserObjectSecurity(long ptr ptr)
@ stdcall SetWindowContextHelpId(long long) NtUserSetWindowContextHelpId
@ stdcall SetWindowDisplayAffinity(long long)
@ stdcall SetWindowFeedbackSetting(ptr long long long ptr) NtUserSetWindowFeedbackSetting
@ stdcall SetWindowLongA(long long long)
@ stdcall -arch=win64 SetWindowLongPtrA(long long long)
@ stdcall -arch=win64 SetWindowLongPtrW(long long long)
@ stdcall SetWindowLongW(long long long)
@ stdcall SetWindowPlacement(long ptr) NtUserSetWindowPlacement
@ stdcall SetWindowPos(long long long long long long long) NtUserSetWindowPos
@ stdcall SetWindowRgn(long long long) NtUserSetWindowRgn
@ stdcall SetWindowsHookA(long ptr)
@ stdcall SetWindowsHookExA(long long long long)
@ stdcall SetWindowsHookExW(long long long long)
@ stdcall SetWindowsHookW(long ptr)
@ stdcall SetWindowTextA(long str)
@ stdcall SetWindowTextW(long wstr)
@ stdcall SetWindowWord(long long long) NtUserSetWindowWord
@ stdcall SetWinEventHook(long long long ptr long long long)
@ stdcall ShellMigrateWindow(ptr ptr ptr)
@ stdcall ShellSetWindowPos(ptr ptr ptr ptr ptr ptr)
@ stdcall ShowCaret(long) NtUserShowCaret
@ stdcall ShowCursor(long) NtUserShowCursor
@ stdcall ShowOwnedPopups(long long) NtUserShowOwnedPopups
@ stdcall ShowScrollBar(long long long) NtUserShowScrollBar
@ stdcall ShowSystemCursor(ptr)
@ stdcall ShowWindow(long long) NtUserShowWindow
@ stdcall ShowWindowAsync(long long) NtUserShowWindowAsync
@ stdcall ShutdownBlockReasonCreate(long wstr) NtUserShutdownBlockReasonCreate
@ stdcall ShutdownBlockReasonDestroy(ptr) NtUserShutdownReasonDestroy
@ stdcall ShutdownBlockReasonQuery(ptr ptr ptr) NtUserShutdownBlockReasonQuery
@ stdcall SkipPointerFrameMessages(long) NtUserDiscardPointerFrameMessages
@ stdcall SoundSentry() NtUserSoundSentry
@ stdcall SubtractRect(ptr ptr ptr)
@ stdcall SwapMouseButton(long) NtUserSwapMouseButton
@ stdcall SwitchDesktop(long) NtUserSwitchDesktop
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
@ stdcall UnregisterPointerInputTarget(ptr long)
@ stdcall UnregisterPointerInputTargetEx(ptr long)
@ stdcall UnregisterPowerSettingNotification(ptr)
@ stdcall UnregisterSuspendResumeNotification(ptr)
@ stdcall UnregisterTouchWindow(long)
@ stdcall UpdateLayeredWindow(long long ptr ptr long ptr long ptr long)
@ stdcall UpdateLayeredWindowIndirect(long ptr)
@ stdcall UpdateWindow(long)
@ stdcall UserHandleGrantAccess(ptr ptr long) NtUserUserHandleGrantAccess
@ stdcall ValidateRect(long ptr) NtUserValidateRect
@ stdcall ValidateRgn(long long) NtUserValidateRgn
@ stdcall VkKeyScanA(long)
@ stdcall VkKeyScanExA(long long)
@ stdcall VkKeyScanExW(long long) NtUserVkKeyScanEx
@ stdcall VkKeyScanW(long)
@ stdcall WaitForInputIdle(long long)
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
1502 stub @
1550 stub @
1551 stub @
1552 stub @
1554 stub @
2001 stub @
2002 stub @
2005 stdcall SetChildWindowNoActivate(ptr) NtUserSetChildWindowNoActivate
2010 stub SlicerControl
2503 stub DelegateInput
2504 stub UndelegateInput
2505 stub HandleDelegatedInput
2506 stub @
2507 stub SetAutoRotation
2508 stub PromotePointer
2509 stub AcquireIAMKey
2510 stub @
2511 stub SetFallbackForeground
2512 stdcall GetDisplayAutoRotationPreferencesByProcessId(long ptr ptr) NtUserGetDisplayAutoRotationPreferencesByProcessId
2513 stub SetActiveProcessForMonitor
2514 stub @
2515 stub @
2516 stub DelegateCapturePointers
2517 stub GetTouchValidationStatus
2518 stub @
2519 stub EnableMouseInputForCursorSuppression
2520 stdcall IsMouseInputEnabled() NtUserIsMouseInputEnabled
2521 stdcall GetProcessUIContextInformation(ptr ptr)
2522 stub SetBrokeredForeground
2523 stub @
2524 stub @
2525 stub @
2526 stub @
2527 stub @
2528 stub IsThreadMessageQueueAttached
2529 stub DisableImmersiveOwner
2530 stdcall WaitAvailableMessageEx(long long) NtUserWaitAvailableMessageEx
2531 stub SetCalibrationData
2532 stub SetDisplayMapping
2533 stub CanBrokerForceForeground
2534 stub @
2535 stub @
2536 stub @
2537 stub SendEventMessage
2538 stub LayoutCompleted
2539 stub HidePointerContactVisualization
2540 stub SetCancelRotationDelayHintWindow
2541 stdcall GetQueueStatusReadonly(long) NtUserGetQueueStatusReadonly
2542 stub SetCoveredWindowStates
2544 stub EnableTouchPad
2545 stub GetPhysicalDeviceRect
2546 stdcall -noname RegisterTouchPadCapable(long) NtUserRegisterTouchPadCapable
2548 stub GetPrecisionTouchPadConfiguration
2549 stub SetPrecisionTouchPadConfiguration
2550 stub CompositionInputSinkLuidFromPoint
2552 stub @
2553 stub @
2554 stub @
2555 stub @
2556 stub SetActivationFilter
2557 stub @
2558 stub @
2559 stub GetOwnerTransformedMonitorRect
2560 stub @
2561 stdcall -noname EnableMouseInPointerForThread() NtUserEnableMouseInPointerForThread
2563 stdcall ClearForeground() NtUserClearForeground
2564 stub RegisterWindowArrangementCallout
2565 stub @
2566 stub @
2567 stdcall EnableShellWindowManagementBehavior(ptr long) NtUserEnableShellWindowManagementBehavior
2568 stub SetModernAppWindow
2569 stdcall -noname GetModernAppWindow(ptr)
2570 stub @
2571 stub SetCoreWindow
2572 stub @
2573 stdcall -noname IsShellFrameWindow(ptr)
2574 stdcall -noname IsShellManagedWindow(ptr)
2575 stub @
2576 stub SetCoreWindowPartner
2578 stub NavigateFocus
2579 stub SetWindowShowState
2581 stub GetWindowTrackInfoAsync
2582 stdcall -noname ScheduleDispatchNotification(ptr) NtUserScheduleDispatchNotification
2584 stub EnableModernAppWindowKeyboardIntercept
2585 stub UpdateWindowTrackingInfo
2586 stub SetInputServiceState
2587 stub @
2588 stub AcquireInteractiveControlBackgroundAccess
2589 stub GetInteractiveControlInfo
2590 stub GetInteractiveControlDeviceInfo
2591 stub SendInteractiveControlHapticsReport
2592 stub SetInteractiveControlFocus
2593 stub InteractiveControlQueryUsage
2594 stub SetInteractiveCtrlRotationAngle
2595 stdcall SetProcessInteractionFlags(long long) NtUserSetProcessInteractionFlags
2597 stub CitSetInfo
2598 stub @
2599 stub @
2600 stub ForceEnableNumpadTranslation
2606 stub EnableSoftwareCursorForScreenCapture
2608 stub ProcessInkFeedbackCommand
2609 stub GetInteractiveCtrlSupportedWaveforms
2610 stub CompositionInputSinkViewInstanceIdFromPoint
2611 stub EnableWindowResizeOptimization
2612 stub InitThreadCoreMessagingIocp
2613 stub DrainThreadCoreMessagingCompletions
2614 stub GetResizeDCompositionSynchronizationObject
2615 stub EnableResizeLayoutSynchronization
2616 stub BeginLayoutUpdate
2617 stub IsResizeLayoutSynchronizationEnabled
2618 stub @
2619 stub @
2620 stub @
2621 stub ConfirmResizeCommit
2622 stub SetTargetForResourceBrokering
2627 stub SetBridgeWindowChild
2633 stub CreateActivationObject
2634 stub SetTSFEventState
2635 stub @
2636 stub @
2637 stub @
2638 stub @
2639 stub @
2640 stub @
2641 stub @
2642 stub ForceWindowToDpiForTest
2643 stub RestoreWindowDpiChanges
2644 stub DeferWindowDpiChanges
2645 stub @
2647 stub ConfigureActivationObject
2648 stub DestroyActivationObject
2649 stub SetForegroundWindowForApplication
2650 stub GetInputContainerId
2651 stub DownlevelTouchpad
2652 stub GetUniformSpaceMapping
2653 stub GetPointerProprietaryId
2656 stdcall EnableMouseInPointerForWindow(ptr long) NtUserEnableMouseInPointerForWindow
2657 stdcall SetProcessMousewheelRoutingMode(long) NtUserSetProcessMousewheelRoutingMode
2658 stub SetDesktopVisualInputSink
2659 stub @
2661 stub SetDpiForWindow
2667 stub RegisterForCustomDockTargets
2668 stdcall GetClipboardMetadata(long ptr) NtUserGetClipboardMetadata
2669 stdcall -noname InitThreadCoreMessagingIocp2(ptr ptr) NtUserInitThreadCoreMessagingIocp2
2670 stdcall -noname DrainThreadCoreMessagingCompletions2(ptr ptr long) NtUserDrainThreadCoreMessagingCompletions2
2671 stub ShellRegisterHotKey
2672 stub SetUserObjectCapability
2673 stub SetWindowMessageCapability
2674 stub ShellForegroundBoostProcess
2675 stub SuppressWindowActions
2676 stub GetSuppressedWindowActions
2680 stub DwmWindowNotificationsEnabled
2684 stub SuppressWindowDisplayChange
2685 stub IsWindowDisplayChangeSuppressed
2686 stub InternalStartMoveSize
2687 stub RaiseLowerShellWindow
2689 stub RegisterPrecisionTouchpadWindow
2700 stub @
2703 stub IsNonClientDpiScalingEnabled
2704 stdcall -noname EnableChildWindowDpiMessage(ptr long) NtUserEnableChildWindowDpiMessage
2705 stdcall -noname IsChildWindowDpiMessageEnabled(ptr) NtUserIsChildWindowDpiMessageEnabled
2706 stdcall IsWindowBroadcastingDpiToChildren(ptr) NtUserIsWindowBroadcastingDpiToChildren
2707 stub @
2708 stub BroadcastThemeChangeEvent
2709 stub EnableWindowGDIScaledDpiMessage
2710 stub IsWindowGDIScaledDpiMessageEnabled
2711 stub GetActiveProcessesDpis
2712 stub @
2713 stub @
2714 stub @
2715 stdcall -noname LogicalToPhysicalDpiPointForWindow(long ptr) NtUserLogicalToPhysicalDpiPointForWindow
2716 stdcall -noname PhysicalToLogicalDpiPointForWindow(long ptr) NtUserPhysicalToLogicalDpiPointForWindow
2800 stub ShellHandwritingDelegateInput
2801 stub ShellHandwritingUndelegateInput
2802 stub ShellHandwritingHandleDelegatedInput
2804 stub EnableWindowShellWindowManagementBehavior
@ stdcall AlignRects(ptr long long long)
@ stdcall CalcChildScroll(long long)
@ stdcall CalcMenuBar(long long long long ptr) CalcMenuBar
@ stdcall CharNextExW(long wstr long)
@ stdcall CharPrevExW(long wstr wstr long)
@ stub CliImmSetHotKey
@ stub ClientThreadConnect
@ stdcall ClientThreadSetup()
@ stdcall CreateDialogIndirectParamAorW(long ptr long ptr long long)
@ stub DdeGetQualityOfService
@ stdcall DialogBoxIndirectParamAorW(long ptr long ptr long long)
@ stdcall DrawCaptionTempA(long long ptr long long str long)
@ stdcall DrawCaptionTempW(long long ptr long long wstr long) NtUserDrawCaptionTemp
@ stdcall DrawMenuBarTemp(long long ptr long long) NtUserDrawMenuBarTemp
@ stub EnumDisplayDeviceModesA
@ stub EnumDisplayDeviceModesW
@ stdcall GetAppCompatFlags(long)
@ stdcall GetAppCompatFlags2(long)
@ stdcall GetCursorFrameInfo(long long long ptr ptr)
@ stdcall GetDpiForMonitorInternal(long long ptr ptr) NtUserGetDpiForMonitor
@ stub GetInternalWindowPos
@ stdcall GetMenuIndex(ptr ptr) NtUserGetMenuIndex
@ stdcall GetProcessDpiAwarenessInternal(long ptr)
@ stdcall GetProgmanWindow()
@ stdcall GetTaskmanWindow()
@ stdcall GetShellChangeNotifyWindow()
@ stdcall InternalGetWindowIcon(ptr long) NtUserInternalGetWindowIcon
@ stdcall IsWindowRedirectedForPrint(long)
@ stdcall KillSystemTimer(long long) NtUserKillSystemTimer
@ stdcall LoadKeyboardLayoutEx(long wstr long)
@ stdcall LoadLocalFonts()
@ stub LoadRemoteFonts
@ stdcall LockWindowStation(ptr) NtUserLockWindowStation
@ stub MBToWCSEx
@ stub MenuWindowProcA
@ stub MenuWindowProcW
@ stub PlaySoundEvent
@ stdcall PrivateExtractIconExA(str long ptr ptr long)
@ stdcall PrivateExtractIconExW(wstr long ptr ptr long)
@ stdcall QuerySendMessage(ptr) NtUserQuerySendMessage
@ stdcall RegisterLogonProcess(long long)
@ stub RegisterNetworkCapabilities
@ stdcall RegisterServicesProcess(long)
@ stdcall RegisterSystemThread(long long)
@ stdcall RegisterTasklist(long)
@ stdcall RegisterUserApiHook(ptr ptr)
@ stub ResetDisplay
@ stdcall ScrollChildren(long long long long)
@ stub ServerSetFunctionPointers
@ stub SetCursorContents
@ stdcall SetInternalWindowPos(long long ptr ptr) NtUserSetInternalWindowPos
@ stdcall SetLogonNotifyWindow(long long)
@ stdcall SetProcessDpiAwarenessInternal(long)
@ stdcall SetProgmanWindow(long) NtUserSetProgmanWindow
@ stdcall SetShellChangeNotifyWindow(long) NtUserSetShellChangeNotifyHWND
@ stdcall SetShellWindowEx(long long) NtUserSetShellWindowEx
@ stdcall SetSysColorsTemp(ptr ptr long)
@ stdcall SetSystemMenu(long long) NtUserSetSystemMenu
@ stdcall SetSystemTimer(long long long ptr)
@ stdcall SetTaskmanWindow(long) NtUserSetTaskmanWindow
@ stdcall SetWindowCompositionAttribute(ptr ptr)
@ stdcall SetWindowStationUser(ptr ptr ptr long) NtUserSetWindowStationUser
@ stub ShowStartGlass
@ stdcall UnlockWindowStation(ptr) NtUserUnlockWindowStation
@ stdcall UnregisterUserApiHook()
@ stdcall UpdatePerUserSystemParameters(long long)
@ stdcall User32InitializeImmEntryTable(ptr)
@ stdcall UserClientDllInitialize(long long ptr) DllMain
@ stdcall UserRealizePalette(long) NtUserRealizePalette
@ stdcall UserRegisterWowHandlers(ptr ptr)
@ stdcall UserSignalProc(long long long long)
@ stub WCSToMBEx
@ stub WNDPROC_CALLBACK
@ cdecl -arch=win64 ?SetThreadCursorCreationScaling@@YAKK@Z(long) User32SetThreadCursorCreationScaling
