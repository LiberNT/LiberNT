@ stdcall NtDCompositionGetMaterialProperty(ptr ptr) Win32uRetiredService2
@ stdcall NtDCompositionSetMaterialProperty(ptr ptr ptr) Win32uRetiredService3
@ stdcall NtRIMRegisterForInput(ptr ptr ptr ptr ptr ptr ptr ptr ptr) Win32uRetiredService9
@ stdcall NtUserAllowForegroundActivation() Win32uRetiredService0
@ stdcall NtUserCallHwnd(ptr ptr) Win32uRetiredService2
@ stdcall NtUserCallHwndLock(ptr ptr) Win32uRetiredService2
@ stdcall NtUserCallHwndLockSafe(ptr ptr) Win32uRetiredService2
@ stdcall NtUserCallHwndOpt(ptr ptr) Win32uRetiredService2
@ stdcall NtUserCallHwndParam(ptr ptr ptr) Win32uRetiredService3
@ stdcall NtUserCallHwndParamLock(ptr ptr ptr) Win32uRetiredService3
@ stdcall NtUserCallHwndParamLockSafe(ptr ptr ptr) Win32uRetiredService3
@ stdcall NtUserCallHwndSafe(ptr ptr) Win32uRetiredService2
@ stdcall NtUserCallNoParam(ptr) Win32uRetiredService1
@ stdcall NtUserCallOneParam(ptr ptr) Win32uRetiredService2
@ stdcall NtUserCallTwoParam(ptr ptr ptr) Win32uRetiredService3
@ stdcall NtUserDirectedYield(ptr) Win32uRetiredService1
@ stdcall NtUserEnablePerMonitorMenuScaling() Win32uRetiredService0
@ stdcall NtUserGetInternalWindowPos(ptr ptr ptr) Win32uRetiredService3
@ stdcall NtUserGetPrecisionTouchPadConfiguration(ptr) Win32uRetiredService1
@ stdcall NtUserInitTask(ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr) Win32uRetiredService12
@ stdcall NtUserInitializePointerDeviceInjection(ptr ptr ptr ptr ptr) Win32uRetiredService5
@ stdcall NtUserInitializePointerDeviceInjectionEx(ptr ptr ptr ptr ptr ptr) Win32uRetiredService6
@ stdcall NtUserIsQueueAttached() Win32uRetiredService0
@ stdcall NtUserRegisterShellPTPListener(ptr ptr) Win32uRetiredService2
@ stdcall NtUserRegisterUserHungAppHandlers(ptr ptr) Win32uRetiredService2
@ stdcall NtUserSetCursorContents(ptr ptr) Win32uRetiredService2
@ stdcall NtUserSetPrecisionTouchPadConfiguration(ptr) Win32uRetiredService1
@ stdcall NtUserSetWindowArrangement(ptr ptr ptr ptr) Win32uRetiredService4
@ stdcall NtUserWOWCleanup(ptr ptr) Win32uRetiredService2
@ stdcall NtUserWOWModuleUnload(ptr) Win32uRetiredService1
@ stdcall NtUserWaitForMsgAndEvent(ptr) Win32uRetiredService1
@ stdcall NtUserYieldTask() Win32uRetiredService0
@ stdcall ABI_Get_ForegroundWindow(ptr)
@ stdcall ABI_Get_apfnClientWorkerNtDll(ptr)
@ stdcall ABI_Get_currentMonitorTopologyId(ptr)
@ stdcall ABI_Get_tooltipStrings(ptr)
@ extern gDispatchTableValues
@ stdcall NtUserForceMaxTouchpadSensitivityForCurrentProcess(long) NtUserSetMaxTouchpadSensitivity
