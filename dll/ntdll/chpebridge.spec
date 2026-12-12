# PROJECT:     ReactOS ARM64EC runtime
# PURPOSE:     Native NTDLL bridge exports for emulated AMD64 imports
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>

40 stdcall DbgBreakPoint() ChpeDbgBreakPoint
41 varargs DbgPrint(str) ChpeDbgPrint
42 varargs DbgPrintEx(long long str) ChpeDbgPrintEx
62 stdcall -version=0x600+ EtwEventActivityIdControl(long ptr) ChpeEtwEventActivityIdControl
65 stdcall -version=0x600+ EtwEventRegister(ptr ptr ptr ptr) ChpeEtwEventRegister
67 stdcall -version=0x600+ EtwEventUnregister(int64) ChpeEtwEventUnregister
68 stdcall -version=0x600+ EtwEventWrite(int64 ptr long ptr) ChpeEtwEventWrite
74 stdcall -version=0x600+ EtwEventWriteTransfer(int64 ptr ptr ptr long ptr) ChpeEtwEventWriteTransfer
1922 cdecl __C_specific_handler(ptr long ptr ptr) ChpeCSpecificHandler
2090 stdcall ChpeDispatchExceptionNative(ptr ptr)
108 stdcall KiUserExceptionDispatcher(ptr ptr) ChpeKiUserExceptionDispatcher
111 stdcall LdrAccessResource(ptr ptr ptr ptr) ChpeLdrAccessResource
114 stdcall LdrAddRefDll(long ptr) ChpeLdrAddRefDll
116 stdcall LdrEnumResources(ptr ptr long ptr ptr) ChpeLdrEnumResources
118 stdcall LdrFindEntryForAddress(ptr ptr) ChpeLdrFindEntryForAddress
119 stdcall LdrFindResourceDirectory_U(ptr ptr long ptr) ChpeLdrFindResourceDirectory_U
121 stdcall LdrFindResource_U(ptr ptr long ptr) ChpeLdrFindResource_U
124 stdcall LdrGetDllHandle(wstr ptr ptr ptr) ChpeLdrGetDllHandle
125 stdcall LdrGetDllHandleEx(long wstr ptr ptr ptr) ChpeLdrGetDllHandleEx
126 stdcall LdrGetDllHandleByName(ptr ptr ptr) ChpeLdrGetDllHandleByName
131 stdcall LdrGetProcedureAddress(ptr ptr long ptr) ChpeLdrGetProcedureAddress
138 stdcall LdrLoadDll(wstr long ptr ptr) ChpeLdrLoadDll
147 stdcall LdrQueryProcessModuleInformation(ptr long ptr) ChpeLdrQueryProcessModuleInformation
151 stdcall -version=0x602+ LdrResolveDelayLoadedAPI(ptr ptr ptr ptr ptr long) ChpeLdrResolveDelayLoadedAPI
152 stdcall -version=0x602+ LdrResolveDelayLoadsFromDll(ptr str long) ChpeLdrResolveDelayLoadsFromDll
167 stdcall LdrUnloadDll(ptr) ChpeLdrUnloadDll
197 stdcall NtAdjustPrivilegesToken(long long ptr long ptr ptr) ChpeAutoNtAdjustPrivilegesToken
206 stdcall NtAllocateVirtualMemory(long ptr ptr ptr long long) ChpeAutoNtAllocateVirtualMemory
207 stdcall NtAllocateVirtualMemoryEx(long ptr ptr long long ptr long) ChpeAutoNtAllocateVirtualMemoryEx
201 stdcall NtAlertThreadByThreadId(long) ChpeAutoNtAlertThreadByThreadId
241 stdcall NtClose(long) ChpeAutoNtClose
252 stdcall NtContinue(ptr long) ChpeNtContinue
253 stdcall -version=0xA00+ NtContinueEx(ptr ptr) ChpeNtContinueEx
261 stdcall NtCreateFile(ptr long ptr ptr ptr long long long long ptr long) ChpeAutoNtCreateFile
273 stdcall NtCreateNamedPipeFile(ptr long ptr ptr long long long long long long long long long ptr) ChpeAutoNtCreateNamedPipeFile
309 stdcall NtDeviceIoControlFile(long long ptr ptr ptr long ptr long ptr long) ChpeAutoNtDeviceIoControlFile
328 stdcall -version=0x600+ NtFlushProcessWriteBuffers() ChpeAutoNtFlushProcessWriteBuffers
326 stdcall NtFlushInstructionCache(long ptr long) ChpeAutoNtFlushInstructionCache
332 stdcall NtFreeVirtualMemory(long ptr ptr long) ChpeAutoNtFreeVirtualMemory
337 stdcall NtGetContextThread(long ptr) ChpeNtGetContextThread
343 stdcall -version=0x600+ NtGetNextThread(ptr ptr long long long ptr) ChpeAutoNtGetNextThread
372 stdcall NtMapViewOfSection(long long ptr long ptr ptr ptr long long long) ChpeAutoNtMapViewOfSection
373 stdcall NtMapViewOfSectionEx(long long ptr ptr ptr long long ptr long) ChpeNtMapViewOfSectionEx
378 stdcall NtNotifyChangeKey(ptr ptr ptr ptr ptr long long ptr long long) ChpeAutoNtNotifyChangeKey
379 stdcall NtNotifyChangeMultipleKeys(ptr long ptr ptr ptr ptr ptr long long ptr long long) ChpeAutoNtNotifyChangeMultipleKeys
384 stdcall NtOpenFile(ptr long ptr ptr long long) ChpeAutoNtOpenFile
421 stdcall NtQueryAttributesFile(ptr ptr) ChpeAutoNtQueryAttributesFile
419 stdcall NtProtectVirtualMemory(long ptr ptr long ptr) ChpeAutoNtProtectVirtualMemory
427 stdcall NtQueryDirectoryFile(long long ptr ptr ptr ptr long long long ptr long) ChpeAutoNtQueryDirectoryFile
437 stdcall NtQueryInformationFile(long ptr ptr long long) ChpeAutoNtQueryInformationFile
450 stdcall NtQueryKey(long long ptr long ptr) ChpeAutoNtQueryKey
268 stdcall NtCreateKey(ptr long ptr long ptr long ptr) ChpeAutoNtCreateKey
442 stdcall NtQueryInformationThread(long long ptr long ptr) ChpeAutoNtQueryInformationThread
440 stdcall NtQueryInformationProcess(ptr long ptr long ptr) ChpeAutoNtQueryInformationProcess
909 stdcall RtlFormatCurrentUserKeyPath(ptr) ChpeRtlFormatCurrentUserKeyPath
920 stdcall RtlFreeUnicodeString(ptr) ChpeRtlFreeUnicodeString
387 stdcall NtOpenKey(ptr long ptr) ChpeAutoNtOpenKey
857 stdcall NtOpenKeyEx(ptr long ptr long) ChpeAutoNtOpenKeyEx
472 stdcall NtQueryValueKey(long ptr long ptr long ptr) ChpeAutoNtQueryValueKey
572 stdcall NtSetValueKey(long ptr long long ptr long) ChpeAutoNtSetValueKey
303 stdcall NtDeleteKey(long) ChpeAutoNtDeleteKey
306 stdcall NtDeleteValueKey(long ptr) ChpeAutoNtDeleteValueKey
315 stdcall NtEnumerateKey(long long long ptr long ptr) ChpeAutoNtEnumerateKey
318 stdcall NtEnumerateValueKey(long long long ptr long ptr) ChpeAutoNtEnumerateValueKey
327 stdcall NtFlushKey(long) ChpeAutoNtFlushKey
263 stdcall NtCreateWaitCompletionPacket(ptr long ptr) ChpeAutoNtCreateWaitCompletionPacket
264 stdcall NtAssociateWaitCompletionPacket(long long long ptr ptr long long ptr) ChpeAutoNtAssociateWaitCompletionPacket
265 stdcall NtCancelWaitCompletionPacket(long long) ChpeAutoNtCancelWaitCompletionPacket
474 stdcall NtQueryVolumeInformationFile(long ptr ptr long long) ChpeAutoNtQueryVolumeInformationFile
454 stdcall NtQueryObject(long long long long long) ChpeAutoNtQueryObject
467 stdcall NtQuerySystemInformation(long ptr long ptr) ChpeAutoNtQuerySystemInformation
958 stdcall RtlGetNativeSystemInformation(long ptr long ptr) ChpeRtlGetNativeSystemInformation
473 stdcall NtQueryVirtualMemory(long ptr long ptr long ptr) ChpeAutoNtQueryVirtualMemory
480 stdcall NtRaiseException(ptr ptr long) ChpeNtRaiseException
482 stdcall NtReadFile(long long ptr ptr ptr ptr long ptr ptr) ChpeAutoNtReadFile
486 stdcall NtReadVirtualMemory(long ptr ptr long ptr) ChpeAutoNtReadVirtualMemory
529 stdcall NtSetContextThread(long ptr) ChpeNtSetContextThread
581 stdcall NtSuspendProcess(ptr) ChpeAutoNtSuspendProcess
582 stdcall NtSuspendThread(ptr ptr) ChpeAutoNtSuspendThread
516 stdcall NtResumeThread(ptr ptr) ChpeAutoNtResumeThread
585 stdcall NtTerminateProcess(long long) ChpeAutoNtTerminateProcess
586 stdcall NtTerminateThread(long long) ChpeAutoNtTerminateThread
599 stdcall NtUnmapViewOfSection(long ptr) ChpeAutoNtUnmapViewOfSection
600 stdcall NtUnmapViewOfSectionEx(long ptr long) ChpeNtUnmapViewOfSectionEx
606 stdcall NtWaitForAlertByThreadId(ptr ptr) ChpeAutoNtWaitForAlertByThreadId
614 stdcall NtWriteFile(long long ptr ptr ptr ptr long ptr ptr) ChpeAutoNtWriteFile
617 stdcall NtWriteVirtualMemory(long ptr ptr long ptr) ChpeAutoNtWriteVirtualMemory
652 stdcall RtlAddFunctionTable(ptr long long) ChpeRtlAddFunctionTable
653 stdcall RtlAddGrowableFunctionTable(ptr ptr long long long long) ChpeRtlAddGrowableFunctionTable
660 stdcall RtlAddVectoredContinueHandler(long ptr) ChpeRtlAddVectoredContinueHandler
661 stdcall RtlAddVectoredExceptionHandler(long ptr) ChpeRtlAddVectoredExceptionHandler
667 stdcall RtlAllocateHeap(ptr long ptr) ChpeRtlAllocateHeap
931 stdcall RtlGetCurrentPeb() ChpeRtlGetCurrentPeb
965 stdcall RtlGetProcessHeaps(long ptr) ChpeRtlGetProcessHeaps
1151 stdcall RtlQueryEnvironmentVariable(ptr ptr long ptr long ptr) ChpeRtlQueryEnvironmentVariable
630 stdcall RtlAcquirePrivilege(ptr long long ptr) ChpeRtlAcquirePrivilege
633 stdcall RtlAcquireSRWLockExclusive(ptr) ChpeRtlAcquireSRWLockExclusive
634 stdcall RtlAcquireSRWLockShared(ptr) ChpeRtlAcquireSRWLockShared
689 stdcall RtlCaptureContext(ptr) ChpeRtlCaptureContextX64
690 stdcall RtlCaptureStackBackTrace(long long ptr ptr) ChpeRtlCaptureStackBackTrace
706 stdcall RtlCompareMemory(ptr ptr long) ChpeRtlCompareMemory
709 stdcall RtlCompareUnicodeString(ptr ptr long) ChpeRtlCompareUnicodeString
738 stdcall RtlCopyUnicodeString(ptr ptr) ChpeRtlCopyUnicodeString
783 stdcall RtlDecodePointer(ptr) ChpeRtlDecodePointer
784 stdcall RtlDecodeSystemPointer(ptr) ChpeRtlDecodeSystemPointer
795 stdcall RtlDeleteCriticalSection(ptr) ChpeRtlDeleteCriticalSection
798 cdecl RtlDeleteFunctionTable(ptr) ChpeRtlDeleteFunctionTable
799 stdcall RtlDeleteGrowableFunctionTable(ptr) ChpeRtlDeleteGrowableFunctionTable
839 stdcall RtlEnterCriticalSection(ptr) ChpeRtlEnterCriticalSection
837 stdcall RtlEncodePointer(ptr) ChpeRtlEncodePointer
838 stdcall RtlEncodeSystemPointer(ptr) ChpeRtlEncodeSystemPointer
877 stdcall RtlExitUserThread(long) ChpeRtlExitUserThread
882 stdcall RtlFillMemory(ptr long long) ChpeRtlFillMemory
904 stdcall RtlFlsAlloc(ptr ptr) ChpeRtlFlsAlloc
905 stdcall RtlFlsFree(long) ChpeRtlFlsFree
906 stdcall RtlFlsGetValue(long ptr) ChpeRtlFlsGetValue
907 stdcall RtlFlsSetValue(long ptr) ChpeRtlFlsSetValue
915 stdcall RtlFreeHeap(long long long) ChpeRtlFreeHeap
949 stdcall RtlGetFunctionTableListHead() ChpeRtlGetFunctionTableListHead
952 stdcall RtlGetLastNtStatus() ChpeRtlGetLastNtStatus
953 stdcall RtlGetLastWin32Error() ChpeRtlGetLastWin32Error
2068 stdcall -version=0x601+ RtlSetSearchPathMode(long) ChpeRtlSetSearchPathMode
932 stdcall RtlGetCurrentProcessorNumber() ChpeRtlGetCurrentProcessorNumber
933 stdcall -version=0x601+ RtlGetCurrentProcessorNumberEx(ptr) ChpeRtlGetCurrentProcessorNumberEx
966 stdcall -version=0x600+ RtlGetProductInfo(long long long long ptr) ChpeRtlGetProductInfo
980 stdcall RtlGetVersion(ptr) ChpeRtlGetVersion
1032 stdcall RtlGrowFunctionTable(ptr long) ChpeRtlGrowFunctionTable
1005 stdcall RtlInitUnicodeString(ptr wstr) ChpeRtlInitUnicodeString
1010 stdcall -version=0x600+ RtlInitializeConditionVariable(ptr) ChpeRtlInitializeConditionVariable
1012 stdcall RtlInitializeCriticalSection(ptr) ChpeRtlInitializeCriticalSection
1023 stdcall RtlInitializeSListHead(ptr) ChpeRtlInitializeSListHead
1024 stdcall -version=0x600+ RtlInitializeSRWLock(ptr) ChpeRtlInitializeSRWLock
1031 cdecl RtlInstallFunctionTableCallback(double double long ptr ptr ptr) ChpeRtlInstallFunctionTableCallback
1036 stdcall RtlInterlockedFlushSList(ptr) ChpeRtlInterlockedFlushSList
1037 stdcall RtlInterlockedPopEntrySList(ptr) ChpeRtlInterlockedPopEntrySList
1038 stdcall RtlInterlockedPushEntrySList(ptr ptr) ChpeRtlInterlockedPushEntrySList
1039 stdcall RtlInterlockedPushListSList(ptr ptr ptr long) ChpeRtlInterlockedPushListSList
1040 stdcall -version=0x602+ RtlInterlockedPushListSListEx(ptr ptr ptr long) ChpeRtlInterlockedPushListSListEx
1072 stdcall RtlIsProcessorFeaturePresent(long) ChpeRtlIsProcessorFeaturePresent
1082 stdcall RtlLeaveCriticalSection(ptr) ChpeRtlLeaveCriticalSection
1104 stdcall RtlLookupFunctionEntry(long ptr ptr) ChpeRtlLookupFunctionEntry
1105 stdcall RtlLookupFunctionTable(int64 ptr ptr) ChpeRtlLookupFunctionTable
1095 stdcall -version=0xA00+ RtlLogUnexpectedCodepath(ptr) ChpeRtlLogUnexpectedCodepath
1109 stdcall RtlMoveMemory(ptr ptr long) ChpeRtlMoveMemory
1123 stdcall RtlNtStatusToDosError(long) ChpeRtlNtStatusToDosError
1136 stdcall RtlPcToFileHeader(ptr ptr) ChpeRtlPcToFileHeader
1148 stdcall RtlQueryDepthSList(ptr) ChpeRtlQueryDepthSList
1172 stdcall -norelay RtlRaiseException(ptr) ChpeRtlRaiseException
1173 stdcall RtlRaiseStatus(long) ChpeRtlRaiseStatus
1174 stdcall RtlRandom(ptr) ChpeRtlRandom
1178 stdcall RtlReAllocateHeap(long long ptr long) ChpeRtlReAllocateHeap
1191 stdcall RtlReleasePrivilege(ptr) ChpeRtlReleasePrivilege
1194 stdcall RtlReleaseSRWLockExclusive(ptr) ChpeRtlReleaseSRWLockExclusive
1195 stdcall RtlReleaseSRWLockShared(ptr) ChpeRtlReleaseSRWLockShared
1198 stdcall RtlRemoveVectoredContinueHandler(ptr) ChpeRtlRemoveVectoredContinueHandler
1199 stdcall RtlRemoveVectoredExceptionHandler(ptr) ChpeRtlRemoveVectoredExceptionHandler
1206 stdcall RtlRestoreContext(ptr ptr) ChpeRtlRestoreContext
1207 stdcall RtlRestoreLastWin32Error(long) ChpeRtlRestoreLastWin32Error
1214 stdcall -version=0x600+ RtlRunOnceExecuteOnce(ptr ptr ptr ptr) ChpeRtlRunOnceExecuteOnce
1215 stdcall -version=0x600+ RtlRunOnceInitialize(ptr) ChpeRtlRunOnceInitialize
1269 stdcall RtlSizeHeap(long long ptr) ChpeRtlSizeHeap
1227 stdcall RtlSetCriticalSectionSpinCount(ptr long) ChpeRtlSetCriticalSectionSpinCount
1241 stdcall RtlSetLastWin32Error(long) ChpeRtlSetLastWin32Error
1297 stdcall RtlTryAcquireSRWLockExclusive(ptr) ChpeRtlTryAcquireSRWLockExclusive
1298 stdcall RtlTryAcquireSRWLockShared(ptr) ChpeRtlTryAcquireSRWLockShared
1299 stdcall RtlTryEnterCriticalSection(ptr) ChpeRtlTryEnterCriticalSection
1305 stdcall -version=0x601+ RtlUTF8ToUnicodeN(ptr long ptr str long) ChpeRtlUTF8ToUnicodeN
1323 stdcall RtlUnwind(ptr ptr ptr ptr) ChpeRtlUnwind
1324 stdcall RtlUnwindEx(ptr ptr ptr ptr ptr ptr) ChpeRtlUnwindEx
1348 stdcall RtlVirtualUnwind(long int64 int64 ptr ptr ptr ptr ptr) ChpeRtlVirtualUnwind
1349 stdcall RtlVirtualUnwind2(long int64 int64 ptr ptr ptr ptr ptr ptr ptr ptr ptr long) ChpeRtlVirtualUnwind2
1350 stdcall -version=0x602+ RtlWaitOnAddress(ptr ptr long ptr) ChpeRtlWaitOnAddress
1352 stdcall -version=0x602+ RtlWakeAddressAll(ptr) ChpeRtlWakeAddressAll
1353 stdcall -version=0x602+ RtlWakeAddressSingle(ptr) ChpeRtlWakeAddressSingle
1351 stdcall RtlWakeAllConditionVariable(ptr) ChpeRtlWakeAllConditionVariable
1354 stdcall RtlWakeConditionVariable(ptr) ChpeRtlWakeConditionVariable
1379 stdcall RtlZeroMemory(ptr long) ChpeRtlZeroMemory
1433 stdcall -version=0x600+ TpCallbackLeaveCriticalSectionOnCompletion(ptr ptr) ChpeTpCallbackLeaveCriticalSectionOnCompletion
1435 stdcall -version=0x600+ TpCallbackReleaseMutexOnCompletion(ptr ptr) ChpeTpCallbackReleaseMutexOnCompletion
1436 stdcall -version=0x600+ TpCallbackReleaseSemaphoreOnCompletion(ptr ptr long) ChpeTpCallbackReleaseSemaphoreOnCompletion
1439 stdcall -version=0x600+ TpCallbackSetEventOnCompletion(ptr ptr) ChpeTpCallbackSetEventOnCompletion
1440 stdcall -version=0x600+ TpCallbackUnloadDllOnCompletion(ptr ptr) ChpeTpCallbackUnloadDllOnCompletion
1441 stdcall -version=0x600+ TpCancelAsyncIoOperation(ptr) ChpeTpCancelAsyncIoOperation
1446 stdcall -version=0x600+ TpDisassociateCallback(ptr) ChpeTpDisassociateCallback
1447 stdcall -version=0x600+ TpIsTimerSet(ptr) ChpeTpIsTimerSet
1448 stdcall -version=0x600+ TpPostWork(ptr) ChpeTpPostWork
1451 stdcall -version=0x600+ TpReleaseCleanupGroup(ptr) ChpeTpReleaseCleanupGroup
1452 stdcall -version=0x600+ TpReleaseCleanupGroupMembers(ptr long ptr) ChpeTpReleaseCleanupGroupMembers
1453 stdcall -version=0x600+ TpReleaseIoCompletion(ptr) ChpeTpReleaseIoCompletion
1454 stdcall -version=0x600+ TpReleasePool(ptr) ChpeTpReleasePool
1455 stdcall TpReleaseTimer(ptr) ChpeTpReleaseTimer
1456 stdcall TpReleaseWait(ptr) ChpeTpReleaseWait
1457 stdcall -version=0x600+ TpReleaseWork(ptr) ChpeTpReleaseWork
1458 stdcall -version=0x600+ TpSetPoolMaxThreads(ptr long) ChpeTpSetPoolMaxThreads
1459 stdcall -version=0x600+ TpSetPoolMinThreads(ptr long) ChpeTpSetPoolMinThreads
1461 stdcall TpSetTimer(ptr ptr long long) ChpeTpSetTimer
1462 stdcall -version=0x602+ TpSetTimerEx(ptr ptr long long) ChpeTpSetTimerEx
1463 stdcall TpSetWait(ptr long ptr) ChpeTpSetWait
1464 stdcall -version=0x602+ TpSetWaitEx(ptr long ptr ptr) ChpeTpSetWaitEx
1466 stdcall -version=0x600+ TpStartAsyncIoOperation(ptr) ChpeTpStartAsyncIoOperation
1468 stdcall -version=0x600+ TpWaitForIoCompletion(ptr long) ChpeTpWaitForIoCompletion
1469 stdcall TpWaitForTimer(ptr long) ChpeTpWaitForTimer
1470 stdcall -version=0x600+ TpWaitForWait(ptr long) ChpeTpWaitForWait
1471 stdcall -version=0x600+ TpWaitForWork(ptr long) ChpeTpWaitForWork
1472 stdcall -ret64 VerSetConditionMask(double long long) ChpeVerSetConditionMask
1944 varargs _snprintf(ptr long str) ChpeSnprintf
1946 varargs _snwprintf(ptr long wstr) ChpeSnwprintf
1955 varargs _swprintf(ptr wstr) ChpeSwprintf
2013 varargs sprintf(ptr str) ChpeSprintf
2035 varargs swprintf(ptr wstr) ChpeSwprintf
1945 varargs _snprintf_s(ptr long long str) ChpeSnprintf_s
1947 varargs _snwprintf_s(ptr long long wstr) ChpeSnwprintf_s
1923 cdecl __chkstk() ChpeChkStk
1937 cdecl _local_unwind(ptr ptr) ChpeLocalUnwind
2007 cdecl memcpy(ptr ptr long) ChpeMemcpy
2091 stdcall ChpeEmulationDispatch(ptr)
2092 cdecl __chkstk_arm64ec()
1368 stdcall RtlWow64GetThreadSelectorEntry(ptr ptr long ptr) ChpeRtlWow64GetThreadSelectorEntry

285 stdcall NtCreateThread(ptr long ptr long ptr ptr ptr long) ChpeNtCreateThread
335 stdcall NtFsControlFile(long long ptr ptr ptr long ptr long ptr long) ChpeAutoNtFsControlFile
568 stdcall NtSetTimer(long ptr ptr ptr long long ptr) ChpeAutoNtSetTimer
774 stdcall RtlCreateUserThread(long ptr long long ptr ptr ptr ptr ptr) ChpeRtlCreateUserThread
787 stdcall RtlDecompressFragment(long ptr long ptr long long ptr ptr) ChpeRtlDecompressFragment
923 stdcall RtlGenerate8dot3Name(ptr long ptr ptr) ChpeRtlGenerate8dot3Name
955 stdcall RtlGetLengthWithoutLastFullDosOrNtPathElement(long ptr ptr) ChpeRtlGetLengthWithoutLastFullDosOrNtPathElement
976 stdcall RtlGetUnloadEventTrace() ChpeRtlGetUnloadEventTrace
1171 stdcall RtlQueueWorkItem(ptr ptr long) ChpeRtlQueueWorkItem
1186 stdcall RtlRegisterWait(ptr ptr ptr ptr long long) ChpeRtlRegisterWait
1381 stdcall RtlpApplyLengthFunction(long long ptr ptr) ChpeRtlpApplyLengthFunction
2042 stdcall vDbgPrintEx(long long str ptr) ChpevDbgPrintEx
2043 stdcall vDbgPrintExWithPrefix(str long long str ptr) ChpevDbgPrintExWithPrefix
856 stdcall LdrGetDllFullName(ptr ptr) ChpeLdrGetDllFullName
893 stdcall RtlFindExportedRoutineByName(ptr str) ChpeRtlFindExportedRoutineByName
859 stdcall RtlIsEcCode(ptr) ChpeRtlIsEcCode
937 stdcall -version=0x600+ RtlGetEnabledExtendedFeatures(int64) ChpeRtlGetEnabledExtendedFeatures
868 stdcall RtlLocateExtendedFeature(ptr long ptr) ChpeRtlLocateExtendedFeature
869 stdcall RtlLocateExtendedFeature2(ptr long ptr ptr) ChpeRtlLocateExtendedFeature2
871 stdcall RtlQueryPerformanceCounter(ptr) ChpeRtlQueryPerformanceCounter
872 stdcall RtlQueryPerformanceFrequency(ptr) ChpeRtlQueryPerformanceFrequency
874 stdcall RtlQuerySystemTime(ptr) ChpeRtlQuerySystemTime
875 stdcall RtlSystemTimeToTimeFields(ptr ptr) ChpeRtlSystemTimeToTimeFields
43 varargs DbgPrintReturnControlC(str) ChpeDbgPrintReturnControlC
57 stdcall DbgUserBreakPoint() ChpeDbgUserBreakPoint
90 varargs EtwTraceMessage(int64 long ptr long) ChpeEtwTraceMessage
1339 stdcall RtlUserThreadStart(long long) ntdll.RtlUserThreadStart
2015 varargs sscanf(str str) ChpeSscanf
2062 cdecl ChpeVsscanf(str str ptr) ChpeAutoVsscanf
2016 varargs sscanf_s(str str) ChpeSscanf_s
2036 varargs swscanf_s(wstr wstr) ChpeSwscanf_s
1948 varargs _snwscanf_s(wstr long wstr) ChpeSnwscanf_s
2063 cdecl ChpeVsscanf_s(str str ptr) ChpeAutoVsscanf_s
2064 cdecl ChpeVswscanf_s(wstr wstr ptr) ChpeAutoVswscanf_s
2065 cdecl ChpeVsnwscanf_s(wstr long wstr ptr) ChpeAutoVsnwscanf_s
2066 stdcall ChpeVDbgPrintReturnControlC(str ptr) ChpeAutoVDbgPrintReturnControlC
1930 cdecl -private _errno() ChpeErrno
1936 cdecl _lfind(ptr ptr ptr long ptr) ChpeLfind
1979 cdecl bsearch(ptr ptr long long ptr) ChpeBsearch
2011 cdecl qsort(ptr long long ptr) ChpeQsort
1942 cdecl _setjmp(ptr ptr) ChpeSetJmpX64
1943 cdecl _setjmpex(ptr ptr) ChpeSetJmpX64
2003 cdecl longjmp(ptr long) ChpeLongJmp
619 stdcall -version=0x600+ NtdllDefWindowProc_A(ptr long long long) ChpeNtdllDefWindowProc_A
620 stdcall -version=0x600+ NtdllDefWindowProc_W(ptr long long long) ChpeNtdllDefWindowProc_W
621 stdcall -version=0x600+ NtdllDialogWndProc_A(ptr long long long) ChpeNtdllDialogWndProc_A
622 stdcall -version=0x600+ NtdllDialogWndProc_W(ptr long long long) ChpeNtdllDialogWndProc_W
716 stdcall -version=0x600+ RtlConnectToSm(ptr ptr long ptr) ChpeRtlConnectToSm
2084 varargs RtlInitializeSidEx(ptr ptr long) ChpeRtlInitializeSidEx
1221 stdcall -version=0x600+ RtlSendMsgToSm(ptr ptr) ChpeRtlSendMsgToSm
99 stdcall ExpInterlockedPopEntrySListEnd() ChpeUnsupportedKernelEntry
101 stdcall ExpInterlockedPopEntrySListFault() ChpeUnsupportedKernelEntry
103 stdcall ExpInterlockedPopEntrySListResume() ChpeUnsupportedKernelEntry
106 stdcall KiUserApcDispatcher(ptr ptr ptr ptr) ChpeUnsupportedApcEntry
110 stdcall KiUserEmulationDispatcher(ptr) ChpeUnsupportedEmulationEntry

# BEGIN typed bridge wrappers (generate_chpe_bridge.py)
1 stdcall ApiSetQueryApiSetPresence(ptr ptr) ChpeAutoApiSetQueryApiSetPresence
2 stdcall ApiSetQueryApiSetPresenceEx(ptr ptr ptr) ChpeAutoApiSetQueryApiSetPresenceEx
3 stdcall -version=0x600+ RtlFlushHeaps() ChpeAutoRtlFlushHeaps
4 stdcall -version=0x602+ RtlQueryWnfStateData(ptr int64 ptr ptr ptr long) ChpeAutoRtlQueryWnfStateData
5 stdcall -version=0x602+ RtlSubscribeWnfStateChangeNotification(ptr int64 long ptr ptr ptr long long long) ChpeAutoRtlSubscribeWnfStateChangeNotification
6 stdcall -version=0x602+ RtlUnsubscribeWnfNotificationWaitForCompletion(ptr) ChpeAutoRtlUnsubscribeWnfNotificationWaitForCompletion
7 stdcall -version=0x602+ RtlUnsubscribeWnfStateChangeNotification(ptr) ChpeAutoRtlUnsubscribeWnfStateChangeNotification
8 stdcall -version=0x600+ A_SHAFinal(ptr ptr) ChpeAutoA_SHAFinal
9 stdcall -version=0x600+ A_SHAInit(ptr) ChpeAutoA_SHAInit
10 stdcall -version=0x600+ A_SHAUpdate(ptr ptr long) ChpeAutoA_SHAUpdate
11 stdcall -version=0x600+ AlpcAdjustCompletionListConcurrencyCount(ptr long) ChpeAutoAlpcAdjustCompletionListConcurrencyCount
12 stdcall -version=0x600+ AlpcFreeCompletionListMessage(ptr ptr) ChpeAutoAlpcFreeCompletionListMessage
13 stdcall -version=0x600+ AlpcGetCompletionListLastMessageInformation(ptr ptr ptr) ChpeAutoAlpcGetCompletionListLastMessageInformation
14 stdcall -version=0x600+ AlpcGetCompletionListMessageAttributes(ptr ptr) ChpeAutoAlpcGetCompletionListMessageAttributes
15 stdcall -version=0x600+ AlpcGetHeaderSize(long) ChpeAutoAlpcGetHeaderSize
16 stdcall -version=0x600+ AlpcGetMessageAttribute(ptr long) ChpeAutoAlpcGetMessageAttribute
17 stdcall -version=0x600+ AlpcGetMessageFromCompletionList(ptr ptr) ChpeAutoAlpcGetMessageFromCompletionList
18 stdcall -version=0x600+ AlpcGetOutstandingCompletionListMessageCount(ptr) ChpeAutoAlpcGetOutstandingCompletionListMessageCount
19 stdcall -version=0x600+ AlpcInitializeMessageAttribute(long ptr long ptr) ChpeAutoAlpcInitializeMessageAttribute
20 stdcall -version=0x600+ AlpcMaxAllowedMessageLength() ChpeAutoAlpcMaxAllowedMessageLength
21 stdcall -version=0x600+ AlpcRegisterCompletionList(ptr ptr long long long) ChpeAutoAlpcRegisterCompletionList
22 stdcall -version=0x600+ AlpcRegisterCompletionListWorkerThread(ptr) ChpeAutoAlpcRegisterCompletionListWorkerThread
23 stdcall -version=0x600+ AlpcRundownCompletionList(ptr) ChpeAutoAlpcRundownCompletionList
24 stdcall -version=0x600+ AlpcUnregisterCompletionList(ptr) ChpeAutoAlpcUnregisterCompletionList
25 stdcall -version=0x600+ AlpcUnregisterCompletionListWorkerThread(ptr) ChpeAutoAlpcUnregisterCompletionListWorkerThread
26 stdcall CsrAllocateCaptureBuffer(long long) ChpeAutoCsrAllocateCaptureBuffer
27 stdcall CsrAllocateMessagePointer(ptr long ptr) ChpeAutoCsrAllocateMessagePointer
28 stdcall CsrCaptureMessageBuffer(ptr ptr long ptr) ChpeAutoCsrCaptureMessageBuffer
29 stdcall CsrCaptureMessageMultiUnicodeStringsInPlace(ptr long ptr) ChpeAutoCsrCaptureMessageMultiUnicodeStringsInPlace
30 stdcall CsrCaptureMessageString(ptr str long long ptr) ChpeAutoCsrCaptureMessageString
31 stdcall CsrCaptureTimeout(long ptr) ChpeAutoCsrCaptureTimeout
32 stdcall CsrClientCallServer(ptr ptr long long) ChpeAutoCsrClientCallServer
33 stdcall CsrClientConnectToServer(str long ptr ptr ptr) ChpeAutoCsrClientConnectToServer
34 stdcall CsrFreeCaptureBuffer(ptr) ChpeAutoCsrFreeCaptureBuffer
35 stdcall CsrGetProcessId() ChpeAutoCsrGetProcessId
36 stdcall CsrIdentifyAlertableThread() ChpeAutoCsrIdentifyAlertableThread
37 stdcall -version=0x502+ CsrNewThread() ChpeAutoCsrNewThread
38 stdcall CsrSetPriorityClass(ptr ptr) ChpeAutoCsrSetPriorityClass
39 stdcall -version=0x600+ CsrVerifyRegion(ptr long) ChpeStubCsrVerifyRegion
44 stdcall DbgPrompt(ptr ptr long) ChpeAutoDbgPrompt
45 stdcall DbgQueryDebugFilterState(long long) ChpeAutoDbgQueryDebugFilterState
46 stdcall DbgSetDebugFilterState(long long long) ChpeAutoDbgSetDebugFilterState
47 stdcall DbgUiConnectToDbg() ChpeAutoDbgUiConnectToDbg
48 stdcall DbgUiContinue(ptr long) ChpeAutoDbgUiContinue
49 stdcall DbgUiConvertStateChangeStructure(ptr ptr) ChpeAutoDbgUiConvertStateChangeStructure
50 stdcall DbgUiDebugActiveProcess(ptr) ChpeAutoDbgUiDebugActiveProcess
51 stdcall DbgUiGetThreadDebugObject() ChpeAutoDbgUiGetThreadDebugObject
52 stdcall DbgUiIssueRemoteBreakin(ptr) ChpeAutoDbgUiIssueRemoteBreakin
53 stdcall DbgUiRemoteBreakin() ChpeAutoDbgUiRemoteBreakin
54 stdcall DbgUiSetThreadDebugObject(ptr) ChpeAutoDbgUiSetThreadDebugObject
55 stdcall DbgUiStopDebugging(ptr) ChpeAutoDbgUiStopDebugging
56 stdcall DbgUiWaitStateChange(ptr ptr) ChpeAutoDbgUiWaitStateChange
58 stdcall -version=0xA00+ EtwCheckCoverage(ptr) ChpeAutoEtwCheckCoverage
59 stdcall EtwCreateTraceInstanceId(ptr ptr) ChpeAutoEtwCreateTraceInstanceId
60 stdcall -version=0x600+ EtwDeliverDataBlock(long) ChpeStubEtwDeliverDataBlock
61 stdcall -version=0x600+ EtwEnumerateProcessRegGuids(ptr long ptr) ChpeStubEtwEnumerateProcessRegGuids
63 stdcall -version=0x600+ EtwEventEnabled(int64 ptr) ChpeAutoEtwEventEnabled
64 stdcall -version=0x600+ EtwEventProviderEnabled(int64 long int64) ChpeAutoEtwEventProviderEnabled
66 stdcall -version=0x600+ EtwEventSetInformation(int64 long ptr long) ChpeAutoEtwEventSetInformation
69 stdcall -version=0x601+ EtwEventWriteEx(int64 ptr int64 long ptr ptr long ptr) ChpeAutoEtwEventWriteEx
70 stdcall -version=0x600+ EtwEventWriteEndScenario(long ptr long long) ChpeStubEtwEventWriteEndScenario
71 stdcall -version=0x600+ EtwEventWriteFull(long long long long long long long) ChpeStubEtwEventWriteFull
72 stdcall -version=0x600+ EtwEventWriteStartScenario(long ptr long long) ChpeStubEtwEventWriteStartScenario
73 stdcall -version=0x600+ EtwEventWriteString(int64 long int64 wstr) ChpeAutoEtwEventWriteString
75 stdcall EtwGetTraceEnableFlags(double) ChpeAutoEtwGetTraceEnableFlags
76 stdcall EtwGetTraceEnableLevel(double) ChpeAutoEtwGetTraceEnableLevel
77 stdcall EtwGetTraceLoggerHandle(ptr) ChpeAutoEtwGetTraceLoggerHandle
78 stdcall -version=0x600+ EtwLogTraceEvent(int64 ptr) ChpeAutoEtwLogTraceEvent
79 stdcall -version=0x600+ EtwNotificationRegister(ptr long long long ptr) ChpeStubEtwNotificationRegister
80 stdcall -version=0x600+ EtwNotificationUnregister(long ptr) ChpeStubEtwNotificationUnregister
81 stdcall -version=0x600+ EtwProcessPrivateLoggerRequest(ptr) ChpeStubEtwProcessPrivateLoggerRequest
82 stdcall -version=0x600+ EtwRegister(ptr ptr ptr ptr) ChpeStubEtwRegister
83 stdcall -version=0x600+ EtwRegisterSecurityProvider() ChpeStubEtwRegisterSecurityProvider
84 stdcall EtwRegisterTraceGuidsA(ptr ptr ptr long ptr str str ptr) ChpeAutoEtwRegisterTraceGuidsA
85 stdcall EtwRegisterTraceGuidsW(ptr ptr ptr long ptr wstr wstr ptr) ChpeAutoEtwRegisterTraceGuidsW
86 stdcall -version=0x600+ EtwReplyNotification(long) ChpeStubEtwReplyNotification
87 stdcall -version=0x600+ EtwSendNotification(long long ptr long long) ChpeStubEtwSendNotification
88 stdcall -version=0x600+ EtwSetMark(long long long) ChpeStubEtwSetMark
89 stdcall EtwTraceEventInstance(int64 ptr ptr ptr) ChpeAutoEtwTraceEventInstance
91 stdcall EtwTraceMessageVa(int64 long ptr long ptr) ChpeAutoEtwTraceMessageVa
92 stdcall -version=0x600+ EtwUnregister(int64) ChpeStubEtwUnregister
93 stdcall EtwUnregisterTraceGuids(double) ChpeAutoEtwUnregisterTraceGuids
94 stdcall -version=0x600+ EtwWrite(int64 ptr ptr long ptr) ChpeStubEtwWrite
95 stdcall -version=0x600+ EtwWriteUMSecurityEvent(ptr long long long) ChpeStubEtwWriteUMSecurityEvent
96 stdcall -version=0x600+ EtwpCreateEtwThread(long long) ChpeStubEtwpCreateEtwThread
97 stdcall -version=0x600+ EtwpGetCpuSpeed(ptr) ChpeStubEtwpGetCpuSpeed
98 stdcall -version=0x600+ EtwpNotificationThread() ChpeStubEtwpNotificationThread
100 stub -version=0x600+ ExpInterlockedPopEntrySListEnd8
102 stub -version=0x600+ ExpInterlockedPopEntrySListFault8
104 stub -version=0x600+ ExpInterlockedPopEntrySListResume8
105 stdcall KiRaiseUserExceptionDispatcher() ChpeAutoKiRaiseUserExceptionDispatcher
107 stdcall KiUserCallbackDispatcher(ptr ptr long) ChpeAutoKiUserCallbackDispatcher
109 stdcall KiUserExceptionDispatcherWorker(ptr ptr) ChpeAutoKiUserExceptionDispatcherWorker
112 stdcall -version=0x600+ LdrAddDllDirectory(ptr ptr) ChpeAutoLdrAddDllDirectory
113 stdcall -version=0x600+ LdrAddLoadAsDataTable(ptr wstr long ptr) ChpeStubLdrAddLoadAsDataTable
115 stdcall LdrDisableThreadCalloutsForDll(ptr) ChpeAutoLdrDisableThreadCalloutsForDll
117 stdcall LdrEnumerateLoadedModules(long ptr ptr) ChpeAutoLdrEnumerateLoadedModules
120 stdcall  LdrFindResourceEx_U(ptr ptr ptr ptr ptr) ChpeStubLdrFindResourceEx_U
122 stdcall LdrFlushAlternateResourceModules() ChpeAutoLdrFlushAlternateResourceModules
123 stdcall -version=0x600+ LdrGetDllDirectory(ptr) ChpeAutoLdrGetDllDirectory
127 stdcall -version=0x600+ LdrGetDllPath(wstr long ptr ptr) ChpeAutoLdrGetDllPath
128 stdcall -version=0x600+ LdrGetFailureData() ChpeStubLdrGetFailureData
129 stdcall -version=0x600+ LdrGetFileNameFromLoadAsDataTable(ptr ptr) ChpeStubLdrGetFileNameFromLoadAsDataTable
130 stdcall -version=0x600+ LdrGetKnownDllSectionHandle(wstr long ptr) ChpeStubLdrGetKnownDllSectionHandle
132 stdcall -version=0x600+ LdrGetProcedureAddressEx(ptr ptr long ptr long) ChpeAutoLdrGetProcedureAddressEx
133 stdcall  LdrHotPatchRoutine(ptr) ChpeStubLdrHotPatchRoutine
134 stdcall LdrInitShimEngineDynamic(ptr) ChpeAutoLdrInitShimEngineDynamic
135 stdcall LdrInitializeThunk(long long long long) ChpeAutoLdrInitializeThunk
136 stdcall LdrLoadAlternateResourceModule(ptr ptr) ChpeAutoLdrLoadAlternateResourceModule
137 stdcall -version=0x600+ LdrLoadAlternateResourceModuleEx(long long ptr ptr long) ChpeStubLdrLoadAlternateResourceModuleEx
139 stdcall LdrLockLoaderLock(long ptr ptr) ChpeAutoLdrLockLoaderLock
140 stdcall LdrOpenImageFileOptionsKey(ptr long ptr) ChpeAutoLdrOpenImageFileOptionsKey
141 stdcall -version=0x600+ LdrProcessInitializationComplete() ChpeStubLdrProcessInitializationComplete
142 stdcall LdrProcessRelocationBlock(ptr long ptr long) ChpeAutoLdrProcessRelocationBlock
143 stdcall LdrQueryImageFileExecutionOptions(ptr str long ptr long ptr) ChpeAutoLdrQueryImageFileExecutionOptions
144 stdcall LdrQueryImageFileExecutionOptionsEx(ptr ptr long ptr long ptr long) ChpeAutoLdrQueryImageFileExecutionOptionsEx
145 stdcall LdrQueryImageFileKeyOption(ptr ptr long ptr long ptr) ChpeAutoLdrQueryImageFileKeyOption
146 stdcall -version=0x600+ LdrQueryModuleServiceTags(ptr ptr ptr) ChpeStubLdrQueryModuleServiceTags
148 stdcall -version=0x600+ LdrRegisterDllNotification(long ptr ptr ptr) ChpeAutoLdrRegisterDllNotification
149 stdcall -version=0x600+ LdrRemoveDllDirectory(ptr) ChpeAutoLdrRemoveDllDirectory
150 stdcall -version=0x600+ LdrRemoveLoadAsDataTable(ptr ptr ptr long) ChpeStubLdrRemoveLoadAsDataTable
153 stdcall -version=0x600+ LdrResFindResource(ptr long long long ptr ptr ptr ptr long) ChpeAutoLdrResFindResource
154 stdcall -version=0x600+ LdrResFindResourceDirectory(ptr long long ptr ptr ptr long) ChpeAutoLdrResFindResourceDirectory
155 stdcall -version=0x600+ LdrResRelease(ptr ptr long long) ChpeStubLdrResRelease
156 stdcall -version=0x600+ LdrResSearchResource(wstr wstr long long long ptr long long) ChpeStubLdrResSearchResource
157 stdcall LdrSetAppCompatDllRedirectionCallback(long ptr ptr) ChpeAutoLdrSetAppCompatDllRedirectionCallback
158 stdcall -version=0x600+ LdrSetDefaultDllDirectories(long) ChpeAutoLdrSetDefaultDllDirectories
159 stdcall -version=0x600+ LdrSetDllDirectory(ptr) ChpeAutoLdrSetDllDirectory
160 stdcall LdrSetDllManifestProber(ptr ptr ptr) ChpeAutoLdrSetDllManifestProber
161 stdcall -version=0x600+ LdrSetMUICacheType(long) ChpeStubLdrSetMUICacheType
162 stdcall LdrShutdownProcess() ChpeAutoLdrShutdownProcess
163 stdcall LdrShutdownThread() ChpeAutoLdrShutdownThread
164 extern LdrSystemDllInitBlock ntdll.LdrSystemDllInitBlock
165 stdcall LdrUnloadAlternateResourceModule(ptr) ChpeAutoLdrUnloadAlternateResourceModule
166 stdcall -version=0x600+ LdrUnloadAlternateResourceModuleEx(long long) ChpeStubLdrUnloadAlternateResourceModuleEx
168 stdcall LdrUnlockLoaderLock(long ptr) ChpeAutoLdrUnlockLoaderLock
169 stdcall -version=0x600+ LdrUnregisterDllNotification(ptr) ChpeAutoLdrUnregisterDllNotification
170 stdcall LdrVerifyImageMatchesChecksum(ptr long long long) ChpeAutoLdrVerifyImageMatchesChecksum
171 stdcall -version=0x600+ LdrVerifyImageMatchesChecksumEx(ptr ptr) ChpeStubLdrVerifyImageMatchesChecksumEx
172 stdcall -version=0x600+ LdrpResGetMappingSize(long ptr long long) ChpeStubLdrpResGetMappingSize
173 stdcall -version=0x600+ LdrpResGetRCConfig(long long ptr long long) ChpeStubLdrpResGetRCConfig
174 stdcall -version=0x600+ LdrpResGetResourceDirectory(long long long ptr ptr) ChpeStubLdrpResGetResourceDirectory
175 stdcall -version=0x600+ MD4Final(ptr) ChpeAutoMD4Final
176 stdcall -version=0x600+ MD4Init(ptr) ChpeAutoMD4Init
177 stdcall -version=0x600+ MD4Update(ptr ptr long) ChpeAutoMD4Update
178 stdcall -version=0x600+ MD5Final(ptr) ChpeAutoMD5Final
179 stdcall -version=0x600+ MD5Init(ptr) ChpeAutoMD5Init
180 stdcall -version=0x600+ MD5Update(ptr ptr long) ChpeAutoMD5Update
181 extern NlsAnsiCodePage ntdll.NlsAnsiCodePage
182 extern NlsMbCodePageTag ntdll.NlsMbCodePageTag
183 extern NlsMbOemCodePageTag ntdll.NlsMbOemCodePageTag
184 stdcall NtAcceptConnectPort(ptr long ptr long long ptr) ChpeAutoNtAcceptConnectPort
185 stdcall NtAccessCheck(ptr long long ptr ptr ptr ptr ptr) ChpeAutoNtAccessCheck
186 stdcall NtAccessCheckAndAuditAlarm(ptr long ptr ptr ptr long ptr long ptr ptr ptr) ChpeAutoNtAccessCheckAndAuditAlarm
187 stdcall NtAccessCheckByType(ptr ptr ptr long ptr long ptr ptr long ptr ptr) ChpeAutoNtAccessCheckByType
188 stdcall NtAccessCheckByTypeAndAuditAlarm(ptr ptr ptr ptr ptr ptr long long long ptr long ptr long ptr ptr ptr) ChpeAutoNtAccessCheckByTypeAndAuditAlarm
189 stdcall NtAccessCheckByTypeResultList(ptr ptr ptr long ptr long ptr ptr long ptr ptr) ChpeAutoNtAccessCheckByTypeResultList
190 stdcall NtAccessCheckByTypeResultListAndAuditAlarm(ptr ptr ptr ptr ptr ptr long long long ptr long ptr long ptr ptr ptr) ChpeAutoNtAccessCheckByTypeResultListAndAuditAlarm
191 stdcall NtAccessCheckByTypeResultListAndAuditAlarmByHandle(ptr ptr ptr ptr ptr ptr ptr long long long ptr long ptr long ptr ptr ptr) ChpeAutoNtAccessCheckByTypeResultListAndAuditAlarmByHandle
192 stdcall -version=0x600+ NtAcquireCMFViewOwnership(ptr ptr long) ChpeStubNtAcquireCMFViewOwnership
193 stdcall NtAddAtom(ptr long ptr) ChpeAutoNtAddAtom
194 stdcall NtAddBootEntry(ptr long) ChpeAutoNtAddBootEntry
195 stdcall NtAddDriverEntry(ptr long) ChpeAutoNtAddDriverEntry
196 stdcall NtAdjustGroupsToken(long long ptr long ptr ptr) ChpeAutoNtAdjustGroupsToken
198 stdcall -version=0xA00+ NtAlertMultipleThreadByThreadId(ptr long ptr ptr) ChpeAutoNtAlertMultipleThreadByThreadId
199 stdcall NtAlertResumeThread(long ptr) ChpeAutoNtAlertResumeThread
200 stdcall NtAlertThread(long) ChpeAutoNtAlertThread
202 stdcall NtAllocateLocallyUniqueId(ptr) ChpeAutoNtAllocateLocallyUniqueId
203 stdcall -version=0x600+ NtAllocateReserveObject(ptr ptr long) ChpeAutoNtAllocateReserveObject
204 stdcall NtAllocateUserPhysicalPages(ptr ptr ptr) ChpeAutoNtAllocateUserPhysicalPages
205 stdcall NtAllocateUuids(ptr ptr ptr ptr) ChpeAutoNtAllocateUuids
208 stdcall -version=0x600+ NtAlpcAcceptConnectPort(ptr ptr long ptr ptr ptr ptr ptr long) ChpeAutoNtAlpcAcceptConnectPort
209 stdcall -version=0x600+ NtAlpcCancelMessage(ptr long ptr) ChpeAutoNtAlpcCancelMessage
210 stdcall -version=0x600+ NtAlpcConnectPort(ptr ptr ptr ptr long ptr ptr ptr ptr ptr ptr) ChpeAutoNtAlpcConnectPort
211 stdcall -version=0x602+ NtAlpcConnectPortEx(ptr ptr ptr ptr long ptr ptr ptr ptr ptr ptr) ChpeAutoNtAlpcConnectPortEx
212 stdcall -version=0x600+ NtAlpcCreatePort(ptr ptr ptr) ChpeAutoNtAlpcCreatePort
213 stdcall -version=0x600+ NtAlpcCreatePortSection(ptr long ptr long ptr ptr) ChpeAutoNtAlpcCreatePortSection
214 stdcall -version=0x600+ NtAlpcCreateResourceReserve(ptr long long ptr) ChpeAutoNtAlpcCreateResourceReserve
215 stdcall -version=0x600+ NtAlpcCreateSectionView(ptr long ptr) ChpeAutoNtAlpcCreateSectionView
216 stdcall -version=0x600+ NtAlpcCreateSecurityContext(ptr long ptr) ChpeAutoNtAlpcCreateSecurityContext
217 stdcall -version=0x600+ NtAlpcDeletePortSection(ptr long ptr) ChpeAutoNtAlpcDeletePortSection
218 stdcall -version=0x600+ NtAlpcDeleteResourceReserve(ptr long long) ChpeAutoNtAlpcDeleteResourceReserve
219 stdcall -version=0x600+ NtAlpcDeleteSectionView(ptr long ptr) ChpeAutoNtAlpcDeleteSectionView
220 stdcall -version=0x600+ NtAlpcDeleteSecurityContext(ptr long ptr) ChpeAutoNtAlpcDeleteSecurityContext
221 stdcall -version=0x600+ NtAlpcDisconnectPort(ptr long) ChpeAutoNtAlpcDisconnectPort
222 stdcall -version=0x600+ NtAlpcImpersonateClientOfPort(ptr ptr ptr) ChpeAutoNtAlpcImpersonateClientOfPort
223 stdcall -version=0xA00+ NtAlpcImpersonateClientContainerOfPort(ptr ptr long) ChpeAutoNtAlpcImpersonateClientContainerOfPort
224 stdcall -version=0x600+ NtAlpcOpenSenderProcess(ptr ptr ptr long long ptr) ChpeAutoNtAlpcOpenSenderProcess
225 stdcall -version=0x600+ NtAlpcOpenSenderThread(ptr ptr ptr long long ptr) ChpeAutoNtAlpcOpenSenderThread
226 stdcall -version=0x600+ NtAlpcQueryInformation(ptr long ptr long ptr) ChpeAutoNtAlpcQueryInformation
227 stdcall -version=0x600+ NtAlpcQueryInformationMessage(ptr ptr long ptr long ptr) ChpeAutoNtAlpcQueryInformationMessage
228 stdcall -version=0x600+ NtAlpcRevokeSecurityContext(ptr long ptr) ChpeAutoNtAlpcRevokeSecurityContext
229 stdcall -version=0x600+ NtAlpcSendWaitReceivePort(ptr long ptr ptr ptr ptr ptr ptr) ChpeAutoNtAlpcSendWaitReceivePort
230 stdcall -version=0x600+ NtAlpcSetInformation(ptr long ptr long) ChpeAutoNtAlpcSetInformation
231 stdcall NtApphelpCacheControl(long ptr) ChpeAutoNtApphelpCacheControl
232 stdcall NtAreMappedFilesTheSame(ptr ptr) ChpeAutoNtAreMappedFilesTheSame
233 stdcall NtAssignProcessToJobObject(long long) ChpeAutoNtAssignProcessToJobObject
234 stdcall NtCallbackReturn(ptr long long) ChpeAutoNtCallbackReturn
235 stdcall NtCancelDeviceWakeupRequest(ptr) ChpeAutoNtCancelDeviceWakeupRequest
236 stdcall NtCancelIoFile(long ptr) ChpeAutoNtCancelIoFile
237 stdcall -version=0x600+ NtCancelIoFileEx(long ptr ptr) ChpeAutoNtCancelIoFileEx
238 stdcall -version=0x600+ NtCancelSynchronousIoFile(long ptr ptr) ChpeAutoNtCancelSynchronousIoFile
239 stdcall NtCancelTimer(long ptr) ChpeAutoNtCancelTimer
240 stdcall NtClearEvent(long) ChpeAutoNtClearEvent
242 stdcall NtCloseObjectAuditAlarm(ptr ptr long) ChpeAutoNtCloseObjectAuditAlarm
243 stdcall -version=0x600+ NtCompareObjects(ptr ptr) ChpeAutoNtCompareObjects
244 stdcall -version=0x600+ NtCommitComplete(ptr ptr) ChpeAutoNtCommitComplete
245 stdcall -version=0x600+ NtCommitEnlistment(ptr ptr) ChpeAutoNtCommitEnlistment
246 stdcall -version=0x600+ NtCommitTransaction(ptr long) ChpeAutoNtCommitTransaction
247 stdcall NtCompactKeys(long ptr) ChpeAutoNtCompactKeys
248 stdcall NtCompareTokens(ptr ptr ptr) ChpeAutoNtCompareTokens
249 stdcall NtCompleteConnectPort(ptr) ChpeAutoNtCompleteConnectPort
250 stdcall NtCompressKey(ptr) ChpeAutoNtCompressKey
251 stdcall NtConnectPort(ptr ptr ptr ptr ptr ptr ptr ptr) ChpeAutoNtConnectPort
254 stdcall -version=0xA00+ NtConvertBetweenAuxiliaryCounterAndPerformanceCounter(long ptr ptr ptr) ChpeAutoNtConvertBetweenAuxiliaryCounterAndPerformanceCounter
255 stdcall NtCopyFileChunk(ptr ptr ptr ptr long ptr ptr ptr ptr long) ChpeAutoNtCopyFileChunk
256 stdcall NtCreateDebugObject(ptr long ptr long) ChpeAutoNtCreateDebugObject
257 stdcall NtCreateDirectoryObject(long long long) ChpeAutoNtCreateDirectoryObject
258 stdcall -version=0x600+ NtCreateEnlistment(ptr long ptr ptr ptr long long ptr) ChpeAutoNtCreateEnlistment
259 stdcall NtCreateEvent(long long long long long) ChpeAutoNtCreateEvent
260 stdcall NtCreateEventPair(ptr long ptr) ChpeAutoNtCreateEventPair
262 stdcall NtCreateIoCompletion(ptr long ptr long) ChpeAutoNtCreateIoCompletion
266 stdcall NtCreateJobObject(ptr long ptr) ChpeAutoNtCreateJobObject
267 stdcall NtCreateJobSet(long ptr long) ChpeAutoNtCreateJobSet
269 stdcall -version=0x600+ NtCreateKeyTransacted(ptr long ptr long ptr long ptr ptr) ChpeAutoNtCreateKeyTransacted
270 stdcall NtCreateKeyedEvent(ptr long ptr long) ChpeAutoNtCreateKeyedEvent
271 stdcall NtCreateMailslotFile(long long long long long long long long) ChpeAutoNtCreateMailslotFile
272 stdcall NtCreateMutant(ptr long ptr long) ChpeAutoNtCreateMutant
274 stdcall NtCreatePagingFile(ptr ptr ptr long) ChpeAutoNtCreatePagingFile
275 stdcall NtCreatePort(ptr ptr long long ptr) ChpeAutoNtCreatePort
276 stdcall -version=0x600+ NtCreatePrivateNamespace(ptr long ptr ptr) ChpeAutoNtCreatePrivateNamespace
277 stdcall NtCreateProcess(ptr long ptr ptr long ptr ptr ptr) ChpeAutoNtCreateProcess
278 stdcall NtCreateProcessEx(ptr long ptr ptr long ptr ptr ptr long) ChpeAutoNtCreateProcessEx
279 stdcall NtCreateProfile(ptr ptr ptr long long ptr long long long) ChpeAutoNtCreateProfile
280 stdcall -version=0x600+ NtCreateResourceManager(ptr long ptr ptr ptr long ptr) ChpeAutoNtCreateResourceManager
281 stdcall NtCreateSection(ptr long ptr ptr long long ptr) ChpeAutoNtCreateSection
282 stdcall NtCreateSectionEx(ptr long ptr ptr long long ptr ptr long) ChpeAutoNtCreateSectionEx
283 stdcall NtCreateSemaphore(ptr long ptr long long) ChpeAutoNtCreateSemaphore
284 stdcall NtCreateSymbolicLinkObject(ptr long ptr ptr) ChpeAutoNtCreateSymbolicLinkObject
286 stdcall -version=0x600+ NtCreateThreadEx(ptr long ptr ptr ptr ptr long long long long ptr) ChpeAutoNtCreateThreadEx
287 stdcall NtCreateTimer(ptr long ptr long) ChpeAutoNtCreateTimer
288 stdcall NtCreateTimer2(ptr ptr ptr long long) ChpeAutoNtCreateTimer2
289 stdcall NtCreateToken(ptr long ptr long ptr ptr ptr ptr ptr ptr ptr ptr ptr) ChpeAutoNtCreateToken
290 stdcall -version=0x600+ NtCreateTransaction(ptr long ptr ptr ptr long long long ptr ptr) ChpeAutoNtCreateTransaction
291 stdcall -version=0x600+ NtCreateTransactionManager(ptr long ptr ptr long long) ChpeAutoNtCreateTransactionManager
292 stdcall -version=0x600+ NtCreateUserProcess(ptr ptr long long ptr ptr long long ptr ptr ptr) ChpeAutoNtCreateUserProcess
293 stdcall NtCreateWaitablePort(ptr ptr long long long) ChpeAutoNtCreateWaitablePort
294 stdcall -version=0x602+ NtCreateWnfStateName(ptr long long long ptr long ptr) ChpeAutoNtCreateWnfStateName
295 stdcall -version=0x600+ NtCreateWorkerFactory(ptr long long long long long long long long long) ChpeStubNtCreateWorkerFactory
296 stdcall NtDebugActiveProcess(ptr ptr) ChpeAutoNtDebugActiveProcess
297 stdcall NtDebugContinue(ptr ptr long) ChpeAutoNtDebugContinue
298 stdcall NtDelayExecution(long ptr) ChpeAutoNtDelayExecution
299 stdcall NtDeleteAtom(long) ChpeAutoNtDeleteAtom
300 stdcall NtDeleteBootEntry(long) ChpeAutoNtDeleteBootEntry
301 stdcall NtDeleteDriverEntry(long) ChpeAutoNtDeleteDriverEntry
302 stdcall NtDeleteFile(ptr) ChpeAutoNtDeleteFile
304 stdcall NtDeleteObjectAuditAlarm(ptr ptr long) ChpeAutoNtDeleteObjectAuditAlarm
305 stdcall -version=0x600+ NtDeletePrivateNamespace(ptr) ChpeAutoNtDeletePrivateNamespace
307 stdcall -version=0x602+ NtDeleteWnfStateData(ptr ptr) ChpeAutoNtDeleteWnfStateData
308 stdcall -version=0x602+ NtDeleteWnfStateName(ptr) ChpeAutoNtDeleteWnfStateName
310 stdcall NtDisplayString(ptr) ChpeAutoNtDisplayString
311 stdcall NtDuplicateObject(long long long ptr long long long) ChpeAutoNtDuplicateObject
312 stdcall NtDuplicateToken(long long long long long long) ChpeAutoNtDuplicateToken
313 stdcall NtEnumerateBootEntries(ptr ptr) ChpeAutoNtEnumerateBootEntries
314 stdcall NtEnumerateDriverEntries(ptr ptr) ChpeAutoNtEnumerateDriverEntries
316 stdcall NtEnumerateSystemEnvironmentValuesEx(long ptr long) ChpeAutoNtEnumerateSystemEnvironmentValuesEx
317 stdcall -version=0x600+ NtEnumerateTransactionObject(ptr long ptr long ptr) ChpeAutoNtEnumerateTransactionObject
319 stdcall NtExtendSection(ptr ptr) ChpeAutoNtExtendSection
320 stdcall NtFilterToken(ptr long ptr ptr ptr ptr) ChpeAutoNtFilterToken
321 stdcall -version=0x602+ NtCreateLowBoxToken(ptr ptr long ptr ptr long ptr long ptr) ChpeAutoNtCreateLowBoxToken
322 stdcall NtFindAtom(ptr long ptr) ChpeAutoNtFindAtom
323 stdcall NtFlushBuffersFile(long ptr) ChpeAutoNtFlushBuffersFile
324 stdcall NtFlushBuffersFileEx(long long ptr long ptr) ChpeAutoNtFlushBuffersFileEx
325 stdcall -version=0x600+ NtFlushInstallUILanguage(long long) ChpeStubNtFlushInstallUILanguage
329 stdcall NtFlushVirtualMemory(ptr ptr ptr ptr) ChpeAutoNtFlushVirtualMemory
330 stdcall NtFlushWriteBuffer() ChpeAutoNtFlushWriteBuffer
331 stdcall NtFreeUserPhysicalPages(ptr ptr ptr) ChpeAutoNtFreeUserPhysicalPages
333 stdcall -version=0x600+ NtFreezeRegistry(long) ChpeStubNtFreezeRegistry
334 stdcall -version=0x600+ NtFreezeTransactions(ptr ptr) ChpeStubNtFreezeTransactions
336 stdcall NtGetCachedSigningLevel(ptr ptr ptr ptr ptr ptr) ChpeAutoNtGetCachedSigningLevel
338 stdcall NtGetCurrentProcessorNumber() ChpeAutoNtGetCurrentProcessorNumber
339 stdcall -version=0xA00+ NtGetCurrentProcessorNumberEx(ptr) ChpeAutoNtGetCurrentProcessorNumberEx
340 stdcall NtGetDevicePowerState(ptr ptr) ChpeAutoNtGetDevicePowerState
341 stdcall -version=0x600+ NtGetMUIRegistryInfo(long ptr ptr) ChpeStubNtGetMUIRegistryInfo
342 stdcall -version=0x600+ NtGetNextProcess(long long long long ptr) ChpeStubNtGetNextProcess
344 stdcall -version=0x600+ NtGetNlsSectionPtr(long long ptr ptr ptr) ChpeAutoNtGetNlsSectionPtr
345 stdcall -version=0x600+ NtGetNotificationResourceManager(ptr ptr long ptr ptr long ptr) ChpeAutoNtGetNotificationResourceManager
346 stdcall NtGetPlugPlayEvent(long long ptr long) ChpeAutoNtGetPlugPlayEvent
347 stdcall NtGetTickCount() ChpeAutoNtGetTickCount
348 stdcall NtGetWriteWatch(long long ptr long ptr ptr ptr) ChpeAutoNtGetWriteWatch
349 stdcall NtImpersonateAnonymousToken(ptr) ChpeAutoNtImpersonateAnonymousToken
350 stdcall NtImpersonateClientOfPort(ptr ptr) ChpeAutoNtImpersonateClientOfPort
351 stdcall NtImpersonateThread(ptr ptr ptr) ChpeAutoNtImpersonateThread
352 stdcall -version=0x600+ NtInitializeNlsFiles(ptr ptr ptr) ChpeAutoNtInitializeNlsFiles
353 stdcall NtInitializeRegistry(long) ChpeAutoNtInitializeRegistry
354 stdcall NtInitiatePowerAction(long long long long) ChpeAutoNtInitiatePowerAction
355 stdcall NtIsProcessInJob(long long) ChpeAutoNtIsProcessInJob
356 stdcall NtIsSystemResumeAutomatic() ChpeAutoNtIsSystemResumeAutomatic
357 stdcall -version=0x600+ NtIsUILanguageComitted() ChpeStubNtIsUILanguageComitted
358 stdcall NtListenPort(ptr ptr) ChpeAutoNtListenPort
359 stdcall NtLoadDriver(ptr) ChpeAutoNtLoadDriver
360 stdcall NtLoadKey2(ptr ptr long) ChpeAutoNtLoadKey2
361 stdcall NtLoadKey(ptr ptr) ChpeAutoNtLoadKey
362 stdcall NtLoadKeyEx(ptr ptr long ptr ptr long ptr ptr) ChpeAutoNtLoadKeyEx
363 stdcall NtLockFile(long long ptr ptr ptr ptr ptr ptr long long) ChpeAutoNtLockFile
364 stdcall NtLockProductActivationKeys(ptr ptr) ChpeAutoNtLockProductActivationKeys
365 stdcall NtLockRegistryKey(ptr) ChpeAutoNtLockRegistryKey
366 stdcall NtLockVirtualMemory(long ptr ptr long) ChpeAutoNtLockVirtualMemory
367 stdcall NtMakePermanentObject(ptr) ChpeAutoNtMakePermanentObject
368 stdcall NtMakeTemporaryObject(long) ChpeAutoNtMakeTemporaryObject
369 stdcall -version=0x600+ NtMapCMFModule(long long ptr ptr ptr ptr) ChpeStubNtMapCMFModule
370 stdcall NtMapUserPhysicalPages(ptr ptr ptr) ChpeAutoNtMapUserPhysicalPages
371 stdcall NtMapUserPhysicalPagesScatter(ptr ptr ptr) ChpeAutoNtMapUserPhysicalPagesScatter
374 stdcall NtModifyBootEntry(ptr) ChpeAutoNtModifyBootEntry
375 stdcall NtModifyDriverEntry(ptr) ChpeAutoNtModifyDriverEntry
376 stdcall NtNotifyChangeDirectoryFile(long long ptr ptr ptr ptr long long long) ChpeAutoNtNotifyChangeDirectoryFile
377 stdcall NtNotifyChangeDirectoryFileEx(long long ptr ptr ptr ptr long long long long) ChpeAutoNtNotifyChangeDirectoryFileEx
380 stdcall NtOpenDirectoryObject(long long long) ChpeAutoNtOpenDirectoryObject
381 stdcall -version=0x600+ NtOpenEnlistment(ptr long ptr ptr ptr) ChpeAutoNtOpenEnlistment
382 stdcall NtOpenEvent(long long long) ChpeAutoNtOpenEvent
383 stdcall NtOpenEventPair(ptr long ptr) ChpeAutoNtOpenEventPair
385 stdcall NtOpenIoCompletion(ptr long ptr) ChpeAutoNtOpenIoCompletion
386 stdcall NtOpenJobObject(ptr long ptr) ChpeAutoNtOpenJobObject
388 stdcall -version=0x600+ NtOpenKeyTransacted(ptr long ptr ptr) ChpeAutoNtOpenKeyTransacted
389 stdcall -version=0x600+ NtOpenKeyTransactedEx(ptr long ptr long ptr) ChpeAutoNtOpenKeyTransactedEx
390 stdcall NtOpenKeyedEvent(ptr long ptr) ChpeAutoNtOpenKeyedEvent
391 stdcall NtOpenMutant(ptr long ptr) ChpeAutoNtOpenMutant
392 stdcall NtOpenObjectAuditAlarm(ptr ptr ptr ptr ptr ptr long long ptr long long ptr) ChpeAutoNtOpenObjectAuditAlarm
393 stdcall -version=0x600+ NtOpenPrivateNamespace(ptr long ptr ptr) ChpeAutoNtOpenPrivateNamespace
394 stdcall NtOpenProcess(ptr long ptr ptr) ChpeAutoNtOpenProcess
395 stdcall NtOpenProcessToken(long long ptr) ChpeAutoNtOpenProcessToken
396 stdcall NtOpenProcessTokenEx(long long long ptr) ChpeAutoNtOpenProcessTokenEx
397 stdcall -version=0x600+ NtOpenResourceManager(ptr long ptr ptr ptr) ChpeAutoNtOpenResourceManager
398 stdcall NtOpenSection(ptr long ptr) ChpeAutoNtOpenSection
399 stdcall NtOpenSemaphore(long long ptr) ChpeAutoNtOpenSemaphore
400 stdcall -version=0x600+ NtOpenSession(ptr long ptr) ChpeStubNtOpenSession
401 stdcall NtOpenSymbolicLinkObject(ptr long ptr) ChpeAutoNtOpenSymbolicLinkObject
402 stdcall NtOpenThread(ptr long ptr ptr) ChpeAutoNtOpenThread
403 stdcall NtOpenThreadToken(long long long ptr) ChpeAutoNtOpenThreadToken
404 stdcall NtOpenThreadTokenEx(long long long long ptr) ChpeAutoNtOpenThreadTokenEx
405 stdcall NtOpenTimer(ptr long ptr) ChpeAutoNtOpenTimer
406 stdcall -version=0x600+ NtOpenTransaction(ptr long ptr ptr ptr) ChpeAutoNtOpenTransaction
407 stdcall -version=0x600+ NtOpenTransactionManager(ptr long ptr ptr ptr long) ChpeAutoNtOpenTransactionManager
408 stdcall NtPlugPlayControl(ptr ptr long) ChpeAutoNtPlugPlayControl
409 stdcall NtPowerInformation(long ptr long ptr long) ChpeAutoNtPowerInformation
410 stdcall -version=0x600+ NtPrePrepareComplete(ptr ptr) ChpeAutoNtPrePrepareComplete
411 stdcall -version=0x600+ NtPrePrepareEnlistment(ptr ptr) ChpeAutoNtPrePrepareEnlistment
412 stdcall -version=0x600+ NtPrepareComplete(ptr ptr) ChpeAutoNtPrepareComplete
413 stdcall -version=0x600+ NtPrepareEnlistment(ptr ptr) ChpeAutoNtPrepareEnlistment
414 stdcall NtPrivilegeCheck(ptr ptr ptr) ChpeAutoNtPrivilegeCheck
415 stdcall NtPrivilegeObjectAuditAlarm(ptr ptr ptr long ptr long) ChpeAutoNtPrivilegeObjectAuditAlarm
416 stdcall NtPrivilegedServiceAuditAlarm(ptr ptr ptr ptr long) ChpeAutoNtPrivilegedServiceAuditAlarm
417 stdcall -version=0x600+ NtPropagationComplete(ptr long long ptr) ChpeAutoNtPropagationComplete
418 stdcall -version=0x600+ NtPropagationFailed(ptr long long) ChpeAutoNtPropagationFailed
420 stdcall NtPulseEvent(long ptr) ChpeAutoNtPulseEvent
422 stdcall NtQueryBootEntryOrder(ptr ptr) ChpeAutoNtQueryBootEntryOrder
423 stdcall NtQueryBootOptions(ptr ptr) ChpeAutoNtQueryBootOptions
424 stdcall NtQueryDebugFilterState(long long) ChpeAutoNtQueryDebugFilterState
425 stdcall NtQueryDefaultLocale(long ptr) ChpeAutoNtQueryDefaultLocale
426 stdcall NtQueryDefaultUILanguage(ptr) ChpeAutoNtQueryDefaultUILanguage
428 stdcall NtQueryDirectoryFileEx(long long ptr ptr ptr ptr long long long ptr) ChpeAutoNtQueryDirectoryFileEx
429 stdcall NtQueryDirectoryObject(long ptr long long long ptr ptr) ChpeAutoNtQueryDirectoryObject
430 stdcall NtQueryDriverEntryOrder(ptr ptr) ChpeAutoNtQueryDriverEntryOrder
431 stdcall NtQueryEaFile(long ptr ptr long long ptr long ptr long) ChpeAutoNtQueryEaFile
432 stdcall NtQueryEvent(long long ptr long ptr) ChpeAutoNtQueryEvent
433 stdcall NtQueryFullAttributesFile(ptr ptr) ChpeAutoNtQueryFullAttributesFile
434 stdcall NtQueryInformationAtom(long long ptr long ptr) ChpeAutoNtQueryInformationAtom
435 stdcall NtQueryInformationByName(ptr ptr ptr long long) ChpeAutoNtQueryInformationByName
436 stdcall -version=0x600+ NtQueryInformationEnlistment(ptr long ptr long ptr) ChpeAutoNtQueryInformationEnlistment
438 stdcall NtQueryInformationJobObject(ptr long ptr long ptr) ChpeAutoNtQueryInformationJobObject
439 stdcall NtQueryInformationPort(ptr long ptr long ptr) ChpeAutoNtQueryInformationPort
441 stdcall -version=0x600+ NtQueryInformationResourceManager(ptr long ptr long ptr) ChpeAutoNtQueryInformationResourceManager
443 stdcall NtQueryInformationToken(ptr long ptr long ptr) ChpeAutoNtQueryInformationToken
444 stdcall -version=0x600+ NtQueryInformationTransaction(ptr long ptr long ptr) ChpeAutoNtQueryInformationTransaction
445 stdcall -version=0x600+ NtQueryInformationTransactionManager(ptr long ptr long ptr) ChpeAutoNtQueryInformationTransactionManager
446 stdcall -version=0x600+ NtQueryInformationWorkerFactory(ptr long ptr long ptr) ChpeStubNtQueryInformationWorkerFactory
447 stdcall NtQueryInstallUILanguage(ptr) ChpeAutoNtQueryInstallUILanguage
448 stdcall NtQueryIntervalProfile(long ptr) ChpeAutoNtQueryIntervalProfile
449 stdcall NtQueryIoCompletion(long long ptr long ptr) ChpeAutoNtQueryIoCompletion
451 stdcall -version=0x600+ NtQueryLicenseValue(ptr ptr ptr long ptr) ChpeAutoNtQueryLicenseValue
452 stdcall NtQueryMultipleValueKey(long ptr long ptr long ptr) ChpeAutoNtQueryMultipleValueKey
453 stdcall NtQueryMutant(long long ptr long ptr) ChpeAutoNtQueryMutant
455 stdcall NtQueryOpenSubKeys(ptr ptr) ChpeAutoNtQueryOpenSubKeys
456 stdcall NtQueryOpenSubKeysEx(ptr long ptr ptr) ChpeAutoNtQueryOpenSubKeysEx
457 stdcall NtQueryPerformanceCounter(ptr ptr) ChpeAutoNtQueryPerformanceCounter
458 stdcall NtQueryPortInformationProcess() ChpeAutoNtQueryPortInformationProcess
459 stdcall NtQueryQuotaInformationFile(ptr ptr ptr long long ptr long ptr long) ChpeAutoNtQueryQuotaInformationFile
460 stdcall NtQuerySection(long long long long long) ChpeAutoNtQuerySection
461 stdcall NtQuerySecurityAttributesToken(ptr ptr long ptr long ptr) ChpeAutoNtQuerySecurityAttributesToken
462 stdcall NtQuerySecurityObject(long long long long long) ChpeAutoNtQuerySecurityObject
463 stdcall NtQuerySemaphore(long long ptr long ptr) ChpeAutoNtQuerySemaphore
464 stdcall NtQuerySymbolicLinkObject(long ptr ptr) ChpeAutoNtQuerySymbolicLinkObject
465 stdcall NtQuerySystemEnvironmentValue(ptr ptr long ptr) ChpeAutoNtQuerySystemEnvironmentValue
466 stdcall NtQuerySystemEnvironmentValueEx(ptr ptr ptr ptr ptr) ChpeAutoNtQuerySystemEnvironmentValueEx
468 stdcall -version=0x601+ NtQuerySystemInformationEx(long ptr long ptr long ptr) ChpeAutoNtQuerySystemInformationEx
469 stdcall NtQuerySystemTime(ptr) ChpeAutoNtQuerySystemTime
470 stdcall NtQueryTimer(ptr long ptr long ptr) ChpeAutoNtQueryTimer
471 stdcall NtQueryTimerResolution(long long long) ChpeAutoNtQueryTimerResolution
475 stdcall -version=0x602+ NtQueryWnfStateData(ptr ptr ptr ptr ptr ptr) ChpeAutoNtQueryWnfStateData
476 stdcall -version=0x602+ NtQueryWnfStateNameInformation(ptr long ptr ptr long) ChpeAutoNtQueryWnfStateNameInformation
477 stdcall NtQueueApcThread(long ptr long long long) ChpeAutoNtQueueApcThread
478 stdcall -version=0x601+ NtQueueApcThreadEx(long long ptr long long long) ChpeAutoNtQueueApcThreadEx
479 stdcall -version=0xA00+ NtQueueApcThreadEx2(long long long ptr long long long) ChpeAutoNtQueueApcThreadEx2
481 stdcall NtRaiseHardError(long long long ptr long ptr) ChpeAutoNtRaiseHardError
483 stdcall NtReadFileScatter(long long ptr ptr ptr ptr long ptr ptr) ChpeAutoNtReadFileScatter
484 stdcall -version=0x600+ NtReadOnlyEnlistment(ptr ptr) ChpeAutoNtReadOnlyEnlistment
485 stdcall NtReadRequestData(ptr ptr long ptr long ptr) ChpeAutoNtReadRequestData
487 stdcall -version=0x600+ NtRecoverEnlistment(ptr ptr) ChpeAutoNtRecoverEnlistment
488 stdcall -version=0x600+ NtRecoverResourceManager(ptr) ChpeAutoNtRecoverResourceManager
489 stdcall -version=0x600+ NtRecoverTransactionManager(ptr) ChpeAutoNtRecoverTransactionManager
490 stdcall -version=0x600+ NtRegisterProtocolAddressInformation(ptr ptr long ptr long) ChpeAutoNtRegisterProtocolAddressInformation
491 stdcall NtRegisterThreadTerminatePort(ptr) ChpeAutoNtRegisterThreadTerminatePort
492 stdcall -version=0x600+ NtReleaseCMFViewOwnership() ChpeStubNtReleaseCMFViewOwnership
493 stdcall NtReleaseKeyedEvent(ptr ptr long ptr) ChpeAutoNtReleaseKeyedEvent
494 stdcall NtReleaseMutant(long ptr) ChpeAutoNtReleaseMutant
495 stdcall NtReleaseSemaphore(long long ptr) ChpeAutoNtReleaseSemaphore
496 stdcall -version=0x600+ NtReleaseWorkerFactoryWorker(ptr) ChpeStubNtReleaseWorkerFactoryWorker
497 stdcall NtRemoveIoCompletion(ptr ptr ptr ptr ptr) ChpeAutoNtRemoveIoCompletion
498 stdcall -version=0x600+ NtRemoveIoCompletionEx(ptr ptr long ptr ptr long) ChpeAutoNtRemoveIoCompletionEx
499 stdcall NtRemoveProcessDebug(ptr ptr) ChpeAutoNtRemoveProcessDebug
500 stdcall NtRenameKey(ptr ptr) ChpeAutoNtRenameKey
501 stdcall -version=0x600+ NtRenameTransactionManager(ptr ptr) ChpeAutoNtRenameTransactionManager
502 stdcall NtReplaceKey(ptr long ptr) ChpeAutoNtReplaceKey
503 stdcall -version=0x600+ NtReplacePartitionUnit(wstr wstr long) ChpeStubNtReplacePartitionUnit
504 stdcall NtReplyPort(ptr ptr) ChpeAutoNtReplyPort
505 stdcall NtReplyWaitReceivePort(ptr ptr ptr ptr) ChpeAutoNtReplyWaitReceivePort
506 stdcall NtReplyWaitReceivePortEx(ptr ptr ptr ptr ptr) ChpeAutoNtReplyWaitReceivePortEx
507 stdcall NtReplyWaitReplyPort(ptr ptr) ChpeAutoNtReplyWaitReplyPort
508 stdcall NtRequestDeviceWakeup(ptr) ChpeAutoNtRequestDeviceWakeup
509 stdcall NtRequestPort(ptr ptr) ChpeAutoNtRequestPort
510 stdcall NtRequestWaitReplyPort(ptr ptr ptr) ChpeAutoNtRequestWaitReplyPort
511 stdcall NtRequestWakeupLatency(long) ChpeAutoNtRequestWakeupLatency
512 stdcall NtResetEvent(long ptr) ChpeAutoNtResetEvent
513 stdcall NtResetWriteWatch(long ptr long) ChpeAutoNtResetWriteWatch
514 stdcall NtRestoreKey(long long long) ChpeAutoNtRestoreKey
515 stdcall NtResumeProcess(ptr) ChpeAutoNtResumeProcess
517 stdcall -version=0x600+ NtRollbackComplete(ptr ptr) ChpeAutoNtRollbackComplete
518 stdcall -version=0x600+ NtRollbackEnlistment(ptr ptr) ChpeAutoNtRollbackEnlistment
519 stdcall -version=0x600+ NtRollbackTransaction(ptr long) ChpeAutoNtRollbackTransaction
520 stdcall -version=0x600+ NtRollforwardTransactionManager(ptr ptr) ChpeAutoNtRollforwardTransactionManager
521 stdcall NtSaveKey(long long) ChpeAutoNtSaveKey
522 stdcall NtSaveKeyEx(ptr ptr long) ChpeAutoNtSaveKeyEx
523 stdcall NtSaveMergedKeys(ptr ptr ptr) ChpeAutoNtSaveMergedKeys
524 stdcall NtSecureConnectPort(ptr ptr ptr ptr ptr ptr ptr ptr ptr) ChpeAutoNtSecureConnectPort
525 stdcall NtSerializeBoot() ChpeAutoNtSerializeBoot
526 stdcall NtSetBootEntryOrder(ptr ptr) ChpeAutoNtSetBootEntryOrder
527 stdcall NtSetBootOptions(ptr long) ChpeAutoNtSetBootOptions
528 stdcall NtSetCachedSigningLevel(long long ptr long ptr) ChpeAutoNtSetCachedSigningLevel
530 stdcall NtSetDebugFilterState(long long long) ChpeAutoNtSetDebugFilterState
531 stdcall NtSetDefaultHardErrorPort(ptr) ChpeAutoNtSetDefaultHardErrorPort
532 stdcall NtSetDefaultLocale(long long) ChpeAutoNtSetDefaultLocale
533 stdcall NtSetDefaultUILanguage(long) ChpeAutoNtSetDefaultUILanguage
534 stdcall NtSetDriverEntryOrder(ptr ptr) ChpeAutoNtSetDriverEntryOrder
535 stdcall NtSetEaFile(long ptr ptr long) ChpeAutoNtSetEaFile
536 stdcall NtSetEvent(long long) ChpeAutoNtSetEvent
537 stdcall NtSetEventBoostPriority(ptr) ChpeAutoNtSetEventBoostPriority
538 stdcall NtSetHighEventPair(ptr) ChpeAutoNtSetHighEventPair
539 stdcall NtSetHighWaitLowEventPair(ptr) ChpeAutoNtSetHighWaitLowEventPair
540 stdcall NtSetInformationDebugObject(ptr long ptr long ptr) ChpeAutoNtSetInformationDebugObject
541 stdcall -version=0x600+ NtSetInformationEnlistment(ptr long ptr long) ChpeAutoNtSetInformationEnlistment
542 stdcall NtSetInformationFile(ptr ptr ptr long long) ChpeAutoNtSetInformationFile
543 stdcall NtSetInformationJobObject(ptr long ptr long) ChpeAutoNtSetInformationJobObject
544 stdcall NtSetInformationKey(ptr long ptr long) ChpeAutoNtSetInformationKey
545 stdcall NtSetInformationObject(ptr long ptr long) ChpeAutoNtSetInformationObject
546 stdcall NtSetInformationProcess(ptr long ptr long) ChpeAutoNtSetInformationProcess
547 stdcall -version=0x600+ NtSetInformationResourceManager(ptr long ptr long) ChpeAutoNtSetInformationResourceManager
548 stdcall NtSetInformationThread(ptr long ptr long) ChpeAutoNtSetInformationThread
549 stdcall NtSetInformationVirtualMemory(ptr long ptr ptr ptr long) ChpeAutoNtSetInformationVirtualMemory
550 stdcall NtSetInformationToken(ptr long ptr long) ChpeAutoNtSetInformationToken
551 stdcall -version=0x600+ NtSetInformationTransaction(ptr long ptr long) ChpeAutoNtSetInformationTransaction
552 stdcall -version=0x600+ NtSetInformationTransactionManager(ptr long ptr long) ChpeAutoNtSetInformationTransactionManager
553 stdcall -version=0x600+ NtSetInformationWorkerFactory(ptr long ptr long) ChpeStubNtSetInformationWorkerFactory
554 stdcall NtSetIntervalProfile(long long) ChpeAutoNtSetIntervalProfile
555 stdcall NtSetIoCompletion(ptr long ptr long long) ChpeAutoNtSetIoCompletion
556 stdcall -version=0x600+ NtSetIoCompletionEx(ptr ptr long long long long) ChpeAutoNtSetIoCompletionEx
557 stdcall NtSetLdtEntries(long int64 long int64) ChpeAutoNtSetLdtEntries
558 stdcall NtSetLowEventPair(ptr) ChpeAutoNtSetLowEventPair
559 stdcall NtSetLowWaitHighEventPair(ptr) ChpeAutoNtSetLowWaitHighEventPair
560 stdcall NtSetQuotaInformationFile(ptr ptr ptr long) ChpeAutoNtSetQuotaInformationFile
561 stdcall NtSetSecurityObject(long long ptr) ChpeAutoNtSetSecurityObject
562 stdcall NtSetSystemEnvironmentValue(ptr ptr) ChpeAutoNtSetSystemEnvironmentValue
563 stdcall NtSetSystemEnvironmentValueEx(ptr ptr ptr ptr ptr) ChpeAutoNtSetSystemEnvironmentValueEx
564 stdcall NtSetSystemInformation(long ptr long) ChpeAutoNtSetSystemInformation
565 stdcall NtSetSystemPowerState(long long long) ChpeAutoNtSetSystemPowerState
566 stdcall NtSetSystemTime(ptr ptr) ChpeAutoNtSetSystemTime
567 stdcall NtSetThreadExecutionState(long ptr) ChpeAutoNtSetThreadExecutionState
569 stdcall NtSetTimerEx(long long ptr long) ChpeAutoNtSetTimerEx
570 stdcall NtSetTimerResolution(long long ptr) ChpeAutoNtSetTimerResolution
571 stdcall NtSetUuidSeed(ptr) ChpeAutoNtSetUuidSeed
573 stdcall NtSetVolumeInformationFile(long ptr ptr long long) ChpeAutoNtSetVolumeInformationFile
574 stdcall NtShutdownSystem(long) ChpeAutoNtShutdownSystem
575 stdcall -version=0x600+ NtShutdownWorkerFactory(ptr ptr) ChpeStubNtShutdownWorkerFactory
576 stdcall NtSignalAndWaitForSingleObject(long long long ptr) ChpeAutoNtSignalAndWaitForSingleObject
577 stdcall -version=0x600+ NtSinglePhaseReject(ptr ptr) ChpeAutoNtSinglePhaseReject
578 stdcall NtStartProfile(ptr) ChpeAutoNtStartProfile
579 stdcall NtStopProfile(ptr) ChpeAutoNtStopProfile
580 stdcall -version=0x602+ NtSubscribeWnfStateChange(ptr long long ptr) ChpeAutoNtSubscribeWnfStateChange
583 stdcall NtSystemDebugControl(long ptr long ptr long ptr) ChpeAutoNtSystemDebugControl
584 stdcall NtTerminateJobObject(ptr long) ChpeAutoNtTerminateJobObject
587 stdcall NtTestAlert() ChpeAutoNtTestAlert
588 stdcall -version=0x600+ NtThawRegistry() ChpeStubNtThawRegistry
589 stdcall -version=0x600+ NtThawTransactions() ChpeStubNtThawTransactions
590 stdcall -version=0x600+ NtTraceControl(long ptr long ptr long ptr) ChpeAutoNtTraceControl
591 stdcall NtTraceEvent(ptr long long ptr) ChpeAutoNtTraceEvent
592 stdcall NtTranslateFilePath(ptr long ptr long) ChpeAutoNtTranslateFilePath
593 stdcall NtUnloadDriver(ptr) ChpeAutoNtUnloadDriver
594 stdcall NtUnloadKey2(ptr long) ChpeAutoNtUnloadKey2
595 stdcall NtUnloadKey(long) ChpeAutoNtUnloadKey
596 stdcall NtUnloadKeyEx(ptr ptr) ChpeAutoNtUnloadKeyEx
597 stdcall NtUnlockFile(long ptr ptr ptr ptr) ChpeAutoNtUnlockFile
598 stdcall NtUnlockVirtualMemory(long ptr ptr long) ChpeAutoNtUnlockVirtualMemory
601 stdcall -version=0x602+ NtUnsubscribeWnfStateChange(ptr) ChpeAutoNtUnsubscribeWnfStateChange
602 stdcall -version=0x602+ NtUpdateWnfStateData(ptr ptr long ptr ptr long long) ChpeAutoNtUpdateWnfStateData
603 stdcall NtVdmControl(long ptr) ChpeAutoNtVdmControl
604 stdcall NtWaitForDebugEvent(ptr long ptr ptr) ChpeAutoNtWaitForDebugEvent
605 stdcall NtWaitForKeyedEvent(ptr ptr long ptr) ChpeAutoNtWaitForKeyedEvent
607 stdcall NtWaitForMultipleObjects32(long ptr long long ptr) ChpeAutoNtWaitForMultipleObjects32
608 stdcall NtWaitForMultipleObjects(long ptr long long ptr) ChpeAutoNtWaitForMultipleObjects
609 stdcall NtWaitForSingleObject(long long long) ChpeAutoNtWaitForSingleObject
610 stub -version=0x600+ NtWaitForWorkViaWorkerFactory
611 stdcall NtWaitHighEventPair(ptr) ChpeAutoNtWaitHighEventPair
612 stdcall NtWaitLowEventPair(ptr) ChpeAutoNtWaitLowEventPair
613 stdcall -version=0x600+ NtWorkerFactoryWorkerReady(long) ChpeStubNtWorkerFactoryWorkerReady
615 stdcall NtWriteFileGather(long long ptr ptr ptr ptr long ptr ptr) ChpeAutoNtWriteFileGather
616 stdcall NtWriteRequestData(ptr ptr long ptr long ptr) ChpeAutoNtWriteRequestData
618 stdcall NtYieldExecution() ChpeAutoNtYieldExecution
623 stdcall PfxFindPrefix(ptr ptr) ChpeAutoPfxFindPrefix
624 stdcall PfxInitialize(ptr) ChpeAutoPfxInitialize
625 stdcall PfxInsertPrefix(ptr ptr ptr) ChpeAutoPfxInsertPrefix
626 stdcall PfxRemovePrefix(ptr ptr) ChpeAutoPfxRemovePrefix
627 stdcall RtlAbortRXact(ptr) ChpeAutoRtlAbortRXact
628 stdcall RtlAbsoluteToSelfRelativeSD(ptr ptr ptr) ChpeAutoRtlAbsoluteToSelfRelativeSD
629 stdcall RtlAcquirePebLock() ChpeAutoRtlAcquirePebLock
631 stdcall RtlAcquireResourceExclusive(ptr long) ChpeAutoRtlAcquireResourceExclusive
632 stdcall RtlAcquireResourceShared(ptr long) ChpeAutoRtlAcquireResourceShared
635 stdcall RtlActivateActivationContext(long ptr ptr) ChpeAutoRtlActivateActivationContext
636 stdcall RtlActivateActivationContextEx(long ptr ptr ptr) ChpeAutoRtlActivateActivationContextEx
637 stdcall RtlActivateActivationContextUnsafeFast(ptr ptr) ChpeAutoRtlActivateActivationContextUnsafeFast
638 stdcall RtlAddAccessAllowedAce(ptr long long ptr) ChpeAutoRtlAddAccessAllowedAce
639 stdcall RtlAddAccessAllowedAceEx(ptr long long long ptr) ChpeAutoRtlAddAccessAllowedAceEx
640 stdcall RtlAddAccessAllowedObjectAce(ptr long long long ptr ptr ptr) ChpeAutoRtlAddAccessAllowedObjectAce
641 stdcall RtlAddAccessDeniedAce(ptr long long ptr) ChpeAutoRtlAddAccessDeniedAce
642 stdcall RtlAddAccessDeniedAceEx(ptr long long long ptr) ChpeAutoRtlAddAccessDeniedAceEx
643 stdcall RtlAddAccessDeniedObjectAce(ptr long long long ptr ptr ptr) ChpeAutoRtlAddAccessDeniedObjectAce
644 stdcall RtlAddAce(ptr long long ptr long) ChpeAutoRtlAddAce
645 stdcall RtlAddActionToRXact(ptr long ptr long ptr long) ChpeAutoRtlAddActionToRXact
646 stdcall RtlAddAtomToAtomTable(ptr wstr ptr) ChpeAutoRtlAddAtomToAtomTable
647 stdcall RtlAddAttributeActionToRXact(ptr long ptr ptr ptr long ptr long) ChpeAutoRtlAddAttributeActionToRXact
648 stdcall RtlAddAuditAccessAce(ptr long long ptr long long) ChpeAutoRtlAddAuditAccessAce
649 stdcall RtlAddAuditAccessAceEx(ptr long long long ptr long long) ChpeAutoRtlAddAuditAccessAceEx
650 stdcall RtlAddAuditAccessObjectAce(ptr long long long ptr ptr ptr long long) ChpeAutoRtlAddAuditAccessObjectAce
651 stdcall  RtlAddCompoundAce(ptr long long long ptr ptr) ChpeStubRtlAddCompoundAce
654 stdcall -version=0x600+ RtlAddMandatoryAce(ptr long long ptr long long) ChpeAutoRtlAddMandatoryAce
655 stdcall -version=0xA00+ RtlAddProcessTrustLabelAce(ptr long long ptr long long) ChpeAutoRtlAddProcessTrustLabelAce
656 stdcall RtlAddRefActivationContext(ptr) ChpeAutoRtlAddRefActivationContext
657 stdcall RtlAddRefMemoryStream(ptr) ChpeAutoRtlAddRefMemoryStream
658 stdcall -version=0x600+ RtlAddSIDToBoundaryDescriptor(ptr ptr) ChpeAutoRtlAddSIDToBoundaryDescriptor
659 stdcall -version=0x600+ RtlAddIntegrityLabelToBoundaryDescriptor(ptr ptr) ChpeAutoRtlAddIntegrityLabelToBoundaryDescriptor
662 stdcall RtlAddressInSectionTable(ptr ptr long) ChpeAutoRtlAddressInSectionTable
663 stdcall RtlAdjustPrivilege(long long long ptr) ChpeAutoRtlAdjustPrivilege
664 stdcall RtlAllocateActivationContextStack(ptr) ChpeAutoRtlAllocateActivationContextStack
665 stdcall RtlAllocateAndInitializeSid(ptr long long long long long long long long long ptr) ChpeAutoRtlAllocateAndInitializeSid
666 stdcall RtlAllocateHandle(ptr ptr) ChpeAutoRtlAllocateHandle
668 stdcall -version=0x600+ RtlAllocateMemoryBlockLookaside(ptr long ptr) ChpeStubRtlAllocateMemoryBlockLookaside
669 stdcall -version=0x600+ RtlAllocateMemoryZone(long long ptr) ChpeStubRtlAllocateMemoryZone
670 stdcall RtlAnsiCharToUnicodeChar(ptr) ChpeAutoRtlAnsiCharToUnicodeChar
671 stdcall RtlAnsiStringToUnicodeSize(ptr) ChpeAutoRtlAnsiStringToUnicodeSize
672 stdcall RtlAnsiStringToUnicodeString(ptr ptr long) ChpeAutoRtlAnsiStringToUnicodeString
673 stdcall RtlAppendAsciizToString(ptr str) ChpeAutoRtlAppendAsciizToString
674 stdcall  RtlAppendPathElement(ptr ptr ptr) ChpeStubRtlAppendPathElement
675 stdcall RtlAppendStringToString(ptr ptr) ChpeAutoRtlAppendStringToString
676 stdcall RtlAppendUnicodeStringToString(ptr ptr) ChpeAutoRtlAppendUnicodeStringToString
677 stdcall RtlAppendUnicodeToString(ptr wstr) ChpeAutoRtlAppendUnicodeToString
678 stdcall RtlApplicationVerifierStop(ptr str ptr str ptr str ptr str ptr str) ChpeAutoRtlApplicationVerifierStop
679 stdcall RtlApplyRXact(ptr) ChpeAutoRtlApplyRXact
680 stdcall RtlApplyRXactNoFlush(ptr) ChpeAutoRtlApplyRXactNoFlush
681 stdcall RtlAreAllAccessesGranted(long long) ChpeAutoRtlAreAllAccessesGranted
682 stdcall RtlAreAnyAccessesGranted(long long) ChpeAutoRtlAreAnyAccessesGranted
683 stdcall RtlAreBitsClear(ptr long long) ChpeAutoRtlAreBitsClear
684 stdcall RtlAreBitsSet(ptr long long) ChpeAutoRtlAreBitsSet
685 stdcall RtlAssert(ptr ptr long ptr) ChpeAutoRtlAssert
686 stdcall RtlBarrier(ptr long) ChpeAutoRtlBarrier
687 stdcall -version=0x600+ RtlBarrierForDelete(long long) ChpeStubRtlBarrierForDelete
688 stdcall RtlCancelTimer(ptr ptr) ChpeAutoRtlCancelTimer
691 stdcall RtlCharToInteger(ptr long ptr) ChpeAutoRtlCharToInteger
692 stdcall RtlCheckForOrphanedCriticalSections(ptr) ChpeAutoRtlCheckForOrphanedCriticalSections
693 stdcall -version=0x602+ RtlCheckPortableOperatingSystem(ptr) ChpeAutoRtlCheckPortableOperatingSystem
694 stdcall RtlCheckRegistryKey(long ptr) ChpeAutoRtlCheckRegistryKey
695 stdcall -version=0x600+ RtlCleanUpTEBLangLists() ChpeStubRtlCleanUpTEBLangLists
696 stdcall RtlClearAllBits(ptr) ChpeAutoRtlClearAllBits
697 stdcall RtlClearBits(ptr long long) ChpeAutoRtlClearBits
698 stdcall RtlCloneMemoryStream(ptr ptr) ChpeAutoRtlCloneMemoryStream
699 stdcall -version=0x600+ RtlCloneUserProcess(long long long long long) ChpeStubRtlCloneUserProcess
700 stdcall -version=0x600+ RtlCmDecodeMemIoResource(ptr ptr) ChpeAutoRtlCmDecodeMemIoResource
701 stdcall -version=0x600+ RtlCmEncodeMemIoResource(ptr long int64 int64) ChpeAutoRtlCmEncodeMemIoResource
702 stdcall -version=0x600+ RtlCommitDebugInfo(ptr long) ChpeStubRtlCommitDebugInfo
703 stdcall RtlCommitMemoryStream(ptr long) ChpeAutoRtlCommitMemoryStream
704 stdcall RtlCompactHeap(long long) ChpeAutoRtlCompactHeap
705 stdcall -version=0x600+ RtlCompareAltitudes(ptr ptr) ChpeAutoRtlCompareAltitudes
707 stdcall RtlCompareMemoryUlong(ptr long long) ChpeAutoRtlCompareMemoryUlong
708 stdcall RtlCompareString(ptr ptr long) ChpeAutoRtlCompareString
710 stdcall -version=0x600+ RtlCompareUnicodeStrings(wstr long wstr long long) ChpeAutoRtlCompareUnicodeStrings
711 stdcall -version=0x600+ RtlCompleteProcessCloning(long) ChpeStubRtlCompleteProcessCloning
712 stdcall RtlCompressBuffer(long ptr long ptr long long ptr ptr) ChpeAutoRtlCompressBuffer
713 stdcall RtlComputeCrc32(long ptr long) ChpeAutoRtlComputeCrc32
714 stdcall RtlComputeImportTableHash(ptr ptr long) ChpeAutoRtlComputeImportTableHash
715 stdcall RtlComputePrivatizedDllName_U(ptr ptr ptr) ChpeAutoRtlComputePrivatizedDllName_U
717 stdcall RtlConsoleMultiByteToUnicodeN(ptr long ptr ptr long ptr) ChpeAutoRtlConsoleMultiByteToUnicodeN
718 stdcall -version=0xA00+ RtlConvertDeviceFamilyInfoToString(ptr ptr ptr ptr) ChpeAutoRtlConvertDeviceFamilyInfoToString
719 stdcall RtlConvertExclusiveToShared(ptr) ChpeAutoRtlConvertExclusiveToShared
720 stdcall -version=0x600+ RtlConvertLCIDToString(long long long ptr long) ChpeAutoRtlConvertLCIDToString
721 stdcall RtlConvertSharedToExclusive(ptr) ChpeAutoRtlConvertSharedToExclusive
722 stdcall RtlConvertSidToUnicodeString(ptr ptr long) ChpeAutoRtlConvertSidToUnicodeString
723 stdcall RtlConvertToAutoInheritSecurityObject(ptr ptr ptr ptr long ptr) ChpeAutoRtlConvertToAutoInheritSecurityObject
724 stdcall RtlConvertUiListToApiList(ptr ptr long) ChpeAutoRtlConvertUiListToApiList
725 stdcall RtlCopyLuid(ptr ptr) ChpeAutoRtlCopyLuid
726 stdcall RtlCopyLuidAndAttributesArray(long ptr ptr) ChpeAutoRtlCopyLuidAndAttributesArray
727 stdcall RtlCopyMappedMemory(ptr ptr long) ChpeAutoRtlCopyMappedMemory
728 stdcall -version=0xA00+ RtlCopyContext(ptr long ptr) ChpeAutoRtlCopyContext
729 stdcall -version=0x600+ RtlCopyExtendedContext(ptr long ptr) ChpeAutoRtlCopyExtendedContext
730 cdecl -version=0x600+ RtlCopyMemory(ptr ptr long) ChpeAutoRtlCopyMemory
731 stdcall -version=0x600+ RtlCopyMemoryNonTemporal(ptr ptr long) ChpeAutoRtlCopyMemoryNonTemporal
732 stdcall RtlCopyMemoryStreamTo(ptr ptr int64 ptr ptr) ChpeAutoRtlCopyMemoryStreamTo
733 stdcall RtlCopyOutOfProcessMemoryStreamTo(ptr ptr int64 ptr ptr) ChpeAutoRtlCopyOutOfProcessMemoryStreamTo
734 stdcall RtlCopySecurityDescriptor(ptr ptr) ChpeAutoRtlCopySecurityDescriptor
735 stdcall RtlCopySid(long ptr ptr) ChpeAutoRtlCopySid
736 stdcall RtlCopySidAndAttributesArray(long ptr long ptr ptr ptr ptr) ChpeAutoRtlCopySidAndAttributesArray
737 stdcall RtlCopyString(ptr ptr) ChpeAutoRtlCopyString
739 stdcall RtlCreateAcl(ptr long long) ChpeAutoRtlCreateAcl
740 stdcall RtlCreateActivationContext(long ptr long ptr ptr ptr) ChpeAutoRtlCreateActivationContext
741 stdcall RtlCreateAndSetSD(ptr long ptr ptr ptr) ChpeAutoRtlCreateAndSetSD
742 stdcall RtlContractHashTable(ptr) ChpeAutoRtlContractHashTable
743 stdcall RtlCreateAtomTable(long ptr) ChpeAutoRtlCreateAtomTable
744 stdcall RtlCreateHashTable(ptr long long) ChpeAutoRtlCreateHashTable
745 stdcall RtlCreateBootStatusDataFile(wstr) ChpeAutoRtlCreateBootStatusDataFile
746 stdcall -version=0x600+ RtlCreateBoundaryDescriptor(ptr long) ChpeAutoRtlCreateBoundaryDescriptor
747 stdcall RtlCreateEnvironment(long ptr) ChpeAutoRtlCreateEnvironment
748 stdcall -version=0x600+ RtlCreateEnvironmentEx(ptr ptr long) ChpeStubRtlCreateEnvironmentEx
749 stdcall RtlCreateHeap(long ptr long long ptr ptr) ChpeAutoRtlCreateHeap
750 stdcall -version=0x600+ RtlCreateMemoryBlockLookaside(ptr long long long long) ChpeStubRtlCreateMemoryBlockLookaside
751 stdcall -version=0x600+ RtlCreateMemoryZone(ptr long long) ChpeStubRtlCreateMemoryZone
752 stdcall RtlCreateProcessParameters(ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr) ChpeAutoRtlCreateProcessParameters
753 stdcall -version=0x600+ RtlCreateProcessParametersEx(ptr wstr ptr wstr wstr ptr wstr wstr ptr ptr long) ChpeAutoRtlCreateProcessParametersEx
754 stdcall RtlCreateProcessReflection(ptr long ptr ptr ptr ptr) ChpeAutoRtlCreateProcessReflection
755 stdcall RtlCreateQueryDebugBuffer(long long) ChpeAutoRtlCreateQueryDebugBuffer
756 stdcall RtlCreateRegistryKey(long wstr) ChpeAutoRtlCreateRegistryKey
757 stdcall RtlCreateSecurityDescriptor(ptr long) ChpeAutoRtlCreateSecurityDescriptor
758 stdcall RtlCreateServiceSid(ptr ptr ptr) ChpeAutoRtlCreateServiceSid
759 stdcall -version=0xA00+ RtlDeriveCapabilitySidsFromName(ptr ptr ptr) ChpeAutoRtlDeriveCapabilitySidsFromName
760 stdcall -version=0x602+ RtlIsCapabilitySid(ptr) ChpeAutoRtlIsCapabilitySid
761 stdcall -version=0x602+ RtlGetAppContainerSidType(ptr ptr) ChpeAutoRtlGetAppContainerSidType
762 stdcall -version=0x602+ RtlGetAppContainerParent(ptr ptr) ChpeAutoRtlGetAppContainerParent
763 stdcall -version=0x602+ RtlIsParentOfChildAppContainer(ptr ptr) ChpeAutoRtlIsParentOfChildAppContainer
764 stdcall -version=0x602+ RtlCheckTokenMembershipEx(ptr ptr long ptr) ChpeAutoRtlCheckTokenMembershipEx
765 stdcall RtlCreateSystemVolumeInformationFolder(ptr) ChpeAutoRtlCreateSystemVolumeInformationFolder
766 stdcall RtlCreateTagHeap(ptr long wstr wstr) ChpeAutoRtlCreateTagHeap
767 stdcall RtlCreateTimer(ptr ptr ptr ptr long long long) ChpeAutoRtlCreateTimer
768 stdcall RtlCreateTimerQueue(ptr) ChpeAutoRtlCreateTimerQueue
769 stdcall RtlCreateUnicodeString(ptr wstr) ChpeAutoRtlCreateUnicodeString
770 stdcall RtlCreateUnicodeStringFromAsciiz(ptr str) ChpeAutoRtlCreateUnicodeStringFromAsciiz
771 stdcall RtlCreateUserProcess(ptr long ptr ptr ptr ptr long ptr ptr ptr) ChpeAutoRtlCreateUserProcess
772 stdcall RtlCreateUserSecurityObject(ptr long ptr ptr long ptr ptr) ChpeAutoRtlCreateUserSecurityObject
773 stdcall -version=0x600+ RtlCreateUserStack(long long long long long ptr) ChpeAutoRtlCreateUserStack
775 stdcall -version=0x600+ RtlCultureNameToLCID(ptr ptr) ChpeAutoRtlCultureNameToLCID
776 stdcall RtlCustomCPToUnicodeN(ptr wstr long ptr str long) ChpeAutoRtlCustomCPToUnicodeN
777 stdcall RtlCutoverTimeToSystemTime(ptr ptr ptr long) ChpeAutoRtlCutoverTimeToSystemTime
778 stdcall -version=0x600+ RtlDeCommitDebugInfo(long long long) ChpeStubRtlDeCommitDebugInfo
779 stdcall RtlDeNormalizeProcessParams(ptr) ChpeAutoRtlDeNormalizeProcessParams
780 stdcall RtlDeactivateActivationContext(long long) ChpeAutoRtlDeactivateActivationContext
781 stdcall RtlDeactivateActivationContextUnsafeFast(ptr) ChpeAutoRtlDeactivateActivationContextUnsafeFast
782 stdcall  RtlDebugPrintTimes() ChpeStubRtlDebugPrintTimes
785 stdcall RtlDecompressBuffer(long ptr long ptr long ptr) ChpeAutoRtlDecompressBuffer
786 stdcall RtlDecompressBufferEx(long ptr long ptr long ptr ptr) ChpeAutoRtlDecompressBufferEx
788 stdcall RtlDefaultNpAcl(ptr) ChpeAutoRtlDefaultNpAcl
789 stdcall RtlDelete(ptr) ChpeAutoRtlDelete
790 stdcall RtlDeleteAce(ptr long) ChpeAutoRtlDeleteAce
791 stdcall RtlDeleteAtomFromAtomTable(ptr long) ChpeAutoRtlDeleteAtomFromAtomTable
792 stdcall RtlDeleteHashTable(ptr) ChpeAutoRtlDeleteHashTable
793 stdcall RtlDeleteBarrier(ptr) ChpeAutoRtlDeleteBarrier
794 stdcall -version=0x600+ RtlDeleteBoundaryDescriptor(ptr) ChpeAutoRtlDeleteBoundaryDescriptor
796 stdcall RtlDeleteElementGenericTable(ptr ptr) ChpeAutoRtlDeleteElementGenericTable
797 stdcall RtlDeleteElementGenericTableAvl(ptr ptr) ChpeAutoRtlDeleteElementGenericTableAvl
800 stdcall RtlDeleteNoSplay(ptr ptr) ChpeAutoRtlDeleteNoSplay
801 stdcall RtlDeleteRegistryValue(long ptr ptr) ChpeAutoRtlDeleteRegistryValue
802 stdcall RtlDeleteResource(ptr) ChpeAutoRtlDeleteResource
803 stdcall RtlDeleteSecurityObject(ptr) ChpeAutoRtlDeleteSecurityObject
804 stdcall RtlDeleteTimer(ptr ptr ptr) ChpeAutoRtlDeleteTimer
805 stdcall RtlDeleteTimerQueue(ptr) ChpeAutoRtlDeleteTimerQueue
806 stdcall RtlDeleteTimerQueueEx(ptr ptr) ChpeAutoRtlDeleteTimerQueueEx
807 stdcall RtlDeregisterSecureMemoryCacheCallback(ptr) ChpeAutoRtlDeregisterSecureMemoryCacheCallback
808 stdcall RtlDeregisterWait(ptr) ChpeAutoRtlDeregisterWait
809 stdcall RtlDeregisterWaitEx(ptr ptr) ChpeAutoRtlDeregisterWaitEx
810 stdcall RtlDestroyAtomTable(ptr) ChpeAutoRtlDestroyAtomTable
811 stdcall RtlDestroyEnvironment(ptr) ChpeAutoRtlDestroyEnvironment
812 stdcall RtlDestroyHandleTable(ptr) ChpeAutoRtlDestroyHandleTable
813 stdcall RtlDestroyHeap(long) ChpeAutoRtlDestroyHeap
814 stdcall -version=0x600+ RtlDestroyMemoryBlockLookaside(long) ChpeStubRtlDestroyMemoryBlockLookaside
815 stdcall -version=0x600+ RtlDestroyMemoryZone(long) ChpeStubRtlDestroyMemoryZone
816 stdcall RtlDestroyProcessParameters(ptr) ChpeAutoRtlDestroyProcessParameters
817 stdcall RtlDestroyQueryDebugBuffer(ptr) ChpeAutoRtlDestroyQueryDebugBuffer
818 stdcall RtlDetermineDosPathNameType_U(wstr) ChpeAutoRtlDetermineDosPathNameType_U
819 stdcall RtlDllShutdownInProgress() ChpeAutoRtlDllShutdownInProgress
820 stdcall RtlDnsHostNameToComputerName(ptr ptr long) ChpeAutoRtlDnsHostNameToComputerName
821 stdcall RtlDoesFileExists_U(wstr) ChpeAutoRtlDoesFileExists_U
822 stdcall RtlDosApplyFileIsolationRedirection_Ustr(long ptr ptr ptr ptr ptr ptr ptr ptr) ChpeAutoRtlDosApplyFileIsolationRedirection_Ustr
823 stdcall RtlDosPathNameToNtPathName_U(wstr ptr ptr ptr) ChpeAutoRtlDosPathNameToNtPathName_U
824 stdcall RtlDosPathNameToNtPathName_U_WithStatus(wstr ptr ptr ptr) ChpeAutoRtlDosPathNameToNtPathName_U_WithStatus
825 stdcall RtlDosPathNameToRelativeNtPathName_U(ptr ptr ptr ptr) ChpeAutoRtlDosPathNameToRelativeNtPathName_U
826 stdcall RtlDosPathNameToRelativeNtPathName_U_WithStatus(wstr ptr ptr ptr) ChpeAutoRtlDosPathNameToRelativeNtPathName_U_WithStatus
827 stdcall RtlDosSearchPath_U(wstr wstr wstr long ptr ptr) ChpeAutoRtlDosSearchPath_U
828 stdcall RtlDosSearchPath_Ustr(long ptr ptr ptr ptr ptr ptr ptr ptr) ChpeAutoRtlDosSearchPath_Ustr
829 stdcall RtlDowncaseUnicodeChar(long) ChpeAutoRtlDowncaseUnicodeChar
830 stdcall RtlDowncaseUnicodeString(ptr ptr long) ChpeAutoRtlDowncaseUnicodeString
831 stdcall RtlDumpResource(ptr) ChpeAutoRtlDumpResource
832 stdcall RtlDuplicateUnicodeString(long ptr ptr) ChpeAutoRtlDuplicateUnicodeString
833 stdcall RtlEmptyAtomTable(ptr long) ChpeAutoRtlEmptyAtomTable
834 stdcall RtlEndEnumerationHashTable(ptr ptr) ChpeAutoRtlEndEnumerationHashTable
835 stdcall RtlEndWeakEnumerationHashTable(ptr ptr) ChpeAutoRtlEndWeakEnumerationHashTable
836 stdcall  RtlEnableEarlyCriticalSectionEventCreation() ChpeStubRtlEnableEarlyCriticalSectionEventCreation
840 stdcall RtlEnumProcessHeaps(ptr ptr) ChpeAutoRtlEnumProcessHeaps
841 stdcall RtlEnumerateEntryHashTable(ptr ptr) ChpeAutoRtlEnumerateEntryHashTable
842 stdcall RtlEnumerateGenericTable(ptr long) ChpeAutoRtlEnumerateGenericTable
843 stdcall RtlEnumerateGenericTableAvl(ptr long) ChpeAutoRtlEnumerateGenericTableAvl
844 stdcall RtlEnumerateGenericTableLikeADirectory(ptr ptr ptr long ptr ptr ptr) ChpeAutoRtlEnumerateGenericTableLikeADirectory
845 stdcall RtlEnumerateGenericTableWithoutSplaying(ptr ptr) ChpeAutoRtlEnumerateGenericTableWithoutSplaying
846 stdcall RtlEnumerateGenericTableWithoutSplayingAvl(ptr ptr) ChpeAutoRtlEnumerateGenericTableWithoutSplayingAvl
847 stdcall RtlEqualComputerName(ptr ptr) ChpeAutoRtlEqualComputerName
848 stdcall RtlEqualDomainName(ptr ptr) ChpeAutoRtlEqualDomainName
849 stdcall RtlEqualLuid(ptr ptr) ChpeAutoRtlEqualLuid
850 stdcall RtlExpandHashTable(ptr) ChpeAutoRtlExpandHashTable
851 stdcall RtlEqualPrefixSid(ptr ptr) ChpeAutoRtlEqualPrefixSid
852 stdcall RtlEqualSid(long long) ChpeAutoRtlEqualSid
853 stdcall RtlEqualString(ptr ptr long) ChpeAutoRtlEqualString
854 stdcall RtlEqualUnicodeString(ptr ptr long) ChpeAutoRtlEqualUnicodeString
855 stdcall RtlEraseUnicodeString(ptr) ChpeAutoRtlEraseUnicodeString
858 stdcall RtlWow64GetCurrentCpuArea(ptr ptr ptr) ChpeAutoRtlWow64GetCurrentCpuArea
860 stdcall ChpeMarkEcCodeRange(ptr long) ChpeAutoChpeMarkEcCodeRange
861 stdcall ChpeCanContinueToGuest() ChpeAutoChpeCanContinueToGuest
862 stdcall ChpeContinueToGuest(ptr) ChpeAutoChpeContinueToGuest
863 stdcall ChpeContinueToGuestEx(ptr long) ChpeAutoChpeContinueToGuestEx
864 stdcall ProcessPendingCrossProcessEmulatorWork() ChpeAutoProcessPendingCrossProcessEmulatorWork
865 stdcall ChpeIsProcessorFeaturePresent(long) ChpeAutoChpeIsProcessorFeaturePresent
866 stdcall RtlWow64PopAllCrossProcessWorkFromWorkList(ptr ptr) ChpeAutoRtlWow64PopAllCrossProcessWorkFromWorkList
867 stdcall RtlWow64PushCrossProcessWorkOntoFreeList(ptr ptr) ChpeAutoRtlWow64PushCrossProcessWorkOntoFreeList
870 stdcall -version=0x600+ RtlLocateLegacyContext(ptr ptr) ChpeAutoRtlLocateLegacyContext
873 stdcall -version=0x601+ RtlQueryUnbiasedInterruptTime(ptr) ChpeAutoRtlQueryUnbiasedInterruptTime
876 stdcall RtlExitUserProcess(long) ChpeAutoRtlExitUserProcess
878 stdcall -version=0x600+ RtlExpandEnvironmentStrings(long ptr long ptr long ptr) ChpeAutoRtlExpandEnvironmentStrings
879 stdcall RtlExpandEnvironmentStrings_U(ptr ptr ptr ptr) ChpeAutoRtlExpandEnvironmentStrings_U
880 stdcall -version=0x600+ RtlExtendMemoryBlockLookaside(long) ChpeStubRtlExtendMemoryBlockLookaside
881 stdcall -version=0x600+ RtlExtendMemoryZone(long long) ChpeStubRtlExtendMemoryZone
883 stdcall RtlFillMemoryUlong(ptr long long) ChpeAutoRtlFillMemoryUlong
884 stdcall RtlFinalReleaseOutOfProcessMemoryStream(ptr) ChpeAutoRtlFinalReleaseOutOfProcessMemoryStream
885 stdcall -version=0x600+ RtlFindAceByType(ptr long ptr) ChpeAutoRtlFindAceByType
886 stdcall RtlFindActivationContextSectionGuid(long ptr long ptr ptr) ChpeAutoRtlFindActivationContextSectionGuid
887 stdcall RtlFindActivationContextSectionString(long ptr long ptr ptr) ChpeAutoRtlFindActivationContextSectionString
888 stdcall RtlFindCharInUnicodeString(long ptr ptr ptr) ChpeAutoRtlFindCharInUnicodeString
889 stdcall RtlFindClearBits(ptr long long) ChpeAutoRtlFindClearBits
890 stdcall RtlFindClearBitsAndSet(ptr long long) ChpeAutoRtlFindClearBitsAndSet
891 stdcall RtlFindClearRuns(ptr ptr long long) ChpeAutoRtlFindClearRuns
892 stdcall -version=0x600+ RtlFindClosestEncodableLength(int64 ptr) ChpeAutoRtlFindClosestEncodableLength
894 stdcall RtlFindLastBackwardRunClear(ptr long ptr) ChpeAutoRtlFindLastBackwardRunClear
895 stdcall RtlFindLeastSignificantBit(double) ChpeAutoRtlFindLeastSignificantBit
896 stdcall RtlFindLongestRunClear(ptr long) ChpeAutoRtlFindLongestRunClear
897 stdcall RtlFindMessage(long long long long ptr) ChpeAutoRtlFindMessage
898 stdcall RtlFindMostSignificantBit(double) ChpeAutoRtlFindMostSignificantBit
899 stdcall RtlFindNextForwardRunClear(ptr long ptr) ChpeAutoRtlFindNextForwardRunClear
900 stdcall RtlFindSetBits(ptr long long) ChpeAutoRtlFindSetBits
901 stdcall RtlFindSetBitsAndClear(ptr long long) ChpeAutoRtlFindSetBitsAndClear
902 stdcall RtlFirstEntrySList(ptr) ChpeAutoRtlFirstEntrySList
903 stdcall RtlFirstFreeAce(ptr ptr) ChpeAutoRtlFirstFreeAce
908 stdcall RtlFlushSecureMemoryCache(ptr ptr) ChpeAutoRtlFlushSecureMemoryCache
910 stdcall RtlFormatMessage(ptr long long long long ptr ptr long ptr) ChpeAutoRtlFormatMessage
911 stdcall RtlFormatMessageEx(ptr long long long long ptr ptr long ptr ptr) ChpeAutoRtlFormatMessageEx
912 stdcall RtlFreeActivationContextStack(ptr) ChpeAutoRtlFreeActivationContextStack
913 stdcall RtlFreeAnsiString(long) ChpeAutoRtlFreeAnsiString
914 stdcall RtlFreeHandle(ptr ptr) ChpeAutoRtlFreeHandle
916 stdcall -version=0x600+ RtlFreeMemoryBlockLookaside(long long) ChpeStubRtlFreeMemoryBlockLookaside
917 stdcall RtlFreeOemString(ptr) ChpeAutoRtlFreeOemString
918 stdcall RtlFreeSid(long) ChpeAutoRtlFreeSid
919 stdcall RtlFreeThreadActivationContextStack() ChpeAutoRtlFreeThreadActivationContextStack
921 stdcall -version=0x600+ RtlFreeUserStack(ptr) ChpeAutoRtlFreeUserStack
922 stdcall RtlGUIDFromString(ptr ptr) ChpeAutoRtlGUIDFromString
924 stdcall RtlGetAce(ptr long ptr) ChpeAutoRtlGetAce
925 stdcall RtlGetActiveActivationContext(ptr) ChpeAutoRtlGetActiveActivationContext
926 stdcall RtlGetCallersAddress(ptr ptr) ChpeAutoRtlGetCallersAddress
927 stdcall RtlGetCompressionWorkSpaceSize(long ptr ptr) ChpeAutoRtlGetCompressionWorkSpaceSize
928 stdcall RtlGetControlSecurityDescriptor(ptr ptr ptr) ChpeAutoRtlGetControlSecurityDescriptor
929 stdcall RtlGetCriticalSectionRecursionCount(ptr) ChpeAutoRtlGetCriticalSectionRecursionCount
930 stdcall RtlGetCurrentDirectory_U(long ptr) ChpeAutoRtlGetCurrentDirectory_U
934 stdcall -version=0x600+ RtlGetCurrentTransaction() ChpeAutoRtlGetCurrentTransaction
935 stdcall RtlGetDaclSecurityDescriptor(ptr ptr ptr ptr) ChpeAutoRtlGetDaclSecurityDescriptor
936 stdcall -version=0xA00+ RtlGetDeviceFamilyInfoEnum(ptr ptr ptr) ChpeAutoRtlGetDeviceFamilyInfoEnum
938 stdcall RtlGetElementGenericTable(ptr long) ChpeAutoRtlGetElementGenericTable
939 stdcall RtlGetElementGenericTableAvl(ptr long) ChpeAutoRtlGetElementGenericTableAvl
940 stdcall -version=0x600+ RtlGetExtendedContextLength(long ptr) ChpeAutoRtlGetExtendedContextLength
941 stdcall -version=0x600+ RtlGetExePath(wstr ptr) ChpeAutoRtlGetExePath
942 stdcall -version=0x600+ RtlGetExtendedContextLength2(long ptr int64) ChpeAutoRtlGetExtendedContextLength2
943 stdcall -version=0x600+ -ret64 RtlGetExtendedFeaturesMask(ptr) ChpeAutoRtlGetExtendedFeaturesMask
944 stdcall -version=0x600+ RtlGetFileMUIPath(long long ptr ptr long long ptr) ChpeStubRtlGetFileMUIPath
945 stdcall RtlGetFrame() ChpeAutoRtlGetFrame
946 stdcall RtlGetFullPathName_U(wstr long ptr ptr) ChpeAutoRtlGetFullPathName_U
947 stdcall RtlGetFullPathName_UEx(wstr long ptr ptr ptr) ChpeAutoRtlGetFullPathName_UEx
948 stdcall RtlGetFullPathName_UstrEx(ptr ptr ptr ptr ptr ptr ptr ptr) ChpeAutoRtlGetFullPathName_UstrEx
950 stdcall RtlGetGroupSecurityDescriptor(ptr ptr ptr) ChpeAutoRtlGetGroupSecurityDescriptor
951 stdcall -version=0x600+ RtlGetIntegerAtom(wstr ptr) ChpeAutoRtlGetIntegerAtom
954 stdcall -version=0x600+ RtlGetLocaleFileMappingAddress(ptr ptr ptr) ChpeAutoRtlGetLocaleFileMappingAddress
956 stdcall RtlGetLengthWithoutTrailingPathSeperators(long ptr ptr) ChpeAutoRtlGetLengthWithoutTrailingPathSeperators
957 stdcall RtlGetLongestNtPathLength() ChpeAutoRtlGetLongestNtPathLength
959 stdcall RtlGetNtGlobalFlags() ChpeAutoRtlGetNtGlobalFlags
960 stdcall RtlGetNtProductType(ptr) ChpeAutoRtlGetNtProductType
961 stdcall RtlGetNtVersionNumbers(ptr ptr ptr) ChpeAutoRtlGetNtVersionNumbers
962 stdcall RtlGetOwnerSecurityDescriptor(ptr ptr ptr) ChpeAutoRtlGetOwnerSecurityDescriptor
963 stdcall -version=0x600+ RtlGetParentLocaleName(wstr long long long) ChpeStubRtlGetParentLocaleName
964 stdcall -version=0x600+ RtlGetProcessPreferredUILanguages(long ptr ptr ptr) ChpeAutoRtlGetProcessPreferredUILanguages
967 stdcall RtlGetSaclSecurityDescriptor(ptr ptr ptr ptr) ChpeAutoRtlGetSaclSecurityDescriptor
968 stdcall -version=0x600+ RtlGetSearchPath(ptr) ChpeAutoRtlGetSearchPath
969 stdcall RtlGetSecurityDescriptorRMControl(ptr ptr) ChpeAutoRtlGetSecurityDescriptorRMControl
970 stdcall RtlGetSetBootStatusData(ptr long long ptr long long) ChpeAutoRtlGetSetBootStatusData
971 stdcall -version=0x600+ RtlGetSystemPreferredUILanguages(long long ptr ptr ptr) ChpeAutoRtlGetSystemPreferredUILanguages
972 stdcall RtlGetThreadErrorMode() ChpeAutoRtlGetThreadErrorMode
973 stdcall -version=0x600+ RtlGetThreadLangIdByIndex(long long ptr ptr) ChpeStubRtlGetThreadLangIdByIndex
974 stdcall -version=0x600+ RtlGetThreadPreferredUILanguages(long ptr ptr ptr) ChpeAutoRtlGetThreadPreferredUILanguages
975 stdcall -version=0x600+ RtlGetUILanguageInfo(long ptr long ptr ptr) ChpeStubRtlGetUILanguageInfo
977 stdcall -version=0x600+ RtlGetUnloadEventTraceEx(ptr ptr ptr) ChpeAutoRtlGetUnloadEventTraceEx
978 stdcall RtlGetUserInfoHeap(ptr long ptr ptr ptr) ChpeAutoRtlGetUserInfoHeap
979 stdcall -version=0x600+ RtlGetUserPreferredUILanguages(long long ptr ptr ptr) ChpeAutoRtlGetUserPreferredUILanguages
981 stdcall RtlHashUnicodeString(ptr long long ptr) ChpeAutoRtlHashUnicodeString
982 stdcall -version=0x600+ RtlHeapTrkInitialize(ptr) ChpeStubRtlHeapTrkInitialize
983 stdcall RtlIdentifierAuthoritySid(ptr) ChpeAutoRtlIdentifierAuthoritySid
984 stdcall -version=0x600+ RtlIdnToAscii(long wstr long ptr ptr) ChpeAutoRtlIdnToAscii
985 stdcall -version=0x600+ RtlIdnToNameprepUnicode(long wstr long ptr ptr) ChpeAutoRtlIdnToNameprepUnicode
986 stdcall -version=0x600+ RtlIdnToUnicode(long wstr long ptr ptr) ChpeAutoRtlIdnToUnicode
987 stdcall RtlImageDirectoryEntryToData(ptr long long ptr) ChpeAutoRtlImageDirectoryEntryToData
988 stdcall RtlImageNtHeader(long) ChpeAutoRtlImageNtHeader
989 stdcall RtlImageNtHeaderEx(long ptr double ptr) ChpeAutoRtlImageNtHeaderEx
990 stdcall RtlImageRvaToSection(ptr long long) ChpeAutoRtlImageRvaToSection
991 stdcall RtlImageRvaToVa(ptr long long ptr) ChpeAutoRtlImageRvaToVa
992 stdcall RtlImpersonateSelf(long) ChpeAutoRtlImpersonateSelf
993 stdcall -version=0x600+ RtlImpersonateSelfEx(long long ptr) ChpeAutoRtlImpersonateSelfEx
994 stdcall RtlInitAnsiString(ptr str) ChpeAutoRtlInitAnsiString
995 stdcall RtlInitAnsiStringEx(ptr str) ChpeAutoRtlInitAnsiStringEx
996 stdcall -version=0xA00+ RtlInitUTF8String(ptr str) ChpeAutoRtlInitUTF8String
997 stdcall RtlInitBarrier(ptr long long) ChpeAutoRtlInitBarrier
998 stdcall RtlInitCodePageTable(ptr ptr) ChpeAutoRtlInitCodePageTable
999 stdcall RtlInitMemoryStream(ptr) ChpeAutoRtlInitMemoryStream
1000 stdcall RtlInitNlsTables(ptr ptr ptr ptr) ChpeAutoRtlInitNlsTables
1001 stdcall RtlInitOutOfProcessMemoryStream(ptr) ChpeAutoRtlInitOutOfProcessMemoryStream
1002 stdcall RtlInitString(ptr str) ChpeAutoRtlInitString
1003 stdcall RtlGetNextEntryHashTable(ptr ptr) ChpeAutoRtlGetNextEntryHashTable
1004 stdcall RtlInitEnumerationHashTable(ptr ptr) ChpeAutoRtlInitEnumerationHashTable
1006 stdcall RtlInitWeakEnumerationHashTable(ptr ptr) ChpeAutoRtlInitWeakEnumerationHashTable
1007 stdcall RtlInitUnicodeStringEx(ptr wstr) ChpeAutoRtlInitUnicodeStringEx
1008 stdcall  RtlInitializeAtomPackage(ptr) ChpeStubRtlInitializeAtomPackage
1009 stdcall RtlInitializeBitMap(ptr long long) ChpeAutoRtlInitializeBitMap
1011 stdcall RtlInitializeContext(ptr ptr ptr ptr ptr) ChpeAutoRtlInitializeContext
1013 stdcall RtlInitializeCriticalSectionAndSpinCount(ptr long) ChpeAutoRtlInitializeCriticalSectionAndSpinCount
1014 stdcall -version=0x600+ RtlInitializeCriticalSectionEx(ptr long long) ChpeAutoRtlInitializeCriticalSectionEx
1015 stdcall -version=0x600+ RtlInitializeExtendedContext(ptr long ptr) ChpeAutoRtlInitializeExtendedContext
1016 stdcall -version=0x600+ RtlInitializeExtendedContext2(ptr long ptr int64) ChpeAutoRtlInitializeExtendedContext2
1017 stdcall RtlInitializeGenericTable(ptr ptr ptr ptr ptr) ChpeAutoRtlInitializeGenericTable
1018 stdcall RtlInitializeGenericTableAvl(ptr ptr ptr ptr ptr) ChpeAutoRtlInitializeGenericTableAvl
1019 stdcall RtlInitializeHandleTable(long long ptr) ChpeAutoRtlInitializeHandleTable
1020 stdcall -version=0x600+ RtlInitializeNtUserPfn(ptr long ptr long ptr long) ChpeAutoRtlInitializeNtUserPfn
1021 stdcall RtlInitializeRXact(ptr long ptr) ChpeAutoRtlInitializeRXact
1022 stdcall RtlInitializeResource(ptr) ChpeAutoRtlInitializeResource
1025 stdcall RtlInitializeSid(ptr ptr long) ChpeAutoRtlInitializeSid
1026 stdcall RtlInsertElementGenericTable(ptr ptr long ptr) ChpeAutoRtlInsertElementGenericTable
1027 stdcall RtlInsertEntryHashTable(ptr ptr long ptr) ChpeAutoRtlInsertEntryHashTable
1028 stdcall RtlInsertElementGenericTableAvl(ptr ptr long ptr) ChpeAutoRtlInsertElementGenericTableAvl
1029 stdcall RtlInsertElementGenericTableFull(ptr ptr long ptr ptr long) ChpeAutoRtlInsertElementGenericTableFull
1030 stdcall RtlInsertElementGenericTableFullAvl(ptr ptr long ptr ptr long) ChpeAutoRtlInsertElementGenericTableFullAvl
1033 stdcall RtlInt64ToUnicodeString(double long ptr) ChpeAutoRtlInt64ToUnicodeString
1034 stdcall RtlIntegerToChar(long long long ptr) ChpeAutoRtlIntegerToChar
1035 stdcall RtlIntegerToUnicodeString(long long ptr) ChpeAutoRtlIntegerToUnicodeString
1041 stdcall -version=0x600+ RtlIoDecodeMemIoResource(ptr ptr ptr ptr) ChpeAutoRtlIoDecodeMemIoResource
1042 stdcall -version=0x600+ RtlIoEncodeMemIoResource(ptr long int64 int64 int64 int64) ChpeAutoRtlIoEncodeMemIoResource
1043 stdcall RtlIpv4AddressToStringA(ptr ptr) ChpeAutoRtlIpv4AddressToStringA
1044 stdcall RtlIpv4AddressToStringExA(ptr long ptr ptr) ChpeAutoRtlIpv4AddressToStringExA
1045 stdcall RtlIpv4AddressToStringExW(ptr long ptr ptr) ChpeAutoRtlIpv4AddressToStringExW
1046 stdcall RtlIpv4AddressToStringW(ptr ptr) ChpeAutoRtlIpv4AddressToStringW
1047 stdcall RtlIpv4StringToAddressA(str long ptr ptr) ChpeAutoRtlIpv4StringToAddressA
1048 stdcall RtlIpv4StringToAddressExA(str long ptr ptr) ChpeAutoRtlIpv4StringToAddressExA
1049 stdcall RtlIpv4StringToAddressExW(wstr long ptr ptr) ChpeAutoRtlIpv4StringToAddressExW
1050 stdcall RtlIpv4StringToAddressW(wstr long ptr ptr) ChpeAutoRtlIpv4StringToAddressW
1051 stdcall RtlIpv6AddressToStringA(ptr ptr) ChpeAutoRtlIpv6AddressToStringA
1052 stdcall RtlIpv6AddressToStringExA(ptr long long ptr ptr) ChpeAutoRtlIpv6AddressToStringExA
1053 stdcall RtlIpv6AddressToStringExW(ptr long long ptr ptr) ChpeAutoRtlIpv6AddressToStringExW
1054 stdcall RtlIpv6AddressToStringW(ptr ptr) ChpeAutoRtlIpv6AddressToStringW
1055 stdcall RtlIpv6StringToAddressA(str ptr ptr) ChpeAutoRtlIpv6StringToAddressA
1056 stdcall RtlIpv6StringToAddressExA(str ptr ptr ptr) ChpeAutoRtlIpv6StringToAddressExA
1057 stdcall RtlIpv6StringToAddressExW(wstr ptr ptr ptr) ChpeAutoRtlIpv6StringToAddressExW
1058 stdcall RtlIpv6StringToAddressW(wstr ptr ptr) ChpeAutoRtlIpv6StringToAddressW
1059 stdcall RtlIsActivationContextActive(ptr) ChpeAutoRtlIsActivationContextActive
1060 stdcall RtlIsCriticalSectionLocked(ptr) ChpeAutoRtlIsCriticalSectionLocked
1061 stdcall RtlIsCriticalSectionLockedByThread(ptr) ChpeAutoRtlIsCriticalSectionLockedByThread
1062 stdcall -version=0x600+ RtlIsCurrentProcess(ptr) ChpeAutoRtlIsCurrentProcess
1063 stdcall -version=0x600+ RtlIsCurrentThreadAttachExempt() ChpeStubRtlIsCurrentThreadAttachExempt
1064 stdcall RtlIsDosDeviceName_U(wstr) ChpeAutoRtlIsDosDeviceName_U
1065 stdcall RtlIsGenericTableEmpty(ptr) ChpeAutoRtlIsGenericTableEmpty
1066 stdcall RtlIsGenericTableEmptyAvl(ptr) ChpeAutoRtlIsGenericTableEmptyAvl
1067 stdcall -version=0x601+ RtlIsNameInExpression(ptr ptr long ptr) ChpeAutoRtlIsNameInExpression
1068 stdcall RtlIsMultiSessionSku() ChpeAutoRtlIsMultiSessionSku
1069 stdcall RtlIsMultiUsersInSessionSku() ChpeAutoRtlIsMultiUsersInSessionSku
1070 stdcall RtlIsNameLegalDOS8Dot3(ptr ptr ptr) ChpeAutoRtlIsNameLegalDOS8Dot3
1071 stdcall -version=0x600+ RtlIsNormalizedString(long ptr long ptr) ChpeAutoRtlIsNormalizedString
1073 stdcall RtlIsStateSeparationEnabled() ChpeAutoRtlIsStateSeparationEnabled
1074 stdcall RtlIsTextUnicode(ptr long ptr) ChpeAutoRtlIsTextUnicode
1075 stdcall RtlIsThreadWithinLoaderCallout() ChpeAutoRtlIsThreadWithinLoaderCallout
1076 stdcall RtlIsValidHandle(ptr ptr) ChpeAutoRtlIsValidHandle
1077 stdcall RtlIsValidIndexHandle(ptr long ptr) ChpeAutoRtlIsValidIndexHandle
1078 stdcall -version=0x600+ RtlIsValidLocaleName(wstr long) ChpeAutoRtlIsValidLocaleName
1079 stdcall -version=0x600+ RtlLCIDToCultureName(long ptr) ChpeAutoRtlLCIDToCultureName
1080 stdcall RtlLargeIntegerToChar(ptr long long ptr) ChpeAutoRtlLargeIntegerToChar
1081 stdcall -version=0x600+ RtlLcidToLocaleName(long ptr long long) ChpeAutoRtlLcidToLocaleName
1083 stdcall RtlLengthRequiredSid(long) ChpeAutoRtlLengthRequiredSid
1084 stdcall RtlLengthSecurityDescriptor(ptr) ChpeAutoRtlLengthSecurityDescriptor
1085 stdcall RtlLengthSid(ptr) ChpeAutoRtlLengthSid
1086 stdcall RtlLocalTimeToSystemTime(ptr ptr) ChpeAutoRtlLocalTimeToSystemTime
1087 stdcall -version=0x600+ RtlLocaleNameToLcid(wstr ptr long) ChpeAutoRtlLocaleNameToLcid
1088 stdcall RtlLockBootStatusData(ptr) ChpeAutoRtlLockBootStatusData
1089 stdcall -version=0x600+ RtlLockCurrentThread() ChpeStubRtlLockCurrentThread
1090 stdcall RtlLockHeap(long) ChpeAutoRtlLockHeap
1091 stdcall -version=0x600+ RtlLockMemoryBlockLookaside(long) ChpeStubRtlLockMemoryBlockLookaside
1092 stdcall RtlLockMemoryStreamRegion(ptr int64 int64 long) ChpeAutoRtlLockMemoryStreamRegion
1093 stdcall -version=0x600+ RtlLockMemoryZone(long) ChpeStubRtlLockMemoryZone
1094 stdcall -version=0x600+ RtlLockModuleSection(long) ChpeStubRtlLockModuleSection
1096 stdcall  RtlLogStackBackTrace() ChpeStubRtlLogStackBackTrace
1097 stdcall RtlLookupAtomInAtomTable(ptr wstr ptr) ChpeAutoRtlLookupAtomInAtomTable
1098 stdcall RtlLookupElementGenericTable(ptr ptr) ChpeAutoRtlLookupElementGenericTable
1099 stdcall RtlLookupEntryHashTable(ptr long ptr) ChpeAutoRtlLookupEntryHashTable
1100 stdcall RtlRemoveEntryHashTable(ptr ptr ptr) ChpeAutoRtlRemoveEntryHashTable
1101 stdcall RtlLookupElementGenericTableAvl(ptr ptr) ChpeAutoRtlLookupElementGenericTableAvl
1102 stdcall RtlLookupElementGenericTableFull(ptr ptr ptr long) ChpeAutoRtlLookupElementGenericTableFull
1103 stdcall RtlLookupElementGenericTableFullAvl(ptr ptr ptr long) ChpeAutoRtlLookupElementGenericTableFullAvl
1106 stdcall RtlMakeSelfRelativeSD(ptr ptr ptr) ChpeAutoRtlMakeSelfRelativeSD
1107 stdcall RtlMapGenericMask(long ptr) ChpeAutoRtlMapGenericMask
1108 stdcall RtlMapSecurityErrorToNtStatus(long) ChpeAutoRtlMapSecurityErrorToNtStatus
1110 stdcall RtlMultiAppendUnicodeStringBuffer(ptr long ptr) ChpeAutoRtlMultiAppendUnicodeStringBuffer
1111 stdcall RtlMultiByteToUnicodeN(ptr long ptr ptr long) ChpeAutoRtlMultiByteToUnicodeN
1112 stdcall RtlMultiByteToUnicodeSize(ptr str long) ChpeAutoRtlMultiByteToUnicodeSize
1113 stdcall RtlMultipleAllocateHeap(ptr long ptr long ptr) ChpeAutoRtlMultipleAllocateHeap
1114 stdcall RtlMultipleFreeHeap(ptr long long ptr) ChpeAutoRtlMultipleFreeHeap
1115 stdcall RtlNewInstanceSecurityObject(long long ptr ptr ptr ptr ptr long ptr ptr) ChpeAutoRtlNewInstanceSecurityObject
1116 stdcall RtlNewSecurityGrantedAccess(long ptr ptr ptr ptr ptr) ChpeAutoRtlNewSecurityGrantedAccess
1117 stdcall RtlNewSecurityObject(ptr ptr ptr long ptr ptr) ChpeAutoRtlNewSecurityObject
1118 stdcall RtlNewSecurityObjectEx(ptr ptr ptr ptr long long ptr ptr) ChpeAutoRtlNewSecurityObjectEx
1119 stdcall RtlNewSecurityObjectWithMultipleInheritance(ptr ptr ptr ptr long long long ptr ptr) ChpeAutoRtlNewSecurityObjectWithMultipleInheritance
1120 stdcall RtlNormalizeProcessParams(ptr) ChpeAutoRtlNormalizeProcessParams
1121 stdcall -version=0x600+ RtlNormalizeString(long ptr long ptr ptr) ChpeAutoRtlNormalizeString
1122 stdcall RtlNtPathNameToDosPathName(long ptr ptr ptr) ChpeAutoRtlNtPathNameToDosPathName
1124 stdcall RtlNtStatusToDosErrorNoTeb(long) ChpeAutoRtlNtStatusToDosErrorNoTeb
1125 stub -version=0x600+ RtlNtdllName
1126 stdcall RtlNumberGenericTableElements(ptr) ChpeAutoRtlNumberGenericTableElements
1127 stdcall RtlNumberGenericTableElementsAvl(ptr) ChpeAutoRtlNumberGenericTableElementsAvl
1128 stdcall RtlNumberOfClearBits(ptr) ChpeAutoRtlNumberOfClearBits
1129 stdcall RtlNumberOfSetBits(ptr) ChpeAutoRtlNumberOfSetBits
1130 stdcall -version=0x600+ RtlNumberOfSetBitsUlongPtr(long) ChpeAutoRtlNumberOfSetBitsUlongPtr
1131 stdcall RtlOemStringToUnicodeSize(ptr) ChpeAutoRtlOemStringToUnicodeSize
1132 stdcall RtlOemStringToUnicodeString(ptr ptr long) ChpeAutoRtlOemStringToUnicodeString
1133 stdcall RtlOemToUnicodeN(ptr long ptr ptr long) ChpeAutoRtlOemToUnicodeN
1134 stdcall RtlOpenCurrentUser(long ptr) ChpeAutoRtlOpenCurrentUser
1135 stdcall -version=0x600+ RtlOwnerAcesPresent(ptr) ChpeAutoRtlOwnerAcesPresent
1137 stdcall RtlPinAtomInAtomTable(ptr long) ChpeAutoRtlPinAtomInAtomTable
1138 stdcall RtlPopFrame(ptr) ChpeAutoRtlPopFrame
1139 stdcall RtlPrefixString(ptr ptr long) ChpeAutoRtlPrefixString
1140 stdcall RtlPrefixUnicodeString(ptr ptr long) ChpeAutoRtlPrefixUnicodeString
1141 stdcall -version=0x600+ RtlPrepareForProcessCloning() ChpeStubRtlPrepareForProcessCloning
1142 stdcall -version=0x600+ RtlProcessFlsData(ptr long) ChpeAutoRtlProcessFlsData
1143 stdcall RtlProtectHeap(ptr long) ChpeAutoRtlProtectHeap
1144 stdcall RtlPushFrame(ptr) ChpeAutoRtlPushFrame
1145 stdcall -version=0x600+ RtlQueryActivationContextApplicationSettings(long ptr wstr wstr ptr ptr ptr) ChpeAutoRtlQueryActivationContextApplicationSettings
1146 stdcall RtlQueryAtomInAtomTable(ptr long ptr ptr ptr ptr) ChpeAutoRtlQueryAtomInAtomTable
1147 stdcall -version=0x600+ RtlQueryCriticalSectionOwner(ptr) ChpeStubRtlQueryCriticalSectionOwner
1149 stdcall -version=0x600+ RtlQueryDynamicTimeZoneInformation(ptr) ChpeAutoRtlQueryDynamicTimeZoneInformation
1150 stdcall -version=0x600+ RtlQueryElevationFlags(ptr) ChpeAutoRtlQueryElevationFlags
1152 stdcall RtlQueryEnvironmentVariable_U(ptr ptr ptr) ChpeAutoRtlQueryEnvironmentVariable_U
1153 stdcall RtlQueryHeapInformation(long long ptr long ptr) ChpeAutoRtlQueryHeapInformation
1154 stdcall RtlQueryInformationAcl(ptr ptr long long) ChpeAutoRtlQueryInformationAcl
1155 stdcall RtlQueryInformationActivationContext(long long ptr long ptr long ptr) ChpeAutoRtlQueryInformationActivationContext
1156 stdcall RtlQueryInformationActiveActivationContext(long ptr long ptr) ChpeAutoRtlQueryInformationActiveActivationContext
1157 stdcall RtlQueryInterfaceMemoryStream(ptr ptr ptr) ChpeAutoRtlQueryInterfaceMemoryStream
1158 stdcall -version=0x600+ RtlQueryModuleInformation(ptr long ptr) ChpeStubRtlQueryModuleInformation
1159 stdcall  RtlQueryProcessBackTraceInformation(ptr) ChpeStubRtlQueryProcessBackTraceInformation
1160 stdcall RtlQueryProcessDebugInformation(long long ptr) ChpeAutoRtlQueryProcessDebugInformation
1161 stdcall RtlQueryProcessHeapInformation(ptr) ChpeAutoRtlQueryProcessHeapInformation
1162 stdcall  RtlQueryProcessLockInformation(ptr) ChpeStubRtlQueryProcessLockInformation
1163 stdcall RtlQueryProcessPlaceholderCompatibilityMode() ChpeAutoRtlQueryProcessPlaceholderCompatibilityMode
1164 stdcall RtlQueryRegistryValues(long ptr ptr ptr ptr) ChpeAutoRtlQueryRegistryValues
1165 stdcall RtlQueryRegistryValuesEx(long ptr ptr ptr ptr) ChpeAutoRtlQueryRegistryValuesEx
1166 stdcall RtlQuerySecurityObject(ptr long ptr long ptr) ChpeAutoRtlQuerySecurityObject
1167 stdcall RtlQueryTagHeap(ptr long long long ptr) ChpeAutoRtlQueryTagHeap
1168 stdcall RtlQueryThreadPlaceholderCompatibilityMode() ChpeAutoRtlQueryThreadPlaceholderCompatibilityMode
1169 stdcall RtlQueryTimeZoneInformation(ptr) ChpeAutoRtlQueryTimeZoneInformation
1170 stdcall RtlQueueApcWow64Thread(ptr ptr ptr ptr ptr) ChpeAutoRtlQueueApcWow64Thread
1175 stdcall RtlRandomEx(ptr) ChpeAutoRtlRandomEx
1176 stdcall -version=0x602+ RtlRbInsertNodeEx(ptr ptr long ptr) ChpeAutoRtlRbInsertNodeEx
1177 stdcall -version=0x602+ RtlRbRemoveNode(ptr ptr) ChpeAutoRtlRbRemoveNode
1179 stdcall RtlReadMemoryStream(ptr ptr long ptr) ChpeAutoRtlReadMemoryStream
1180 stdcall RtlReadOutOfProcessMemoryStream(ptr ptr long ptr) ChpeAutoRtlReadOutOfProcessMemoryStream
1181 stdcall RtlRealPredecessor(ptr) ChpeAutoRtlRealPredecessor
1182 stdcall RtlRealSuccessor(ptr) ChpeAutoRtlRealSuccessor
1183 stdcall RtlRegisterSecureMemoryCacheCallback(ptr) ChpeAutoRtlRegisterSecureMemoryCacheCallback
1184 stdcall RtlRegisterCfgTargetRange(ptr long) ChpeAutoRtlRegisterCfgTargetRange
1185 stdcall -version=0x600+ RtlRegisterThreadWithCsrss() ChpeStubRtlRegisterThreadWithCsrss
1187 stdcall RtlReleaseActivationContext(ptr) ChpeAutoRtlReleaseActivationContext
1188 stdcall RtlReleaseMemoryStream(ptr) ChpeAutoRtlReleaseMemoryStream
1189 stdcall -version=0x600+ RtlReleasePath(ptr) ChpeAutoRtlReleasePath
1190 stdcall RtlReleasePebLock() ChpeAutoRtlReleasePebLock
1192 stdcall RtlReleaseRelativeName(ptr) ChpeAutoRtlReleaseRelativeName
1193 stdcall RtlReleaseResource(ptr) ChpeAutoRtlReleaseResource
1196 stdcall RtlRemoteCall(ptr ptr ptr long ptr long long) ChpeAutoRtlRemoteCall
1197 stdcall -version=0x600+ RtlRemovePrivileges(ptr ptr long) ChpeAutoRtlRemovePrivileges
1200 stdcall -version=0x600+ RtlReportException(long long long) ChpeStubRtlReportException
1201 stdcall -version=0x601+ RtlReportSilentProcessExit(ptr long) ChpeAutoRtlReportSilentProcessExit
1202 stdcall -version=0x600+ RtlResetMemoryBlockLookaside(long) ChpeStubRtlResetMemoryBlockLookaside
1203 stdcall -version=0x600+ RtlResetMemoryZone(long) ChpeStubRtlResetMemoryZone
1204 stdcall -version=0x600+ RtlResetNtUserPfn() ChpeAutoRtlResetNtUserPfn
1205 stdcall RtlResetRtlTranslations(ptr) ChpeAutoRtlResetRtlTranslations
1208 stdcall -version=0x600+ RtlRetrieveNtUserPfn(ptr ptr ptr) ChpeAutoRtlRetrieveNtUserPfn
1209 stdcall RtlRevertMemoryStream(ptr) ChpeAutoRtlRevertMemoryStream
1210 stdcall RtlRunDecodeUnicodeString(long ptr) ChpeAutoRtlRunDecodeUnicodeString
1211 stdcall RtlRunEncodeUnicodeString(long ptr) ChpeAutoRtlRunEncodeUnicodeString
1212 stdcall -version=0x600+ RtlRunOnceBeginInitialize(ptr long ptr) ChpeAutoRtlRunOnceBeginInitialize
1213 stdcall -version=0x600+ RtlRunOnceComplete(ptr long ptr) ChpeAutoRtlRunOnceComplete
1216 stdcall RtlSecondsSince1970ToTime(long ptr) ChpeAutoRtlSecondsSince1970ToTime
1217 stdcall RtlSecondsSince1980ToTime(long ptr) ChpeAutoRtlSecondsSince1980ToTime
1218 stdcall RtlSeekMemoryStream(ptr int64 long ptr) ChpeAutoRtlSeekMemoryStream
1219 stdcall RtlSelfRelativeToAbsoluteSD2(ptr ptr) ChpeAutoRtlSelfRelativeToAbsoluteSD2
1220 stdcall RtlSelfRelativeToAbsoluteSD(ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr) ChpeAutoRtlSelfRelativeToAbsoluteSD
1222 stdcall RtlSetAllBits(ptr) ChpeAutoRtlSetAllBits
1223 stdcall RtlSetAttributesSecurityDescriptor(ptr long ptr) ChpeAutoRtlSetAttributesSecurityDescriptor
1224 stdcall RtlSetBits(ptr long long) ChpeAutoRtlSetBits
1225 stdcall RtlSetCfgTargetValidity(ptr long long ptr) ChpeAutoRtlSetCfgTargetValidity
1226 stdcall RtlSetControlSecurityDescriptor(ptr long long) ChpeAutoRtlSetControlSecurityDescriptor
1228 stdcall RtlSetCurrentDirectory_U(ptr) ChpeAutoRtlSetCurrentDirectory_U
1229 stdcall RtlSetCurrentEnvironment(wstr ptr) ChpeAutoRtlSetCurrentEnvironment
1230 stdcall -version=0x600+ RtlSetCurrentTransaction(ptr) ChpeAutoRtlSetCurrentTransaction
1231 stdcall RtlSetDaclSecurityDescriptor(ptr long ptr long) ChpeAutoRtlSetDaclSecurityDescriptor
1232 stdcall -version=0x600+ RtlSetDynamicTimeZoneInformation(ptr) ChpeAutoRtlSetDynamicTimeZoneInformation
1233 stdcall RtlSetEnvironmentStrings(wstr long) ChpeAutoRtlSetEnvironmentStrings
1234 stdcall -version=0x600+ RtlSetEnvironmentVar(ptr ptr long ptr long) ChpeStubRtlSetEnvironmentVar
1235 stdcall RtlSetEnvironmentVariable(ptr ptr ptr) ChpeAutoRtlSetEnvironmentVariable
1236 stdcall -version=0x600+ RtlSetExtendedFeaturesMask(ptr int64) ChpeAutoRtlSetExtendedFeaturesMask
1237 stdcall RtlSetGroupSecurityDescriptor(ptr ptr long) ChpeAutoRtlSetGroupSecurityDescriptor
1238 stdcall RtlSetHeapInformation(ptr long ptr ptr) ChpeAutoRtlSetHeapInformation
1239 stdcall RtlSetInformationAcl(ptr ptr long long) ChpeAutoRtlSetInformationAcl
1240 stdcall RtlSetIoCompletionCallback(long ptr long) ChpeAutoRtlSetIoCompletionCallback
1242 stdcall RtlSetLastWin32ErrorAndNtStatusFromNtStatus(long) ChpeAutoRtlSetLastWin32ErrorAndNtStatusFromNtStatus
1243 stdcall RtlSetMemoryStreamSize(ptr int64) ChpeAutoRtlSetMemoryStreamSize
1244 stdcall RtlSetOwnerSecurityDescriptor(ptr ptr long) ChpeAutoRtlSetOwnerSecurityDescriptor
1245 stdcall -version=0x602+ RtlSetPortableOperatingSystem(long) ChpeAutoRtlSetPortableOperatingSystem
1246 stdcall -version=0x600+ RtlSetProcessDebugInformation(ptr long ptr) ChpeStubRtlSetProcessDebugInformation
1247 stdcall -version=0x600+ RtlSetProcessPreferredUILanguages(long ptr ptr) ChpeAutoRtlSetProcessPreferredUILanguages
1248 cdecl RtlSetProcessIsCritical(long ptr long) ChpeAutoRtlSetProcessIsCritical
1249 stdcall RtlSetProcessPlaceholderCompatibilityMode(long) ChpeAutoRtlSetProcessPlaceholderCompatibilityMode
1250 stdcall RtlSetSaclSecurityDescriptor(ptr long ptr long) ChpeAutoRtlSetSaclSecurityDescriptor
1251 stdcall RtlSetSecurityDescriptorRMControl(ptr ptr) ChpeAutoRtlSetSecurityDescriptorRMControl
1252 stdcall RtlSetSecurityObject(long ptr ptr ptr ptr) ChpeAutoRtlSetSecurityObject
1253 stdcall RtlSetSecurityObjectEx(long ptr ptr long ptr ptr) ChpeAutoRtlSetSecurityObjectEx
1254 stdcall RtlSetThreadErrorMode(long ptr) ChpeAutoRtlSetThreadErrorMode
1255 cdecl RtlSetThreadIsCritical(long ptr long) ChpeAutoRtlSetThreadIsCritical
1256 stdcall RtlSetThreadPlaceholderCompatibilityMode(long) ChpeAutoRtlSetThreadPlaceholderCompatibilityMode
1257 stdcall RtlSetThreadPoolStartFunc(ptr ptr) ChpeAutoRtlSetThreadPoolStartFunc
1258 stdcall -version=0x600+ RtlSetThreadPreferredUILanguages(long ptr ptr) ChpeAutoRtlSetThreadPreferredUILanguages
1259 stdcall RtlSetTimeZoneInformation(ptr) ChpeAutoRtlSetTimeZoneInformation
1260 stdcall RtlSetTimer(ptr ptr ptr ptr long long long) ChpeAutoRtlSetTimer
1261 stdcall RtlSetUnhandledExceptionFilter(ptr) ChpeAutoRtlSetUnhandledExceptionFilter
1262 stdcall RtlSetUserFlagsHeap(ptr long ptr long long) ChpeAutoRtlSetUserFlagsHeap
1263 stdcall RtlSetUserValueHeap(ptr long ptr ptr) ChpeAutoRtlSetUserValueHeap
1264 stdcall -version=0x600+ RtlSidDominates(long long ptr) ChpeStubRtlSidDominates
1265 stdcall -version=0x600+ RtlSidEqualLevel(long long ptr) ChpeStubRtlSidEqualLevel
1266 stdcall -version=0x600+ RtlSidHashInitialize(ptr long ptr) ChpeAutoRtlSidHashInitialize
1267 stdcall -version=0x600+ RtlSidHashLookup(ptr ptr) ChpeAutoRtlSidHashLookup
1268 stdcall -version=0x600+ RtlSidIsHigherLevel(long long ptr) ChpeStubRtlSidIsHigherLevel
1270 stdcall -version=0x600+ RtlSleepConditionVariableCS(ptr ptr ptr) ChpeAutoRtlSleepConditionVariableCS
1271 stdcall -version=0x600+ RtlSleepConditionVariableSRW(ptr ptr ptr long) ChpeAutoRtlSleepConditionVariableSRW
1272 stdcall RtlSplay(ptr) ChpeAutoRtlSplay
1273 stdcall RtlStartRXact(ptr) ChpeAutoRtlStartRXact
1274 stdcall RtlStatMemoryStream(ptr ptr long) ChpeAutoRtlStatMemoryStream
1275 stdcall RtlStringFromGUID(ptr ptr) ChpeAutoRtlStringFromGUID
1276 stdcall RtlStringFromGUIDEx(ptr ptr long) ChpeAutoRtlStringFromGUIDEx
1277 stdcall RtlSubAuthorityCountSid(ptr) ChpeAutoRtlSubAuthorityCountSid
1278 stdcall RtlSubAuthoritySid(ptr long) ChpeAutoRtlSubAuthoritySid
1279 stdcall RtlSubtreePredecessor(ptr) ChpeAutoRtlSubtreePredecessor
1280 stdcall RtlSubtreeSuccessor(ptr) ChpeAutoRtlSubtreeSuccessor
1281 stdcall RtlSystemTimeToLocalTime(ptr ptr) ChpeAutoRtlSystemTimeToLocalTime
1282 stdcall -version=0x600+ RtlTestBit(ptr long) ChpeAutoRtlTestBit
1283 stdcall RtlTimeFieldsToTime(ptr ptr) ChpeAutoRtlTimeFieldsToTime
1284 stdcall RtlTimeToElapsedTimeFields(long long) ChpeAutoRtlTimeToElapsedTimeFields
1285 stdcall RtlTimeToSecondsSince1970(ptr ptr) ChpeAutoRtlTimeToSecondsSince1970
1286 stdcall RtlTimeToSecondsSince1980(ptr ptr) ChpeAutoRtlTimeToSecondsSince1980
1287 stdcall RtlTimeToTimeFields(long long) ChpeAutoRtlTimeToTimeFields
1288 stdcall RtlTraceDatabaseAdd(ptr long ptr ptr) ChpeAutoRtlTraceDatabaseAdd
1289 stdcall RtlTraceDatabaseCreate(long ptr long long ptr) ChpeAutoRtlTraceDatabaseCreate
1290 stdcall RtlTraceDatabaseDestroy(ptr) ChpeAutoRtlTraceDatabaseDestroy
1291 stdcall RtlTraceDatabaseEnumerate(ptr ptr ptr) ChpeAutoRtlTraceDatabaseEnumerate
1292 stdcall RtlTraceDatabaseFind(ptr long ptr ptr) ChpeAutoRtlTraceDatabaseFind
1293 stdcall RtlTraceDatabaseLock(ptr) ChpeAutoRtlTraceDatabaseLock
1294 stdcall RtlTraceDatabaseUnlock(ptr) ChpeAutoRtlTraceDatabaseUnlock
1295 stdcall RtlTraceDatabaseValidate(ptr) ChpeAutoRtlTraceDatabaseValidate
1296 stdcall RtlTryAcquirePebLock() ChpeAutoRtlTryAcquirePebLock
1300 stdcall RtlUnhandledExceptionFilter2(ptr long) ChpeAutoRtlUnhandledExceptionFilter2
1301 stdcall RtlUnhandledExceptionFilter(ptr) ChpeAutoRtlUnhandledExceptionFilter
1302 stdcall RtlUnicodeStringToAnsiSize(ptr) ChpeAutoRtlUnicodeStringToAnsiSize
1303 stdcall -version=0x601+ RtlUnicodeToUTF8N(ptr long ptr wstr long) ChpeAutoRtlUnicodeToUTF8N
1304 stdcall -version=0xA00+ RtlUTF8StringToUnicodeString(ptr ptr long) ChpeAutoRtlUTF8StringToUnicodeString
1306 stdcall RtlUnicodeStringToAnsiString(ptr ptr long) ChpeAutoRtlUnicodeStringToAnsiString
1307 stdcall RtlUnicodeStringToCountedOemString(ptr ptr long) ChpeAutoRtlUnicodeStringToCountedOemString
1308 stdcall RtlUnicodeStringToInteger(ptr long ptr) ChpeAutoRtlUnicodeStringToInteger
1309 stdcall RtlUnicodeStringToOemSize(ptr) ChpeAutoRtlUnicodeStringToOemSize
1310 stdcall RtlUnicodeStringToOemString(ptr ptr long) ChpeAutoRtlUnicodeStringToOemString
1311 stdcall RtlUnicodeToCustomCPN(ptr ptr long ptr wstr long) ChpeAutoRtlUnicodeToCustomCPN
1312 stdcall RtlUnicodeToMultiByteN(ptr long ptr ptr long) ChpeAutoRtlUnicodeToMultiByteN
1313 stdcall RtlUnicodeToMultiByteSize(ptr ptr long) ChpeAutoRtlUnicodeToMultiByteSize
1314 stdcall RtlUnicodeToOemN(ptr long ptr ptr long) ChpeAutoRtlUnicodeToOemN
1315 stdcall RtlUniform(ptr) ChpeAutoRtlUniform
1316 stdcall RtlUnlockBootStatusData(ptr) ChpeAutoRtlUnlockBootStatusData
1317 stdcall -version=0x600+ RtlUnlockCurrentThread() ChpeStubRtlUnlockCurrentThread
1318 stdcall RtlUnlockHeap(long) ChpeAutoRtlUnlockHeap
1319 stdcall -version=0x600+ RtlUnlockMemoryBlockLookaside(long) ChpeStubRtlUnlockMemoryBlockLookaside
1320 stdcall RtlUnlockMemoryStreamRegion(ptr int64 int64 long) ChpeAutoRtlUnlockMemoryStreamRegion
1321 stdcall -version=0x600+ RtlUnlockMemoryZone(long) ChpeStubRtlUnlockMemoryZone
1322 stdcall -version=0x600+ RtlUnlockModuleSection(long) ChpeStubRtlUnlockModuleSection
1325 stdcall RtlUnregisterCfgTargetRange(ptr) ChpeAutoRtlUnregisterCfgTargetRange
1326 stdcall RtlUpcaseUnicodeChar(long) ChpeAutoRtlUpcaseUnicodeChar
1327 stdcall RtlUpcaseUnicodeString(ptr ptr long) ChpeAutoRtlUpcaseUnicodeString
1328 stdcall RtlUpcaseUnicodeStringToAnsiString(ptr ptr long) ChpeAutoRtlUpcaseUnicodeStringToAnsiString
1329 stdcall RtlUpcaseUnicodeStringToCountedOemString(ptr ptr long) ChpeAutoRtlUpcaseUnicodeStringToCountedOemString
1330 stdcall RtlUpcaseUnicodeStringToOemString(ptr ptr long) ChpeAutoRtlUpcaseUnicodeStringToOemString
1331 stdcall RtlUpcaseUnicodeToCustomCPN(ptr ptr long ptr wstr long) ChpeAutoRtlUpcaseUnicodeToCustomCPN
1332 stdcall RtlUpcaseUnicodeToMultiByteN(ptr long ptr ptr long) ChpeAutoRtlUpcaseUnicodeToMultiByteN
1333 stdcall RtlUpcaseUnicodeToOemN(ptr long ptr ptr long) ChpeAutoRtlUpcaseUnicodeToOemN
1334 stdcall -version=0x600+ RtlUpdateClonedCriticalSection(long) ChpeStubRtlUpdateClonedCriticalSection
1335 stdcall -version=0x600+ RtlUpdateClonedSRWLock(ptr long) ChpeStubRtlUpdateClonedSRWLock
1336 stdcall RtlUpdateTimer(ptr ptr long long) ChpeAutoRtlUpdateTimer
1337 stdcall RtlUpperChar(long) ChpeAutoRtlUpperChar
1338 stdcall RtlUpperString(ptr ptr) ChpeAutoRtlUpperString
1340 stdcall RtlValidAcl(ptr) ChpeAutoRtlValidAcl
1341 stdcall RtlValidRelativeSecurityDescriptor(ptr long long) ChpeAutoRtlValidRelativeSecurityDescriptor
1342 stdcall RtlValidSecurityDescriptor(ptr) ChpeAutoRtlValidSecurityDescriptor
1343 stdcall RtlValidSid(ptr) ChpeAutoRtlValidSid
1344 stdcall RtlValidateHeap(long long ptr) ChpeAutoRtlValidateHeap
1345 stdcall RtlValidateProcessHeaps() ChpeAutoRtlValidateProcessHeaps
1346 stdcall RtlValidateUnicodeString(long ptr) ChpeAutoRtlValidateUnicodeString
1347 stdcall RtlVerifyVersionInfo(ptr long double) ChpeAutoRtlVerifyVersionInfo
1355 stdcall RtlWalkFrameChain(ptr long long) ChpeAutoRtlWalkFrameChain
1356 stdcall RtlWeaklyEnumerateEntryHashTable(ptr ptr) ChpeAutoRtlWeaklyEnumerateEntryHashTable
1357 stdcall RtlWalkHeap(long ptr) ChpeAutoRtlWalkHeap
1358 stdcall -version=0x600+ RtlWerpReportException(long long ptr long long ptr) ChpeStubRtlWerpReportException
1359 stdcall -version=0x600+ RtlWow64CallFunction64() ChpeStubRtlWow64CallFunction64
1360 stdcall RtlWow64EnableFsRedirection(long) ChpeAutoRtlWow64EnableFsRedirection
1361 stdcall RtlWow64EnableFsRedirectionEx(long ptr) ChpeAutoRtlWow64EnableFsRedirectionEx
1362 stdcall -version=0x600+ RtlOpenCrossProcessEmulatorWorkConnection(ptr ptr ptr) ChpeAutoRtlOpenCrossProcessEmulatorWorkConnection
1363 stdcall -version=0x600+ RtlWow64GetCpuAreaInfo(ptr long ptr) ChpeAutoRtlWow64GetCpuAreaInfo
1364 stdcall -version=0x600+ RtlWow64GetCurrentMachine() ChpeAutoRtlWow64GetCurrentMachine
1365 stdcall -version=0x600+ RtlWow64GetProcessMachines(ptr ptr ptr) ChpeAutoRtlWow64GetProcessMachines
1366 stdcall -version=0x600+ RtlWow64GetSharedInfoProcess(ptr ptr ptr) ChpeAutoRtlWow64GetSharedInfoProcess
1367 stdcall -version=0x600+ RtlWow64GetThreadContext(ptr ptr) ChpeAutoRtlWow64GetThreadContext
1369 stdcall -version=0x600+ RtlWow64IsWowGuestMachineSupported(long ptr) ChpeAutoRtlWow64IsWowGuestMachineSupported
1370 stdcall -version=0x600+ RtlWow64LogMessageInEventLogger(long long long) ChpeStubRtlWow64LogMessageInEventLogger
1371 stdcall -version=0x600+ RtlWow64PopCrossProcessWorkFromFreeList(ptr) ChpeAutoRtlWow64PopCrossProcessWorkFromFreeList
1372 stdcall -version=0x600+ RtlWow64PushCrossProcessWorkOntoWorkList(ptr ptr ptr) ChpeAutoRtlWow64PushCrossProcessWorkOntoWorkList
1373 stdcall -version=0x600+ RtlWow64RequestCrossProcessHeavyFlush(ptr) ChpeAutoRtlWow64RequestCrossProcessHeavyFlush
1374 stdcall -version=0x600+ RtlWow64SetThreadContext(ptr ptr) ChpeAutoRtlWow64SetThreadContext
1375 stdcall -version=0x600+ RtlWow64SuspendThread(ptr ptr) ChpeAutoRtlWow64SuspendThread
1376 stdcall RtlWriteMemoryStream(ptr ptr long ptr) ChpeAutoRtlWriteMemoryStream
1377 stdcall RtlWriteRegistryValue(long ptr ptr long ptr long) ChpeAutoRtlWriteRegistryValue
1378 stdcall RtlZeroHeap(ptr long) ChpeAutoRtlZeroHeap
1380 stdcall RtlZombifyActivationContext(ptr) ChpeAutoRtlZombifyActivationContext
1382 stdcall -version=0x600+ RtlpCheckDynamicTimeZoneInformation(ptr long) ChpeStubRtlpCheckDynamicTimeZoneInformation
1383 stdcall -version=0x600+ RtlpCleanupRegistryKeys() ChpeStubRtlpCleanupRegistryKeys
1384 stdcall -version=0x600+ RtlpConvertCultureNamesToLCIDs(wstr ptr) ChpeStubRtlpConvertCultureNamesToLCIDs
1385 stdcall -version=0x600+ RtlpConvertLCIDsToCultureNames(wstr ptr) ChpeStubRtlpConvertLCIDsToCultureNames
1386 stdcall -version=0x600+ RtlpCreateProcessRegistryInfo(ptr) ChpeStubRtlpCreateProcessRegistryInfo
1387 stdcall RtlpEnsureBufferSize(long ptr long) ChpeAutoRtlpEnsureBufferSize
1388 stdcall -version=0x600+ RtlpGetLCIDFromLangInfoNode(long long ptr) ChpeStubRtlpGetLCIDFromLangInfoNode
1389 stdcall -version=0x600+ RtlpGetNameFromLangInfoNode(long long long) ChpeStubRtlpGetNameFromLangInfoNode
1390 stdcall -version=0x600+ RtlpGetSystemDefaultUILanguage(ptr long) ChpeStubRtlpGetSystemDefaultUILanguage
1391 stdcall -version=0x600+ RtlpGetUserOrMachineUILanguage4NLS(long long ptr) ChpeStubRtlpGetUserOrMachineUILanguage4NLS
1392 stdcall -version=0x600+ RtlpInitializeLangRegistryInfo(ptr) ChpeStubRtlpInitializeLangRegistryInfo
1393 stdcall -version=0x600+ RtlpIsQualifiedLanguage(long ptr long) ChpeStubRtlpIsQualifiedLanguage
1394 stdcall -version=0x600+ RtlpLoadMachineUIByPolicy(ptr long ptr) ChpeStubRtlpLoadMachineUIByPolicy
1395 stdcall -version=0x600+ RtlpLoadUserUIByPolicy(ptr long ptr) ChpeStubRtlpLoadUserUIByPolicy
1396 stdcall -version=0x600+ RtlpMuiFreeLangRegistryInfo(long) ChpeStubRtlpMuiFreeLangRegistryInfo
1397 stdcall -version=0x600+ RtlpMuiRegCreateRegistryInfo() ChpeStubRtlpMuiRegCreateRegistryInfo
1398 stdcall -version=0x600+ RtlpMuiRegFreeRegistryInfo(long long) ChpeStubRtlpMuiRegFreeRegistryInfo
1399 stdcall -version=0x600+ RtlpMuiRegLoadRegistryInfo(long long) ChpeStubRtlpMuiRegLoadRegistryInfo
1400 stdcall RtlpNotOwnerCriticalSection(ptr) ChpeAutoRtlpNotOwnerCriticalSection
1401 stdcall RtlpNtCreateKey(ptr long ptr long ptr ptr) ChpeAutoRtlpNtCreateKey
1402 stdcall RtlpNtEnumerateSubKey(ptr ptr long long) ChpeAutoRtlpNtEnumerateSubKey
1403 stdcall RtlpNtMakeTemporaryKey(ptr) ChpeAutoRtlpNtMakeTemporaryKey
1404 stdcall RtlpNtOpenKey(ptr long ptr long) ChpeAutoRtlpNtOpenKey
1405 stdcall RtlpNtQueryValueKey(ptr ptr ptr ptr long) ChpeAutoRtlpNtQueryValueKey
1406 stdcall RtlpNtSetValueKey(ptr long ptr long) ChpeAutoRtlpNtSetValueKey
1407 stdcall -version=0x600+ RtlpQueryDefaultUILanguage(ptr long) ChpeStubRtlpQueryDefaultUILanguage
1408 stdcall -version=0x600+ RtlpQueryProcessDebugInformationFromWow64(long ptr) ChpeStubRtlpQueryProcessDebugInformationFromWow64
1409 stdcall -version=0x600+ RtlpRefreshCachedUILanguage(wstr long) ChpeStubRtlpRefreshCachedUILanguage
1410 stdcall -version=0x600+ RtlpSetInstallLanguage(long ptr) ChpeStubRtlpSetInstallLanguage
1411 stdcall -version=0x600+ RtlpSetPreferredUILanguages(long ptr ptr) ChpeStubRtlpSetPreferredUILanguages
1412 stdcall RtlpUnWaitCriticalSection(ptr) ChpeAutoRtlpUnWaitCriticalSection
1413 stdcall -version=0x600+ RtlpVerifyAndCommitUILanguageSettings(long) ChpeStubRtlpVerifyAndCommitUILanguageSettings
1414 stdcall RtlpWaitForCriticalSection(ptr) ChpeAutoRtlpWaitForCriticalSection
1415 stdcall RtlxAnsiStringToUnicodeSize(ptr) ChpeAutoRtlxAnsiStringToUnicodeSize
1416 stdcall RtlxOemStringToUnicodeSize(ptr) ChpeAutoRtlxOemStringToUnicodeSize
1417 stdcall RtlxUnicodeStringToAnsiSize(ptr) ChpeAutoRtlxUnicodeStringToAnsiSize
1418 stdcall RtlxUnicodeStringToOemSize(ptr) ChpeAutoRtlxUnicodeStringToOemSize
1419 stdcall -version=0x600+ ShipAssert(long long) ChpeStubShipAssert
1420 stdcall -version=0x600+ ShipAssertGetBufferInfo(ptr ptr) ChpeStubShipAssertGetBufferInfo
1421 stdcall -version=0x600+ ShipAssertMsgA(long long) ChpeStubShipAssertMsgA
1422 stdcall -version=0x600+ ShipAssertMsgW(long long) ChpeStubShipAssertMsgW
1423 stdcall -version=0x600+ TpAllocAlpcCompletion(ptr ptr ptr ptr ptr) ChpeAutoTpAllocAlpcCompletion
1424 stdcall -version=0x600+ TpAllocAlpcCompletionEx(ptr ptr ptr ptr ptr) ChpeAutoTpAllocAlpcCompletionEx
1425 stdcall -version=0x600+ TpAllocCleanupGroup(ptr) ChpeAutoTpAllocCleanupGroup
1426 stdcall -version=0x600+ TpAllocIoCompletion(ptr ptr ptr ptr ptr) ChpeAutoTpAllocIoCompletion
1427 stdcall -version=0x600+ TpAllocPool(ptr ptr) ChpeAutoTpAllocPool
1428 stdcall -version=0x600+ TpAllocTimer(ptr ptr ptr ptr) ChpeAutoTpAllocTimer
1429 stdcall -version=0x600+ TpAllocWait(ptr ptr ptr ptr) ChpeAutoTpAllocWait
1430 stdcall -version=0x600+ TpAllocWork(ptr ptr ptr ptr) ChpeAutoTpAllocWork
1431 stdcall -version=0x600+ TpAlpcRegisterCompletionList(ptr) ChpeAutoTpAlpcRegisterCompletionList
1432 stdcall -version=0x600+ TpAlpcUnregisterCompletionList(ptr) ChpeAutoTpAlpcUnregisterCompletionList
1434 stdcall -version=0x600+ TpCallbackMayRunLong(ptr) ChpeAutoTpCallbackMayRunLong
1437 stdcall -version=0x600+ TpCallbackSendAlpcMessageOnCompletion(ptr ptr long ptr) ChpeAutoTpCallbackSendAlpcMessageOnCompletion
1438 stdcall -version=0x600+ TpCallbackSendPendingAlpcMessage(ptr) ChpeAutoTpCallbackSendPendingAlpcMessage
1442 stdcall -version=0x600+ TpCaptureCaller(long) ChpeStubTpCaptureCaller
1443 stdcall -version=0x600+ TpCheckTerminateWorker(ptr) ChpeAutoTpCheckTerminateWorker
1444 stdcall -version=0x600+ TpDbgDumpHeapUsage(long ptr long) ChpeStubTpDbgDumpHeapUsage
1445 stdcall -version=0x600+ TpDbgSetLogRoutine() ChpeStubTpDbgSetLogRoutine
1449 stdcall -version=0x601+ TpQueryPoolStackInformation(ptr ptr) ChpeAutoTpQueryPoolStackInformation
1450 stdcall -version=0x600+ TpReleaseAlpcCompletion(ptr) ChpeAutoTpReleaseAlpcCompletion
1460 stdcall -version=0x601+ TpSetPoolStackInformation(ptr ptr) ChpeAutoTpSetPoolStackInformation
1465 stdcall -version=0x600+ TpSimpleTryPost(ptr ptr ptr) ChpeAutoTpSimpleTryPost
1467 stdcall -version=0x600+ TpWaitForAlpcCompletion(ptr) ChpeAutoTpWaitForAlpcCompletion
1473 stdcall -version=0x600+ WerCheckEventEscalation(long ptr) ChpeStubWerCheckEventEscalation
1474 stdcall -version=0x600+ WerReportSQMEvent(long long long) ChpeStubWerReportSQMEvent
1475 stdcall -version=0x600+ WerReportWatsonEvent(long long long long) ChpeStubWerReportWatsonEvent
1476 stdcall -version=0x600+ WinSqmAddToStream(ptr long long long) ChpeStubWinSqmAddToStream
1477 stdcall -version=0x600+ WinSqmAddToStreamEx(ptr long long ptr long) ChpeStubWinSqmAddToStreamEx
1478 stdcall -version=0x600+ WinSqmEndSession(ptr) ChpeAutoWinSqmEndSession
1479 stdcall -version=0x600+ WinSqmEventEnabled(long ptr) ChpeAutoWinSqmEventEnabled
1480 stdcall -version=0x600+ WinSqmEventWrite(long long long) ChpeStubWinSqmEventWrite
1481 stdcall -version=0x600+ WinSqmIncrementDWORD(long long long) ChpeAutoWinSqmIncrementDWORD
1482 stdcall -version=0x600+ WinSqmIsOptedIn() ChpeAutoWinSqmIsOptedIn
1483 stdcall -version=0x600+ WinSqmSetDWORD(ptr long long) ChpeAutoWinSqmSetDWORD
1484 stdcall -version=0x600+ WinSqmSetDWORD64(ptr long int64) ChpeAutoWinSqmSetDWORD64
1485 stdcall -version=0x600+ WinSqmSetString(ptr long ptr) ChpeStubWinSqmSetString
1486 stdcall -version=0x600+ WinSqmStartSession(ptr long long) ChpeAutoWinSqmStartSession
1487 stdcall ZwAcceptConnectPort(ptr long ptr long long ptr) ChpeAutoZwAcceptConnectPort
1488 stdcall ZwAccessCheck(ptr long long ptr ptr ptr ptr ptr) ChpeAutoZwAccessCheck
1489 stdcall ZwAccessCheckAndAuditAlarm(ptr long ptr ptr ptr long ptr long ptr ptr ptr) ChpeAutoZwAccessCheckAndAuditAlarm
1490 stdcall ZwAccessCheckByType(ptr ptr ptr long ptr long ptr ptr long ptr ptr) ChpeAutoZwAccessCheckByType
1491 stdcall ZwAccessCheckByTypeAndAuditAlarm(ptr ptr ptr ptr ptr ptr long long long ptr long ptr long ptr ptr ptr) ChpeAutoZwAccessCheckByTypeAndAuditAlarm
1492 stdcall ZwAccessCheckByTypeResultList(ptr ptr ptr long ptr long ptr ptr long ptr ptr) ChpeAutoZwAccessCheckByTypeResultList
1493 stdcall ZwAccessCheckByTypeResultListAndAuditAlarm(ptr ptr ptr ptr ptr ptr long long long ptr long ptr long ptr ptr ptr) ChpeAutoZwAccessCheckByTypeResultListAndAuditAlarm
1494 stdcall ZwAccessCheckByTypeResultListAndAuditAlarmByHandle(ptr ptr ptr ptr ptr ptr ptr long long long ptr long ptr long ptr ptr ptr) ChpeAutoZwAccessCheckByTypeResultListAndAuditAlarmByHandle
1495 stub -version=0x600+ ZwAcquireCMFViewOwnership
1496 stdcall ZwAddAtom(ptr long ptr) ChpeAutoZwAddAtom
1497 stdcall ZwAddBootEntry(ptr long) ChpeAutoZwAddBootEntry
1498 stdcall ZwAddDriverEntry(ptr long) ChpeAutoZwAddDriverEntry
1499 stdcall ZwAdjustGroupsToken(long long long long long long) ChpeAutoZwAdjustGroupsToken
1500 stdcall ZwAdjustPrivilegesToken(long long long long long long) ChpeAutoZwAdjustPrivilegesToken
1501 stdcall ZwAlertResumeThread(long ptr) ChpeAutoZwAlertResumeThread
1502 stdcall -version=0xA00+ ZwAlertMultipleThreadByThreadId(ptr long ptr ptr) ChpeAutoZwAlertMultipleThreadByThreadId
1503 stdcall ZwAlertThread(long) ChpeAutoZwAlertThread
1504 stdcall ZwAlertThreadByThreadId(long) ChpeAutoZwAlertThreadByThreadId
1505 stdcall ZwAllocateLocallyUniqueId(ptr) ChpeAutoZwAllocateLocallyUniqueId
1506 stdcall -version=0x600+ ZwAllocateReserveObject(ptr ptr long) ChpeAutoZwAllocateReserveObject
1507 stdcall ZwAllocateUserPhysicalPages(ptr ptr ptr) ChpeAutoZwAllocateUserPhysicalPages
1508 stdcall ZwAllocateUuids(ptr ptr ptr ptr) ChpeAutoZwAllocateUuids
1509 stdcall ZwAllocateVirtualMemory(long ptr ptr ptr long long) ChpeAutoZwAllocateVirtualMemory
1510 stdcall ZwAllocateVirtualMemoryEx(long ptr ptr long long ptr long) ChpeAutoZwAllocateVirtualMemoryEx
1511 stdcall -version=0x600+ ZwAlpcAcceptConnectPort(ptr ptr long ptr ptr ptr ptr ptr long) ChpeAutoZwAlpcAcceptConnectPort
1512 stdcall -version=0x600+ ZwAlpcCancelMessage(ptr long ptr) ChpeAutoZwAlpcCancelMessage
1513 stdcall -version=0x600+ ZwAlpcConnectPort(ptr ptr ptr ptr long ptr ptr ptr ptr ptr ptr) ChpeAutoZwAlpcConnectPort
1514 stdcall -version=0x602+ ZwAlpcConnectPortEx(ptr ptr ptr ptr long ptr ptr ptr ptr ptr ptr) ChpeAutoZwAlpcConnectPortEx
1515 stdcall -version=0x600+ ZwAlpcCreatePort(ptr ptr ptr) ChpeAutoZwAlpcCreatePort
1516 stdcall -version=0x600+ ZwAlpcCreatePortSection(ptr long ptr long ptr ptr) ChpeAutoZwAlpcCreatePortSection
1517 stdcall -version=0x600+ ZwAlpcCreateResourceReserve(ptr long long ptr) ChpeAutoZwAlpcCreateResourceReserve
1518 stdcall -version=0x600+ ZwAlpcCreateSectionView(ptr long ptr) ChpeAutoZwAlpcCreateSectionView
1519 stdcall -version=0x600+ ZwAlpcCreateSecurityContext(ptr long ptr) ChpeAutoZwAlpcCreateSecurityContext
1520 stdcall -version=0x600+ ZwAlpcDeletePortSection(ptr long ptr) ChpeAutoZwAlpcDeletePortSection
1521 stdcall -version=0x600+ ZwAlpcDeleteResourceReserve(ptr long long) ChpeAutoZwAlpcDeleteResourceReserve
1522 stdcall -version=0x600+ ZwAlpcDeleteSectionView(ptr long ptr) ChpeAutoZwAlpcDeleteSectionView
1523 stdcall -version=0x600+ ZwAlpcDeleteSecurityContext(ptr long ptr) ChpeAutoZwAlpcDeleteSecurityContext
1524 stdcall -version=0x600+ ZwAlpcDisconnectPort(ptr long) ChpeAutoZwAlpcDisconnectPort
1525 stdcall -version=0x600+ ZwAlpcImpersonateClientOfPort(ptr ptr ptr) ChpeAutoZwAlpcImpersonateClientOfPort
1526 stdcall -version=0xA00+ ZwAlpcImpersonateClientContainerOfPort(ptr ptr long) ChpeAutoZwAlpcImpersonateClientContainerOfPort
1527 stdcall -version=0x600+ ZwAlpcOpenSenderProcess(ptr ptr ptr long long ptr) ChpeAutoZwAlpcOpenSenderProcess
1528 stdcall -version=0x600+ ZwAlpcOpenSenderThread(ptr ptr ptr long long ptr) ChpeAutoZwAlpcOpenSenderThread
1529 stdcall -version=0x600+ ZwAlpcQueryInformation(ptr long ptr long ptr) ChpeAutoZwAlpcQueryInformation
1530 stdcall -version=0x600+ ZwAlpcQueryInformationMessage(ptr ptr long ptr long ptr) ChpeAutoZwAlpcQueryInformationMessage
1531 stdcall -version=0x600+ ZwAlpcRevokeSecurityContext(ptr long ptr) ChpeAutoZwAlpcRevokeSecurityContext
1532 stdcall -version=0x600+ ZwAlpcSendWaitReceivePort(ptr long ptr ptr ptr ptr ptr ptr) ChpeAutoZwAlpcSendWaitReceivePort
1533 stdcall -version=0x600+ ZwAlpcSetInformation(ptr long ptr long) ChpeAutoZwAlpcSetInformation
1534 stdcall ZwApphelpCacheControl(long ptr) ChpeAutoZwApphelpCacheControl
1535 stdcall ZwAreMappedFilesTheSame(ptr ptr) ChpeAutoZwAreMappedFilesTheSame
1536 stdcall ZwAssignProcessToJobObject(long long) ChpeAutoZwAssignProcessToJobObject
1537 stdcall ZwCallbackReturn(ptr long long) ChpeAutoZwCallbackReturn
1538 stdcall ZwCancelDeviceWakeupRequest(ptr) ChpeAutoZwCancelDeviceWakeupRequest
1539 stdcall ZwCancelIoFile(long ptr) ChpeAutoZwCancelIoFile
1540 stdcall -version=0x600+ ZwCancelIoFileEx(ptr ptr ptr) ChpeAutoZwCancelIoFileEx
1541 stdcall -version=0x600+ ZwCancelSynchronousIoFile(ptr ptr ptr) ChpeAutoZwCancelSynchronousIoFile
1542 stdcall ZwCancelTimer(long ptr) ChpeAutoZwCancelTimer
1543 stdcall ZwClearEvent(long) ChpeAutoZwClearEvent
1544 stdcall ZwClose(long) ChpeAutoZwClose
1545 stdcall ZwCloseObjectAuditAlarm(ptr ptr long) ChpeAutoZwCloseObjectAuditAlarm
1546 stdcall -version=0x600+ ZwCommitComplete(ptr ptr) ChpeAutoZwCommitComplete
1547 stdcall -version=0x600+ ZwCommitEnlistment(ptr ptr) ChpeAutoZwCommitEnlistment
1548 stdcall -version=0x600+ ZwCommitTransaction(ptr long) ChpeAutoZwCommitTransaction
1549 stdcall ZwCompactKeys(long ptr) ChpeAutoZwCompactKeys
1550 stdcall -version=0x600+ ZwCompareObjects(ptr ptr) ChpeAutoZwCompareObjects
1551 stdcall ZwCompareTokens(ptr ptr ptr) ChpeAutoZwCompareTokens
1552 stdcall ZwCompleteConnectPort(ptr) ChpeAutoZwCompleteConnectPort
1553 stdcall ZwCompressKey(ptr) ChpeAutoZwCompressKey
1554 stdcall ZwConnectPort(ptr ptr ptr ptr ptr ptr ptr ptr) ChpeAutoZwConnectPort
1555 stdcall ZwContinue(ptr long) ChpeAutoZwContinue
1556 stdcall -version=0xA00+ ZwContinueEx(ptr ptr) ChpeAutoZwContinueEx
1557 stdcall -version=0xA00+ ZwConvertBetweenAuxiliaryCounterAndPerformanceCounter(long ptr ptr ptr) ChpeAutoZwConvertBetweenAuxiliaryCounterAndPerformanceCounter
1558 stdcall ZwCopyFileChunk(ptr ptr ptr ptr long ptr ptr ptr ptr long) ChpeAutoZwCopyFileChunk
1559 stdcall ZwCreateDebugObject(ptr long ptr long) ChpeAutoZwCreateDebugObject
1560 stdcall ZwCreateDirectoryObject(long long long) ChpeAutoZwCreateDirectoryObject
1561 stdcall -version=0x600+ ZwCreateEnlistment(ptr long ptr ptr ptr long long ptr) ChpeAutoZwCreateEnlistment
1562 stdcall ZwCreateEvent(long long long long long) ChpeAutoZwCreateEvent
1563 stdcall ZwCreateEventPair(ptr long ptr) ChpeAutoZwCreateEventPair
1564 stdcall ZwCreateFile(ptr long ptr ptr long long long ptr long long ptr) ChpeAutoZwCreateFile
1565 stdcall ZwCreateIoCompletion(ptr long ptr long) ChpeAutoZwCreateIoCompletion
1566 stdcall -version=0x602+ ZwCreateWaitCompletionPacket(ptr long ptr) ChpeAutoZwCreateWaitCompletionPacket
1567 stdcall -version=0x602+ ZwAssociateWaitCompletionPacket(ptr ptr ptr ptr ptr long ptr ptr) ChpeAutoZwAssociateWaitCompletionPacket
1568 stdcall -version=0x602+ ZwCancelWaitCompletionPacket(ptr long) ChpeAutoZwCancelWaitCompletionPacket
1569 stdcall ZwCreateJobObject(ptr long ptr) ChpeAutoZwCreateJobObject
1570 stdcall ZwCreateJobSet(long ptr long) ChpeAutoZwCreateJobSet
1571 stdcall ZwCreateKey(ptr long ptr long ptr long long) ChpeAutoZwCreateKey
1572 stdcall -version=0x600+ ZwCreateKeyTransacted(ptr long ptr long ptr long ptr ptr) ChpeAutoZwCreateKeyTransacted
1573 stdcall ZwCreateKeyedEvent(ptr long ptr long) ChpeAutoZwCreateKeyedEvent
1574 stdcall ZwCreateMailslotFile(long long long long long long long long) ChpeAutoZwCreateMailslotFile
1575 stdcall ZwCreateMutant(ptr long ptr long) ChpeAutoZwCreateMutant
1576 stdcall ZwCreateNamedPipeFile(ptr long ptr ptr long long long long long long long long long ptr) ChpeAutoZwCreateNamedPipeFile
1577 stdcall ZwCreatePagingFile(ptr ptr ptr long) ChpeAutoZwCreatePagingFile
1578 stdcall ZwCreatePort(ptr ptr long long long) ChpeAutoZwCreatePort
1579 stdcall ZwCreateProcess(ptr long ptr ptr long ptr ptr ptr) ChpeAutoZwCreateProcess
1580 stdcall ZwCreateProcessEx(ptr long ptr ptr long ptr ptr ptr long) ChpeAutoZwCreateProcessEx
1581 stdcall ZwCreateProfile(ptr ptr ptr long long ptr long long long) ChpeAutoZwCreateProfile
1582 stdcall -version=0x600+ ZwCreateResourceManager(ptr long ptr ptr ptr long ptr) ChpeAutoZwCreateResourceManager
1583 stdcall ZwCreateSection(ptr long ptr ptr long long long) ChpeAutoZwCreateSection
1584 stdcall ZwCreateSectionEx(ptr long ptr ptr long long ptr ptr long) ChpeAutoZwCreateSectionEx
1585 stdcall ZwCreateSemaphore(ptr long ptr long long) ChpeAutoZwCreateSemaphore
1586 stdcall ZwCreateSymbolicLinkObject(ptr long ptr ptr) ChpeAutoZwCreateSymbolicLinkObject
1587 stdcall ZwCreateThread(ptr long ptr ptr ptr ptr ptr long) ChpeAutoZwCreateThread
1588 stdcall -version=0x600+ ZwCreateThreadEx(ptr long ptr ptr ptr ptr long long long long ptr) ChpeAutoZwCreateThreadEx
1589 stdcall ZwCreateTimer(ptr long ptr long) ChpeAutoZwCreateTimer
1590 stdcall ZwCreateTimer2(ptr ptr ptr long long) ChpeAutoZwCreateTimer2
1591 stdcall ZwCreateToken(ptr long ptr long ptr ptr ptr ptr ptr ptr ptr ptr ptr) ChpeAutoZwCreateToken
1592 stdcall -version=0x600+ ZwCreateTransaction(ptr long ptr ptr ptr long long long ptr ptr) ChpeAutoZwCreateTransaction
1593 stdcall -version=0x600+ ZwCreateTransactionManager(ptr long ptr ptr long long) ChpeAutoZwCreateTransactionManager
1594 stdcall -version=0x600+ ZwCreateUserProcess(ptr ptr long long ptr ptr long long ptr ptr ptr) ChpeAutoZwCreateUserProcess
1595 stdcall ZwCreateWaitablePort(ptr ptr long long long) ChpeAutoZwCreateWaitablePort
1596 stdcall -version=0x602+ ZwCreateWnfStateName(ptr long long long ptr long ptr) ChpeAutoZwCreateWnfStateName
1597 stdcall -version=0x600+ ZwCreateWorkerFactory(ptr long ptr ptr ptr ptr ptr long long long) ChpeStubZwCreateWorkerFactory
1598 stdcall ZwDebugActiveProcess(ptr ptr) ChpeAutoZwDebugActiveProcess
1599 stdcall ZwDebugContinue(ptr ptr long) ChpeAutoZwDebugContinue
1600 stdcall ZwDelayExecution(long ptr) ChpeAutoZwDelayExecution
1601 stdcall ZwDeleteAtom(long) ChpeAutoZwDeleteAtom
1602 stdcall ZwDeleteBootEntry(long) ChpeAutoZwDeleteBootEntry
1603 stdcall ZwDeleteDriverEntry(long) ChpeAutoZwDeleteDriverEntry
1604 stdcall ZwDeleteFile(ptr) ChpeAutoZwDeleteFile
1605 stdcall ZwDeleteKey(long) ChpeAutoZwDeleteKey
1606 stdcall ZwDeleteObjectAuditAlarm(ptr ptr long) ChpeAutoZwDeleteObjectAuditAlarm
1607 stdcall -version=0x600+ ZwDeletePrivateNamespace(ptr) ChpeAutoZwDeletePrivateNamespace
1608 stdcall ZwDeleteValueKey(long ptr) ChpeAutoZwDeleteValueKey
1609 stdcall -version=0x602+ ZwDeleteWnfStateData(ptr ptr) ChpeAutoZwDeleteWnfStateData
1610 stdcall -version=0x602+ ZwDeleteWnfStateName(ptr) ChpeAutoZwDeleteWnfStateName
1611 stdcall ZwDeviceIoControlFile(long long long long long long long long long long) ChpeAutoZwDeviceIoControlFile
1612 stdcall ZwDisplayString(ptr) ChpeAutoZwDisplayString
1613 stdcall ZwDuplicateObject(long long long ptr long long long) ChpeAutoZwDuplicateObject
1614 stdcall ZwDuplicateToken(long long long long long long) ChpeAutoZwDuplicateToken
1615 stdcall ZwEnumerateBootEntries(ptr ptr) ChpeAutoZwEnumerateBootEntries
1616 stdcall ZwEnumerateDriverEntries(ptr ptr) ChpeAutoZwEnumerateDriverEntries
1617 stdcall ZwEnumerateKey(long long long ptr long ptr) ChpeAutoZwEnumerateKey
1618 stdcall ZwEnumerateSystemEnvironmentValuesEx(long ptr long) ChpeAutoZwEnumerateSystemEnvironmentValuesEx
1619 stdcall -version=0x600+ ZwEnumerateTransactionObject(ptr long ptr long ptr) ChpeAutoZwEnumerateTransactionObject
1620 stdcall ZwEnumerateValueKey(long long long ptr long ptr) ChpeAutoZwEnumerateValueKey
1621 stdcall ZwExtendSection(ptr ptr) ChpeAutoZwExtendSection
1622 stdcall ZwFilterToken(ptr long ptr ptr ptr ptr) ChpeAutoZwFilterToken
1623 stdcall -version=0x602+ ZwCreateLowBoxToken(ptr ptr long ptr ptr long ptr long ptr) ChpeAutoZwCreateLowBoxToken
1624 stdcall -version=0x600+ ZwCreatePrivateNamespace(ptr long ptr ptr) ChpeAutoZwCreatePrivateNamespace
1625 stdcall ZwFindAtom(ptr long ptr) ChpeAutoZwFindAtom
1626 stdcall ZwFlushBuffersFile(long ptr) ChpeAutoZwFlushBuffersFile
1627 stdcall ZwFlushBuffersFileEx(long long ptr long ptr) ChpeAutoZwFlushBuffersFileEx
1628 stdcall -version=0x600+ ZwFlushInstallUILanguage(long long) ChpeStubZwFlushInstallUILanguage
1629 stdcall ZwFlushInstructionCache(long ptr long) ChpeAutoZwFlushInstructionCache
1630 stdcall ZwFlushKey(long) ChpeAutoZwFlushKey
1631 stdcall -version=0x600+ ZwFlushProcessWriteBuffers() ChpeAutoZwFlushProcessWriteBuffers
1632 stdcall ZwFlushVirtualMemory(ptr ptr ptr ptr) ChpeAutoZwFlushVirtualMemory
1633 stdcall ZwFlushWriteBuffer() ChpeAutoZwFlushWriteBuffer
1634 stdcall ZwFreeUserPhysicalPages(ptr ptr ptr) ChpeAutoZwFreeUserPhysicalPages
1635 stdcall ZwFreeVirtualMemory(long ptr ptr long) ChpeAutoZwFreeVirtualMemory
1636 stdcall -version=0x600+ ZwFreezeRegistry(long) ChpeStubZwFreezeRegistry
1637 stdcall -version=0x600+ ZwFreezeTransactions(ptr ptr) ChpeStubZwFreezeTransactions
1638 stdcall ZwFsControlFile(long long long long long long long long long long) ChpeAutoZwFsControlFile
1639 stdcall ZwGetCachedSigningLevel(ptr ptr ptr ptr ptr ptr) ChpeAutoZwGetCachedSigningLevel
1640 stdcall ZwGetContextThread(long ptr) ChpeAutoZwGetContextThread
1641 stdcall ZwGetCurrentProcessorNumber() ChpeAutoZwGetCurrentProcessorNumber
1642 stdcall -version=0xA00+ ZwGetCurrentProcessorNumberEx(ptr) ChpeAutoZwGetCurrentProcessorNumberEx
1643 stdcall ZwGetDevicePowerState(ptr ptr) ChpeAutoZwGetDevicePowerState
1644 stdcall -version=0x600+ ZwGetMUIRegistryInfo(long ptr ptr) ChpeStubZwGetMUIRegistryInfo
1645 stdcall -version=0x600+ ZwGetNextProcess(ptr long long long ptr) ChpeStubZwGetNextProcess
1646 stdcall -version=0x600+ ZwGetNextThread(ptr ptr long long long ptr) ChpeAutoZwGetNextThread
1647 stdcall -version=0x600+ ZwGetNlsSectionPtr(long long ptr ptr ptr) ChpeAutoZwGetNlsSectionPtr
1648 stdcall -version=0x600+ ZwGetNotificationResourceManager(ptr ptr long ptr ptr long ptr) ChpeAutoZwGetNotificationResourceManager
1649 stdcall ZwGetPlugPlayEvent(long long ptr long) ChpeAutoZwGetPlugPlayEvent
1650 stdcall ZwGetWriteWatch(long long ptr long ptr ptr ptr) ChpeAutoZwGetWriteWatch
1651 stdcall ZwImpersonateAnonymousToken(ptr) ChpeAutoZwImpersonateAnonymousToken
1652 stdcall ZwImpersonateClientOfPort(ptr ptr) ChpeAutoZwImpersonateClientOfPort
1653 stdcall ZwImpersonateThread(ptr ptr ptr) ChpeAutoZwImpersonateThread
1654 stdcall -version=0x600+ ZwInitializeNlsFiles(ptr ptr ptr ptr) ChpeStubZwInitializeNlsFiles
1655 stdcall ZwInitializeRegistry(long) ChpeAutoZwInitializeRegistry
1656 stdcall ZwInitiatePowerAction(long long long long) ChpeAutoZwInitiatePowerAction
1657 stdcall ZwIsProcessInJob(long long) ChpeAutoZwIsProcessInJob
1658 stdcall ZwIsSystemResumeAutomatic() ChpeAutoZwIsSystemResumeAutomatic
1659 stdcall -version=0x600+ ZwIsUILanguageComitted() ChpeStubZwIsUILanguageComitted
1660 stdcall ZwListenPort(ptr ptr) ChpeAutoZwListenPort
1661 stdcall ZwLoadDriver(ptr) ChpeAutoZwLoadDriver
1662 stdcall ZwLoadKey2(ptr ptr long) ChpeAutoZwLoadKey2
1663 stdcall ZwLoadKey(ptr ptr) ChpeAutoZwLoadKey
1664 stdcall ZwLoadKeyEx(ptr ptr long ptr ptr long ptr ptr) ChpeAutoZwLoadKeyEx
1665 stdcall ZwLockFile(long long ptr ptr ptr ptr ptr ptr long long) ChpeAutoZwLockFile
1666 stdcall ZwLockProductActivationKeys(ptr ptr) ChpeAutoZwLockProductActivationKeys
1667 stdcall ZwLockRegistryKey(ptr) ChpeAutoZwLockRegistryKey
1668 stdcall ZwLockVirtualMemory(long ptr ptr long) ChpeAutoZwLockVirtualMemory
1669 stdcall ZwMakePermanentObject(ptr) ChpeAutoZwMakePermanentObject
1670 stdcall ZwMakeTemporaryObject(long) ChpeAutoZwMakeTemporaryObject
1671 stdcall -version=0x600+ ZwMapCMFModule(long long ptr ptr ptr) ChpeStubZwMapCMFModule
1672 stdcall ZwMapUserPhysicalPages(ptr ptr ptr) ChpeAutoZwMapUserPhysicalPages
1673 stdcall ZwMapUserPhysicalPagesScatter(ptr ptr ptr) ChpeAutoZwMapUserPhysicalPagesScatter
1674 stdcall ZwMapViewOfSection(long long ptr long long ptr ptr long long long) ChpeAutoZwMapViewOfSection
1675 stdcall ZwMapViewOfSectionEx(long long ptr ptr ptr long long ptr long) ChpeAutoZwMapViewOfSectionEx
1676 stdcall ZwModifyBootEntry(ptr) ChpeAutoZwModifyBootEntry
1677 stdcall ZwModifyDriverEntry(ptr) ChpeAutoZwModifyDriverEntry
1678 stdcall ZwNotifyChangeDirectoryFile(long long ptr ptr ptr ptr long long long) ChpeAutoZwNotifyChangeDirectoryFile
1679 stdcall ZwNotifyChangeDirectoryFileEx(long long ptr ptr ptr ptr long long long long) ChpeAutoZwNotifyChangeDirectoryFileEx
1680 stdcall ZwNotifyChangeKey(long long ptr ptr ptr long long ptr long long) ChpeAutoZwNotifyChangeKey
1681 stdcall ZwNotifyChangeMultipleKeys(ptr long ptr ptr ptr ptr ptr long long ptr long long) ChpeAutoZwNotifyChangeMultipleKeys
1682 stdcall ZwOpenDirectoryObject(long long long) ChpeAutoZwOpenDirectoryObject
1683 stdcall -version=0x600+ ZwOpenEnlistment(ptr long ptr ptr ptr) ChpeAutoZwOpenEnlistment
1684 stdcall ZwOpenEvent(long long long) ChpeAutoZwOpenEvent
1685 stdcall ZwOpenEventPair(ptr long ptr) ChpeAutoZwOpenEventPair
1686 stdcall ZwOpenFile(ptr long ptr ptr long long) ChpeAutoZwOpenFile
1687 stdcall ZwOpenIoCompletion(ptr long ptr) ChpeAutoZwOpenIoCompletion
1688 stdcall ZwOpenJobObject(ptr long ptr) ChpeAutoZwOpenJobObject
1689 stdcall ZwOpenKey(ptr long ptr) ChpeAutoZwOpenKey
1690 stdcall ZwOpenKeyEx(ptr long ptr long) ChpeAutoZwOpenKeyEx
1691 stdcall -version=0x600+ ZwOpenKeyTransacted(ptr long ptr ptr) ChpeAutoZwOpenKeyTransacted
1692 stdcall ZwOpenKeyedEvent(ptr long ptr) ChpeAutoZwOpenKeyedEvent
1693 stdcall -version=0x600+ ZwOpenKeyTransactedEx(ptr long ptr long ptr) ChpeAutoZwOpenKeyTransactedEx
1694 stdcall ZwOpenMutant(ptr long ptr) ChpeAutoZwOpenMutant
1695 stdcall ZwOpenObjectAuditAlarm(ptr ptr ptr ptr ptr ptr long long ptr long long ptr) ChpeAutoZwOpenObjectAuditAlarm
1696 stdcall -version=0x600+ ZwOpenPrivateNamespace(ptr long ptr ptr) ChpeAutoZwOpenPrivateNamespace
1697 stdcall ZwOpenProcess(ptr long ptr ptr) ChpeAutoZwOpenProcess
1698 stdcall ZwOpenProcessToken(long long ptr) ChpeAutoZwOpenProcessToken
1699 stdcall ZwOpenProcessTokenEx(long long long ptr) ChpeAutoZwOpenProcessTokenEx
1700 stdcall -version=0x600+ ZwOpenResourceManager(ptr long ptr ptr ptr) ChpeAutoZwOpenResourceManager
1701 stdcall ZwOpenSection(ptr long ptr) ChpeAutoZwOpenSection
1702 stdcall ZwOpenSemaphore(long long ptr) ChpeAutoZwOpenSemaphore
1703 stdcall -version=0x600+ ZwOpenSession(ptr long ptr) ChpeStubZwOpenSession
1704 stdcall ZwOpenSymbolicLinkObject(ptr long ptr) ChpeAutoZwOpenSymbolicLinkObject
1705 stdcall ZwOpenThread(ptr long ptr ptr) ChpeAutoZwOpenThread
1706 stdcall ZwOpenThreadToken(long long long ptr) ChpeAutoZwOpenThreadToken
1707 stdcall ZwOpenThreadTokenEx(long long long long ptr) ChpeAutoZwOpenThreadTokenEx
1708 stdcall ZwOpenTimer(ptr long ptr) ChpeAutoZwOpenTimer
1709 stdcall -version=0x600+ ZwOpenTransaction(ptr long ptr ptr ptr) ChpeAutoZwOpenTransaction
1710 stdcall -version=0x600+ ZwOpenTransactionManager(ptr long ptr ptr ptr long) ChpeAutoZwOpenTransactionManager
1711 stdcall ZwPlugPlayControl(ptr ptr long) ChpeAutoZwPlugPlayControl
1712 stdcall ZwPowerInformation(long ptr long ptr long) ChpeAutoZwPowerInformation
1713 stdcall -version=0x600+ ZwPrePrepareComplete(ptr ptr) ChpeAutoZwPrePrepareComplete
1714 stdcall -version=0x600+ ZwPrePrepareEnlistment(ptr ptr) ChpeAutoZwPrePrepareEnlistment
1715 stdcall -version=0x600+ ZwPrepareComplete(ptr ptr) ChpeAutoZwPrepareComplete
1716 stdcall -version=0x600+ ZwPrepareEnlistment(ptr ptr) ChpeAutoZwPrepareEnlistment
1717 stdcall ZwPrivilegeCheck(ptr ptr ptr) ChpeAutoZwPrivilegeCheck
1718 stdcall ZwPrivilegeObjectAuditAlarm(ptr ptr ptr long ptr long) ChpeAutoZwPrivilegeObjectAuditAlarm
1719 stdcall ZwPrivilegedServiceAuditAlarm(ptr ptr ptr ptr long) ChpeAutoZwPrivilegedServiceAuditAlarm
1720 stdcall -version=0x600+ ZwPropagationComplete(ptr long long ptr) ChpeAutoZwPropagationComplete
1721 stdcall -version=0x600+ ZwPropagationFailed(ptr long long) ChpeAutoZwPropagationFailed
1722 stdcall ZwProtectVirtualMemory(long ptr ptr long ptr) ChpeAutoZwProtectVirtualMemory
1723 stdcall ZwPulseEvent(long ptr) ChpeAutoZwPulseEvent
1724 stdcall ZwQueryAttributesFile(ptr ptr) ChpeAutoZwQueryAttributesFile
1725 stdcall ZwQueryBootEntryOrder(ptr ptr) ChpeAutoZwQueryBootEntryOrder
1726 stdcall ZwQueryBootOptions(ptr ptr) ChpeAutoZwQueryBootOptions
1727 stdcall ZwQueryDebugFilterState(long long) ChpeAutoZwQueryDebugFilterState
1728 stdcall ZwQueryDefaultLocale(long ptr) ChpeAutoZwQueryDefaultLocale
1729 stdcall ZwQueryDefaultUILanguage(ptr) ChpeAutoZwQueryDefaultUILanguage
1730 stdcall ZwQueryDirectoryFile(long long ptr ptr ptr ptr long long long ptr long) ChpeAutoZwQueryDirectoryFile
1731 stdcall ZwQueryDirectoryFileEx(long long ptr ptr ptr ptr long long long ptr) ChpeAutoZwQueryDirectoryFileEx
1732 stdcall ZwQueryDirectoryObject(long ptr long long long ptr ptr) ChpeAutoZwQueryDirectoryObject
1733 stdcall ZwQueryDriverEntryOrder(ptr ptr) ChpeAutoZwQueryDriverEntryOrder
1734 stdcall ZwQueryEaFile(long ptr ptr long long ptr long ptr long) ChpeAutoZwQueryEaFile
1735 stdcall ZwQueryEvent(long long ptr long ptr) ChpeAutoZwQueryEvent
1736 stdcall ZwQueryFullAttributesFile(ptr ptr) ChpeAutoZwQueryFullAttributesFile
1737 stdcall ZwQueryInformationAtom(long long ptr long ptr) ChpeAutoZwQueryInformationAtom
1738 stdcall ZwQueryInformationByName(ptr ptr ptr long long) ChpeAutoZwQueryInformationByName
1739 stdcall -version=0x600+ ZwQueryInformationEnlistment(ptr long ptr long ptr) ChpeAutoZwQueryInformationEnlistment
1740 stdcall ZwQueryInformationFile(long ptr ptr long long) ChpeAutoZwQueryInformationFile
1741 stdcall ZwQueryInformationJobObject(long long ptr long ptr) ChpeAutoZwQueryInformationJobObject
1742 stdcall ZwQueryInformationPort(ptr long ptr long ptr) ChpeAutoZwQueryInformationPort
1743 stdcall ZwQueryInformationProcess(long long ptr long ptr) ChpeAutoZwQueryInformationProcess
1744 stdcall -version=0x600+ ZwQueryInformationResourceManager(ptr long ptr long ptr) ChpeAutoZwQueryInformationResourceManager
1745 stdcall ZwQueryInformationThread(long long ptr long ptr) ChpeAutoZwQueryInformationThread
1746 stdcall ZwQueryInformationToken(long long ptr long ptr) ChpeAutoZwQueryInformationToken
1747 stdcall -version=0x600+ ZwQueryInformationTransaction(ptr long ptr long ptr) ChpeAutoZwQueryInformationTransaction
1748 stdcall -version=0x600+ ZwQueryInformationTransactionManager(ptr long ptr long ptr) ChpeAutoZwQueryInformationTransactionManager
1749 stdcall -version=0x600+ ZwQueryInformationWorkerFactory(ptr long ptr long ptr) ChpeStubZwQueryInformationWorkerFactory
1750 stdcall ZwQueryInstallUILanguage(ptr) ChpeAutoZwQueryInstallUILanguage
1751 stdcall ZwQueryIntervalProfile(long ptr) ChpeAutoZwQueryIntervalProfile
1752 stdcall ZwQueryIoCompletion(long long ptr long ptr) ChpeAutoZwQueryIoCompletion
1753 stdcall ZwQueryKey(long long ptr long ptr) ChpeAutoZwQueryKey
1754 stdcall -version=0x600+ ZwQueryLicenseValue(ptr ptr ptr long ptr) ChpeAutoZwQueryLicenseValue
1755 stdcall ZwQueryMultipleValueKey(long ptr long ptr long ptr) ChpeAutoZwQueryMultipleValueKey
1756 stdcall ZwQueryMutant(long long ptr long ptr) ChpeAutoZwQueryMutant
1757 stdcall ZwQueryObject(long long long long long) ChpeAutoZwQueryObject
1758 stdcall ZwQueryOpenSubKeys(ptr ptr) ChpeAutoZwQueryOpenSubKeys
1759 stdcall ZwQueryOpenSubKeysEx(ptr long ptr ptr) ChpeAutoZwQueryOpenSubKeysEx
1760 stdcall ZwQueryPerformanceCounter(long long) ChpeAutoZwQueryPerformanceCounter
1761 stdcall ZwQueryPortInformationProcess() ChpeAutoZwQueryPortInformationProcess
1762 stdcall ZwQueryQuotaInformationFile(ptr ptr ptr long long ptr long ptr long) ChpeAutoZwQueryQuotaInformationFile
1763 stdcall ZwQuerySection(long long long long long) ChpeAutoZwQuerySection
1764 stdcall ZwQuerySecurityAttributesToken(ptr ptr long ptr long ptr) ChpeAutoZwQuerySecurityAttributesToken
1765 stdcall ZwQuerySecurityObject(long long long long long) ChpeAutoZwQuerySecurityObject
1766 stdcall ZwQuerySemaphore(long long long long long) ChpeAutoZwQuerySemaphore
1767 stdcall ZwQuerySymbolicLinkObject(long ptr ptr) ChpeAutoZwQuerySymbolicLinkObject
1768 stdcall ZwQuerySystemEnvironmentValue(ptr ptr long ptr) ChpeAutoZwQuerySystemEnvironmentValue
1769 stdcall ZwQuerySystemEnvironmentValueEx(ptr ptr ptr ptr ptr) ChpeAutoZwQuerySystemEnvironmentValueEx
1770 stdcall ZwQuerySystemInformation(long long long long) ChpeAutoZwQuerySystemInformation
1771 stdcall -version=0x601+ ZwQuerySystemInformationEx(long ptr long ptr long ptr) ChpeAutoZwQuerySystemInformationEx
1772 stdcall ZwQuerySystemTime(ptr) ChpeAutoZwQuerySystemTime
1773 stdcall ZwQueryTimer(ptr long ptr long ptr) ChpeAutoZwQueryTimer
1774 stdcall ZwQueryTimerResolution(long long long) ChpeAutoZwQueryTimerResolution
1775 stdcall ZwQueryValueKey(long ptr long ptr long ptr) ChpeAutoZwQueryValueKey
1776 stdcall ZwQueryVirtualMemory(long ptr long ptr long ptr) ChpeAutoZwQueryVirtualMemory
1777 stdcall ZwQueryVolumeInformationFile(long ptr ptr long long) ChpeAutoZwQueryVolumeInformationFile
1778 stdcall -version=0x602+ ZwQueryWnfStateData(ptr ptr ptr ptr ptr ptr) ChpeAutoZwQueryWnfStateData
1779 stdcall -version=0x602+ ZwQueryWnfStateNameInformation(ptr long ptr ptr long) ChpeAutoZwQueryWnfStateNameInformation
1780 stdcall ZwQueueApcThread(long ptr long long long) ChpeAutoZwQueueApcThread
1781 stdcall -version=0x601+ ZwQueueApcThreadEx(long long ptr long long long) ChpeAutoZwQueueApcThreadEx
1782 stdcall -version=0xA00+ ZwQueueApcThreadEx2(long long long ptr long long long) ChpeAutoZwQueueApcThreadEx2
1783 stdcall ZwRaiseException(ptr ptr long) ChpeAutoZwRaiseException
1784 stdcall ZwRaiseHardError(long long long ptr long ptr) ChpeAutoZwRaiseHardError
1785 stdcall ZwReadFile(long long ptr ptr ptr ptr long ptr ptr) ChpeAutoZwReadFile
1786 stdcall ZwReadFileScatter(long long ptr ptr ptr ptr long ptr ptr) ChpeAutoZwReadFileScatter
1787 stdcall -version=0x600+ ZwReadOnlyEnlistment(ptr ptr) ChpeAutoZwReadOnlyEnlistment
1788 stdcall ZwReadRequestData(ptr ptr long ptr long ptr) ChpeAutoZwReadRequestData
1789 stdcall ZwReadVirtualMemory(long ptr ptr long ptr) ChpeAutoZwReadVirtualMemory
1790 stdcall -version=0x600+ ZwRecoverEnlistment(ptr ptr) ChpeAutoZwRecoverEnlistment
1791 stdcall -version=0x600+ ZwRecoverResourceManager(ptr) ChpeAutoZwRecoverResourceManager
1792 stdcall -version=0x600+ ZwRecoverTransactionManager(ptr) ChpeAutoZwRecoverTransactionManager
1793 stdcall -version=0x600+ ZwRegisterProtocolAddressInformation(ptr ptr long ptr long) ChpeAutoZwRegisterProtocolAddressInformation
1794 stdcall ZwRegisterThreadTerminatePort(ptr) ChpeAutoZwRegisterThreadTerminatePort
1795 stdcall -version=0x600+ ZwReleaseCMFViewOwnership() ChpeStubZwReleaseCMFViewOwnership
1796 stdcall ZwReleaseKeyedEvent(ptr ptr long ptr) ChpeAutoZwReleaseKeyedEvent
1797 stdcall ZwReleaseMutant(long ptr) ChpeAutoZwReleaseMutant
1798 stdcall ZwReleaseSemaphore(long long ptr) ChpeAutoZwReleaseSemaphore
1799 stdcall -version=0x600+ ZwReleaseWorkerFactoryWorker(ptr) ChpeStubZwReleaseWorkerFactoryWorker
1800 stdcall ZwRemoveIoCompletion(ptr ptr ptr ptr ptr) ChpeAutoZwRemoveIoCompletion
1801 stdcall -version=0x600+ ZwRemoveIoCompletionEx(ptr ptr long ptr ptr long) ChpeAutoZwRemoveIoCompletionEx
1802 stdcall ZwRemoveProcessDebug(ptr ptr) ChpeAutoZwRemoveProcessDebug
1803 stdcall ZwRenameKey(ptr ptr) ChpeAutoZwRenameKey
1804 stdcall -version=0x600+ ZwRenameTransactionManager(ptr ptr) ChpeAutoZwRenameTransactionManager
1805 stdcall ZwReplaceKey(ptr long ptr) ChpeAutoZwReplaceKey
1806 stdcall -version=0x600+ ZwReplacePartitionUnit(wstr wstr long) ChpeStubZwReplacePartitionUnit
1807 stdcall ZwReplyPort(ptr ptr) ChpeAutoZwReplyPort
1808 stdcall ZwReplyWaitReceivePort(ptr ptr ptr ptr) ChpeAutoZwReplyWaitReceivePort
1809 stdcall ZwReplyWaitReceivePortEx(ptr ptr ptr ptr ptr) ChpeAutoZwReplyWaitReceivePortEx
1810 stdcall ZwReplyWaitReplyPort(ptr ptr) ChpeAutoZwReplyWaitReplyPort
1811 stdcall ZwRequestDeviceWakeup(ptr) ChpeAutoZwRequestDeviceWakeup
1812 stdcall ZwRequestPort(ptr ptr) ChpeAutoZwRequestPort
1813 stdcall ZwRequestWaitReplyPort(ptr ptr ptr) ChpeAutoZwRequestWaitReplyPort
1814 stdcall ZwRequestWakeupLatency(long) ChpeAutoZwRequestWakeupLatency
1815 stdcall ZwResetEvent(long ptr) ChpeAutoZwResetEvent
1816 stdcall ZwResetWriteWatch(long ptr long) ChpeAutoZwResetWriteWatch
1817 stdcall ZwRestoreKey(long long long) ChpeAutoZwRestoreKey
1818 stdcall ZwResumeProcess(ptr) ChpeAutoZwResumeProcess
1819 stdcall ZwResumeThread(long long) ChpeAutoZwResumeThread
1820 stdcall -version=0x600+ ZwRollbackComplete(ptr ptr) ChpeAutoZwRollbackComplete
1821 stdcall -version=0x600+ ZwRollbackEnlistment(ptr ptr) ChpeAutoZwRollbackEnlistment
1822 stdcall -version=0x600+ ZwRollbackTransaction(ptr long) ChpeAutoZwRollbackTransaction
1823 stdcall -version=0x600+ ZwRollforwardTransactionManager(ptr ptr) ChpeAutoZwRollforwardTransactionManager
1824 stdcall ZwSaveKey(long long) ChpeAutoZwSaveKey
1825 stdcall ZwSaveKeyEx(ptr ptr long) ChpeAutoZwSaveKeyEx
1826 stdcall ZwSaveMergedKeys(ptr ptr ptr) ChpeAutoZwSaveMergedKeys
1827 stdcall ZwSecureConnectPort(ptr ptr ptr ptr ptr ptr ptr ptr ptr) ChpeAutoZwSecureConnectPort
1828 stdcall ZwSerializeBoot() ChpeAutoZwSerializeBoot
1829 stdcall ZwSetBootEntryOrder(ptr ptr) ChpeAutoZwSetBootEntryOrder
1830 stdcall ZwSetBootOptions(ptr long) ChpeAutoZwSetBootOptions
1831 stdcall ZwSetCachedSigningLevel(long long ptr long ptr) ChpeAutoZwSetCachedSigningLevel
1832 stdcall ZwSetContextThread(long ptr) ChpeAutoZwSetContextThread
1833 stdcall ZwSetDebugFilterState(long long long) ChpeAutoZwSetDebugFilterState
1834 stdcall ZwSetDefaultHardErrorPort(ptr) ChpeAutoZwSetDefaultHardErrorPort
1835 stdcall ZwSetDefaultLocale(long long) ChpeAutoZwSetDefaultLocale
1836 stdcall ZwSetDefaultUILanguage(long) ChpeAutoZwSetDefaultUILanguage
1837 stdcall ZwSetDriverEntryOrder(ptr ptr) ChpeAutoZwSetDriverEntryOrder
1838 stdcall ZwSetEaFile(long ptr ptr long) ChpeAutoZwSetEaFile
1839 stdcall ZwSetEvent(long long) ChpeAutoZwSetEvent
1840 stdcall ZwSetEventBoostPriority(ptr) ChpeAutoZwSetEventBoostPriority
1841 stdcall ZwSetHighEventPair(ptr) ChpeAutoZwSetHighEventPair
1842 stdcall ZwSetHighWaitLowEventPair(ptr) ChpeAutoZwSetHighWaitLowEventPair
1843 stdcall ZwSetInformationDebugObject(ptr long ptr long ptr) ChpeAutoZwSetInformationDebugObject
1844 stdcall -version=0x600+ ZwSetInformationEnlistment(ptr long ptr long) ChpeAutoZwSetInformationEnlistment
1845 stdcall ZwSetInformationFile(long long long long long) ChpeAutoZwSetInformationFile
1846 stdcall ZwSetInformationJobObject(long long ptr long) ChpeAutoZwSetInformationJobObject
1847 stdcall ZwSetInformationKey(long long ptr long) ChpeAutoZwSetInformationKey
1848 stdcall ZwSetInformationObject(long long ptr long) ChpeAutoZwSetInformationObject
1849 stdcall ZwSetInformationProcess(long long long long) ChpeAutoZwSetInformationProcess
1850 stdcall -version=0x600+ ZwSetInformationResourceManager(ptr long ptr long) ChpeAutoZwSetInformationResourceManager
1851 stdcall ZwSetInformationThread(long long ptr long) ChpeAutoZwSetInformationThread
1852 stdcall ZwSetInformationToken(long long ptr long) ChpeAutoZwSetInformationToken
1853 stdcall -version=0x600+ ZwSetInformationTransaction(ptr long ptr long) ChpeAutoZwSetInformationTransaction
1854 stdcall -version=0x600+ ZwSetInformationTransactionManager(ptr long ptr long) ChpeAutoZwSetInformationTransactionManager
1855 stdcall ZwSetInformationVirtualMemory(ptr long ptr ptr ptr long) ChpeAutoZwSetInformationVirtualMemory
1856 stdcall -version=0x600+ ZwSetInformationWorkerFactory(ptr long ptr long) ChpeStubZwSetInformationWorkerFactory
1857 stdcall ZwSetIntervalProfile(long long) ChpeAutoZwSetIntervalProfile
1858 stdcall ZwSetIoCompletion(ptr long ptr long long) ChpeAutoZwSetIoCompletion
1859 stdcall -version=0x600+ ZwSetIoCompletionEx(ptr ptr long long long long) ChpeAutoZwSetIoCompletionEx
1860 stdcall ZwSetLdtEntries(long int64 long int64) ChpeAutoZwSetLdtEntries
1861 stdcall ZwSetLowEventPair(ptr) ChpeAutoZwSetLowEventPair
1862 stdcall ZwSetLowWaitHighEventPair(ptr) ChpeAutoZwSetLowWaitHighEventPair
1863 stdcall ZwSetQuotaInformationFile(ptr ptr ptr long) ChpeAutoZwSetQuotaInformationFile
1864 stdcall ZwSetSecurityObject(long long ptr) ChpeAutoZwSetSecurityObject
1865 stdcall ZwSetSystemEnvironmentValue(ptr ptr) ChpeAutoZwSetSystemEnvironmentValue
1866 stdcall ZwSetSystemEnvironmentValueEx(ptr ptr ptr ptr ptr) ChpeAutoZwSetSystemEnvironmentValueEx
1867 stdcall ZwSetSystemInformation(long ptr long) ChpeAutoZwSetSystemInformation
1868 stdcall ZwSetSystemPowerState(long long long) ChpeAutoZwSetSystemPowerState
1869 stdcall ZwSetSystemTime(ptr ptr) ChpeAutoZwSetSystemTime
1870 stdcall ZwSetThreadExecutionState(long ptr) ChpeAutoZwSetThreadExecutionState
1871 stdcall ZwSetTimer(long ptr ptr ptr long long ptr) ChpeAutoZwSetTimer
1872 stdcall ZwSetTimerEx(long long ptr long) ChpeAutoZwSetTimerEx
1873 stdcall ZwSetTimerResolution(long long ptr) ChpeAutoZwSetTimerResolution
1874 stdcall ZwSetUuidSeed(ptr) ChpeAutoZwSetUuidSeed
1875 stdcall ZwSetValueKey(long long long long long long) ChpeAutoZwSetValueKey
1876 stdcall ZwSetVolumeInformationFile(long ptr ptr long long) ChpeAutoZwSetVolumeInformationFile
1877 stdcall ZwShutdownSystem(long) ChpeAutoZwShutdownSystem
1878 stdcall -version=0x600+ ZwShutdownWorkerFactory(ptr ptr) ChpeStubZwShutdownWorkerFactory
1879 stdcall ZwSignalAndWaitForSingleObject(long long long ptr) ChpeAutoZwSignalAndWaitForSingleObject
1880 stdcall -version=0x600+ ZwSinglePhaseReject(ptr ptr) ChpeAutoZwSinglePhaseReject
1881 stdcall ZwStartProfile(ptr) ChpeAutoZwStartProfile
1882 stdcall ZwStopProfile(ptr) ChpeAutoZwStopProfile
1883 stdcall -version=0x602+ ZwSubscribeWnfStateChange(ptr long long ptr) ChpeAutoZwSubscribeWnfStateChange
1884 stdcall ZwSuspendProcess(ptr) ChpeAutoZwSuspendProcess
1885 stdcall ZwSuspendThread(long ptr) ChpeAutoZwSuspendThread
1886 stdcall ZwSystemDebugControl(long ptr long ptr long ptr) ChpeAutoZwSystemDebugControl
1887 stdcall ZwTerminateJobObject(ptr long) ChpeAutoZwTerminateJobObject
1888 stdcall ZwTerminateProcess(ptr long) ChpeAutoZwTerminateProcess
1889 stdcall ZwTerminateThread(ptr long) ChpeAutoZwTerminateThread
1890 stdcall ZwTestAlert() ChpeAutoZwTestAlert
1891 stdcall -version=0x600+ ZwThawRegistry() ChpeStubZwThawRegistry
1892 stdcall -version=0x600+ ZwThawTransactions() ChpeStubZwThawTransactions
1893 stdcall -version=0x600+ ZwTraceControl(long ptr long ptr long ptr) ChpeAutoZwTraceControl
1894 stdcall ZwTraceEvent(ptr long long ptr) ChpeAutoZwTraceEvent
1895 stdcall ZwTranslateFilePath(ptr long ptr long) ChpeAutoZwTranslateFilePath
1896 stdcall ZwUnloadDriver(ptr) ChpeAutoZwUnloadDriver
1897 stdcall ZwUnloadKey2(ptr long) ChpeAutoZwUnloadKey2
1898 stdcall ZwUnloadKey(long) ChpeAutoZwUnloadKey
1899 stdcall ZwUnloadKeyEx(ptr ptr) ChpeAutoZwUnloadKeyEx
1900 stdcall ZwUnlockFile(long ptr ptr ptr ptr) ChpeAutoZwUnlockFile
1901 stdcall ZwUnlockVirtualMemory(long ptr ptr long) ChpeAutoZwUnlockVirtualMemory
1902 stdcall ZwUnmapViewOfSection(long ptr) ChpeAutoZwUnmapViewOfSection
1903 stdcall ZwUnmapViewOfSectionEx(long ptr long) ChpeAutoZwUnmapViewOfSectionEx
1904 stdcall -version=0x602+ ZwUnsubscribeWnfStateChange(ptr) ChpeAutoZwUnsubscribeWnfStateChange
1905 stdcall -version=0x602+ ZwUpdateWnfStateData(ptr ptr long ptr ptr long long) ChpeAutoZwUpdateWnfStateData
1906 stdcall ZwVdmControl(long ptr) ChpeAutoZwVdmControl
1907 stdcall ZwWaitForDebugEvent(ptr long ptr ptr) ChpeAutoZwWaitForDebugEvent
1908 stdcall ZwWaitForKeyedEvent(ptr ptr long ptr) ChpeAutoZwWaitForKeyedEvent
1909 stdcall ZwWaitForAlertByThreadId(ptr ptr) ChpeAutoZwWaitForAlertByThreadId
1910 stdcall ZwWaitForMultipleObjects32(long ptr long long ptr) ChpeAutoZwWaitForMultipleObjects32
1911 stdcall ZwWaitForMultipleObjects(long ptr long long ptr) ChpeAutoZwWaitForMultipleObjects
1912 stdcall ZwWaitForSingleObject(long long long) ChpeAutoZwWaitForSingleObject
1913 stdcall -version=0x600+ ZwWaitForWorkViaWorkerFactory(ptr ptr long ptr ptr) ChpeStubZwWaitForWorkViaWorkerFactory
1914 stdcall ZwWaitHighEventPair(ptr) ChpeAutoZwWaitHighEventPair
1915 stdcall ZwWaitLowEventPair(ptr) ChpeAutoZwWaitLowEventPair
1916 stdcall -version=0x600+ ZwWorkerFactoryWorkerReady(ptr) ChpeStubZwWorkerFactoryWorkerReady
1917 stdcall ZwWriteFile(long long ptr ptr ptr ptr long ptr ptr) ChpeAutoZwWriteFile
1918 stdcall ZwWriteFileGather(long long ptr ptr ptr ptr long ptr ptr) ChpeAutoZwWriteFileGather
1919 stdcall ZwWriteRequestData(ptr ptr long ptr long ptr) ChpeAutoZwWriteRequestData
1920 stdcall ZwWriteVirtualMemory(long ptr ptr long ptr) ChpeAutoZwWriteVirtualMemory
1921 stdcall ZwYieldExecution() ChpeAutoZwYieldExecution
1924 cdecl __isascii(long) ChpeAuto__isascii
1925 cdecl __iscsym(long) ChpeAuto__iscsym
1926 cdecl __iscsymf(long) ChpeAuto__iscsymf
1927 cdecl -version=0x600+ __misaligned_access() ChpeStub__misaligned_access
1928 cdecl __toascii(long) ChpeAuto__toascii
1929 cdecl -ret64 _atoi64(str) ChpeAuto_atoi64
1931 extern _fltused ntdll._fltused
1932 cdecl _i64toa(double ptr long) ChpeAuto_i64toa
1933 cdecl _i64tow(double ptr long) ChpeAuto_i64tow
1934 cdecl _itoa(long ptr long) ChpeAuto_itoa
1935 cdecl _itow(long ptr long) ChpeAuto_itow
1938 cdecl _ltoa(long ptr long) ChpeAuto_ltoa
1939 cdecl _ltow(long ptr long) ChpeAuto_ltow
1940 cdecl _memccpy(ptr ptr long long) ChpeAuto_memccpy
1941 cdecl _memicmp(str str long) ChpeAuto_memicmp
1949 cdecl _splitpath(str ptr ptr ptr ptr) ChpeAuto_splitpath
1950 cdecl _strcmpi(str str) ChpeAuto_strcmpi
1951 cdecl _stricmp(str str) ChpeAuto_stricmp
1952 cdecl _strlwr(str) ChpeAuto_strlwr
1953 cdecl _strnicmp(str str long) ChpeAuto_strnicmp
1954 cdecl _strupr(str) ChpeAuto_strupr
1956 cdecl _ui64toa(double ptr long) ChpeAuto_ui64toa
1957 cdecl _ui64tow(double ptr long) ChpeAuto_ui64tow
1958 cdecl _ultoa(long ptr long) ChpeAuto_ultoa
1959 cdecl _ultow(long ptr long) ChpeAuto_ultow
1960 cdecl _vscwprintf(wstr ptr) ChpeAuto_vscwprintf
1961 cdecl _vsnprintf(ptr long str ptr) ChpeAuto_vsnprintf
1962 cdecl _vsnprintf_s(ptr long long str ptr) ChpeAuto_vsnprintf_s
1963 cdecl _vsnwprintf(ptr long wstr ptr) ChpeAuto_vsnwprintf
1964 cdecl _vsnwprintf_s(ptr long long wstr ptr) ChpeAuto_vsnwprintf_s
1965 cdecl -version=0x600+ _vswprintf(ptr wstr ptr) ChpeAuto_vswprintf
1966 cdecl _wcsicmp(wstr wstr) ChpeAuto_wcsicmp
1967 cdecl _wcslwr(wstr) ChpeAuto_wcslwr
1968 cdecl _wcsnicmp(wstr wstr long) ChpeAuto_wcsnicmp
1969 cdecl _wcstoui64(wstr ptr long) ChpeAuto_wcstoui64
1970 cdecl _wcsupr(wstr) ChpeAuto_wcsupr
1971 cdecl _wtoi(wstr) ChpeAuto_wtoi
1972 cdecl _wtoi64(wstr) ChpeAuto_wtoi64
1973 cdecl _wtol(wstr) ChpeAuto_wtol
1974 cdecl abs(long) ChpeAutoabs
1975 cdecl atan(double) ChpeAutoatan
1976 cdecl atan2(double double) ChpeAutoatan2
1977 cdecl atoi(str) ChpeAutoatoi
1978 cdecl atol(str) ChpeAutoatol
1980 cdecl ceil(double) ChpeAutoceil
1981 cdecl cos(double) ChpeAutocos
1982 cdecl fabs(double) ChpeAutofabs
1983 cdecl floor(double) ChpeAutofloor
1984 cdecl isalnum(long) ChpeAutoisalnum
1985 cdecl isalpha(long) ChpeAutoisalpha
1986 cdecl iscntrl(long) ChpeAutoiscntrl
1987 cdecl isdigit(long) ChpeAutoisdigit
1988 cdecl isgraph(long) ChpeAutoisgraph
1989 cdecl islower(long) ChpeAutoislower
1990 cdecl isprint(long) ChpeAutoisprint
1991 cdecl ispunct(long) ChpeAutoispunct
1992 cdecl isspace(long) ChpeAutoisspace
1993 cdecl isupper(long) ChpeAutoisupper
1994 cdecl iswalpha(long) ChpeAutoiswalpha
1995 cdecl iswctype(long long) ChpeAutoiswctype
1996 cdecl iswdigit(long) ChpeAutoiswdigit
1997 cdecl iswlower(long) ChpeAutoiswlower
1998 cdecl iswspace(long) ChpeAutoiswspace
1999 cdecl iswxdigit(long) ChpeAutoiswxdigit
2000 cdecl isxdigit(long) ChpeAutoisxdigit
2001 cdecl labs(long) ChpeAutolabs
2002 cdecl log(double) ChpeAutolog
2004 cdecl mbstowcs(ptr str long) ChpeAutombstowcs
2005 cdecl memchr(ptr long long) ChpeAutomemchr
2006 cdecl memcmp(ptr ptr long) ChpeAutomemcmp
2008 cdecl memmove(ptr ptr long) ChpeAutomemmove
2009 cdecl memset(ptr long long) ChpeAutomemset
2010 cdecl pow(double double) ChpeAutopow
2012 cdecl sin(double) ChpeAutosin
2014 cdecl sqrt(double) ChpeAutosqrt
2017 cdecl strcat(str str) ChpeAutostrcat
2018 cdecl strchr(str long) ChpeAutostrchr
2019 cdecl strcmp(str str) ChpeAutostrcmp
2020 cdecl strcpy(ptr str) ChpeAutostrcpy
2021 cdecl -version=0x600+ strcpy_s(ptr long str) ChpeAutostrcpy_s
2022 cdecl -version=0x600+ strcat_s(ptr long str) ChpeAutostrcat_s
2023 cdecl -version=0x600+ strncpy_s(ptr long str long) ChpeAutostrncpy_s
2024 cdecl strcspn(str str) ChpeAutostrcspn
2025 cdecl strlen(str) ChpeAutostrlen
2026 cdecl strncat(str str long) ChpeAutostrncat
2027 cdecl strncmp(str str long) ChpeAutostrncmp
2028 cdecl strncpy(ptr str long) ChpeAutostrncpy
2029 cdecl strpbrk(str str) ChpeAutostrpbrk
2030 cdecl strrchr(str long) ChpeAutostrrchr
2031 cdecl strspn(str str) ChpeAutostrspn
2032 cdecl strstr(str str) ChpeAutostrstr
2033 cdecl strtol(str ptr long) ChpeAutostrtol
2034 cdecl strtoul(str ptr long) ChpeAutostrtoul
2037 cdecl tan(double) ChpeAutotan
2038 cdecl tolower(long) ChpeAutotolower
2039 cdecl toupper(long) ChpeAutotoupper
2040 cdecl towlower(long) ChpeAutotowlower
2041 cdecl towupper(long) ChpeAutotowupper
2044 cdecl vsprintf(ptr str ptr) ChpeAutovsprintf
2045 cdecl wcscat(wstr wstr) ChpeAutowcscat
2046 cdecl wcschr(wstr long) ChpeAutowcschr
2047 cdecl wcscmp(wstr wstr) ChpeAutowcscmp
2048 cdecl wcscpy(ptr wstr) ChpeAutowcscpy
2049 cdecl wcscspn(wstr wstr) ChpeAutowcscspn
2050 cdecl wcslen(wstr) ChpeAutowcslen
2051 cdecl wcsncat(wstr wstr long) ChpeAutowcsncat
2052 cdecl wcsncmp(wstr wstr long) ChpeAutowcsncmp
2053 cdecl wcsncpy(ptr wstr long) ChpeAutowcsncpy
2054 cdecl wcsnlen(wstr long) ChpeAutowcsnlen
2055 cdecl wcspbrk(wstr wstr) ChpeAutowcspbrk
2056 cdecl wcsrchr(wstr long) ChpeAutowcsrchr
2057 cdecl wcsspn(wstr wstr) ChpeAutowcsspn
2058 cdecl wcsstr(wstr wstr) ChpeAutowcsstr
2059 cdecl wcstol(wstr ptr long) ChpeAutowcstol
2060 cdecl wcstombs(ptr ptr long) ChpeAutowcstombs
2061 cdecl wcstoul(wstr ptr long) ChpeAutowcstoul
2067 stdcall -version=0x602+ -ret64 RtlGetSystemTimePrecise() ChpeAutoRtlGetSystemTimePrecise
2069 fastcall RtlUshortByteSwap(long) ChpeAutoRtlUshortByteSwap
2070 fastcall RtlUlongByteSwap(long) ChpeAutoRtlUlongByteSwap
2071 fastcall -ret64 RtlUlonglongByteSwap(int64) ChpeAutoRtlUlonglongByteSwap
2072 stdcall RtlFillMemoryUlonglong(ptr long int64) ChpeAutoRtlFillMemoryUlonglong
2073 stdcall RtlEthernetAddressToStringA(ptr ptr) ChpeAutoRtlEthernetAddressToStringA
2074 stdcall RtlEthernetAddressToStringW(ptr ptr) ChpeAutoRtlEthernetAddressToStringW
2075 stdcall RtlEthernetStringToAddressA(str ptr ptr) ChpeAutoRtlEthernetStringToAddressA
2076 stdcall RtlEthernetStringToAddressW(wstr ptr ptr) ChpeAutoRtlEthernetStringToAddressW
2077 stdcall RtlCheckBootStatusIntegrity(ptr ptr) ChpeAutoRtlCheckBootStatusIntegrity
2078 stdcall RtlCheckSystemBootStatusIntegrity(ptr) ChpeAutoRtlCheckSystemBootStatusIntegrity
2079 stdcall RtlGetSystemBootStatus(long ptr long ptr) ChpeAutoRtlGetSystemBootStatus
2080 stdcall RtlRestoreBootStatusDefaults(ptr) ChpeAutoRtlRestoreBootStatusDefaults
2081 stdcall RtlRestoreSystemBootStatusDefaults() ChpeAutoRtlRestoreSystemBootStatusDefaults
2082 stdcall RtlSetSystemBootStatus(long ptr long ptr) ChpeAutoRtlSetSystemBootStatus
2083 stdcall RtlAllocateAndInitializeSidEx(ptr long ptr ptr) ChpeAutoRtlAllocateAndInitializeSidEx
2085 stdcall RtlIsPackageSid(ptr) ChpeAutoRtlIsPackageSid
2086 stdcall RtlLengthSidAsUnicodeString(ptr ptr) ChpeAutoRtlLengthSidAsUnicodeString
2087 stdcall RtlCrc32(ptr long long) ChpeAutoRtlCrc32
2088 stdcall RtlCrc64(ptr long int64) ChpeAutoRtlCrc64
2089 stdcall -version=0xa00+ RtlAreLongPathsEnabled() ChpeAutoRtlAreLongPathsEnabled
# END typed bridge wrappers
