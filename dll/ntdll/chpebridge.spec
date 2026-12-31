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
1901 cdecl __C_specific_handler(ptr long ptr ptr) ChpeCSpecificHandler
2047 stdcall ChpeDispatchExceptionNative(ptr ptr)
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
336 stdcall NtGetContextThread(long ptr) ChpeNtGetContextThread
342 stdcall -version=0x600+ NtGetNextThread(ptr ptr long long long ptr) ChpeAutoNtGetNextThread
371 stdcall NtMapViewOfSection(long long ptr long ptr ptr ptr long long long) ChpeAutoNtMapViewOfSection
372 stdcall NtMapViewOfSectionEx(long long ptr ptr ptr long long ptr long) ChpeNtMapViewOfSectionEx
377 stdcall NtNotifyChangeKey(ptr ptr ptr ptr ptr long long ptr long long) ChpeAutoNtNotifyChangeKey
378 stdcall NtNotifyChangeMultipleKeys(ptr long ptr ptr ptr ptr ptr long long ptr long long) ChpeAutoNtNotifyChangeMultipleKeys
383 stdcall NtOpenFile(ptr long ptr ptr long long) ChpeAutoNtOpenFile
420 stdcall NtQueryAttributesFile(ptr ptr) ChpeAutoNtQueryAttributesFile
418 stdcall NtProtectVirtualMemory(long ptr ptr long ptr) ChpeAutoNtProtectVirtualMemory
426 stdcall NtQueryDirectoryFile(long long ptr ptr ptr ptr long long long ptr long) ChpeAutoNtQueryDirectoryFile
436 stdcall NtQueryInformationFile(long ptr ptr long long) ChpeAutoNtQueryInformationFile
449 stdcall NtQueryKey(long long ptr long ptr) ChpeAutoNtQueryKey
268 stdcall NtCreateKey(ptr long ptr long ptr long ptr) ChpeAutoNtCreateKey
441 stdcall NtQueryInformationThread(long long ptr long ptr) ChpeAutoNtQueryInformationThread
439 stdcall NtQueryInformationProcess(ptr long ptr long ptr) ChpeAutoNtQueryInformationProcess
904 stdcall RtlFormatCurrentUserKeyPath(ptr) ChpeRtlFormatCurrentUserKeyPath
915 stdcall RtlFreeUnicodeString(ptr) ChpeRtlFreeUnicodeString
386 stdcall NtOpenKey(ptr long ptr) ChpeAutoNtOpenKey
852 stdcall NtOpenKeyEx(ptr long ptr long) ChpeAutoNtOpenKeyEx
471 stdcall NtQueryValueKey(long ptr long ptr long ptr) ChpeAutoNtQueryValueKey
569 stdcall NtSetValueKey(long ptr long long ptr long) ChpeAutoNtSetValueKey
303 stdcall NtDeleteKey(long) ChpeAutoNtDeleteKey
306 stdcall NtDeleteValueKey(long ptr) ChpeAutoNtDeleteValueKey
315 stdcall NtEnumerateKey(long long long ptr long ptr) ChpeAutoNtEnumerateKey
318 stdcall NtEnumerateValueKey(long long long ptr long ptr) ChpeAutoNtEnumerateValueKey
327 stdcall NtFlushKey(long) ChpeAutoNtFlushKey
263 stdcall NtCreateWaitCompletionPacket(ptr long ptr) ChpeAutoNtCreateWaitCompletionPacket
264 stdcall NtAssociateWaitCompletionPacket(long long long ptr ptr long long ptr) ChpeAutoNtAssociateWaitCompletionPacket
265 stdcall NtCancelWaitCompletionPacket(long long) ChpeAutoNtCancelWaitCompletionPacket
473 stdcall NtQueryVolumeInformationFile(long ptr ptr long long) ChpeAutoNtQueryVolumeInformationFile
453 stdcall NtQueryObject(long long long long long) ChpeAutoNtQueryObject
466 stdcall NtQuerySystemInformation(long ptr long ptr) ChpeAutoNtQuerySystemInformation
953 stdcall RtlGetNativeSystemInformation(long ptr long ptr) ChpeRtlGetNativeSystemInformation
472 stdcall NtQueryVirtualMemory(long ptr long ptr long ptr) ChpeAutoNtQueryVirtualMemory
479 stdcall NtRaiseException(ptr ptr long) ChpeNtRaiseException
481 stdcall NtReadFile(long long ptr ptr ptr ptr long ptr ptr) ChpeAutoNtReadFile
485 stdcall NtReadVirtualMemory(long ptr ptr long ptr) ChpeAutoNtReadVirtualMemory
526 stdcall NtSetContextThread(long ptr) ChpeNtSetContextThread
578 stdcall NtSuspendProcess(ptr) ChpeAutoNtSuspendProcess
579 stdcall NtSuspendThread(ptr ptr) ChpeAutoNtSuspendThread
515 stdcall NtResumeThread(ptr ptr) ChpeAutoNtResumeThread
582 stdcall NtTerminateProcess(long long) ChpeAutoNtTerminateProcess
583 stdcall NtTerminateThread(long long) ChpeAutoNtTerminateThread
596 stdcall NtUnmapViewOfSection(long ptr) ChpeAutoNtUnmapViewOfSection
597 stdcall NtUnmapViewOfSectionEx(long ptr long) ChpeNtUnmapViewOfSectionEx
603 stdcall NtWaitForAlertByThreadId(ptr ptr) ChpeAutoNtWaitForAlertByThreadId
611 stdcall NtWriteFile(long long ptr ptr ptr ptr long ptr ptr) ChpeAutoNtWriteFile
614 stdcall NtWriteVirtualMemory(long ptr ptr long ptr) ChpeAutoNtWriteVirtualMemory
649 stdcall RtlAddFunctionTable(ptr long long) ChpeRtlAddFunctionTable
650 stdcall RtlAddGrowableFunctionTable(ptr ptr long long long long) ChpeRtlAddGrowableFunctionTable
656 stdcall RtlAddVectoredContinueHandler(long ptr) ChpeRtlAddVectoredContinueHandler
657 stdcall RtlAddVectoredExceptionHandler(long ptr) ChpeRtlAddVectoredExceptionHandler
663 stdcall RtlAllocateHeap(ptr long ptr) ChpeRtlAllocateHeap
926 stdcall RtlGetCurrentPeb() ChpeRtlGetCurrentPeb
960 stdcall RtlGetProcessHeaps(long ptr) ChpeRtlGetProcessHeaps
1146 stdcall RtlQueryEnvironmentVariable(ptr ptr long ptr long ptr) ChpeRtlQueryEnvironmentVariable
627 stdcall RtlAcquirePrivilege(ptr long long ptr) ChpeRtlAcquirePrivilege
630 stdcall RtlAcquireSRWLockExclusive(ptr) ChpeRtlAcquireSRWLockExclusive
631 stdcall RtlAcquireSRWLockShared(ptr) ChpeRtlAcquireSRWLockShared
685 stdcall RtlCaptureContext(ptr) ChpeRtlCaptureContextX64
686 stdcall RtlCaptureStackBackTrace(long long ptr ptr) ChpeRtlCaptureStackBackTrace
702 stdcall RtlCompareMemory(ptr ptr long) ChpeRtlCompareMemory
705 stdcall RtlCompareUnicodeString(ptr ptr long) ChpeRtlCompareUnicodeString
734 stdcall RtlCopyUnicodeString(ptr ptr) ChpeRtlCopyUnicodeString
779 stdcall RtlDecodePointer(ptr) ChpeRtlDecodePointer
780 stdcall RtlDecodeSystemPointer(ptr) ChpeRtlDecodeSystemPointer
790 stdcall RtlDeleteCriticalSection(ptr) ChpeRtlDeleteCriticalSection
793 cdecl RtlDeleteFunctionTable(ptr) ChpeRtlDeleteFunctionTable
794 stdcall RtlDeleteGrowableFunctionTable(ptr) ChpeRtlDeleteGrowableFunctionTable
834 stdcall RtlEnterCriticalSection(ptr) ChpeRtlEnterCriticalSection
832 stdcall RtlEncodePointer(ptr) ChpeRtlEncodePointer
833 stdcall RtlEncodeSystemPointer(ptr) ChpeRtlEncodeSystemPointer
872 stdcall RtlExitUserThread(long) ChpeRtlExitUserThread
877 stdcall RtlFillMemory(ptr long long) ChpeRtlFillMemory
899 stdcall RtlFlsAlloc(ptr ptr) ChpeRtlFlsAlloc
900 stdcall RtlFlsFree(long) ChpeRtlFlsFree
901 stdcall RtlFlsGetValue(long ptr) ChpeRtlFlsGetValue
902 stdcall RtlFlsSetValue(long ptr) ChpeRtlFlsSetValue
910 stdcall RtlFreeHeap(long long long) ChpeRtlFreeHeap
944 stdcall RtlGetFunctionTableListHead() ChpeRtlGetFunctionTableListHead
947 stdcall RtlGetLastNtStatus() ChpeRtlGetLastNtStatus
948 stdcall RtlGetLastWin32Error() ChpeRtlGetLastWin32Error
2065 stdcall -version=0x601+ RtlSetSearchPathMode(long) ChpeRtlSetSearchPathMode
927 stdcall RtlGetCurrentProcessorNumber() ChpeRtlGetCurrentProcessorNumber
928 stdcall -version=0x601+ RtlGetCurrentProcessorNumberEx(ptr) ChpeRtlGetCurrentProcessorNumberEx
961 stdcall -version=0x600+ RtlGetProductInfo(long long long long ptr) ChpeRtlGetProductInfo
975 stdcall RtlGetVersion(ptr) ChpeRtlGetVersion
1027 stdcall RtlGrowFunctionTable(ptr long) ChpeRtlGrowFunctionTable
1000 stdcall RtlInitUnicodeString(ptr wstr) ChpeRtlInitUnicodeString
1005 stdcall -version=0x600+ RtlInitializeConditionVariable(ptr) ChpeRtlInitializeConditionVariable
1007 stdcall RtlInitializeCriticalSection(ptr) ChpeRtlInitializeCriticalSection
1018 stdcall RtlInitializeSListHead(ptr) ChpeRtlInitializeSListHead
1019 stdcall -version=0x600+ RtlInitializeSRWLock(ptr) ChpeRtlInitializeSRWLock
1026 cdecl RtlInstallFunctionTableCallback(double double long ptr ptr ptr) ChpeRtlInstallFunctionTableCallback
1031 stdcall RtlInterlockedFlushSList(ptr) ChpeRtlInterlockedFlushSList
1032 stdcall RtlInterlockedPopEntrySList(ptr) ChpeRtlInterlockedPopEntrySList
1033 stdcall RtlInterlockedPushEntrySList(ptr ptr) ChpeRtlInterlockedPushEntrySList
1034 stdcall RtlInterlockedPushListSList(ptr ptr ptr long) ChpeRtlInterlockedPushListSList
1035 stdcall -version=0x602+ RtlInterlockedPushListSListEx(ptr ptr ptr long) ChpeRtlInterlockedPushListSListEx
1067 stdcall RtlIsProcessorFeaturePresent(long) ChpeRtlIsProcessorFeaturePresent
1077 stdcall RtlLeaveCriticalSection(ptr) ChpeRtlLeaveCriticalSection
1099 stdcall RtlLookupFunctionEntry(long ptr ptr) ChpeRtlLookupFunctionEntry
1100 stdcall RtlLookupFunctionTable(int64 ptr ptr) ChpeRtlLookupFunctionTable
1090 stdcall -version=0xA00+ RtlLogUnexpectedCodepath(ptr) ChpeRtlLogUnexpectedCodepath
1104 stdcall RtlMoveMemory(ptr ptr long) ChpeRtlMoveMemory
1118 stdcall RtlNtStatusToDosError(long) ChpeRtlNtStatusToDosError
1131 stdcall RtlPcToFileHeader(ptr ptr) ChpeRtlPcToFileHeader
1143 stdcall RtlQueryDepthSList(ptr) ChpeRtlQueryDepthSList
1167 stdcall -norelay RtlRaiseException(ptr) ChpeRtlRaiseException
1168 stdcall RtlRaiseStatus(long) ChpeRtlRaiseStatus
1169 stdcall RtlRandom(ptr) ChpeRtlRandom
1173 stdcall RtlReAllocateHeap(long long ptr long) ChpeRtlReAllocateHeap
1186 stdcall RtlReleasePrivilege(ptr) ChpeRtlReleasePrivilege
1189 stdcall RtlReleaseSRWLockExclusive(ptr) ChpeRtlReleaseSRWLockExclusive
1190 stdcall RtlReleaseSRWLockShared(ptr) ChpeRtlReleaseSRWLockShared
1193 stdcall RtlRemoveVectoredContinueHandler(ptr) ChpeRtlRemoveVectoredContinueHandler
1194 stdcall RtlRemoveVectoredExceptionHandler(ptr) ChpeRtlRemoveVectoredExceptionHandler
1201 stdcall RtlRestoreContext(ptr ptr) ChpeRtlRestoreContext
1202 stdcall RtlRestoreLastWin32Error(long) ChpeRtlRestoreLastWin32Error
1209 stdcall -version=0x600+ RtlRunOnceExecuteOnce(ptr ptr ptr ptr) ChpeRtlRunOnceExecuteOnce
1210 stdcall -version=0x600+ RtlRunOnceInitialize(ptr) ChpeRtlRunOnceInitialize
1264 stdcall RtlSizeHeap(long long ptr) ChpeRtlSizeHeap
1222 stdcall RtlSetCriticalSectionSpinCount(ptr long) ChpeRtlSetCriticalSectionSpinCount
1236 stdcall RtlSetLastWin32Error(long) ChpeRtlSetLastWin32Error
1291 stdcall RtlTryAcquireSRWLockExclusive(ptr) ChpeRtlTryAcquireSRWLockExclusive
1292 stdcall RtlTryAcquireSRWLockShared(ptr) ChpeRtlTryAcquireSRWLockShared
1293 stdcall RtlTryEnterCriticalSection(ptr) ChpeRtlTryEnterCriticalSection
1299 stdcall -version=0x601+ RtlUTF8ToUnicodeN(ptr long ptr str long) ChpeRtlUTF8ToUnicodeN
1317 stdcall RtlUnwind(ptr ptr ptr ptr) ChpeRtlUnwind
1318 stdcall RtlUnwindEx(ptr ptr ptr ptr ptr ptr) ChpeRtlUnwindEx
1342 stdcall RtlVirtualUnwind(long int64 int64 ptr ptr ptr ptr ptr) ChpeRtlVirtualUnwind
1344 stdcall -version=0x602+ RtlWaitOnAddress(ptr ptr long ptr) ChpeRtlWaitOnAddress
1346 stdcall -version=0x602+ RtlWakeAddressAll(ptr) ChpeRtlWakeAddressAll
1347 stdcall -version=0x602+ RtlWakeAddressSingle(ptr) ChpeRtlWakeAddressSingle
1345 stdcall RtlWakeAllConditionVariable(ptr) ChpeRtlWakeAllConditionVariable
1348 stdcall RtlWakeConditionVariable(ptr) ChpeRtlWakeConditionVariable
1373 stdcall RtlZeroMemory(ptr long) ChpeRtlZeroMemory
1427 stdcall -version=0x600+ TpCallbackLeaveCriticalSectionOnCompletion(ptr ptr) ChpeTpCallbackLeaveCriticalSectionOnCompletion
1429 stdcall -version=0x600+ TpCallbackReleaseMutexOnCompletion(ptr ptr) ChpeTpCallbackReleaseMutexOnCompletion
1430 stdcall -version=0x600+ TpCallbackReleaseSemaphoreOnCompletion(ptr ptr long) ChpeTpCallbackReleaseSemaphoreOnCompletion
1433 stdcall -version=0x600+ TpCallbackSetEventOnCompletion(ptr ptr) ChpeTpCallbackSetEventOnCompletion
1434 stdcall -version=0x600+ TpCallbackUnloadDllOnCompletion(ptr ptr) ChpeTpCallbackUnloadDllOnCompletion
1435 stdcall -version=0x600+ TpCancelAsyncIoOperation(ptr) ChpeTpCancelAsyncIoOperation
1440 stdcall -version=0x600+ TpDisassociateCallback(ptr) ChpeTpDisassociateCallback
1441 stdcall -version=0x600+ TpIsTimerSet(ptr) ChpeTpIsTimerSet
1442 stdcall -version=0x600+ TpPostWork(ptr) ChpeTpPostWork
1445 stdcall -version=0x600+ TpReleaseCleanupGroup(ptr) ChpeTpReleaseCleanupGroup
1446 stdcall -version=0x600+ TpReleaseCleanupGroupMembers(ptr long ptr) ChpeTpReleaseCleanupGroupMembers
1447 stdcall -version=0x600+ TpReleaseIoCompletion(ptr) ChpeTpReleaseIoCompletion
1448 stdcall -version=0x600+ TpReleasePool(ptr) ChpeTpReleasePool
1449 stdcall TpReleaseTimer(ptr) ChpeTpReleaseTimer
1450 stdcall TpReleaseWait(ptr) ChpeTpReleaseWait
1451 stdcall -version=0x600+ TpReleaseWork(ptr) ChpeTpReleaseWork
1452 stdcall -version=0x600+ TpSetPoolMaxThreads(ptr long) ChpeTpSetPoolMaxThreads
1453 stdcall -version=0x600+ TpSetPoolMinThreads(ptr long) ChpeTpSetPoolMinThreads
1455 stdcall TpSetTimer(ptr ptr long long) ChpeTpSetTimer
1456 stdcall -version=0x602+ TpSetTimerEx(ptr ptr long long) ChpeTpSetTimerEx
1457 stdcall TpSetWait(ptr long ptr) ChpeTpSetWait
1458 stdcall -version=0x602+ TpSetWaitEx(ptr long ptr ptr) ChpeTpSetWaitEx
1460 stdcall -version=0x600+ TpStartAsyncIoOperation(ptr) ChpeTpStartAsyncIoOperation
1462 stdcall -version=0x600+ TpWaitForIoCompletion(ptr long) ChpeTpWaitForIoCompletion
1463 stdcall TpWaitForTimer(ptr long) ChpeTpWaitForTimer
1464 stdcall -version=0x600+ TpWaitForWait(ptr long) ChpeTpWaitForWait
1465 stdcall -version=0x600+ TpWaitForWork(ptr long) ChpeTpWaitForWork
1466 stdcall -ret64 VerSetConditionMask(double long long) ChpeVerSetConditionMask
1923 varargs _snprintf(ptr long str) ChpeSnprintf
1925 varargs _snwprintf(ptr long wstr) ChpeSnwprintf
1934 varargs _swprintf(ptr wstr) ChpeSwprintf
1992 varargs sprintf(ptr str) ChpeSprintf
2014 varargs swprintf(ptr wstr) ChpeSwprintf
1924 varargs _snprintf_s(ptr long long str) ChpeSnprintf_s
1926 varargs _snwprintf_s(ptr long long wstr) ChpeSnwprintf_s
1902 cdecl __chkstk() ChpeChkStk
1916 cdecl _local_unwind(ptr ptr) ChpeLocalUnwind
1986 cdecl memcpy(ptr ptr long) ChpeMemcpy
2048 stdcall ChpeEmulationDispatch(ptr)
2049 cdecl __chkstk_arm64ec()
1362 stdcall RtlWow64GetThreadSelectorEntry(ptr ptr long ptr) ChpeRtlWow64GetThreadSelectorEntry

285 stdcall NtCreateThread(ptr long ptr long ptr ptr ptr long) ChpeNtCreateThread
335 stdcall NtFsControlFile(long long ptr ptr ptr long ptr long ptr long) ChpeAutoNtFsControlFile
565 stdcall NtSetTimer(long ptr ptr ptr long long ptr) ChpeAutoNtSetTimer
770 stdcall RtlCreateUserThread(long ptr long long ptr ptr ptr ptr ptr) ChpeRtlCreateUserThread
782 stdcall RtlDecompressFragment(long ptr long ptr long long ptr ptr) ChpeRtlDecompressFragment
918 stdcall RtlGenerate8dot3Name(ptr long ptr ptr) ChpeRtlGenerate8dot3Name
950 stdcall RtlGetLengthWithoutLastFullDosOrNtPathElement(long ptr ptr) ChpeRtlGetLengthWithoutLastFullDosOrNtPathElement
971 stdcall RtlGetUnloadEventTrace() ChpeRtlGetUnloadEventTrace
1166 stdcall RtlQueueWorkItem(ptr ptr long) ChpeRtlQueueWorkItem
1181 stdcall RtlRegisterWait(ptr ptr ptr ptr long long) ChpeRtlRegisterWait
1375 stdcall RtlpApplyLengthFunction(long long ptr ptr) ChpeRtlpApplyLengthFunction
2021 stdcall vDbgPrintEx(long long str ptr) ChpevDbgPrintEx
2022 stdcall vDbgPrintExWithPrefix(str long long str ptr) ChpevDbgPrintExWithPrefix
851 stdcall LdrGetDllFullName(ptr ptr) ChpeLdrGetDllFullName
888 stdcall RtlFindExportedRoutineByName(ptr str) ChpeRtlFindExportedRoutineByName
854 stdcall RtlIsEcCode(ptr) ChpeRtlIsEcCode
932 stdcall -version=0x600+ RtlGetEnabledExtendedFeatures(int64) ChpeRtlGetEnabledExtendedFeatures
863 stdcall RtlLocateExtendedFeature(ptr long ptr) ChpeRtlLocateExtendedFeature
864 stdcall RtlLocateExtendedFeature2(ptr long ptr ptr) ChpeRtlLocateExtendedFeature2
866 stdcall RtlQueryPerformanceCounter(ptr) ChpeRtlQueryPerformanceCounter
867 stdcall RtlQueryPerformanceFrequency(ptr) ChpeRtlQueryPerformanceFrequency
869 stdcall RtlQuerySystemTime(ptr) ChpeRtlQuerySystemTime
870 stdcall RtlSystemTimeToTimeFields(ptr ptr) ChpeRtlSystemTimeToTimeFields
43 varargs DbgPrintReturnControlC(str) ChpeDbgPrintReturnControlC
57 stdcall DbgUserBreakPoint() ChpeDbgUserBreakPoint
90 varargs EtwTraceMessage(int64 long ptr long) ChpeEtwTraceMessage
1333 stdcall RtlUserThreadStart(long long) ntdll.RtlUserThreadStart
1994 varargs sscanf(str str) ChpeSscanf
2041 cdecl ChpeVsscanf(str str ptr) ChpeAutoVsscanf
1995 varargs sscanf_s(str str) ChpeSscanf_s
2015 varargs swscanf_s(wstr wstr) ChpeSwscanf_s
1927 varargs _snwscanf_s(wstr long wstr) ChpeSnwscanf_s
2042 cdecl ChpeVsscanf_s(str str ptr) ChpeAutoVsscanf_s
2043 cdecl ChpeVswscanf_s(wstr wstr ptr) ChpeAutoVswscanf_s
2044 cdecl ChpeVsnwscanf_s(wstr long wstr ptr) ChpeAutoVsnwscanf_s
2045 stdcall ChpeVDbgPrintReturnControlC(str ptr) ChpeAutoVDbgPrintReturnControlC
1909 cdecl -private _errno() ChpeErrno
1915 cdecl _lfind(ptr ptr ptr long ptr) ChpeLfind
1958 cdecl bsearch(ptr ptr long long ptr) ChpeBsearch
1990 cdecl qsort(ptr long long ptr) ChpeQsort
1921 cdecl _setjmp(ptr ptr) ChpeSetJmpX64
1922 cdecl _setjmpex(ptr ptr) ChpeSetJmpX64
1982 cdecl longjmp(ptr long) ChpeLongJmp
994 stdcall RtlInitMemoryStream(ptr) ChpeAutoRtlInitMemoryStream
996 stdcall RtlInitOutOfProcessMemoryStream(ptr) ChpeAutoRtlInitOutOfProcessMemoryStream
1183 stdcall RtlReleaseMemoryStream(ptr) ChpeAutoRtlReleaseMemoryStream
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
154 stdcall -version=0x600+ LdrResFindResourceDirectory(ptr long long ptr ptr ptr long ptr) ChpeAutoLdrResFindResourceDirectory
155 stdcall -version=0x600+ LdrResRelease(ptr ptr long long) ChpeStubLdrResRelease
156 stdcall -version=0x600+ LdrResSearchResource(wstr wstr long long long ptr long long) ChpeStubLdrResSearchResource
157 stdcall LdrSetAppCompatDllRedirectionCallback(long ptr ptr) ChpeAutoLdrSetAppCompatDllRedirectionCallback
158 stdcall -version=0x600+ LdrSetDefaultDllDirectories(long) ChpeAutoLdrSetDefaultDllDirectories
159 stdcall -version=0x600+ LdrSetDllDirectory(ptr) ChpeAutoLdrSetDllDirectory
160 stdcall LdrSetDllManifestProber(ptr) ChpeAutoLdrSetDllManifestProber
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
337 stdcall NtGetCurrentProcessorNumber() ChpeAutoNtGetCurrentProcessorNumber
338 stdcall -version=0xA00+ NtGetCurrentProcessorNumberEx(ptr) ChpeAutoNtGetCurrentProcessorNumberEx
339 stdcall NtGetDevicePowerState(ptr ptr) ChpeAutoNtGetDevicePowerState
340 stdcall -version=0x600+ NtGetMUIRegistryInfo(long ptr ptr) ChpeStubNtGetMUIRegistryInfo
341 stdcall -version=0x600+ NtGetNextProcess(long long long long ptr) ChpeStubNtGetNextProcess
343 stdcall -version=0x600+ NtGetNlsSectionPtr(long long ptr ptr ptr) ChpeAutoNtGetNlsSectionPtr
344 stdcall -version=0x600+ NtGetNotificationResourceManager(ptr ptr long ptr ptr long ptr) ChpeAutoNtGetNotificationResourceManager
345 stdcall NtGetPlugPlayEvent(long long ptr long) ChpeAutoNtGetPlugPlayEvent
346 stdcall NtGetTickCount() ChpeAutoNtGetTickCount
347 stdcall NtGetWriteWatch(long long ptr long ptr ptr ptr) ChpeAutoNtGetWriteWatch
348 stdcall NtImpersonateAnonymousToken(ptr) ChpeAutoNtImpersonateAnonymousToken
349 stdcall NtImpersonateClientOfPort(ptr ptr) ChpeAutoNtImpersonateClientOfPort
350 stdcall NtImpersonateThread(ptr ptr ptr) ChpeAutoNtImpersonateThread
351 stdcall -version=0x600+ NtInitializeNlsFiles(ptr ptr ptr) ChpeAutoNtInitializeNlsFiles
352 stdcall NtInitializeRegistry(long) ChpeAutoNtInitializeRegistry
353 stdcall NtInitiatePowerAction(long long long long) ChpeAutoNtInitiatePowerAction
354 stdcall NtIsProcessInJob(long long) ChpeAutoNtIsProcessInJob
355 stdcall NtIsSystemResumeAutomatic() ChpeAutoNtIsSystemResumeAutomatic
356 stdcall -version=0x600+ NtIsUILanguageComitted() ChpeStubNtIsUILanguageComitted
357 stdcall NtListenPort(ptr ptr) ChpeAutoNtListenPort
358 stdcall NtLoadDriver(ptr) ChpeAutoNtLoadDriver
359 stdcall NtLoadKey2(ptr ptr long) ChpeAutoNtLoadKey2
360 stdcall NtLoadKey(ptr ptr) ChpeAutoNtLoadKey
361 stdcall NtLoadKeyEx(ptr ptr long ptr ptr long ptr ptr) ChpeAutoNtLoadKeyEx
362 stdcall NtLockFile(long long ptr ptr ptr ptr ptr ptr long long) ChpeAutoNtLockFile
363 stdcall NtLockProductActivationKeys(ptr ptr) ChpeAutoNtLockProductActivationKeys
364 stdcall NtLockRegistryKey(ptr) ChpeAutoNtLockRegistryKey
365 stdcall NtLockVirtualMemory(long ptr ptr long) ChpeAutoNtLockVirtualMemory
366 stdcall NtMakePermanentObject(ptr) ChpeAutoNtMakePermanentObject
367 stdcall NtMakeTemporaryObject(long) ChpeAutoNtMakeTemporaryObject
368 stdcall -version=0x600+ NtMapCMFModule(long long ptr ptr ptr ptr) ChpeStubNtMapCMFModule
369 stdcall NtMapUserPhysicalPages(ptr ptr ptr) ChpeAutoNtMapUserPhysicalPages
370 stdcall NtMapUserPhysicalPagesScatter(ptr ptr ptr) ChpeAutoNtMapUserPhysicalPagesScatter
373 stdcall NtModifyBootEntry(ptr) ChpeAutoNtModifyBootEntry
374 stdcall NtModifyDriverEntry(ptr) ChpeAutoNtModifyDriverEntry
375 stdcall NtNotifyChangeDirectoryFile(long long ptr ptr ptr ptr long long long) ChpeAutoNtNotifyChangeDirectoryFile
376 stdcall NtNotifyChangeDirectoryFileEx(long long ptr ptr ptr ptr long long long long) ChpeAutoNtNotifyChangeDirectoryFileEx
379 stdcall NtOpenDirectoryObject(long long long) ChpeAutoNtOpenDirectoryObject
380 stdcall -version=0x600+ NtOpenEnlistment(ptr long ptr ptr ptr) ChpeAutoNtOpenEnlistment
381 stdcall NtOpenEvent(long long long) ChpeAutoNtOpenEvent
382 stdcall NtOpenEventPair(ptr long ptr) ChpeAutoNtOpenEventPair
384 stdcall NtOpenIoCompletion(ptr long ptr) ChpeAutoNtOpenIoCompletion
385 stdcall NtOpenJobObject(ptr long ptr) ChpeAutoNtOpenJobObject
387 stdcall -version=0x600+ NtOpenKeyTransacted(ptr long ptr ptr) ChpeAutoNtOpenKeyTransacted
388 stdcall -version=0x600+ NtOpenKeyTransactedEx(ptr long ptr long ptr) ChpeAutoNtOpenKeyTransactedEx
389 stdcall NtOpenKeyedEvent(ptr long ptr) ChpeAutoNtOpenKeyedEvent
390 stdcall NtOpenMutant(ptr long ptr) ChpeAutoNtOpenMutant
391 stdcall NtOpenObjectAuditAlarm(ptr ptr ptr ptr ptr ptr long long ptr long long ptr) ChpeAutoNtOpenObjectAuditAlarm
392 stdcall -version=0x600+ NtOpenPrivateNamespace(ptr long ptr ptr) ChpeAutoNtOpenPrivateNamespace
393 stdcall NtOpenProcess(ptr long ptr ptr) ChpeAutoNtOpenProcess
394 stdcall NtOpenProcessToken(long long ptr) ChpeAutoNtOpenProcessToken
395 stdcall NtOpenProcessTokenEx(long long long ptr) ChpeAutoNtOpenProcessTokenEx
396 stdcall -version=0x600+ NtOpenResourceManager(ptr long ptr ptr ptr) ChpeAutoNtOpenResourceManager
397 stdcall NtOpenSection(ptr long ptr) ChpeAutoNtOpenSection
398 stdcall NtOpenSemaphore(long long ptr) ChpeAutoNtOpenSemaphore
399 stdcall -version=0x600+ NtOpenSession(ptr long ptr) ChpeStubNtOpenSession
400 stdcall NtOpenSymbolicLinkObject(ptr long ptr) ChpeAutoNtOpenSymbolicLinkObject
401 stdcall NtOpenThread(ptr long ptr ptr) ChpeAutoNtOpenThread
402 stdcall NtOpenThreadToken(long long long ptr) ChpeAutoNtOpenThreadToken
403 stdcall NtOpenThreadTokenEx(long long long long ptr) ChpeAutoNtOpenThreadTokenEx
404 stdcall NtOpenTimer(ptr long ptr) ChpeAutoNtOpenTimer
405 stdcall -version=0x600+ NtOpenTransaction(ptr long ptr ptr ptr) ChpeAutoNtOpenTransaction
406 stdcall -version=0x600+ NtOpenTransactionManager(ptr long ptr ptr ptr long) ChpeAutoNtOpenTransactionManager
407 stdcall NtPlugPlayControl(ptr ptr long) ChpeAutoNtPlugPlayControl
408 stdcall NtPowerInformation(long ptr long ptr long) ChpeAutoNtPowerInformation
409 stdcall -version=0x600+ NtPrePrepareComplete(ptr ptr) ChpeAutoNtPrePrepareComplete
410 stdcall -version=0x600+ NtPrePrepareEnlistment(ptr ptr) ChpeAutoNtPrePrepareEnlistment
411 stdcall -version=0x600+ NtPrepareComplete(ptr ptr) ChpeAutoNtPrepareComplete
412 stdcall -version=0x600+ NtPrepareEnlistment(ptr ptr) ChpeAutoNtPrepareEnlistment
413 stdcall NtPrivilegeCheck(ptr ptr ptr) ChpeAutoNtPrivilegeCheck
414 stdcall NtPrivilegeObjectAuditAlarm(ptr ptr ptr long ptr long) ChpeAutoNtPrivilegeObjectAuditAlarm
415 stdcall NtPrivilegedServiceAuditAlarm(ptr ptr ptr ptr long) ChpeAutoNtPrivilegedServiceAuditAlarm
416 stdcall -version=0x600+ NtPropagationComplete(ptr long long ptr) ChpeAutoNtPropagationComplete
417 stdcall -version=0x600+ NtPropagationFailed(ptr long long) ChpeAutoNtPropagationFailed
419 stdcall NtPulseEvent(long ptr) ChpeAutoNtPulseEvent
421 stdcall NtQueryBootEntryOrder(ptr ptr) ChpeAutoNtQueryBootEntryOrder
422 stdcall NtQueryBootOptions(ptr ptr) ChpeAutoNtQueryBootOptions
423 stdcall NtQueryDebugFilterState(long long) ChpeAutoNtQueryDebugFilterState
424 stdcall NtQueryDefaultLocale(long ptr) ChpeAutoNtQueryDefaultLocale
425 stdcall NtQueryDefaultUILanguage(ptr) ChpeAutoNtQueryDefaultUILanguage
427 stdcall NtQueryDirectoryFileEx(long long ptr ptr ptr ptr long long long ptr) ChpeAutoNtQueryDirectoryFileEx
428 stdcall NtQueryDirectoryObject(long ptr long long long ptr ptr) ChpeAutoNtQueryDirectoryObject
429 stdcall NtQueryDriverEntryOrder(ptr ptr) ChpeAutoNtQueryDriverEntryOrder
430 stdcall NtQueryEaFile(long ptr ptr long long ptr long ptr long) ChpeAutoNtQueryEaFile
431 stdcall NtQueryEvent(long long ptr long ptr) ChpeAutoNtQueryEvent
432 stdcall NtQueryFullAttributesFile(ptr ptr) ChpeAutoNtQueryFullAttributesFile
433 stdcall NtQueryInformationAtom(long long ptr long ptr) ChpeAutoNtQueryInformationAtom
434 stdcall NtQueryInformationByName(ptr ptr ptr long long) ChpeAutoNtQueryInformationByName
435 stdcall -version=0x600+ NtQueryInformationEnlistment(ptr long ptr long ptr) ChpeAutoNtQueryInformationEnlistment
437 stdcall NtQueryInformationJobObject(ptr long ptr long ptr) ChpeAutoNtQueryInformationJobObject
438 stdcall NtQueryInformationPort(ptr long ptr long ptr) ChpeAutoNtQueryInformationPort
440 stdcall -version=0x600+ NtQueryInformationResourceManager(ptr long ptr long ptr) ChpeAutoNtQueryInformationResourceManager
442 stdcall NtQueryInformationToken(ptr long ptr long ptr) ChpeAutoNtQueryInformationToken
443 stdcall -version=0x600+ NtQueryInformationTransaction(ptr long ptr long ptr) ChpeAutoNtQueryInformationTransaction
444 stdcall -version=0x600+ NtQueryInformationTransactionManager(ptr long ptr long ptr) ChpeAutoNtQueryInformationTransactionManager
445 stdcall -version=0x600+ NtQueryInformationWorkerFactory(ptr long ptr long ptr) ChpeStubNtQueryInformationWorkerFactory
446 stdcall NtQueryInstallUILanguage(ptr) ChpeAutoNtQueryInstallUILanguage
447 stdcall NtQueryIntervalProfile(long ptr) ChpeAutoNtQueryIntervalProfile
448 stdcall NtQueryIoCompletion(long long ptr long ptr) ChpeAutoNtQueryIoCompletion
450 stdcall -version=0x600+ NtQueryLicenseValue(ptr ptr ptr long ptr) ChpeAutoNtQueryLicenseValue
451 stdcall NtQueryMultipleValueKey(long ptr long ptr long ptr) ChpeAutoNtQueryMultipleValueKey
452 stdcall NtQueryMutant(long long ptr long ptr) ChpeAutoNtQueryMutant
454 stdcall NtQueryOpenSubKeys(ptr ptr) ChpeAutoNtQueryOpenSubKeys
455 stdcall NtQueryOpenSubKeysEx(ptr long ptr ptr) ChpeAutoNtQueryOpenSubKeysEx
456 stdcall NtQueryPerformanceCounter(ptr ptr) ChpeAutoNtQueryPerformanceCounter
457 stdcall NtQueryPortInformationProcess() ChpeAutoNtQueryPortInformationProcess
458 stdcall NtQueryQuotaInformationFile(ptr ptr ptr long long ptr long ptr long) ChpeAutoNtQueryQuotaInformationFile
459 stdcall NtQuerySection(long long long long long) ChpeAutoNtQuerySection
460 stdcall NtQuerySecurityAttributesToken(ptr ptr long ptr long ptr) ChpeAutoNtQuerySecurityAttributesToken
461 stdcall NtQuerySecurityObject(long long long long long) ChpeAutoNtQuerySecurityObject
462 stdcall NtQuerySemaphore(long long ptr long ptr) ChpeAutoNtQuerySemaphore
463 stdcall NtQuerySymbolicLinkObject(long ptr ptr) ChpeAutoNtQuerySymbolicLinkObject
464 stdcall NtQuerySystemEnvironmentValue(ptr ptr long ptr) ChpeAutoNtQuerySystemEnvironmentValue
465 stdcall NtQuerySystemEnvironmentValueEx(ptr ptr ptr ptr ptr) ChpeAutoNtQuerySystemEnvironmentValueEx
467 stdcall -version=0x601+ NtQuerySystemInformationEx(long ptr long ptr long ptr) ChpeAutoNtQuerySystemInformationEx
468 stdcall NtQuerySystemTime(ptr) ChpeAutoNtQuerySystemTime
469 stdcall NtQueryTimer(ptr long ptr long ptr) ChpeAutoNtQueryTimer
470 stdcall NtQueryTimerResolution(long long long) ChpeAutoNtQueryTimerResolution
474 stdcall -version=0x602+ NtQueryWnfStateData(ptr ptr ptr ptr ptr ptr) ChpeAutoNtQueryWnfStateData
475 stdcall -version=0x602+ NtQueryWnfStateNameInformation(ptr long ptr ptr long) ChpeAutoNtQueryWnfStateNameInformation
476 stdcall NtQueueApcThread(long ptr long long long) ChpeAutoNtQueueApcThread
477 stdcall -version=0x601+ NtQueueApcThreadEx(long long ptr long long long) ChpeAutoNtQueueApcThreadEx
478 stdcall -version=0xA00+ NtQueueApcThreadEx2(long long long ptr long long long) ChpeAutoNtQueueApcThreadEx2
480 stdcall NtRaiseHardError(long long long ptr long ptr) ChpeAutoNtRaiseHardError
482 stdcall NtReadFileScatter(long long ptr ptr ptr ptr long ptr ptr) ChpeAutoNtReadFileScatter
483 stdcall -version=0x600+ NtReadOnlyEnlistment(ptr ptr) ChpeAutoNtReadOnlyEnlistment
484 stdcall NtReadRequestData(ptr ptr long ptr long ptr) ChpeAutoNtReadRequestData
486 stdcall -version=0x600+ NtRecoverEnlistment(ptr ptr) ChpeAutoNtRecoverEnlistment
487 stdcall -version=0x600+ NtRecoverResourceManager(ptr) ChpeAutoNtRecoverResourceManager
488 stdcall -version=0x600+ NtRecoverTransactionManager(ptr) ChpeAutoNtRecoverTransactionManager
489 stdcall -version=0x600+ NtRegisterProtocolAddressInformation(ptr ptr long ptr long) ChpeAutoNtRegisterProtocolAddressInformation
490 stdcall NtRegisterThreadTerminatePort(ptr) ChpeAutoNtRegisterThreadTerminatePort
491 stdcall -version=0x600+ NtReleaseCMFViewOwnership() ChpeStubNtReleaseCMFViewOwnership
492 stdcall NtReleaseKeyedEvent(ptr ptr long ptr) ChpeAutoNtReleaseKeyedEvent
493 stdcall NtReleaseMutant(long ptr) ChpeAutoNtReleaseMutant
494 stdcall NtReleaseSemaphore(long long ptr) ChpeAutoNtReleaseSemaphore
495 stdcall -version=0x600+ NtReleaseWorkerFactoryWorker(ptr) ChpeStubNtReleaseWorkerFactoryWorker
496 stdcall NtRemoveIoCompletion(ptr ptr ptr ptr ptr) ChpeAutoNtRemoveIoCompletion
497 stdcall -version=0x600+ NtRemoveIoCompletionEx(ptr ptr long ptr ptr long) ChpeAutoNtRemoveIoCompletionEx
498 stdcall NtRemoveProcessDebug(ptr ptr) ChpeAutoNtRemoveProcessDebug
499 stdcall NtRenameKey(ptr ptr) ChpeAutoNtRenameKey
500 stdcall -version=0x600+ NtRenameTransactionManager(ptr ptr) ChpeAutoNtRenameTransactionManager
501 stdcall NtReplaceKey(ptr long ptr) ChpeAutoNtReplaceKey
502 stdcall -version=0x600+ NtReplacePartitionUnit(wstr wstr long) ChpeStubNtReplacePartitionUnit
503 stdcall NtReplyPort(ptr ptr) ChpeAutoNtReplyPort
504 stdcall NtReplyWaitReceivePort(ptr ptr ptr ptr) ChpeAutoNtReplyWaitReceivePort
505 stdcall NtReplyWaitReceivePortEx(ptr ptr ptr ptr ptr) ChpeAutoNtReplyWaitReceivePortEx
506 stdcall NtReplyWaitReplyPort(ptr ptr) ChpeAutoNtReplyWaitReplyPort
507 stdcall NtRequestDeviceWakeup(ptr) ChpeAutoNtRequestDeviceWakeup
508 stdcall NtRequestPort(ptr ptr) ChpeAutoNtRequestPort
509 stdcall NtRequestWaitReplyPort(ptr ptr ptr) ChpeAutoNtRequestWaitReplyPort
510 stdcall NtRequestWakeupLatency(long) ChpeAutoNtRequestWakeupLatency
511 stdcall NtResetEvent(long ptr) ChpeAutoNtResetEvent
512 stdcall NtResetWriteWatch(long ptr long) ChpeAutoNtResetWriteWatch
513 stdcall NtRestoreKey(long long long) ChpeAutoNtRestoreKey
514 stdcall NtResumeProcess(ptr) ChpeAutoNtResumeProcess
516 stdcall -version=0x600+ NtRollbackComplete(ptr ptr) ChpeAutoNtRollbackComplete
517 stdcall -version=0x600+ NtRollbackEnlistment(ptr ptr) ChpeAutoNtRollbackEnlistment
518 stdcall -version=0x600+ NtRollbackTransaction(ptr long) ChpeAutoNtRollbackTransaction
519 stdcall -version=0x600+ NtRollforwardTransactionManager(ptr ptr) ChpeAutoNtRollforwardTransactionManager
520 stdcall NtSaveKey(long long) ChpeAutoNtSaveKey
521 stdcall NtSaveKeyEx(ptr ptr long) ChpeAutoNtSaveKeyEx
522 stdcall NtSaveMergedKeys(ptr ptr ptr) ChpeAutoNtSaveMergedKeys
523 stdcall NtSecureConnectPort(ptr ptr ptr ptr ptr ptr ptr ptr ptr) ChpeAutoNtSecureConnectPort
524 stdcall NtSetBootEntryOrder(ptr ptr) ChpeAutoNtSetBootEntryOrder
525 stdcall NtSetBootOptions(ptr long) ChpeAutoNtSetBootOptions
527 stdcall NtSetDebugFilterState(long long long) ChpeAutoNtSetDebugFilterState
528 stdcall NtSetDefaultHardErrorPort(ptr) ChpeAutoNtSetDefaultHardErrorPort
529 stdcall NtSetDefaultLocale(long long) ChpeAutoNtSetDefaultLocale
530 stdcall NtSetDefaultUILanguage(long) ChpeAutoNtSetDefaultUILanguage
531 stdcall NtSetDriverEntryOrder(ptr ptr) ChpeAutoNtSetDriverEntryOrder
532 stdcall NtSetEaFile(long ptr ptr long) ChpeAutoNtSetEaFile
533 stdcall NtSetEvent(long long) ChpeAutoNtSetEvent
534 stdcall NtSetEventBoostPriority(ptr) ChpeAutoNtSetEventBoostPriority
535 stdcall NtSetHighEventPair(ptr) ChpeAutoNtSetHighEventPair
536 stdcall NtSetHighWaitLowEventPair(ptr) ChpeAutoNtSetHighWaitLowEventPair
537 stdcall NtSetInformationDebugObject(ptr long ptr long ptr) ChpeAutoNtSetInformationDebugObject
538 stdcall -version=0x600+ NtSetInformationEnlistment(ptr long ptr long) ChpeAutoNtSetInformationEnlistment
539 stdcall NtSetInformationFile(ptr ptr ptr long long) ChpeAutoNtSetInformationFile
540 stdcall NtSetInformationJobObject(ptr long ptr long) ChpeAutoNtSetInformationJobObject
541 stdcall NtSetInformationKey(ptr long ptr long) ChpeAutoNtSetInformationKey
542 stdcall NtSetInformationObject(ptr long ptr long) ChpeAutoNtSetInformationObject
543 stdcall NtSetInformationProcess(ptr long ptr long) ChpeAutoNtSetInformationProcess
544 stdcall -version=0x600+ NtSetInformationResourceManager(ptr long ptr long) ChpeAutoNtSetInformationResourceManager
545 stdcall NtSetInformationThread(ptr long ptr long) ChpeAutoNtSetInformationThread
546 stdcall NtSetInformationVirtualMemory(ptr long ptr ptr ptr long) ChpeAutoNtSetInformationVirtualMemory
547 stdcall NtSetInformationToken(ptr long ptr long) ChpeAutoNtSetInformationToken
548 stdcall -version=0x600+ NtSetInformationTransaction(ptr long ptr long) ChpeAutoNtSetInformationTransaction
549 stdcall -version=0x600+ NtSetInformationTransactionManager(ptr long ptr long) ChpeAutoNtSetInformationTransactionManager
550 stdcall -version=0x600+ NtSetInformationWorkerFactory(ptr long ptr long) ChpeStubNtSetInformationWorkerFactory
551 stdcall NtSetIntervalProfile(long long) ChpeAutoNtSetIntervalProfile
552 stdcall NtSetIoCompletion(ptr long ptr long long) ChpeAutoNtSetIoCompletion
553 stdcall -version=0x600+ NtSetIoCompletionEx(ptr ptr long long long long) ChpeAutoNtSetIoCompletionEx
554 stdcall NtSetLdtEntries(long int64 long int64) ChpeAutoNtSetLdtEntries
555 stdcall NtSetLowEventPair(ptr) ChpeAutoNtSetLowEventPair
556 stdcall NtSetLowWaitHighEventPair(ptr) ChpeAutoNtSetLowWaitHighEventPair
557 stdcall NtSetQuotaInformationFile(ptr ptr ptr long) ChpeAutoNtSetQuotaInformationFile
558 stdcall NtSetSecurityObject(long long ptr) ChpeAutoNtSetSecurityObject
559 stdcall NtSetSystemEnvironmentValue(ptr ptr) ChpeAutoNtSetSystemEnvironmentValue
560 stdcall NtSetSystemEnvironmentValueEx(ptr ptr ptr ptr ptr) ChpeAutoNtSetSystemEnvironmentValueEx
561 stdcall NtSetSystemInformation(long ptr long) ChpeAutoNtSetSystemInformation
562 stdcall NtSetSystemPowerState(long long long) ChpeAutoNtSetSystemPowerState
563 stdcall NtSetSystemTime(ptr ptr) ChpeAutoNtSetSystemTime
564 stdcall NtSetThreadExecutionState(long ptr) ChpeAutoNtSetThreadExecutionState
566 stdcall NtSetTimerEx(long long ptr long) ChpeAutoNtSetTimerEx
567 stdcall NtSetTimerResolution(long long ptr) ChpeAutoNtSetTimerResolution
568 stdcall NtSetUuidSeed(ptr) ChpeAutoNtSetUuidSeed
570 stdcall NtSetVolumeInformationFile(long ptr ptr long long) ChpeAutoNtSetVolumeInformationFile
571 stdcall NtShutdownSystem(long) ChpeAutoNtShutdownSystem
572 stdcall -version=0x600+ NtShutdownWorkerFactory(ptr ptr) ChpeStubNtShutdownWorkerFactory
573 stdcall NtSignalAndWaitForSingleObject(long long long ptr) ChpeAutoNtSignalAndWaitForSingleObject
574 stdcall -version=0x600+ NtSinglePhaseReject(ptr ptr) ChpeAutoNtSinglePhaseReject
575 stdcall NtStartProfile(ptr) ChpeAutoNtStartProfile
576 stdcall NtStopProfile(ptr) ChpeAutoNtStopProfile
577 stdcall -version=0x602+ NtSubscribeWnfStateChange(ptr long long ptr) ChpeAutoNtSubscribeWnfStateChange
580 stdcall NtSystemDebugControl(long ptr long ptr long ptr) ChpeAutoNtSystemDebugControl
581 stdcall NtTerminateJobObject(ptr long) ChpeAutoNtTerminateJobObject
584 stdcall NtTestAlert() ChpeAutoNtTestAlert
585 stdcall -version=0x600+ NtThawRegistry() ChpeStubNtThawRegistry
586 stdcall -version=0x600+ NtThawTransactions() ChpeStubNtThawTransactions
587 stdcall -version=0x600+ NtTraceControl(long ptr long ptr long ptr) ChpeAutoNtTraceControl
588 stdcall NtTraceEvent(ptr long long ptr) ChpeAutoNtTraceEvent
589 stdcall NtTranslateFilePath(ptr long ptr long) ChpeAutoNtTranslateFilePath
590 stdcall NtUnloadDriver(ptr) ChpeAutoNtUnloadDriver
591 stdcall NtUnloadKey2(ptr long) ChpeAutoNtUnloadKey2
592 stdcall NtUnloadKey(long) ChpeAutoNtUnloadKey
593 stdcall NtUnloadKeyEx(ptr ptr) ChpeAutoNtUnloadKeyEx
594 stdcall NtUnlockFile(long ptr ptr ptr ptr) ChpeAutoNtUnlockFile
595 stdcall NtUnlockVirtualMemory(long ptr ptr long) ChpeAutoNtUnlockVirtualMemory
598 stdcall -version=0x602+ NtUnsubscribeWnfStateChange(ptr) ChpeAutoNtUnsubscribeWnfStateChange
599 stdcall -version=0x602+ NtUpdateWnfStateData(ptr ptr long ptr ptr long long) ChpeAutoNtUpdateWnfStateData
600 stdcall NtVdmControl(long ptr) ChpeAutoNtVdmControl
601 stdcall NtWaitForDebugEvent(ptr long ptr ptr) ChpeAutoNtWaitForDebugEvent
602 stdcall NtWaitForKeyedEvent(ptr ptr long ptr) ChpeAutoNtWaitForKeyedEvent
604 stdcall NtWaitForMultipleObjects32(long ptr long long ptr) ChpeAutoNtWaitForMultipleObjects32
605 stdcall NtWaitForMultipleObjects(long ptr long long ptr) ChpeAutoNtWaitForMultipleObjects
606 stdcall NtWaitForSingleObject(long long long) ChpeAutoNtWaitForSingleObject
607 stub -version=0x600+ NtWaitForWorkViaWorkerFactory
608 stdcall NtWaitHighEventPair(ptr) ChpeAutoNtWaitHighEventPair
609 stdcall NtWaitLowEventPair(ptr) ChpeAutoNtWaitLowEventPair
610 stdcall -version=0x600+ NtWorkerFactoryWorkerReady(long) ChpeStubNtWorkerFactoryWorkerReady
612 stdcall NtWriteFileGather(long long ptr ptr ptr ptr long ptr ptr) ChpeAutoNtWriteFileGather
613 stdcall NtWriteRequestData(ptr ptr long ptr long ptr) ChpeAutoNtWriteRequestData
615 stdcall NtYieldExecution() ChpeAutoNtYieldExecution
620 stdcall PfxFindPrefix(ptr ptr) ChpeAutoPfxFindPrefix
621 stdcall PfxInitialize(ptr) ChpeAutoPfxInitialize
622 stdcall PfxInsertPrefix(ptr ptr ptr) ChpeAutoPfxInsertPrefix
623 stdcall PfxRemovePrefix(ptr ptr) ChpeAutoPfxRemovePrefix
624 stdcall RtlAbortRXact(ptr) ChpeAutoRtlAbortRXact
625 stdcall RtlAbsoluteToSelfRelativeSD(ptr ptr ptr) ChpeAutoRtlAbsoluteToSelfRelativeSD
626 stdcall RtlAcquirePebLock() ChpeAutoRtlAcquirePebLock
628 stdcall RtlAcquireResourceExclusive(ptr long) ChpeAutoRtlAcquireResourceExclusive
629 stdcall RtlAcquireResourceShared(ptr long) ChpeAutoRtlAcquireResourceShared
632 stdcall RtlActivateActivationContext(long ptr ptr) ChpeAutoRtlActivateActivationContext
633 stdcall RtlActivateActivationContextEx(long ptr ptr ptr) ChpeAutoRtlActivateActivationContextEx
634 stdcall RtlActivateActivationContextUnsafeFast(ptr ptr) ChpeAutoRtlActivateActivationContextUnsafeFast
635 stdcall RtlAddAccessAllowedAce(ptr long long ptr) ChpeAutoRtlAddAccessAllowedAce
636 stdcall RtlAddAccessAllowedAceEx(ptr long long long ptr) ChpeAutoRtlAddAccessAllowedAceEx
637 stdcall RtlAddAccessAllowedObjectAce(ptr long long long ptr ptr ptr) ChpeAutoRtlAddAccessAllowedObjectAce
638 stdcall RtlAddAccessDeniedAce(ptr long long ptr) ChpeAutoRtlAddAccessDeniedAce
639 stdcall RtlAddAccessDeniedAceEx(ptr long long long ptr) ChpeAutoRtlAddAccessDeniedAceEx
640 stdcall RtlAddAccessDeniedObjectAce(ptr long long long ptr ptr ptr) ChpeAutoRtlAddAccessDeniedObjectAce
641 stdcall RtlAddAce(ptr long long ptr long) ChpeAutoRtlAddAce
642 stdcall RtlAddActionToRXact(ptr long ptr long ptr long) ChpeAutoRtlAddActionToRXact
643 stdcall RtlAddAtomToAtomTable(ptr wstr ptr) ChpeAutoRtlAddAtomToAtomTable
644 stdcall RtlAddAttributeActionToRXact(ptr long ptr ptr ptr long ptr long) ChpeAutoRtlAddAttributeActionToRXact
645 stdcall RtlAddAuditAccessAce(ptr long long ptr long long) ChpeAutoRtlAddAuditAccessAce
646 stdcall RtlAddAuditAccessAceEx(ptr long long long ptr long long) ChpeAutoRtlAddAuditAccessAceEx
647 stdcall RtlAddAuditAccessObjectAce(ptr long long long ptr ptr ptr long long) ChpeAutoRtlAddAuditAccessObjectAce
648 stdcall  RtlAddCompoundAce(ptr long long long ptr ptr) ChpeStubRtlAddCompoundAce
651 stdcall -version=0x600+ RtlAddMandatoryAce(ptr long long ptr long long) ChpeAutoRtlAddMandatoryAce
652 stdcall RtlAddRefActivationContext(ptr) ChpeAutoRtlAddRefActivationContext
653 stdcall RtlAddRefMemoryStream(ptr) ChpeAutoRtlAddRefMemoryStream
654 stdcall -version=0x600+ RtlAddSIDToBoundaryDescriptor(ptr ptr) ChpeAutoRtlAddSIDToBoundaryDescriptor
655 stdcall -version=0x600+ RtlAddIntegrityLabelToBoundaryDescriptor(ptr ptr) ChpeAutoRtlAddIntegrityLabelToBoundaryDescriptor
658 stdcall RtlAddressInSectionTable(ptr ptr long) ChpeAutoRtlAddressInSectionTable
659 stdcall RtlAdjustPrivilege(long long long ptr) ChpeAutoRtlAdjustPrivilege
660 stdcall RtlAllocateActivationContextStack(ptr) ChpeAutoRtlAllocateActivationContextStack
661 stdcall RtlAllocateAndInitializeSid(ptr long long long long long long long long long ptr) ChpeAutoRtlAllocateAndInitializeSid
662 stdcall RtlAllocateHandle(ptr ptr) ChpeAutoRtlAllocateHandle
664 stdcall -version=0x600+ RtlAllocateMemoryBlockLookaside(ptr long ptr) ChpeStubRtlAllocateMemoryBlockLookaside
665 stdcall -version=0x600+ RtlAllocateMemoryZone(long long ptr) ChpeStubRtlAllocateMemoryZone
666 stdcall RtlAnsiCharToUnicodeChar(ptr) ChpeAutoRtlAnsiCharToUnicodeChar
667 stdcall RtlAnsiStringToUnicodeSize(ptr) ChpeAutoRtlAnsiStringToUnicodeSize
668 stdcall RtlAnsiStringToUnicodeString(ptr ptr long) ChpeAutoRtlAnsiStringToUnicodeString
669 stdcall RtlAppendAsciizToString(ptr str) ChpeAutoRtlAppendAsciizToString
670 stdcall  RtlAppendPathElement(ptr ptr ptr) ChpeStubRtlAppendPathElement
671 stdcall RtlAppendStringToString(ptr ptr) ChpeAutoRtlAppendStringToString
672 stdcall RtlAppendUnicodeStringToString(ptr ptr) ChpeAutoRtlAppendUnicodeStringToString
673 stdcall RtlAppendUnicodeToString(ptr wstr) ChpeAutoRtlAppendUnicodeToString
674 stdcall RtlApplicationVerifierStop(ptr str ptr str ptr str ptr str ptr str) ChpeAutoRtlApplicationVerifierStop
675 stdcall RtlApplyRXact(ptr) ChpeAutoRtlApplyRXact
676 stdcall RtlApplyRXactNoFlush(ptr) ChpeAutoRtlApplyRXactNoFlush
677 stdcall RtlAreAllAccessesGranted(long long) ChpeAutoRtlAreAllAccessesGranted
678 stdcall RtlAreAnyAccessesGranted(long long) ChpeAutoRtlAreAnyAccessesGranted
679 stdcall RtlAreBitsClear(ptr long long) ChpeAutoRtlAreBitsClear
680 stdcall RtlAreBitsSet(ptr long long) ChpeAutoRtlAreBitsSet
681 stdcall RtlAssert(ptr ptr long ptr) ChpeAutoRtlAssert
682 stdcall RtlBarrier(ptr long) ChpeAutoRtlBarrier
683 stdcall -version=0x600+ RtlBarrierForDelete(long long) ChpeStubRtlBarrierForDelete
684 stdcall RtlCancelTimer(ptr ptr) ChpeAutoRtlCancelTimer
687 stdcall RtlCharToInteger(ptr long ptr) ChpeAutoRtlCharToInteger
688 stdcall RtlCheckForOrphanedCriticalSections(ptr) ChpeAutoRtlCheckForOrphanedCriticalSections
689 stdcall -version=0x602+ RtlCheckPortableOperatingSystem(ptr) ChpeAutoRtlCheckPortableOperatingSystem
690 stdcall RtlCheckRegistryKey(long ptr) ChpeAutoRtlCheckRegistryKey
691 stdcall -version=0x600+ RtlCleanUpTEBLangLists() ChpeStubRtlCleanUpTEBLangLists
692 stdcall RtlClearAllBits(ptr) ChpeAutoRtlClearAllBits
693 stdcall RtlClearBits(ptr long long) ChpeAutoRtlClearBits
694 stdcall RtlCloneMemoryStream(ptr ptr) ChpeAutoRtlCloneMemoryStream
695 stdcall -version=0x600+ RtlCloneUserProcess(long long long long long) ChpeStubRtlCloneUserProcess
696 stdcall -version=0x600+ RtlCmDecodeMemIoResource(ptr ptr) ChpeAutoRtlCmDecodeMemIoResource
697 stdcall -version=0x600+ RtlCmEncodeMemIoResource(ptr long int64 int64) ChpeAutoRtlCmEncodeMemIoResource
698 stdcall -version=0x600+ RtlCommitDebugInfo(ptr long) ChpeStubRtlCommitDebugInfo
699 stdcall RtlCommitMemoryStream(ptr long) ChpeAutoRtlCommitMemoryStream
700 stdcall RtlCompactHeap(long long) ChpeAutoRtlCompactHeap
701 stdcall -version=0x600+ RtlCompareAltitudes(ptr ptr) ChpeAutoRtlCompareAltitudes
703 stdcall RtlCompareMemoryUlong(ptr long long) ChpeAutoRtlCompareMemoryUlong
704 stdcall RtlCompareString(ptr ptr long) ChpeAutoRtlCompareString
706 stdcall -version=0x600+ RtlCompareUnicodeStrings(wstr long wstr long long) ChpeAutoRtlCompareUnicodeStrings
707 stdcall -version=0x600+ RtlCompleteProcessCloning(long) ChpeStubRtlCompleteProcessCloning
708 stdcall RtlCompressBuffer(long ptr long ptr long long ptr ptr) ChpeAutoRtlCompressBuffer
709 stdcall RtlComputeCrc32(long ptr long) ChpeAutoRtlComputeCrc32
710 stdcall RtlComputeImportTableHash(ptr ptr long) ChpeAutoRtlComputeImportTableHash
711 stdcall RtlComputePrivatizedDllName_U(ptr ptr ptr) ChpeAutoRtlComputePrivatizedDllName_U
713 stdcall RtlConsoleMultiByteToUnicodeN(ptr long ptr ptr long ptr) ChpeAutoRtlConsoleMultiByteToUnicodeN
714 stdcall -version=0xA00+ RtlConvertDeviceFamilyInfoToString(ptr ptr ptr ptr) ChpeAutoRtlConvertDeviceFamilyInfoToString
715 stdcall RtlConvertExclusiveToShared(ptr) ChpeAutoRtlConvertExclusiveToShared
716 stdcall -version=0x600+ RtlConvertLCIDToString(long long long ptr long) ChpeAutoRtlConvertLCIDToString
717 stdcall RtlConvertSharedToExclusive(ptr) ChpeAutoRtlConvertSharedToExclusive
718 stdcall RtlConvertSidToUnicodeString(ptr ptr long) ChpeAutoRtlConvertSidToUnicodeString
719 stdcall RtlConvertToAutoInheritSecurityObject(ptr ptr ptr ptr long ptr) ChpeAutoRtlConvertToAutoInheritSecurityObject
720 stdcall RtlConvertUiListToApiList(ptr ptr long) ChpeAutoRtlConvertUiListToApiList
721 stdcall RtlCopyLuid(ptr ptr) ChpeAutoRtlCopyLuid
722 stdcall RtlCopyLuidAndAttributesArray(long ptr ptr) ChpeAutoRtlCopyLuidAndAttributesArray
723 stdcall RtlCopyMappedMemory(ptr ptr long) ChpeAutoRtlCopyMappedMemory
724 stdcall -version=0xA00+ RtlCopyContext(ptr long ptr) ChpeAutoRtlCopyContext
725 stdcall -version=0x600+ RtlCopyExtendedContext(ptr long ptr) ChpeAutoRtlCopyExtendedContext
726 cdecl -version=0x600+ RtlCopyMemory(ptr ptr long) ChpeAutoRtlCopyMemory
728 stdcall RtlCopyMemoryStreamTo(ptr ptr int64 ptr ptr) ChpeAutoRtlCopyMemoryStreamTo
729 stdcall RtlCopyOutOfProcessMemoryStreamTo(ptr ptr int64 ptr ptr) ChpeAutoRtlCopyOutOfProcessMemoryStreamTo
730 stdcall RtlCopySecurityDescriptor(ptr ptr) ChpeAutoRtlCopySecurityDescriptor
731 stdcall RtlCopySid(long ptr ptr) ChpeAutoRtlCopySid
732 stdcall RtlCopySidAndAttributesArray(long ptr long ptr ptr ptr ptr) ChpeAutoRtlCopySidAndAttributesArray
733 stdcall RtlCopyString(ptr ptr) ChpeAutoRtlCopyString
735 stdcall RtlCreateAcl(ptr long long) ChpeAutoRtlCreateAcl
736 stdcall RtlCreateActivationContext(long ptr long ptr ptr ptr) ChpeAutoRtlCreateActivationContext
737 stdcall RtlCreateAndSetSD(ptr long ptr ptr ptr) ChpeAutoRtlCreateAndSetSD
738 stdcall RtlContractHashTable(ptr) ChpeAutoRtlContractHashTable
739 stdcall RtlCreateAtomTable(long ptr) ChpeAutoRtlCreateAtomTable
740 stdcall RtlCreateHashTable(ptr long long) ChpeAutoRtlCreateHashTable
741 stdcall RtlCreateBootStatusDataFile(wstr) ChpeAutoRtlCreateBootStatusDataFile
742 stdcall -version=0x600+ RtlCreateBoundaryDescriptor(ptr long) ChpeAutoRtlCreateBoundaryDescriptor
743 stdcall RtlCreateEnvironment(long ptr) ChpeAutoRtlCreateEnvironment
744 stdcall -version=0x600+ RtlCreateEnvironmentEx(ptr ptr long) ChpeStubRtlCreateEnvironmentEx
745 stdcall RtlCreateHeap(long ptr long long ptr ptr) ChpeAutoRtlCreateHeap
746 stdcall -version=0x600+ RtlCreateMemoryBlockLookaside(ptr long long long long) ChpeStubRtlCreateMemoryBlockLookaside
747 stdcall -version=0x600+ RtlCreateMemoryZone(ptr long long) ChpeStubRtlCreateMemoryZone
748 stdcall RtlCreateProcessParameters(ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr) ChpeAutoRtlCreateProcessParameters
749 stdcall -version=0x600+ RtlCreateProcessParametersEx(ptr wstr ptr wstr wstr ptr wstr wstr ptr ptr long) ChpeAutoRtlCreateProcessParametersEx
750 stdcall RtlCreateProcessReflection(ptr long ptr ptr ptr ptr) ChpeAutoRtlCreateProcessReflection
751 stdcall RtlCreateQueryDebugBuffer(long long) ChpeAutoRtlCreateQueryDebugBuffer
752 stdcall RtlCreateRegistryKey(long wstr) ChpeAutoRtlCreateRegistryKey
753 stdcall RtlCreateSecurityDescriptor(ptr long) ChpeAutoRtlCreateSecurityDescriptor
754 stdcall RtlCreateServiceSid(ptr ptr ptr) ChpeAutoRtlCreateServiceSid
755 stdcall -version=0xA00+ RtlDeriveCapabilitySidsFromName(ptr ptr ptr) ChpeAutoRtlDeriveCapabilitySidsFromName
756 stdcall -version=0x602+ RtlIsCapabilitySid(ptr) ChpeAutoRtlIsCapabilitySid
757 stdcall -version=0x602+ RtlGetAppContainerSidType(ptr ptr) ChpeAutoRtlGetAppContainerSidType
758 stdcall -version=0x602+ RtlGetAppContainerParent(ptr ptr) ChpeAutoRtlGetAppContainerParent
759 stdcall -version=0x602+ RtlIsParentOfChildAppContainer(ptr ptr) ChpeAutoRtlIsParentOfChildAppContainer
760 stdcall -version=0x602+ RtlCheckTokenMembershipEx(ptr ptr long ptr) ChpeAutoRtlCheckTokenMembershipEx
761 stdcall RtlCreateSystemVolumeInformationFolder(ptr) ChpeAutoRtlCreateSystemVolumeInformationFolder
762 stdcall RtlCreateTagHeap(ptr long wstr wstr) ChpeAutoRtlCreateTagHeap
763 stdcall RtlCreateTimer(ptr ptr ptr ptr long long long) ChpeAutoRtlCreateTimer
764 stdcall RtlCreateTimerQueue(ptr) ChpeAutoRtlCreateTimerQueue
765 stdcall RtlCreateUnicodeString(ptr wstr) ChpeAutoRtlCreateUnicodeString
766 stdcall RtlCreateUnicodeStringFromAsciiz(ptr str) ChpeAutoRtlCreateUnicodeStringFromAsciiz
767 stdcall RtlCreateUserProcess(ptr long ptr ptr ptr ptr long ptr ptr ptr) ChpeAutoRtlCreateUserProcess
768 stdcall RtlCreateUserSecurityObject(ptr long ptr ptr long ptr ptr) ChpeAutoRtlCreateUserSecurityObject
769 stdcall -version=0x600+ RtlCreateUserStack(long long long long long ptr) ChpeAutoRtlCreateUserStack
771 stdcall -version=0x600+ RtlCultureNameToLCID(ptr ptr) ChpeAutoRtlCultureNameToLCID
772 stdcall RtlCustomCPToUnicodeN(ptr wstr long ptr str long) ChpeAutoRtlCustomCPToUnicodeN
773 stdcall RtlCutoverTimeToSystemTime(ptr ptr ptr long) ChpeAutoRtlCutoverTimeToSystemTime
774 stdcall -version=0x600+ RtlDeCommitDebugInfo(long long long) ChpeStubRtlDeCommitDebugInfo
775 stdcall RtlDeNormalizeProcessParams(ptr) ChpeAutoRtlDeNormalizeProcessParams
776 stdcall RtlDeactivateActivationContext(long long) ChpeAutoRtlDeactivateActivationContext
777 stdcall RtlDeactivateActivationContextUnsafeFast(ptr) ChpeAutoRtlDeactivateActivationContextUnsafeFast
778 stdcall  RtlDebugPrintTimes() ChpeStubRtlDebugPrintTimes
781 stdcall RtlDecompressBuffer(long ptr long ptr long ptr) ChpeAutoRtlDecompressBuffer
783 stdcall RtlDefaultNpAcl(ptr) ChpeAutoRtlDefaultNpAcl
784 stdcall RtlDelete(ptr) ChpeAutoRtlDelete
785 stdcall RtlDeleteAce(ptr long) ChpeAutoRtlDeleteAce
786 stdcall RtlDeleteAtomFromAtomTable(ptr long) ChpeAutoRtlDeleteAtomFromAtomTable
787 stdcall RtlDeleteHashTable(ptr) ChpeAutoRtlDeleteHashTable
788 stdcall RtlDeleteBarrier(ptr) ChpeAutoRtlDeleteBarrier
789 stdcall -version=0x600+ RtlDeleteBoundaryDescriptor(ptr) ChpeAutoRtlDeleteBoundaryDescriptor
791 stdcall RtlDeleteElementGenericTable(ptr ptr) ChpeAutoRtlDeleteElementGenericTable
792 stdcall RtlDeleteElementGenericTableAvl(ptr ptr) ChpeAutoRtlDeleteElementGenericTableAvl
795 stdcall RtlDeleteNoSplay(ptr ptr) ChpeAutoRtlDeleteNoSplay
796 stdcall RtlDeleteRegistryValue(long ptr ptr) ChpeAutoRtlDeleteRegistryValue
797 stdcall RtlDeleteResource(ptr) ChpeAutoRtlDeleteResource
798 stdcall RtlDeleteSecurityObject(ptr) ChpeAutoRtlDeleteSecurityObject
799 stdcall RtlDeleteTimer(ptr ptr ptr) ChpeAutoRtlDeleteTimer
800 stdcall RtlDeleteTimerQueue(ptr) ChpeAutoRtlDeleteTimerQueue
801 stdcall RtlDeleteTimerQueueEx(ptr ptr) ChpeAutoRtlDeleteTimerQueueEx
802 stdcall RtlDeregisterSecureMemoryCacheCallback(ptr) ChpeAutoRtlDeregisterSecureMemoryCacheCallback
803 stdcall RtlDeregisterWait(ptr) ChpeAutoRtlDeregisterWait
804 stdcall RtlDeregisterWaitEx(ptr ptr) ChpeAutoRtlDeregisterWaitEx
805 stdcall RtlDestroyAtomTable(ptr) ChpeAutoRtlDestroyAtomTable
806 stdcall RtlDestroyEnvironment(ptr) ChpeAutoRtlDestroyEnvironment
807 stdcall RtlDestroyHandleTable(ptr) ChpeAutoRtlDestroyHandleTable
808 stdcall RtlDestroyHeap(long) ChpeAutoRtlDestroyHeap
809 stdcall -version=0x600+ RtlDestroyMemoryBlockLookaside(long) ChpeStubRtlDestroyMemoryBlockLookaside
810 stdcall -version=0x600+ RtlDestroyMemoryZone(long) ChpeStubRtlDestroyMemoryZone
811 stdcall RtlDestroyProcessParameters(ptr) ChpeAutoRtlDestroyProcessParameters
812 stdcall RtlDestroyQueryDebugBuffer(ptr) ChpeAutoRtlDestroyQueryDebugBuffer
813 stdcall RtlDetermineDosPathNameType_U(wstr) ChpeAutoRtlDetermineDosPathNameType_U
814 stdcall RtlDllShutdownInProgress() ChpeAutoRtlDllShutdownInProgress
815 stdcall RtlDnsHostNameToComputerName(ptr ptr long) ChpeAutoRtlDnsHostNameToComputerName
816 stdcall RtlDoesFileExists_U(wstr) ChpeAutoRtlDoesFileExists_U
817 stdcall RtlDosApplyFileIsolationRedirection_Ustr(long ptr ptr ptr ptr ptr ptr ptr ptr) ChpeAutoRtlDosApplyFileIsolationRedirection_Ustr
818 stdcall RtlDosPathNameToNtPathName_U(wstr ptr ptr ptr) ChpeAutoRtlDosPathNameToNtPathName_U
819 stdcall RtlDosPathNameToNtPathName_U_WithStatus(wstr ptr ptr ptr) ChpeAutoRtlDosPathNameToNtPathName_U_WithStatus
820 stdcall RtlDosPathNameToRelativeNtPathName_U(ptr ptr ptr ptr) ChpeAutoRtlDosPathNameToRelativeNtPathName_U
821 stdcall RtlDosPathNameToRelativeNtPathName_U_WithStatus(wstr ptr ptr ptr) ChpeAutoRtlDosPathNameToRelativeNtPathName_U_WithStatus
822 stdcall RtlDosSearchPath_U(wstr wstr wstr long ptr ptr) ChpeAutoRtlDosSearchPath_U
823 stdcall RtlDosSearchPath_Ustr(long ptr ptr ptr ptr ptr ptr ptr ptr) ChpeAutoRtlDosSearchPath_Ustr
824 stdcall RtlDowncaseUnicodeChar(long) ChpeAutoRtlDowncaseUnicodeChar
825 stdcall RtlDowncaseUnicodeString(ptr ptr long) ChpeAutoRtlDowncaseUnicodeString
826 stdcall RtlDumpResource(ptr) ChpeAutoRtlDumpResource
827 stdcall RtlDuplicateUnicodeString(long ptr ptr) ChpeAutoRtlDuplicateUnicodeString
828 stdcall RtlEmptyAtomTable(ptr long) ChpeAutoRtlEmptyAtomTable
829 stdcall RtlEndEnumerationHashTable(ptr ptr) ChpeAutoRtlEndEnumerationHashTable
830 stdcall RtlEndWeakEnumerationHashTable(ptr ptr) ChpeAutoRtlEndWeakEnumerationHashTable
831 stdcall  RtlEnableEarlyCriticalSectionEventCreation() ChpeStubRtlEnableEarlyCriticalSectionEventCreation
835 stdcall RtlEnumProcessHeaps(ptr ptr) ChpeAutoRtlEnumProcessHeaps
836 stdcall RtlEnumerateEntryHashTable(ptr ptr) ChpeAutoRtlEnumerateEntryHashTable
837 stdcall RtlEnumerateGenericTable(ptr long) ChpeAutoRtlEnumerateGenericTable
838 stdcall RtlEnumerateGenericTableAvl(ptr long) ChpeAutoRtlEnumerateGenericTableAvl
839 stdcall RtlEnumerateGenericTableLikeADirectory(ptr ptr ptr long ptr ptr ptr) ChpeAutoRtlEnumerateGenericTableLikeADirectory
840 stdcall RtlEnumerateGenericTableWithoutSplaying(ptr ptr) ChpeAutoRtlEnumerateGenericTableWithoutSplaying
841 stdcall RtlEnumerateGenericTableWithoutSplayingAvl(ptr ptr) ChpeAutoRtlEnumerateGenericTableWithoutSplayingAvl
842 stdcall RtlEqualComputerName(ptr ptr) ChpeAutoRtlEqualComputerName
843 stdcall RtlEqualDomainName(ptr ptr) ChpeAutoRtlEqualDomainName
844 stdcall RtlEqualLuid(ptr ptr) ChpeAutoRtlEqualLuid
845 stdcall RtlExpandHashTable(ptr) ChpeAutoRtlExpandHashTable
846 stdcall RtlEqualPrefixSid(ptr ptr) ChpeAutoRtlEqualPrefixSid
847 stdcall RtlEqualSid(long long) ChpeAutoRtlEqualSid
848 stdcall RtlEqualString(ptr ptr long) ChpeAutoRtlEqualString
849 stdcall RtlEqualUnicodeString(ptr ptr long) ChpeAutoRtlEqualUnicodeString
850 stdcall RtlEraseUnicodeString(ptr) ChpeAutoRtlEraseUnicodeString
853 stdcall RtlWow64GetCurrentCpuArea(ptr ptr ptr) ChpeAutoRtlWow64GetCurrentCpuArea
855 stdcall ChpeMarkEcCodeRange(ptr long) ChpeAutoChpeMarkEcCodeRange
856 stdcall ChpeCanContinueToGuest() ChpeAutoChpeCanContinueToGuest
857 stdcall ChpeContinueToGuest(ptr) ChpeAutoChpeContinueToGuest
858 stdcall ChpeContinueToGuestEx(ptr long) ChpeAutoChpeContinueToGuestEx
859 stdcall ProcessPendingCrossProcessEmulatorWork() ChpeAutoProcessPendingCrossProcessEmulatorWork
860 stdcall ChpeIsProcessorFeaturePresent(long) ChpeAutoChpeIsProcessorFeaturePresent
861 stdcall RtlWow64PopAllCrossProcessWorkFromWorkList(ptr ptr) ChpeAutoRtlWow64PopAllCrossProcessWorkFromWorkList
862 stdcall RtlWow64PushCrossProcessWorkOntoFreeList(ptr ptr) ChpeAutoRtlWow64PushCrossProcessWorkOntoFreeList
865 stdcall -version=0x600+ RtlLocateLegacyContext(ptr ptr) ChpeAutoRtlLocateLegacyContext
868 stdcall -version=0x601+ RtlQueryUnbiasedInterruptTime(ptr) ChpeAutoRtlQueryUnbiasedInterruptTime
871 stdcall RtlExitUserProcess(long) ChpeAutoRtlExitUserProcess
873 stdcall -version=0x600+ RtlExpandEnvironmentStrings(long ptr long ptr long ptr) ChpeAutoRtlExpandEnvironmentStrings
874 stdcall RtlExpandEnvironmentStrings_U(ptr ptr ptr ptr) ChpeAutoRtlExpandEnvironmentStrings_U
875 stdcall -version=0x600+ RtlExtendMemoryBlockLookaside(long) ChpeStubRtlExtendMemoryBlockLookaside
876 stdcall -version=0x600+ RtlExtendMemoryZone(long long) ChpeStubRtlExtendMemoryZone
878 stdcall RtlFillMemoryUlong(ptr long long) ChpeAutoRtlFillMemoryUlong
879 stdcall RtlFinalReleaseOutOfProcessMemoryStream(ptr) ChpeAutoRtlFinalReleaseOutOfProcessMemoryStream
880 stdcall -version=0x600+ RtlFindAceByType(long long ptr) ChpeStubRtlFindAceByType
881 stdcall RtlFindActivationContextSectionGuid(long ptr long ptr ptr) ChpeAutoRtlFindActivationContextSectionGuid
882 stdcall RtlFindActivationContextSectionString(long ptr long ptr ptr) ChpeAutoRtlFindActivationContextSectionString
883 stdcall RtlFindCharInUnicodeString(long ptr ptr ptr) ChpeAutoRtlFindCharInUnicodeString
884 stdcall RtlFindClearBits(ptr long long) ChpeAutoRtlFindClearBits
885 stdcall RtlFindClearBitsAndSet(ptr long long) ChpeAutoRtlFindClearBitsAndSet
886 stdcall RtlFindClearRuns(ptr ptr long long) ChpeAutoRtlFindClearRuns
887 stdcall -version=0x600+ RtlFindClosestEncodableLength(int64 ptr) ChpeAutoRtlFindClosestEncodableLength
889 stdcall RtlFindLastBackwardRunClear(ptr long ptr) ChpeAutoRtlFindLastBackwardRunClear
890 stdcall RtlFindLeastSignificantBit(double) ChpeAutoRtlFindLeastSignificantBit
891 stdcall RtlFindLongestRunClear(ptr long) ChpeAutoRtlFindLongestRunClear
892 stdcall RtlFindMessage(long long long long ptr) ChpeAutoRtlFindMessage
893 stdcall RtlFindMostSignificantBit(double) ChpeAutoRtlFindMostSignificantBit
894 stdcall RtlFindNextForwardRunClear(ptr long ptr) ChpeAutoRtlFindNextForwardRunClear
895 stdcall RtlFindSetBits(ptr long long) ChpeAutoRtlFindSetBits
896 stdcall RtlFindSetBitsAndClear(ptr long long) ChpeAutoRtlFindSetBitsAndClear
897 stdcall RtlFirstEntrySList(ptr) ChpeAutoRtlFirstEntrySList
898 stdcall RtlFirstFreeAce(ptr ptr) ChpeAutoRtlFirstFreeAce
903 stdcall RtlFlushSecureMemoryCache(ptr ptr) ChpeAutoRtlFlushSecureMemoryCache
905 stdcall RtlFormatMessage(ptr long long long long ptr ptr long ptr) ChpeAutoRtlFormatMessage
906 stdcall RtlFormatMessageEx(ptr long long long long ptr ptr long ptr ptr) ChpeAutoRtlFormatMessageEx
907 stdcall RtlFreeActivationContextStack(ptr) ChpeAutoRtlFreeActivationContextStack
908 stdcall RtlFreeAnsiString(long) ChpeAutoRtlFreeAnsiString
909 stdcall RtlFreeHandle(ptr ptr) ChpeAutoRtlFreeHandle
911 stdcall -version=0x600+ RtlFreeMemoryBlockLookaside(long long) ChpeStubRtlFreeMemoryBlockLookaside
912 stdcall RtlFreeOemString(ptr) ChpeAutoRtlFreeOemString
913 stdcall RtlFreeSid(long) ChpeAutoRtlFreeSid
914 stdcall RtlFreeThreadActivationContextStack() ChpeAutoRtlFreeThreadActivationContextStack
916 stdcall -version=0x600+ RtlFreeUserStack(ptr) ChpeAutoRtlFreeUserStack
917 stdcall RtlGUIDFromString(ptr ptr) ChpeAutoRtlGUIDFromString
919 stdcall RtlGetAce(ptr long ptr) ChpeAutoRtlGetAce
920 stdcall RtlGetActiveActivationContext(ptr) ChpeAutoRtlGetActiveActivationContext
921 stdcall RtlGetCallersAddress(ptr ptr) ChpeAutoRtlGetCallersAddress
922 stdcall RtlGetCompressionWorkSpaceSize(long ptr ptr) ChpeAutoRtlGetCompressionWorkSpaceSize
923 stdcall RtlGetControlSecurityDescriptor(ptr ptr ptr) ChpeAutoRtlGetControlSecurityDescriptor
924 stdcall RtlGetCriticalSectionRecursionCount(ptr) ChpeAutoRtlGetCriticalSectionRecursionCount
925 stdcall RtlGetCurrentDirectory_U(long ptr) ChpeAutoRtlGetCurrentDirectory_U
929 stdcall -version=0x600+ RtlGetCurrentTransaction() ChpeAutoRtlGetCurrentTransaction
930 stdcall RtlGetDaclSecurityDescriptor(ptr ptr ptr ptr) ChpeAutoRtlGetDaclSecurityDescriptor
931 stdcall -version=0xA00+ RtlGetDeviceFamilyInfoEnum(ptr ptr ptr) ChpeAutoRtlGetDeviceFamilyInfoEnum
933 stdcall RtlGetElementGenericTable(ptr long) ChpeAutoRtlGetElementGenericTable
934 stdcall RtlGetElementGenericTableAvl(ptr long) ChpeAutoRtlGetElementGenericTableAvl
935 stdcall -version=0x600+ RtlGetExtendedContextLength(long ptr) ChpeAutoRtlGetExtendedContextLength
936 stdcall -version=0x600+ RtlGetExePath(wstr ptr) ChpeAutoRtlGetExePath
937 stdcall -version=0x600+ RtlGetExtendedContextLength2(long ptr int64) ChpeAutoRtlGetExtendedContextLength2
938 stdcall -version=0x600+ -ret64 RtlGetExtendedFeaturesMask(ptr) ChpeAutoRtlGetExtendedFeaturesMask
939 stdcall -version=0x600+ RtlGetFileMUIPath(long long ptr ptr long long ptr) ChpeStubRtlGetFileMUIPath
940 stdcall RtlGetFrame() ChpeAutoRtlGetFrame
941 stdcall RtlGetFullPathName_U(wstr long ptr ptr) ChpeAutoRtlGetFullPathName_U
942 stdcall RtlGetFullPathName_UEx(wstr long ptr ptr ptr) ChpeAutoRtlGetFullPathName_UEx
943 stdcall RtlGetFullPathName_UstrEx(ptr ptr ptr ptr ptr ptr ptr ptr) ChpeAutoRtlGetFullPathName_UstrEx
945 stdcall RtlGetGroupSecurityDescriptor(ptr ptr ptr) ChpeAutoRtlGetGroupSecurityDescriptor
946 stdcall -version=0x600+ RtlGetIntegerAtom(wstr ptr) ChpeAutoRtlGetIntegerAtom
949 stdcall -version=0x600+ RtlGetLocaleFileMappingAddress(ptr ptr ptr) ChpeAutoRtlGetLocaleFileMappingAddress
951 stdcall RtlGetLengthWithoutTrailingPathSeperators(long ptr ptr) ChpeAutoRtlGetLengthWithoutTrailingPathSeperators
952 stdcall RtlGetLongestNtPathLength() ChpeAutoRtlGetLongestNtPathLength
954 stdcall RtlGetNtGlobalFlags() ChpeAutoRtlGetNtGlobalFlags
955 stdcall RtlGetNtProductType(ptr) ChpeAutoRtlGetNtProductType
956 stdcall RtlGetNtVersionNumbers(ptr ptr ptr) ChpeAutoRtlGetNtVersionNumbers
957 stdcall RtlGetOwnerSecurityDescriptor(ptr ptr ptr) ChpeAutoRtlGetOwnerSecurityDescriptor
958 stdcall -version=0x600+ RtlGetParentLocaleName(wstr long long long) ChpeStubRtlGetParentLocaleName
959 stdcall -version=0x600+ RtlGetProcessPreferredUILanguages(long ptr ptr ptr) ChpeAutoRtlGetProcessPreferredUILanguages
962 stdcall RtlGetSaclSecurityDescriptor(ptr ptr ptr ptr) ChpeAutoRtlGetSaclSecurityDescriptor
963 stdcall -version=0x600+ RtlGetSearchPath(ptr) ChpeAutoRtlGetSearchPath
964 stdcall RtlGetSecurityDescriptorRMControl(ptr ptr) ChpeAutoRtlGetSecurityDescriptorRMControl
965 stdcall RtlGetSetBootStatusData(ptr long long ptr long long) ChpeAutoRtlGetSetBootStatusData
966 stdcall -version=0x600+ RtlGetSystemPreferredUILanguages(long long ptr ptr ptr) ChpeAutoRtlGetSystemPreferredUILanguages
967 stdcall RtlGetThreadErrorMode() ChpeAutoRtlGetThreadErrorMode
968 stdcall -version=0x600+ RtlGetThreadLangIdByIndex(long long ptr ptr) ChpeStubRtlGetThreadLangIdByIndex
969 stdcall -version=0x600+ RtlGetThreadPreferredUILanguages(long ptr ptr ptr) ChpeAutoRtlGetThreadPreferredUILanguages
970 stdcall -version=0x600+ RtlGetUILanguageInfo(long ptr long ptr ptr) ChpeStubRtlGetUILanguageInfo
972 stdcall -version=0x600+ RtlGetUnloadEventTraceEx(ptr ptr ptr) ChpeAutoRtlGetUnloadEventTraceEx
973 stdcall RtlGetUserInfoHeap(ptr long ptr ptr ptr) ChpeAutoRtlGetUserInfoHeap
974 stdcall -version=0x600+ RtlGetUserPreferredUILanguages(long long ptr ptr ptr) ChpeAutoRtlGetUserPreferredUILanguages
976 stdcall RtlHashUnicodeString(ptr long long ptr) ChpeAutoRtlHashUnicodeString
977 stdcall -version=0x600+ RtlHeapTrkInitialize(ptr) ChpeStubRtlHeapTrkInitialize
978 stdcall RtlIdentifierAuthoritySid(ptr) ChpeAutoRtlIdentifierAuthoritySid
979 stdcall -version=0x600+ RtlIdnToAscii(long wstr long ptr ptr) ChpeAutoRtlIdnToAscii
980 stdcall -version=0x600+ RtlIdnToNameprepUnicode(long wstr long ptr ptr) ChpeAutoRtlIdnToNameprepUnicode
981 stdcall -version=0x600+ RtlIdnToUnicode(long wstr long ptr ptr) ChpeAutoRtlIdnToUnicode
982 stdcall RtlImageDirectoryEntryToData(ptr long long ptr) ChpeAutoRtlImageDirectoryEntryToData
983 stdcall RtlImageNtHeader(long) ChpeAutoRtlImageNtHeader
984 stdcall RtlImageNtHeaderEx(long ptr double ptr) ChpeAutoRtlImageNtHeaderEx
985 stdcall RtlImageRvaToSection(ptr long long) ChpeAutoRtlImageRvaToSection
986 stdcall RtlImageRvaToVa(ptr long long ptr) ChpeAutoRtlImageRvaToVa
987 stdcall RtlImpersonateSelf(long) ChpeAutoRtlImpersonateSelf
988 stdcall -version=0x600+ RtlImpersonateSelfEx(long long ptr) ChpeStubRtlImpersonateSelfEx
989 stdcall RtlInitAnsiString(ptr str) ChpeAutoRtlInitAnsiString
990 stdcall RtlInitAnsiStringEx(ptr str) ChpeAutoRtlInitAnsiStringEx
991 stdcall -version=0xA00+ RtlInitUTF8String(ptr str) ChpeAutoRtlInitUTF8String
992 stdcall RtlInitBarrier(ptr long long) ChpeAutoRtlInitBarrier
993 stdcall RtlInitCodePageTable(ptr ptr) ChpeAutoRtlInitCodePageTable
995 stdcall RtlInitNlsTables(ptr ptr ptr ptr) ChpeAutoRtlInitNlsTables
997 stdcall RtlInitString(ptr str) ChpeAutoRtlInitString
998 stdcall RtlGetNextEntryHashTable(ptr ptr) ChpeAutoRtlGetNextEntryHashTable
999 stdcall RtlInitEnumerationHashTable(ptr ptr) ChpeAutoRtlInitEnumerationHashTable
1001 stdcall RtlInitWeakEnumerationHashTable(ptr ptr) ChpeAutoRtlInitWeakEnumerationHashTable
1002 stdcall RtlInitUnicodeStringEx(ptr wstr) ChpeAutoRtlInitUnicodeStringEx
1003 stdcall  RtlInitializeAtomPackage(ptr) ChpeStubRtlInitializeAtomPackage
1004 stdcall RtlInitializeBitMap(ptr long long) ChpeAutoRtlInitializeBitMap
1006 stdcall RtlInitializeContext(ptr ptr ptr ptr ptr) ChpeAutoRtlInitializeContext
1008 stdcall RtlInitializeCriticalSectionAndSpinCount(ptr long) ChpeAutoRtlInitializeCriticalSectionAndSpinCount
1009 stdcall -version=0x600+ RtlInitializeCriticalSectionEx(ptr long long) ChpeAutoRtlInitializeCriticalSectionEx
1010 stdcall -version=0x600+ RtlInitializeExtendedContext(ptr long ptr) ChpeAutoRtlInitializeExtendedContext
1011 stdcall -version=0x600+ RtlInitializeExtendedContext2(ptr long ptr int64) ChpeAutoRtlInitializeExtendedContext2
1012 stdcall RtlInitializeGenericTable(ptr ptr ptr ptr ptr) ChpeAutoRtlInitializeGenericTable
1013 stdcall RtlInitializeGenericTableAvl(ptr ptr ptr ptr ptr) ChpeAutoRtlInitializeGenericTableAvl
1014 stdcall RtlInitializeHandleTable(long long ptr) ChpeAutoRtlInitializeHandleTable
1015 stdcall -version=0x600+ RtlInitializeNtUserPfn(ptr long ptr long ptr long) ChpeAutoRtlInitializeNtUserPfn
1016 stdcall RtlInitializeRXact(ptr long ptr) ChpeAutoRtlInitializeRXact
1017 stdcall RtlInitializeResource(ptr) ChpeAutoRtlInitializeResource
1020 stdcall RtlInitializeSid(ptr ptr long) ChpeAutoRtlInitializeSid
1021 stdcall RtlInsertElementGenericTable(ptr ptr long ptr) ChpeAutoRtlInsertElementGenericTable
1022 stdcall RtlInsertEntryHashTable(ptr ptr long ptr) ChpeAutoRtlInsertEntryHashTable
1023 stdcall RtlInsertElementGenericTableAvl(ptr ptr long ptr) ChpeAutoRtlInsertElementGenericTableAvl
1024 stdcall RtlInsertElementGenericTableFull(ptr ptr long ptr ptr long) ChpeAutoRtlInsertElementGenericTableFull
1025 stdcall RtlInsertElementGenericTableFullAvl(ptr ptr long ptr ptr long) ChpeAutoRtlInsertElementGenericTableFullAvl
1028 stdcall RtlInt64ToUnicodeString(double long ptr) ChpeAutoRtlInt64ToUnicodeString
1029 stdcall RtlIntegerToChar(long long long ptr) ChpeAutoRtlIntegerToChar
1030 stdcall RtlIntegerToUnicodeString(long long ptr) ChpeAutoRtlIntegerToUnicodeString
1036 stdcall -version=0x600+ RtlIoDecodeMemIoResource(ptr ptr ptr ptr) ChpeAutoRtlIoDecodeMemIoResource
1037 stdcall -version=0x600+ RtlIoEncodeMemIoResource(ptr long int64 int64 int64 int64) ChpeAutoRtlIoEncodeMemIoResource
1038 stdcall RtlIpv4AddressToStringA(ptr ptr) ChpeAutoRtlIpv4AddressToStringA
1039 stdcall RtlIpv4AddressToStringExA(ptr long ptr ptr) ChpeAutoRtlIpv4AddressToStringExA
1040 stdcall RtlIpv4AddressToStringExW(ptr long ptr ptr) ChpeAutoRtlIpv4AddressToStringExW
1041 stdcall RtlIpv4AddressToStringW(ptr ptr) ChpeAutoRtlIpv4AddressToStringW
1042 stdcall RtlIpv4StringToAddressA(str long ptr ptr) ChpeAutoRtlIpv4StringToAddressA
1043 stdcall RtlIpv4StringToAddressExA(str long ptr ptr) ChpeAutoRtlIpv4StringToAddressExA
1044 stdcall RtlIpv4StringToAddressExW(wstr long ptr ptr) ChpeAutoRtlIpv4StringToAddressExW
1045 stdcall RtlIpv4StringToAddressW(wstr long ptr ptr) ChpeAutoRtlIpv4StringToAddressW
1046 stdcall RtlIpv6AddressToStringA(ptr ptr) ChpeAutoRtlIpv6AddressToStringA
1047 stdcall RtlIpv6AddressToStringExA(ptr long long ptr ptr) ChpeAutoRtlIpv6AddressToStringExA
1048 stdcall RtlIpv6AddressToStringExW(ptr long long ptr ptr) ChpeAutoRtlIpv6AddressToStringExW
1049 stdcall RtlIpv6AddressToStringW(ptr ptr) ChpeAutoRtlIpv6AddressToStringW
1050 stdcall RtlIpv6StringToAddressA(str ptr ptr) ChpeAutoRtlIpv6StringToAddressA
1051 stdcall RtlIpv6StringToAddressExA(str ptr ptr ptr) ChpeAutoRtlIpv6StringToAddressExA
1052 stdcall RtlIpv6StringToAddressExW(wstr ptr ptr ptr) ChpeAutoRtlIpv6StringToAddressExW
1053 stdcall RtlIpv6StringToAddressW(wstr ptr ptr) ChpeAutoRtlIpv6StringToAddressW
1054 stdcall RtlIsActivationContextActive(ptr) ChpeAutoRtlIsActivationContextActive
1055 stdcall RtlIsCriticalSectionLocked(ptr) ChpeAutoRtlIsCriticalSectionLocked
1056 stdcall RtlIsCriticalSectionLockedByThread(ptr) ChpeAutoRtlIsCriticalSectionLockedByThread
1057 stdcall -version=0x600+ RtlIsCurrentProcess(ptr) ChpeAutoRtlIsCurrentProcess
1058 stdcall -version=0x600+ RtlIsCurrentThreadAttachExempt() ChpeStubRtlIsCurrentThreadAttachExempt
1059 stdcall RtlIsDosDeviceName_U(wstr) ChpeAutoRtlIsDosDeviceName_U
1060 stdcall RtlIsGenericTableEmpty(ptr) ChpeAutoRtlIsGenericTableEmpty
1061 stdcall RtlIsGenericTableEmptyAvl(ptr) ChpeAutoRtlIsGenericTableEmptyAvl
1062 stdcall -version=0x601+ RtlIsNameInExpression(ptr ptr long ptr) ChpeAutoRtlIsNameInExpression
1063 stdcall RtlIsMultiSessionSku() ChpeAutoRtlIsMultiSessionSku
1064 stdcall RtlIsMultiUsersInSessionSku() ChpeAutoRtlIsMultiUsersInSessionSku
1065 stdcall RtlIsNameLegalDOS8Dot3(ptr ptr ptr) ChpeAutoRtlIsNameLegalDOS8Dot3
1066 stdcall -version=0x600+ RtlIsNormalizedString(long ptr long ptr) ChpeAutoRtlIsNormalizedString
1068 stdcall RtlIsStateSeparationEnabled() ChpeAutoRtlIsStateSeparationEnabled
1069 stdcall RtlIsTextUnicode(ptr long ptr) ChpeAutoRtlIsTextUnicode
1070 stdcall RtlIsThreadWithinLoaderCallout() ChpeAutoRtlIsThreadWithinLoaderCallout
1071 stdcall RtlIsValidHandle(ptr ptr) ChpeAutoRtlIsValidHandle
1072 stdcall RtlIsValidIndexHandle(ptr long ptr) ChpeAutoRtlIsValidIndexHandle
1073 stdcall -version=0x600+ RtlIsValidLocaleName(wstr long) ChpeAutoRtlIsValidLocaleName
1074 stdcall -version=0x600+ RtlLCIDToCultureName(long ptr) ChpeAutoRtlLCIDToCultureName
1075 stdcall RtlLargeIntegerToChar(ptr long long ptr) ChpeAutoRtlLargeIntegerToChar
1076 stdcall -version=0x600+ RtlLcidToLocaleName(long ptr long long) ChpeAutoRtlLcidToLocaleName
1078 stdcall RtlLengthRequiredSid(long) ChpeAutoRtlLengthRequiredSid
1079 stdcall RtlLengthSecurityDescriptor(ptr) ChpeAutoRtlLengthSecurityDescriptor
1080 stdcall RtlLengthSid(ptr) ChpeAutoRtlLengthSid
1081 stdcall RtlLocalTimeToSystemTime(ptr ptr) ChpeAutoRtlLocalTimeToSystemTime
1082 stdcall -version=0x600+ RtlLocaleNameToLcid(wstr ptr long) ChpeAutoRtlLocaleNameToLcid
1083 stdcall RtlLockBootStatusData(ptr) ChpeAutoRtlLockBootStatusData
1084 stdcall -version=0x600+ RtlLockCurrentThread() ChpeStubRtlLockCurrentThread
1085 stdcall RtlLockHeap(long) ChpeAutoRtlLockHeap
1086 stdcall -version=0x600+ RtlLockMemoryBlockLookaside(long) ChpeStubRtlLockMemoryBlockLookaside
1087 stdcall RtlLockMemoryStreamRegion(ptr int64 int64 long) ChpeAutoRtlLockMemoryStreamRegion
1088 stdcall -version=0x600+ RtlLockMemoryZone(long) ChpeStubRtlLockMemoryZone
1089 stdcall -version=0x600+ RtlLockModuleSection(long) ChpeStubRtlLockModuleSection
1091 stdcall  RtlLogStackBackTrace() ChpeStubRtlLogStackBackTrace
1092 stdcall RtlLookupAtomInAtomTable(ptr wstr ptr) ChpeAutoRtlLookupAtomInAtomTable
1093 stdcall RtlLookupElementGenericTable(ptr ptr) ChpeAutoRtlLookupElementGenericTable
1094 stdcall RtlLookupEntryHashTable(ptr long ptr) ChpeAutoRtlLookupEntryHashTable
1095 stdcall RtlRemoveEntryHashTable(ptr ptr ptr) ChpeAutoRtlRemoveEntryHashTable
1096 stdcall RtlLookupElementGenericTableAvl(ptr ptr) ChpeAutoRtlLookupElementGenericTableAvl
1097 stdcall RtlLookupElementGenericTableFull(ptr ptr ptr long) ChpeAutoRtlLookupElementGenericTableFull
1098 stdcall RtlLookupElementGenericTableFullAvl(ptr ptr ptr long) ChpeAutoRtlLookupElementGenericTableFullAvl
1101 stdcall RtlMakeSelfRelativeSD(ptr ptr ptr) ChpeAutoRtlMakeSelfRelativeSD
1102 stdcall RtlMapGenericMask(long ptr) ChpeAutoRtlMapGenericMask
1103 stdcall RtlMapSecurityErrorToNtStatus(long) ChpeAutoRtlMapSecurityErrorToNtStatus
1105 stdcall RtlMultiAppendUnicodeStringBuffer(ptr long ptr) ChpeAutoRtlMultiAppendUnicodeStringBuffer
1106 stdcall RtlMultiByteToUnicodeN(ptr long ptr ptr long) ChpeAutoRtlMultiByteToUnicodeN
1107 stdcall RtlMultiByteToUnicodeSize(ptr str long) ChpeAutoRtlMultiByteToUnicodeSize
1108 stdcall RtlMultipleAllocateHeap(ptr long ptr long ptr) ChpeAutoRtlMultipleAllocateHeap
1109 stdcall RtlMultipleFreeHeap(ptr long long ptr) ChpeAutoRtlMultipleFreeHeap
1110 stdcall RtlNewInstanceSecurityObject(long long ptr ptr ptr ptr ptr long ptr ptr) ChpeAutoRtlNewInstanceSecurityObject
1111 stdcall RtlNewSecurityGrantedAccess(long ptr ptr ptr ptr ptr) ChpeAutoRtlNewSecurityGrantedAccess
1112 stdcall RtlNewSecurityObject(ptr ptr ptr long ptr ptr) ChpeAutoRtlNewSecurityObject
1113 stdcall RtlNewSecurityObjectEx(ptr ptr ptr ptr long long ptr ptr) ChpeAutoRtlNewSecurityObjectEx
1114 stdcall RtlNewSecurityObjectWithMultipleInheritance(ptr ptr ptr ptr long long long ptr ptr) ChpeAutoRtlNewSecurityObjectWithMultipleInheritance
1115 stdcall RtlNormalizeProcessParams(ptr) ChpeAutoRtlNormalizeProcessParams
1116 stdcall -version=0x600+ RtlNormalizeString(long ptr long ptr ptr) ChpeAutoRtlNormalizeString
1117 stdcall RtlNtPathNameToDosPathName(long ptr ptr ptr) ChpeAutoRtlNtPathNameToDosPathName
1119 stdcall RtlNtStatusToDosErrorNoTeb(long) ChpeAutoRtlNtStatusToDosErrorNoTeb
1120 stub -version=0x600+ RtlNtdllName
1121 stdcall RtlNumberGenericTableElements(ptr) ChpeAutoRtlNumberGenericTableElements
1122 stdcall RtlNumberGenericTableElementsAvl(ptr) ChpeAutoRtlNumberGenericTableElementsAvl
1123 stdcall RtlNumberOfClearBits(ptr) ChpeAutoRtlNumberOfClearBits
1124 stdcall RtlNumberOfSetBits(ptr) ChpeAutoRtlNumberOfSetBits
1125 stdcall -version=0x600+ RtlNumberOfSetBitsUlongPtr(long) ChpeAutoRtlNumberOfSetBitsUlongPtr
1126 stdcall RtlOemStringToUnicodeSize(ptr) ChpeAutoRtlOemStringToUnicodeSize
1127 stdcall RtlOemStringToUnicodeString(ptr ptr long) ChpeAutoRtlOemStringToUnicodeString
1128 stdcall RtlOemToUnicodeN(ptr long ptr ptr long) ChpeAutoRtlOemToUnicodeN
1129 stdcall RtlOpenCurrentUser(long ptr) ChpeAutoRtlOpenCurrentUser
1130 stdcall -version=0x600+ RtlOwnerAcesPresent(long) ChpeStubRtlOwnerAcesPresent
1132 stdcall RtlPinAtomInAtomTable(ptr long) ChpeAutoRtlPinAtomInAtomTable
1133 stdcall RtlPopFrame(ptr) ChpeAutoRtlPopFrame
1134 stdcall RtlPrefixString(ptr ptr long) ChpeAutoRtlPrefixString
1135 stdcall RtlPrefixUnicodeString(ptr ptr long) ChpeAutoRtlPrefixUnicodeString
1136 stdcall -version=0x600+ RtlPrepareForProcessCloning() ChpeStubRtlPrepareForProcessCloning
1137 stdcall -version=0x600+ RtlProcessFlsData(ptr long) ChpeAutoRtlProcessFlsData
1138 stdcall RtlProtectHeap(ptr long) ChpeAutoRtlProtectHeap
1139 stdcall RtlPushFrame(ptr) ChpeAutoRtlPushFrame
1140 stdcall -version=0x600+ RtlQueryActivationContextApplicationSettings(long ptr wstr wstr ptr ptr ptr) ChpeAutoRtlQueryActivationContextApplicationSettings
1141 stdcall RtlQueryAtomInAtomTable(ptr long ptr ptr ptr ptr) ChpeAutoRtlQueryAtomInAtomTable
1142 stdcall -version=0x600+ RtlQueryCriticalSectionOwner(ptr) ChpeStubRtlQueryCriticalSectionOwner
1144 stdcall -version=0x600+ RtlQueryDynamicTimeZoneInformation(ptr) ChpeAutoRtlQueryDynamicTimeZoneInformation
1145 stdcall -version=0x600+ RtlQueryElevationFlags(ptr) ChpeAutoRtlQueryElevationFlags
1147 stdcall RtlQueryEnvironmentVariable_U(ptr ptr ptr) ChpeAutoRtlQueryEnvironmentVariable_U
1148 stdcall RtlQueryHeapInformation(long long ptr long ptr) ChpeAutoRtlQueryHeapInformation
1149 stdcall RtlQueryInformationAcl(ptr ptr long long) ChpeAutoRtlQueryInformationAcl
1150 stdcall RtlQueryInformationActivationContext(long long ptr long ptr long ptr) ChpeAutoRtlQueryInformationActivationContext
1151 stdcall RtlQueryInformationActiveActivationContext(long ptr long ptr) ChpeAutoRtlQueryInformationActiveActivationContext
1152 stdcall RtlQueryInterfaceMemoryStream(ptr ptr ptr) ChpeAutoRtlQueryInterfaceMemoryStream
1153 stdcall -version=0x600+ RtlQueryModuleInformation(ptr long ptr) ChpeStubRtlQueryModuleInformation
1154 stdcall  RtlQueryProcessBackTraceInformation(ptr) ChpeStubRtlQueryProcessBackTraceInformation
1155 stdcall RtlQueryProcessDebugInformation(long long ptr) ChpeAutoRtlQueryProcessDebugInformation
1156 stdcall RtlQueryProcessHeapInformation(ptr) ChpeAutoRtlQueryProcessHeapInformation
1157 stdcall  RtlQueryProcessLockInformation(ptr) ChpeStubRtlQueryProcessLockInformation
1158 stdcall RtlQueryProcessPlaceholderCompatibilityMode() ChpeAutoRtlQueryProcessPlaceholderCompatibilityMode
1159 stdcall RtlQueryRegistryValues(long ptr ptr ptr ptr) ChpeAutoRtlQueryRegistryValues
1160 stdcall RtlQueryRegistryValuesEx(long ptr ptr ptr ptr) ChpeAutoRtlQueryRegistryValuesEx
1161 stdcall RtlQuerySecurityObject(ptr long ptr long ptr) ChpeAutoRtlQuerySecurityObject
1162 stdcall RtlQueryTagHeap(ptr long long long ptr) ChpeAutoRtlQueryTagHeap
1163 stdcall RtlQueryThreadPlaceholderCompatibilityMode() ChpeAutoRtlQueryThreadPlaceholderCompatibilityMode
1164 stdcall RtlQueryTimeZoneInformation(ptr) ChpeAutoRtlQueryTimeZoneInformation
1165 stdcall RtlQueueApcWow64Thread(ptr ptr ptr ptr ptr) ChpeAutoRtlQueueApcWow64Thread
1170 stdcall RtlRandomEx(ptr) ChpeAutoRtlRandomEx
1171 stdcall -version=0x602+ RtlRbInsertNodeEx(ptr ptr long ptr) ChpeAutoRtlRbInsertNodeEx
1172 stdcall -version=0x602+ RtlRbRemoveNode(ptr ptr) ChpeAutoRtlRbRemoveNode
1174 stdcall RtlReadMemoryStream(ptr ptr long ptr) ChpeAutoRtlReadMemoryStream
1175 stdcall RtlReadOutOfProcessMemoryStream(ptr ptr long ptr) ChpeAutoRtlReadOutOfProcessMemoryStream
1176 stdcall RtlRealPredecessor(ptr) ChpeAutoRtlRealPredecessor
1177 stdcall RtlRealSuccessor(ptr) ChpeAutoRtlRealSuccessor
1178 stdcall RtlRegisterSecureMemoryCacheCallback(ptr) ChpeAutoRtlRegisterSecureMemoryCacheCallback
1179 stdcall RtlRegisterCfgTargetRange(ptr long) ChpeAutoRtlRegisterCfgTargetRange
1180 stdcall -version=0x600+ RtlRegisterThreadWithCsrss() ChpeStubRtlRegisterThreadWithCsrss
1182 stdcall RtlReleaseActivationContext(ptr) ChpeAutoRtlReleaseActivationContext
1184 stdcall -version=0x600+ RtlReleasePath(ptr) ChpeAutoRtlReleasePath
1185 stdcall RtlReleasePebLock() ChpeAutoRtlReleasePebLock
1187 stdcall RtlReleaseRelativeName(ptr) ChpeAutoRtlReleaseRelativeName
1188 stdcall RtlReleaseResource(ptr) ChpeAutoRtlReleaseResource
1191 stdcall RtlRemoteCall(ptr ptr ptr long ptr long long) ChpeAutoRtlRemoteCall
1192 stdcall -version=0x600+ RtlRemovePrivileges(ptr ptr long) ChpeAutoRtlRemovePrivileges
1195 stdcall -version=0x600+ RtlReportException(long long long) ChpeStubRtlReportException
1196 stdcall -version=0x601+ RtlReportSilentProcessExit(ptr long) ChpeAutoRtlReportSilentProcessExit
1197 stdcall -version=0x600+ RtlResetMemoryBlockLookaside(long) ChpeStubRtlResetMemoryBlockLookaside
1198 stdcall -version=0x600+ RtlResetMemoryZone(long) ChpeStubRtlResetMemoryZone
1199 stdcall -version=0x600+ RtlResetNtUserPfn() ChpeAutoRtlResetNtUserPfn
1200 stdcall RtlResetRtlTranslations(ptr) ChpeAutoRtlResetRtlTranslations
1203 stdcall -version=0x600+ RtlRetrieveNtUserPfn(ptr ptr ptr) ChpeAutoRtlRetrieveNtUserPfn
1204 stdcall RtlRevertMemoryStream(ptr) ChpeAutoRtlRevertMemoryStream
1205 stdcall RtlRunDecodeUnicodeString(long ptr) ChpeAutoRtlRunDecodeUnicodeString
1206 stdcall RtlRunEncodeUnicodeString(long ptr) ChpeAutoRtlRunEncodeUnicodeString
1207 stdcall -version=0x600+ RtlRunOnceBeginInitialize(ptr long ptr) ChpeAutoRtlRunOnceBeginInitialize
1208 stdcall -version=0x600+ RtlRunOnceComplete(ptr long ptr) ChpeAutoRtlRunOnceComplete
1211 stdcall RtlSecondsSince1970ToTime(long ptr) ChpeAutoRtlSecondsSince1970ToTime
1212 stdcall RtlSecondsSince1980ToTime(long ptr) ChpeAutoRtlSecondsSince1980ToTime
1213 stdcall RtlSeekMemoryStream(ptr int64 long ptr) ChpeAutoRtlSeekMemoryStream
1214 stdcall RtlSelfRelativeToAbsoluteSD2(ptr ptr) ChpeAutoRtlSelfRelativeToAbsoluteSD2
1215 stdcall RtlSelfRelativeToAbsoluteSD(ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr) ChpeAutoRtlSelfRelativeToAbsoluteSD
1217 stdcall RtlSetAllBits(ptr) ChpeAutoRtlSetAllBits
1218 stdcall RtlSetAttributesSecurityDescriptor(ptr long ptr) ChpeAutoRtlSetAttributesSecurityDescriptor
1219 stdcall RtlSetBits(ptr long long) ChpeAutoRtlSetBits
1220 stdcall RtlSetCfgTargetValidity(ptr long long ptr) ChpeAutoRtlSetCfgTargetValidity
1221 stdcall RtlSetControlSecurityDescriptor(ptr long long) ChpeAutoRtlSetControlSecurityDescriptor
1223 stdcall RtlSetCurrentDirectory_U(ptr) ChpeAutoRtlSetCurrentDirectory_U
1224 stdcall RtlSetCurrentEnvironment(wstr ptr) ChpeAutoRtlSetCurrentEnvironment
1225 stdcall -version=0x600+ RtlSetCurrentTransaction(ptr) ChpeAutoRtlSetCurrentTransaction
1226 stdcall RtlSetDaclSecurityDescriptor(ptr long ptr long) ChpeAutoRtlSetDaclSecurityDescriptor
1227 stdcall -version=0x600+ RtlSetDynamicTimeZoneInformation(ptr) ChpeAutoRtlSetDynamicTimeZoneInformation
1228 stdcall RtlSetEnvironmentStrings(wstr long) ChpeAutoRtlSetEnvironmentStrings
1229 stdcall -version=0x600+ RtlSetEnvironmentVar(ptr ptr long ptr long) ChpeStubRtlSetEnvironmentVar
1230 stdcall RtlSetEnvironmentVariable(ptr ptr ptr) ChpeAutoRtlSetEnvironmentVariable
1231 stdcall -version=0x600+ RtlSetExtendedFeaturesMask(ptr int64) ChpeAutoRtlSetExtendedFeaturesMask
1232 stdcall RtlSetGroupSecurityDescriptor(ptr ptr long) ChpeAutoRtlSetGroupSecurityDescriptor
1233 stdcall RtlSetHeapInformation(ptr long ptr ptr) ChpeAutoRtlSetHeapInformation
1234 stdcall RtlSetInformationAcl(ptr ptr long long) ChpeAutoRtlSetInformationAcl
1235 stdcall RtlSetIoCompletionCallback(long ptr long) ChpeAutoRtlSetIoCompletionCallback
1237 stdcall RtlSetLastWin32ErrorAndNtStatusFromNtStatus(long) ChpeAutoRtlSetLastWin32ErrorAndNtStatusFromNtStatus
1238 stdcall RtlSetMemoryStreamSize(ptr int64) ChpeAutoRtlSetMemoryStreamSize
1239 stdcall RtlSetOwnerSecurityDescriptor(ptr ptr long) ChpeAutoRtlSetOwnerSecurityDescriptor
1240 stdcall -version=0x602+ RtlSetPortableOperatingSystem(long) ChpeAutoRtlSetPortableOperatingSystem
1241 stdcall -version=0x600+ RtlSetProcessDebugInformation(ptr long ptr) ChpeStubRtlSetProcessDebugInformation
1242 stdcall -version=0x600+ RtlSetProcessPreferredUILanguages(long ptr ptr) ChpeAutoRtlSetProcessPreferredUILanguages
1243 cdecl RtlSetProcessIsCritical(long ptr long) ChpeAutoRtlSetProcessIsCritical
1244 stdcall RtlSetProcessPlaceholderCompatibilityMode(long) ChpeAutoRtlSetProcessPlaceholderCompatibilityMode
1245 stdcall RtlSetSaclSecurityDescriptor(ptr long ptr long) ChpeAutoRtlSetSaclSecurityDescriptor
1246 stdcall RtlSetSecurityDescriptorRMControl(ptr ptr) ChpeAutoRtlSetSecurityDescriptorRMControl
1247 stdcall RtlSetSecurityObject(long ptr ptr ptr ptr) ChpeAutoRtlSetSecurityObject
1248 stdcall RtlSetSecurityObjectEx(long ptr ptr long ptr ptr) ChpeAutoRtlSetSecurityObjectEx
1249 stdcall RtlSetThreadErrorMode(long ptr) ChpeAutoRtlSetThreadErrorMode
1250 cdecl RtlSetThreadIsCritical(long ptr long) ChpeAutoRtlSetThreadIsCritical
1251 stdcall RtlSetThreadPlaceholderCompatibilityMode(long) ChpeAutoRtlSetThreadPlaceholderCompatibilityMode
1252 stdcall RtlSetThreadPoolStartFunc(ptr ptr) ChpeAutoRtlSetThreadPoolStartFunc
1253 stdcall -version=0x600+ RtlSetThreadPreferredUILanguages(long ptr ptr) ChpeAutoRtlSetThreadPreferredUILanguages
1254 stdcall RtlSetTimeZoneInformation(ptr) ChpeAutoRtlSetTimeZoneInformation
1255 stdcall RtlSetTimer(ptr ptr ptr ptr long long long) ChpeAutoRtlSetTimer
1256 stdcall RtlSetUnhandledExceptionFilter(ptr) ChpeAutoRtlSetUnhandledExceptionFilter
1257 stdcall RtlSetUserFlagsHeap(ptr long ptr long long) ChpeAutoRtlSetUserFlagsHeap
1258 stdcall RtlSetUserValueHeap(ptr long ptr ptr) ChpeAutoRtlSetUserValueHeap
1259 stdcall -version=0x600+ RtlSidDominates(long long ptr) ChpeStubRtlSidDominates
1260 stdcall -version=0x600+ RtlSidEqualLevel(long long ptr) ChpeStubRtlSidEqualLevel
1261 stdcall -version=0x600+ RtlSidHashInitialize(ptr long ptr) ChpeStubRtlSidHashInitialize
1262 stdcall -version=0x600+ RtlSidHashLookup(long ptr) ChpeStubRtlSidHashLookup
1263 stdcall -version=0x600+ RtlSidIsHigherLevel(long long ptr) ChpeStubRtlSidIsHigherLevel
1265 stdcall -version=0x600+ RtlSleepConditionVariableCS(ptr ptr ptr) ChpeAutoRtlSleepConditionVariableCS
1266 stdcall -version=0x600+ RtlSleepConditionVariableSRW(ptr ptr ptr long) ChpeAutoRtlSleepConditionVariableSRW
1267 stdcall RtlSplay(ptr) ChpeAutoRtlSplay
1268 stdcall RtlStartRXact(ptr) ChpeAutoRtlStartRXact
1269 stdcall RtlStatMemoryStream(ptr ptr long) ChpeAutoRtlStatMemoryStream
1270 stdcall RtlStringFromGUID(ptr ptr) ChpeAutoRtlStringFromGUID
1271 stdcall RtlSubAuthorityCountSid(ptr) ChpeAutoRtlSubAuthorityCountSid
1272 stdcall RtlSubAuthoritySid(ptr long) ChpeAutoRtlSubAuthoritySid
1273 stdcall RtlSubtreePredecessor(ptr) ChpeAutoRtlSubtreePredecessor
1274 stdcall RtlSubtreeSuccessor(ptr) ChpeAutoRtlSubtreeSuccessor
1275 stdcall RtlSystemTimeToLocalTime(ptr ptr) ChpeAutoRtlSystemTimeToLocalTime
1276 stdcall -version=0x600+ RtlTestBit(ptr long) ChpeAutoRtlTestBit
1277 stdcall RtlTimeFieldsToTime(ptr ptr) ChpeAutoRtlTimeFieldsToTime
1278 stdcall RtlTimeToElapsedTimeFields(long long) ChpeAutoRtlTimeToElapsedTimeFields
1279 stdcall RtlTimeToSecondsSince1970(ptr ptr) ChpeAutoRtlTimeToSecondsSince1970
1280 stdcall RtlTimeToSecondsSince1980(ptr ptr) ChpeAutoRtlTimeToSecondsSince1980
1281 stdcall RtlTimeToTimeFields(long long) ChpeAutoRtlTimeToTimeFields
1282 stdcall RtlTraceDatabaseAdd(ptr long ptr ptr) ChpeAutoRtlTraceDatabaseAdd
1283 stdcall RtlTraceDatabaseCreate(long ptr long long ptr) ChpeAutoRtlTraceDatabaseCreate
1284 stdcall RtlTraceDatabaseDestroy(ptr) ChpeAutoRtlTraceDatabaseDestroy
1285 stdcall RtlTraceDatabaseEnumerate(ptr ptr ptr) ChpeAutoRtlTraceDatabaseEnumerate
1286 stdcall RtlTraceDatabaseFind(ptr long ptr ptr) ChpeAutoRtlTraceDatabaseFind
1287 stdcall RtlTraceDatabaseLock(ptr) ChpeAutoRtlTraceDatabaseLock
1288 stdcall RtlTraceDatabaseUnlock(ptr) ChpeAutoRtlTraceDatabaseUnlock
1289 stdcall RtlTraceDatabaseValidate(ptr) ChpeAutoRtlTraceDatabaseValidate
1290 stdcall RtlTryAcquirePebLock() ChpeAutoRtlTryAcquirePebLock
1294 stdcall RtlUnhandledExceptionFilter2(ptr long) ChpeAutoRtlUnhandledExceptionFilter2
1295 stdcall RtlUnhandledExceptionFilter(ptr) ChpeAutoRtlUnhandledExceptionFilter
1296 stdcall RtlUnicodeStringToAnsiSize(ptr) ChpeAutoRtlUnicodeStringToAnsiSize
1297 stdcall -version=0x601+ RtlUnicodeToUTF8N(ptr long ptr wstr long) ChpeAutoRtlUnicodeToUTF8N
1298 stdcall -version=0xA00+ RtlUTF8StringToUnicodeString(ptr ptr long) ChpeAutoRtlUTF8StringToUnicodeString
1300 stdcall RtlUnicodeStringToAnsiString(ptr ptr long) ChpeAutoRtlUnicodeStringToAnsiString
1301 stdcall RtlUnicodeStringToCountedOemString(ptr ptr long) ChpeAutoRtlUnicodeStringToCountedOemString
1302 stdcall RtlUnicodeStringToInteger(ptr long ptr) ChpeAutoRtlUnicodeStringToInteger
1303 stdcall RtlUnicodeStringToOemSize(ptr) ChpeAutoRtlUnicodeStringToOemSize
1304 stdcall RtlUnicodeStringToOemString(ptr ptr long) ChpeAutoRtlUnicodeStringToOemString
1305 stdcall RtlUnicodeToCustomCPN(ptr ptr long ptr wstr long) ChpeAutoRtlUnicodeToCustomCPN
1306 stdcall RtlUnicodeToMultiByteN(ptr long ptr ptr long) ChpeAutoRtlUnicodeToMultiByteN
1307 stdcall RtlUnicodeToMultiByteSize(ptr ptr long) ChpeAutoRtlUnicodeToMultiByteSize
1308 stdcall RtlUnicodeToOemN(ptr long ptr ptr long) ChpeAutoRtlUnicodeToOemN
1309 stdcall RtlUniform(ptr) ChpeAutoRtlUniform
1310 stdcall RtlUnlockBootStatusData(ptr) ChpeAutoRtlUnlockBootStatusData
1311 stdcall -version=0x600+ RtlUnlockCurrentThread() ChpeStubRtlUnlockCurrentThread
1312 stdcall RtlUnlockHeap(long) ChpeAutoRtlUnlockHeap
1313 stdcall -version=0x600+ RtlUnlockMemoryBlockLookaside(long) ChpeStubRtlUnlockMemoryBlockLookaside
1314 stdcall RtlUnlockMemoryStreamRegion(ptr int64 int64 long) ChpeAutoRtlUnlockMemoryStreamRegion
1315 stdcall -version=0x600+ RtlUnlockMemoryZone(long) ChpeStubRtlUnlockMemoryZone
1316 stdcall -version=0x600+ RtlUnlockModuleSection(long) ChpeStubRtlUnlockModuleSection
1319 stdcall RtlUnregisterCfgTargetRange(ptr) ChpeAutoRtlUnregisterCfgTargetRange
1320 stdcall RtlUpcaseUnicodeChar(long) ChpeAutoRtlUpcaseUnicodeChar
1321 stdcall RtlUpcaseUnicodeString(ptr ptr long) ChpeAutoRtlUpcaseUnicodeString
1322 stdcall RtlUpcaseUnicodeStringToAnsiString(ptr ptr long) ChpeAutoRtlUpcaseUnicodeStringToAnsiString
1323 stdcall RtlUpcaseUnicodeStringToCountedOemString(ptr ptr long) ChpeAutoRtlUpcaseUnicodeStringToCountedOemString
1324 stdcall RtlUpcaseUnicodeStringToOemString(ptr ptr long) ChpeAutoRtlUpcaseUnicodeStringToOemString
1325 stdcall RtlUpcaseUnicodeToCustomCPN(ptr ptr long ptr wstr long) ChpeAutoRtlUpcaseUnicodeToCustomCPN
1326 stdcall RtlUpcaseUnicodeToMultiByteN(ptr long ptr ptr long) ChpeAutoRtlUpcaseUnicodeToMultiByteN
1327 stdcall RtlUpcaseUnicodeToOemN(ptr long ptr ptr long) ChpeAutoRtlUpcaseUnicodeToOemN
1328 stdcall -version=0x600+ RtlUpdateClonedCriticalSection(long) ChpeStubRtlUpdateClonedCriticalSection
1329 stdcall -version=0x600+ RtlUpdateClonedSRWLock(ptr long) ChpeStubRtlUpdateClonedSRWLock
1330 stdcall RtlUpdateTimer(ptr ptr long long) ChpeAutoRtlUpdateTimer
1331 stdcall RtlUpperChar(long) ChpeAutoRtlUpperChar
1332 stdcall RtlUpperString(ptr ptr) ChpeAutoRtlUpperString
1334 stdcall RtlValidAcl(ptr) ChpeAutoRtlValidAcl
1335 stdcall RtlValidRelativeSecurityDescriptor(ptr long long) ChpeAutoRtlValidRelativeSecurityDescriptor
1336 stdcall RtlValidSecurityDescriptor(ptr) ChpeAutoRtlValidSecurityDescriptor
1337 stdcall RtlValidSid(ptr) ChpeAutoRtlValidSid
1338 stdcall RtlValidateHeap(long long ptr) ChpeAutoRtlValidateHeap
1339 stdcall RtlValidateProcessHeaps() ChpeAutoRtlValidateProcessHeaps
1340 stdcall RtlValidateUnicodeString(long ptr) ChpeAutoRtlValidateUnicodeString
1341 stdcall RtlVerifyVersionInfo(ptr long double) ChpeAutoRtlVerifyVersionInfo
1343 stdcall RtlVirtualUnwind2(long int64 int64 ptr ptr ptr ptr ptr ptr ptr ptr ptr long) ChpeAutoRtlVirtualUnwind2
1349 stdcall RtlWalkFrameChain(ptr long long) ChpeAutoRtlWalkFrameChain
1350 stdcall RtlWeaklyEnumerateEntryHashTable(ptr ptr) ChpeAutoRtlWeaklyEnumerateEntryHashTable
1351 stdcall RtlWalkHeap(long ptr) ChpeAutoRtlWalkHeap
1352 stdcall -version=0x600+ RtlWerpReportException(long long ptr long long ptr) ChpeStubRtlWerpReportException
1353 stdcall -version=0x600+ RtlWow64CallFunction64() ChpeStubRtlWow64CallFunction64
1354 stdcall RtlWow64EnableFsRedirection(long) ChpeAutoRtlWow64EnableFsRedirection
1355 stdcall RtlWow64EnableFsRedirectionEx(long ptr) ChpeAutoRtlWow64EnableFsRedirectionEx
1356 stdcall -version=0x600+ RtlOpenCrossProcessEmulatorWorkConnection(ptr ptr ptr) ChpeAutoRtlOpenCrossProcessEmulatorWorkConnection
1357 stdcall -version=0x600+ RtlWow64GetCpuAreaInfo(ptr long ptr) ChpeAutoRtlWow64GetCpuAreaInfo
1358 stdcall -version=0x600+ RtlWow64GetCurrentMachine() ChpeAutoRtlWow64GetCurrentMachine
1359 stdcall -version=0x600+ RtlWow64GetProcessMachines(ptr ptr ptr) ChpeAutoRtlWow64GetProcessMachines
1360 stdcall -version=0x600+ RtlWow64GetSharedInfoProcess(ptr ptr ptr) ChpeAutoRtlWow64GetSharedInfoProcess
1361 stdcall -version=0x600+ RtlWow64GetThreadContext(ptr ptr) ChpeAutoRtlWow64GetThreadContext
1363 stdcall -version=0x600+ RtlWow64IsWowGuestMachineSupported(long ptr) ChpeAutoRtlWow64IsWowGuestMachineSupported
1364 stdcall -version=0x600+ RtlWow64LogMessageInEventLogger(long long long) ChpeStubRtlWow64LogMessageInEventLogger
1365 stdcall -version=0x600+ RtlWow64PopCrossProcessWorkFromFreeList(ptr) ChpeAutoRtlWow64PopCrossProcessWorkFromFreeList
1366 stdcall -version=0x600+ RtlWow64PushCrossProcessWorkOntoWorkList(ptr ptr ptr) ChpeAutoRtlWow64PushCrossProcessWorkOntoWorkList
1367 stdcall -version=0x600+ RtlWow64RequestCrossProcessHeavyFlush(ptr) ChpeAutoRtlWow64RequestCrossProcessHeavyFlush
1368 stdcall -version=0x600+ RtlWow64SetThreadContext(ptr ptr) ChpeAutoRtlWow64SetThreadContext
1369 stdcall -version=0x600+ RtlWow64SuspendThread(ptr ptr) ChpeAutoRtlWow64SuspendThread
1370 stdcall RtlWriteMemoryStream(ptr ptr long ptr) ChpeAutoRtlWriteMemoryStream
1371 stdcall RtlWriteRegistryValue(long ptr ptr long ptr long) ChpeAutoRtlWriteRegistryValue
1372 stdcall RtlZeroHeap(ptr long) ChpeAutoRtlZeroHeap
1374 stdcall RtlZombifyActivationContext(ptr) ChpeAutoRtlZombifyActivationContext
1376 stdcall -version=0x600+ RtlpCheckDynamicTimeZoneInformation(ptr long) ChpeStubRtlpCheckDynamicTimeZoneInformation
1377 stdcall -version=0x600+ RtlpCleanupRegistryKeys() ChpeStubRtlpCleanupRegistryKeys
1378 stdcall -version=0x600+ RtlpConvertCultureNamesToLCIDs(wstr ptr) ChpeStubRtlpConvertCultureNamesToLCIDs
1379 stdcall -version=0x600+ RtlpConvertLCIDsToCultureNames(wstr ptr) ChpeStubRtlpConvertLCIDsToCultureNames
1380 stdcall -version=0x600+ RtlpCreateProcessRegistryInfo(ptr) ChpeStubRtlpCreateProcessRegistryInfo
1381 stdcall RtlpEnsureBufferSize(long ptr long) ChpeAutoRtlpEnsureBufferSize
1382 stdcall -version=0x600+ RtlpGetLCIDFromLangInfoNode(long long ptr) ChpeStubRtlpGetLCIDFromLangInfoNode
1383 stdcall -version=0x600+ RtlpGetNameFromLangInfoNode(long long long) ChpeStubRtlpGetNameFromLangInfoNode
1384 stdcall -version=0x600+ RtlpGetSystemDefaultUILanguage(ptr long) ChpeStubRtlpGetSystemDefaultUILanguage
1385 stdcall -version=0x600+ RtlpGetUserOrMachineUILanguage4NLS(long long ptr) ChpeStubRtlpGetUserOrMachineUILanguage4NLS
1386 stdcall -version=0x600+ RtlpInitializeLangRegistryInfo(ptr) ChpeStubRtlpInitializeLangRegistryInfo
1387 stdcall -version=0x600+ RtlpIsQualifiedLanguage(long ptr long) ChpeStubRtlpIsQualifiedLanguage
1388 stdcall -version=0x600+ RtlpLoadMachineUIByPolicy(ptr long ptr) ChpeStubRtlpLoadMachineUIByPolicy
1389 stdcall -version=0x600+ RtlpLoadUserUIByPolicy(ptr long ptr) ChpeStubRtlpLoadUserUIByPolicy
1390 stdcall -version=0x600+ RtlpMuiFreeLangRegistryInfo(long) ChpeStubRtlpMuiFreeLangRegistryInfo
1391 stdcall -version=0x600+ RtlpMuiRegCreateRegistryInfo() ChpeStubRtlpMuiRegCreateRegistryInfo
1392 stdcall -version=0x600+ RtlpMuiRegFreeRegistryInfo(long long) ChpeStubRtlpMuiRegFreeRegistryInfo
1393 stdcall -version=0x600+ RtlpMuiRegLoadRegistryInfo(long long) ChpeStubRtlpMuiRegLoadRegistryInfo
1394 stdcall RtlpNotOwnerCriticalSection(ptr) ChpeAutoRtlpNotOwnerCriticalSection
1395 stdcall RtlpNtCreateKey(ptr long ptr long ptr ptr) ChpeAutoRtlpNtCreateKey
1396 stdcall RtlpNtEnumerateSubKey(ptr ptr long long) ChpeAutoRtlpNtEnumerateSubKey
1397 stdcall RtlpNtMakeTemporaryKey(ptr) ChpeAutoRtlpNtMakeTemporaryKey
1398 stdcall RtlpNtOpenKey(ptr long ptr long) ChpeAutoRtlpNtOpenKey
1399 stdcall RtlpNtQueryValueKey(ptr ptr ptr ptr long) ChpeAutoRtlpNtQueryValueKey
1400 stdcall RtlpNtSetValueKey(ptr long ptr long) ChpeAutoRtlpNtSetValueKey
1401 stdcall -version=0x600+ RtlpQueryDefaultUILanguage(ptr long) ChpeStubRtlpQueryDefaultUILanguage
1402 stdcall -version=0x600+ RtlpQueryProcessDebugInformationFromWow64(long ptr) ChpeStubRtlpQueryProcessDebugInformationFromWow64
1403 stdcall -version=0x600+ RtlpRefreshCachedUILanguage(wstr long) ChpeStubRtlpRefreshCachedUILanguage
1404 stdcall -version=0x600+ RtlpSetInstallLanguage(long ptr) ChpeStubRtlpSetInstallLanguage
1405 stdcall -version=0x600+ RtlpSetPreferredUILanguages(long ptr ptr) ChpeStubRtlpSetPreferredUILanguages
1406 stdcall RtlpUnWaitCriticalSection(ptr) ChpeAutoRtlpUnWaitCriticalSection
1407 stdcall -version=0x600+ RtlpVerifyAndCommitUILanguageSettings(long) ChpeStubRtlpVerifyAndCommitUILanguageSettings
1408 stdcall RtlpWaitForCriticalSection(ptr) ChpeAutoRtlpWaitForCriticalSection
1409 stdcall RtlxAnsiStringToUnicodeSize(ptr) ChpeAutoRtlxAnsiStringToUnicodeSize
1410 stdcall RtlxOemStringToUnicodeSize(ptr) ChpeAutoRtlxOemStringToUnicodeSize
1411 stdcall RtlxUnicodeStringToAnsiSize(ptr) ChpeAutoRtlxUnicodeStringToAnsiSize
1412 stdcall RtlxUnicodeStringToOemSize(ptr) ChpeAutoRtlxUnicodeStringToOemSize
1413 stdcall -version=0x600+ ShipAssert(long long) ChpeStubShipAssert
1414 stdcall -version=0x600+ ShipAssertGetBufferInfo(ptr ptr) ChpeStubShipAssertGetBufferInfo
1415 stdcall -version=0x600+ ShipAssertMsgA(long long) ChpeStubShipAssertMsgA
1416 stdcall -version=0x600+ ShipAssertMsgW(long long) ChpeStubShipAssertMsgW
1417 stdcall -version=0x600+ TpAllocAlpcCompletion(ptr ptr ptr ptr ptr) ChpeAutoTpAllocAlpcCompletion
1418 stdcall -version=0x600+ TpAllocAlpcCompletionEx(ptr ptr ptr ptr ptr) ChpeAutoTpAllocAlpcCompletionEx
1419 stdcall -version=0x600+ TpAllocCleanupGroup(ptr) ChpeAutoTpAllocCleanupGroup
1420 stdcall -version=0x600+ TpAllocIoCompletion(ptr ptr ptr ptr ptr) ChpeAutoTpAllocIoCompletion
1421 stdcall -version=0x600+ TpAllocPool(ptr ptr) ChpeAutoTpAllocPool
1422 stdcall -version=0x600+ TpAllocTimer(ptr ptr ptr ptr) ChpeAutoTpAllocTimer
1423 stdcall -version=0x600+ TpAllocWait(ptr ptr ptr ptr) ChpeAutoTpAllocWait
1424 stdcall -version=0x600+ TpAllocWork(ptr ptr ptr ptr) ChpeAutoTpAllocWork
1425 stdcall -version=0x600+ TpAlpcRegisterCompletionList(ptr) ChpeAutoTpAlpcRegisterCompletionList
1426 stdcall -version=0x600+ TpAlpcUnregisterCompletionList(ptr) ChpeAutoTpAlpcUnregisterCompletionList
1428 stdcall -version=0x600+ TpCallbackMayRunLong(ptr) ChpeAutoTpCallbackMayRunLong
1431 stdcall -version=0x600+ TpCallbackSendAlpcMessageOnCompletion(ptr ptr long ptr) ChpeAutoTpCallbackSendAlpcMessageOnCompletion
1432 stdcall -version=0x600+ TpCallbackSendPendingAlpcMessage(ptr) ChpeAutoTpCallbackSendPendingAlpcMessage
1436 stdcall -version=0x600+ TpCaptureCaller(long) ChpeStubTpCaptureCaller
1437 stdcall -version=0x600+ TpCheckTerminateWorker(ptr) ChpeAutoTpCheckTerminateWorker
1438 stdcall -version=0x600+ TpDbgDumpHeapUsage(long ptr long) ChpeStubTpDbgDumpHeapUsage
1439 stdcall -version=0x600+ TpDbgSetLogRoutine() ChpeStubTpDbgSetLogRoutine
1443 stdcall -version=0x601+ TpQueryPoolStackInformation(ptr ptr) ChpeAutoTpQueryPoolStackInformation
1444 stdcall -version=0x600+ TpReleaseAlpcCompletion(ptr) ChpeAutoTpReleaseAlpcCompletion
1454 stdcall -version=0x601+ TpSetPoolStackInformation(ptr ptr) ChpeAutoTpSetPoolStackInformation
1459 stdcall -version=0x600+ TpSimpleTryPost(ptr ptr ptr) ChpeAutoTpSimpleTryPost
1461 stdcall -version=0x600+ TpWaitForAlpcCompletion(ptr) ChpeAutoTpWaitForAlpcCompletion
1467 stdcall -version=0x600+ WerCheckEventEscalation(long ptr) ChpeStubWerCheckEventEscalation
1468 stdcall -version=0x600+ WerReportSQMEvent(long long long) ChpeStubWerReportSQMEvent
1469 stdcall -version=0x600+ WerReportWatsonEvent(long long long long) ChpeStubWerReportWatsonEvent
1470 stdcall -version=0x600+ WinSqmAddToStream(ptr long long long) ChpeStubWinSqmAddToStream
1471 stdcall -version=0x600+ WinSqmAddToStreamEx(ptr long long ptr long) ChpeStubWinSqmAddToStreamEx
1472 stdcall -version=0x600+ WinSqmEndSession(ptr) ChpeAutoWinSqmEndSession
1473 stdcall -version=0x600+ WinSqmEventEnabled(long ptr) ChpeAutoWinSqmEventEnabled
1474 stdcall -version=0x600+ WinSqmEventWrite(long long long) ChpeStubWinSqmEventWrite
1475 stdcall -version=0x600+ WinSqmIncrementDWORD(long long long) ChpeAutoWinSqmIncrementDWORD
1476 stdcall -version=0x600+ WinSqmIsOptedIn() ChpeAutoWinSqmIsOptedIn
1477 stdcall -version=0x600+ WinSqmSetDWORD(ptr long long) ChpeAutoWinSqmSetDWORD
1478 stdcall -version=0x600+ WinSqmSetDWORD64(ptr long int64) ChpeAutoWinSqmSetDWORD64
1479 stdcall -version=0x600+ WinSqmSetString(ptr long ptr) ChpeStubWinSqmSetString
1481 stdcall ZwAcceptConnectPort(ptr long ptr long long ptr) ChpeAutoZwAcceptConnectPort
1482 stdcall ZwAccessCheck(ptr long long ptr ptr ptr ptr ptr) ChpeAutoZwAccessCheck
1483 stdcall ZwAccessCheckAndAuditAlarm(ptr long ptr ptr ptr long ptr long ptr ptr ptr) ChpeAutoZwAccessCheckAndAuditAlarm
1484 stdcall ZwAccessCheckByType(ptr ptr ptr long ptr long ptr ptr long ptr ptr) ChpeAutoZwAccessCheckByType
1485 stdcall ZwAccessCheckByTypeAndAuditAlarm(ptr ptr ptr ptr ptr ptr long long long ptr long ptr long ptr ptr ptr) ChpeAutoZwAccessCheckByTypeAndAuditAlarm
1486 stdcall ZwAccessCheckByTypeResultList(ptr ptr ptr long ptr long ptr ptr long ptr ptr) ChpeAutoZwAccessCheckByTypeResultList
1487 stdcall ZwAccessCheckByTypeResultListAndAuditAlarm(ptr ptr ptr ptr ptr ptr long long long ptr long ptr long ptr ptr ptr) ChpeAutoZwAccessCheckByTypeResultListAndAuditAlarm
1488 stdcall ZwAccessCheckByTypeResultListAndAuditAlarmByHandle(ptr ptr ptr ptr ptr ptr ptr long long long ptr long ptr long ptr ptr ptr) ChpeAutoZwAccessCheckByTypeResultListAndAuditAlarmByHandle
1489 stub -version=0x600+ ZwAcquireCMFViewOwnership
1490 stdcall ZwAddAtom(ptr long ptr) ChpeAutoZwAddAtom
1491 stdcall ZwAddBootEntry(ptr long) ChpeAutoZwAddBootEntry
1492 stdcall ZwAddDriverEntry(ptr long) ChpeAutoZwAddDriverEntry
1493 stdcall ZwAdjustGroupsToken(long long long long long long) ChpeAutoZwAdjustGroupsToken
1494 stdcall ZwAdjustPrivilegesToken(long long long long long long) ChpeAutoZwAdjustPrivilegesToken
1495 stdcall ZwAlertResumeThread(long ptr) ChpeAutoZwAlertResumeThread
1496 stdcall ZwAlertThread(long) ChpeAutoZwAlertThread
1497 stdcall ZwAlertThreadByThreadId(long) ChpeAutoZwAlertThreadByThreadId
1498 stdcall ZwAllocateLocallyUniqueId(ptr) ChpeAutoZwAllocateLocallyUniqueId
1499 stdcall ZwAllocateUserPhysicalPages(ptr ptr ptr) ChpeAutoZwAllocateUserPhysicalPages
1500 stdcall ZwAllocateUuids(ptr ptr ptr ptr) ChpeAutoZwAllocateUuids
1501 stdcall ZwAllocateVirtualMemory(long ptr ptr ptr long long) ChpeAutoZwAllocateVirtualMemory
1502 stdcall ZwAllocateVirtualMemoryEx(long ptr ptr long long ptr long) ChpeAutoZwAllocateVirtualMemoryEx
1503 stdcall -version=0x600+ ZwAlpcAcceptConnectPort(ptr ptr long ptr ptr ptr ptr ptr long) ChpeAutoZwAlpcAcceptConnectPort
1504 stdcall -version=0x600+ ZwAlpcCancelMessage(ptr long ptr) ChpeAutoZwAlpcCancelMessage
1505 stdcall -version=0x600+ ZwAlpcConnectPort(ptr ptr ptr ptr long ptr ptr ptr ptr ptr ptr) ChpeAutoZwAlpcConnectPort
1506 stdcall -version=0x602+ ZwAlpcConnectPortEx(ptr ptr ptr ptr long ptr ptr ptr ptr ptr ptr) ChpeAutoZwAlpcConnectPortEx
1507 stdcall -version=0x600+ ZwAlpcCreatePort(ptr ptr ptr) ChpeAutoZwAlpcCreatePort
1508 stdcall -version=0x600+ ZwAlpcCreatePortSection(ptr long ptr long ptr ptr) ChpeAutoZwAlpcCreatePortSection
1509 stdcall -version=0x600+ ZwAlpcCreateResourceReserve(ptr long long ptr) ChpeAutoZwAlpcCreateResourceReserve
1510 stdcall -version=0x600+ ZwAlpcCreateSectionView(ptr long ptr) ChpeAutoZwAlpcCreateSectionView
1511 stdcall -version=0x600+ ZwAlpcCreateSecurityContext(ptr long ptr) ChpeAutoZwAlpcCreateSecurityContext
1512 stdcall -version=0x600+ ZwAlpcDeletePortSection(ptr long ptr) ChpeAutoZwAlpcDeletePortSection
1513 stdcall -version=0x600+ ZwAlpcDeleteResourceReserve(ptr long long) ChpeAutoZwAlpcDeleteResourceReserve
1514 stdcall -version=0x600+ ZwAlpcDeleteSectionView(ptr long ptr) ChpeAutoZwAlpcDeleteSectionView
1515 stdcall -version=0x600+ ZwAlpcDeleteSecurityContext(ptr long ptr) ChpeAutoZwAlpcDeleteSecurityContext
1516 stdcall -version=0x600+ ZwAlpcDisconnectPort(ptr long) ChpeAutoZwAlpcDisconnectPort
1517 stdcall -version=0x600+ ZwAlpcImpersonateClientOfPort(ptr ptr ptr) ChpeAutoZwAlpcImpersonateClientOfPort
1518 stdcall -version=0xA00+ ZwAlpcImpersonateClientContainerOfPort(ptr ptr long) ChpeAutoZwAlpcImpersonateClientContainerOfPort
1519 stdcall -version=0x600+ ZwAlpcOpenSenderProcess(ptr ptr ptr long long ptr) ChpeAutoZwAlpcOpenSenderProcess
1520 stdcall -version=0x600+ ZwAlpcOpenSenderThread(ptr ptr ptr long long ptr) ChpeAutoZwAlpcOpenSenderThread
1521 stdcall -version=0x600+ ZwAlpcQueryInformation(ptr long ptr long ptr) ChpeAutoZwAlpcQueryInformation
1522 stdcall -version=0x600+ ZwAlpcQueryInformationMessage(ptr ptr long ptr long ptr) ChpeAutoZwAlpcQueryInformationMessage
1523 stdcall -version=0x600+ ZwAlpcRevokeSecurityContext(ptr long ptr) ChpeAutoZwAlpcRevokeSecurityContext
1524 stdcall -version=0x600+ ZwAlpcSendWaitReceivePort(ptr long ptr ptr ptr ptr ptr ptr) ChpeAutoZwAlpcSendWaitReceivePort
1525 stdcall -version=0x600+ ZwAlpcSetInformation(ptr long ptr long) ChpeAutoZwAlpcSetInformation
1526 stdcall ZwApphelpCacheControl(long ptr) ChpeAutoZwApphelpCacheControl
1527 stdcall ZwAreMappedFilesTheSame(ptr ptr) ChpeAutoZwAreMappedFilesTheSame
1528 stdcall ZwAssignProcessToJobObject(long long) ChpeAutoZwAssignProcessToJobObject
1529 stdcall ZwCallbackReturn(ptr long long) ChpeAutoZwCallbackReturn
1530 stdcall ZwCancelDeviceWakeupRequest(ptr) ChpeAutoZwCancelDeviceWakeupRequest
1531 stdcall ZwCancelIoFile(long ptr) ChpeAutoZwCancelIoFile
1532 stdcall -version=0x600+ ZwCancelIoFileEx(ptr ptr ptr) ChpeAutoZwCancelIoFileEx
1533 stdcall -version=0x600+ ZwCancelSynchronousIoFile(ptr ptr ptr) ChpeAutoZwCancelSynchronousIoFile
1534 stdcall ZwCancelTimer(long ptr) ChpeAutoZwCancelTimer
1535 stdcall ZwClearEvent(long) ChpeAutoZwClearEvent
1536 stdcall ZwClose(long) ChpeAutoZwClose
1537 stdcall ZwCloseObjectAuditAlarm(ptr ptr long) ChpeAutoZwCloseObjectAuditAlarm
1538 stdcall -version=0x600+ ZwCommitComplete(ptr ptr) ChpeAutoZwCommitComplete
1539 stdcall -version=0x600+ ZwCommitEnlistment(ptr ptr) ChpeAutoZwCommitEnlistment
1540 stdcall -version=0x600+ ZwCommitTransaction(ptr long) ChpeAutoZwCommitTransaction
1541 stdcall ZwCompactKeys(long ptr) ChpeAutoZwCompactKeys
1542 stdcall ZwCompareTokens(ptr ptr ptr) ChpeAutoZwCompareTokens
1543 stdcall ZwCompleteConnectPort(ptr) ChpeAutoZwCompleteConnectPort
1544 stdcall ZwCompressKey(ptr) ChpeAutoZwCompressKey
1545 stdcall ZwConnectPort(ptr ptr ptr ptr ptr ptr ptr ptr) ChpeAutoZwConnectPort
1546 stdcall ZwContinue(ptr long) ChpeAutoZwContinue
1547 stdcall ZwCopyFileChunk(ptr ptr ptr ptr long ptr ptr ptr ptr long) ChpeAutoZwCopyFileChunk
1548 stdcall ZwCreateDebugObject(ptr long ptr long) ChpeAutoZwCreateDebugObject
1549 stdcall ZwCreateDirectoryObject(long long long) ChpeAutoZwCreateDirectoryObject
1550 stdcall -version=0x600+ ZwCreateEnlistment(ptr long ptr ptr ptr long long ptr) ChpeAutoZwCreateEnlistment
1551 stdcall ZwCreateEvent(long long long long long) ChpeAutoZwCreateEvent
1552 stdcall ZwCreateEventPair(ptr long ptr) ChpeAutoZwCreateEventPair
1553 stdcall ZwCreateFile(ptr long ptr ptr long long long ptr long long ptr) ChpeAutoZwCreateFile
1554 stdcall ZwCreateIoCompletion(ptr long ptr long) ChpeAutoZwCreateIoCompletion
1555 stdcall -version=0x602+ ZwCreateWaitCompletionPacket(ptr long ptr) ChpeAutoZwCreateWaitCompletionPacket
1556 stdcall -version=0x602+ ZwAssociateWaitCompletionPacket(ptr ptr ptr ptr ptr long ptr ptr) ChpeAutoZwAssociateWaitCompletionPacket
1557 stdcall -version=0x602+ ZwCancelWaitCompletionPacket(ptr long) ChpeAutoZwCancelWaitCompletionPacket
1558 stdcall ZwCreateJobObject(ptr long ptr) ChpeAutoZwCreateJobObject
1559 stdcall ZwCreateJobSet(long ptr long) ChpeAutoZwCreateJobSet
1560 stdcall ZwCreateKey(ptr long ptr long ptr long long) ChpeAutoZwCreateKey
1561 stdcall -version=0x600+ ZwCreateKeyTransacted(ptr long ptr long ptr long ptr ptr) ChpeAutoZwCreateKeyTransacted
1562 stdcall ZwCreateKeyedEvent(ptr long ptr long) ChpeAutoZwCreateKeyedEvent
1563 stdcall ZwCreateMailslotFile(long long long long long long long long) ChpeAutoZwCreateMailslotFile
1564 stdcall ZwCreateMutant(ptr long ptr long) ChpeAutoZwCreateMutant
1565 stdcall ZwCreateNamedPipeFile(ptr long ptr ptr long long long long long long long long long ptr) ChpeAutoZwCreateNamedPipeFile
1566 stdcall ZwCreatePagingFile(ptr ptr ptr long) ChpeAutoZwCreatePagingFile
1567 stdcall ZwCreatePort(ptr ptr long long long) ChpeAutoZwCreatePort
1568 stdcall ZwCreateProcess(ptr long ptr ptr long ptr ptr ptr) ChpeAutoZwCreateProcess
1569 stdcall ZwCreateProcessEx(ptr long ptr ptr long ptr ptr ptr long) ChpeAutoZwCreateProcessEx
1570 stdcall ZwCreateProfile(ptr ptr ptr long long ptr long long long) ChpeAutoZwCreateProfile
1571 stdcall -version=0x600+ ZwCreateResourceManager(ptr long ptr ptr ptr long ptr) ChpeAutoZwCreateResourceManager
1572 stdcall ZwCreateSection(ptr long ptr ptr long long long) ChpeAutoZwCreateSection
1573 stdcall ZwCreateSemaphore(ptr long ptr long long) ChpeAutoZwCreateSemaphore
1574 stdcall ZwCreateSymbolicLinkObject(ptr long ptr ptr) ChpeAutoZwCreateSymbolicLinkObject
1575 stdcall ZwCreateThread(ptr long ptr ptr ptr ptr ptr long) ChpeAutoZwCreateThread
1576 stdcall -version=0x600+ ZwCreateThreadEx(ptr long ptr ptr ptr ptr long long long long ptr) ChpeAutoZwCreateThreadEx
1577 stdcall ZwCreateTimer(ptr long ptr long) ChpeAutoZwCreateTimer
1578 stdcall ZwCreateTimer2(ptr ptr ptr long long) ChpeAutoZwCreateTimer2
1579 stdcall ZwCreateToken(ptr long ptr long ptr ptr ptr ptr ptr ptr ptr ptr ptr) ChpeAutoZwCreateToken
1580 stdcall -version=0x600+ ZwCreateTransaction(ptr long ptr ptr ptr long long long ptr ptr) ChpeAutoZwCreateTransaction
1581 stdcall -version=0x600+ ZwCreateTransactionManager(ptr long ptr ptr long long) ChpeAutoZwCreateTransactionManager
1582 stdcall -version=0x600+ ZwCreateUserProcess(ptr ptr long long ptr ptr long long ptr ptr ptr) ChpeAutoZwCreateUserProcess
1583 stdcall ZwCreateWaitablePort(ptr ptr long long long) ChpeAutoZwCreateWaitablePort
1584 stdcall -version=0x602+ ZwCreateWnfStateName(ptr long long long ptr long ptr) ChpeAutoZwCreateWnfStateName
1585 stdcall -version=0x600+ ZwCreateWorkerFactory(ptr long ptr ptr ptr ptr ptr long long long) ChpeStubZwCreateWorkerFactory
1586 stdcall ZwDebugActiveProcess(ptr ptr) ChpeAutoZwDebugActiveProcess
1587 stdcall ZwDebugContinue(ptr ptr long) ChpeAutoZwDebugContinue
1588 stdcall ZwDelayExecution(long ptr) ChpeAutoZwDelayExecution
1589 stdcall ZwDeleteAtom(long) ChpeAutoZwDeleteAtom
1590 stdcall ZwDeleteBootEntry(long) ChpeAutoZwDeleteBootEntry
1591 stdcall ZwDeleteDriverEntry(long) ChpeAutoZwDeleteDriverEntry
1592 stdcall ZwDeleteFile(ptr) ChpeAutoZwDeleteFile
1593 stdcall ZwDeleteKey(long) ChpeAutoZwDeleteKey
1594 stdcall ZwDeleteObjectAuditAlarm(ptr ptr long) ChpeAutoZwDeleteObjectAuditAlarm
1595 stdcall -version=0x600+ ZwDeletePrivateNamespace(ptr) ChpeAutoZwDeletePrivateNamespace
1596 stdcall ZwDeleteValueKey(long ptr) ChpeAutoZwDeleteValueKey
1597 stdcall -version=0x602+ ZwDeleteWnfStateData(ptr ptr) ChpeAutoZwDeleteWnfStateData
1598 stdcall -version=0x602+ ZwDeleteWnfStateName(ptr) ChpeAutoZwDeleteWnfStateName
1599 stdcall ZwDeviceIoControlFile(long long long long long long long long long long) ChpeAutoZwDeviceIoControlFile
1600 stdcall ZwDisplayString(ptr) ChpeAutoZwDisplayString
1601 stdcall ZwDuplicateObject(long long long ptr long long long) ChpeAutoZwDuplicateObject
1602 stdcall ZwDuplicateToken(long long long long long long) ChpeAutoZwDuplicateToken
1603 stdcall ZwEnumerateBootEntries(ptr ptr) ChpeAutoZwEnumerateBootEntries
1604 stdcall ZwEnumerateDriverEntries(ptr ptr) ChpeAutoZwEnumerateDriverEntries
1605 stdcall ZwEnumerateKey(long long long ptr long ptr) ChpeAutoZwEnumerateKey
1606 stdcall ZwEnumerateSystemEnvironmentValuesEx(long ptr long) ChpeAutoZwEnumerateSystemEnvironmentValuesEx
1607 stdcall -version=0x600+ ZwEnumerateTransactionObject(ptr long ptr long ptr) ChpeAutoZwEnumerateTransactionObject
1608 stdcall ZwEnumerateValueKey(long long long ptr long ptr) ChpeAutoZwEnumerateValueKey
1609 stdcall ZwExtendSection(ptr ptr) ChpeAutoZwExtendSection
1610 stdcall ZwFilterToken(ptr long ptr ptr ptr ptr) ChpeAutoZwFilterToken
1611 stdcall -version=0x602+ ZwCreateLowBoxToken(ptr ptr long ptr ptr long ptr long ptr) ChpeAutoZwCreateLowBoxToken
1612 stdcall -version=0x600+ ZwCreatePrivateNamespace(ptr long ptr ptr) ChpeAutoZwCreatePrivateNamespace
1613 stdcall ZwFindAtom(ptr long ptr) ChpeAutoZwFindAtom
1614 stdcall ZwFlushBuffersFile(long ptr) ChpeAutoZwFlushBuffersFile
1615 stdcall ZwFlushBuffersFileEx(long long ptr long ptr) ChpeAutoZwFlushBuffersFileEx
1616 stdcall -version=0x600+ ZwFlushInstallUILanguage(long long) ChpeStubZwFlushInstallUILanguage
1617 stdcall ZwFlushInstructionCache(long ptr long) ChpeAutoZwFlushInstructionCache
1618 stdcall ZwFlushKey(long) ChpeAutoZwFlushKey
1619 stdcall -version=0x600+ ZwFlushProcessWriteBuffers() ChpeAutoZwFlushProcessWriteBuffers
1620 stdcall ZwFlushVirtualMemory(ptr ptr ptr ptr) ChpeAutoZwFlushVirtualMemory
1621 stdcall ZwFlushWriteBuffer() ChpeAutoZwFlushWriteBuffer
1622 stdcall ZwFreeUserPhysicalPages(ptr ptr ptr) ChpeAutoZwFreeUserPhysicalPages
1623 stdcall ZwFreeVirtualMemory(long ptr ptr long) ChpeAutoZwFreeVirtualMemory
1624 stdcall -version=0x600+ ZwFreezeRegistry(long) ChpeStubZwFreezeRegistry
1625 stdcall -version=0x600+ ZwFreezeTransactions(ptr ptr) ChpeStubZwFreezeTransactions
1626 stdcall ZwFsControlFile(long long long long long long long long long long) ChpeAutoZwFsControlFile
1627 stdcall ZwGetContextThread(long ptr) ChpeAutoZwGetContextThread
1628 stdcall ZwGetCurrentProcessorNumber() ChpeAutoZwGetCurrentProcessorNumber
1629 stdcall -version=0xA00+ ZwGetCurrentProcessorNumberEx(ptr) ChpeAutoZwGetCurrentProcessorNumberEx
1630 stdcall ZwGetDevicePowerState(ptr ptr) ChpeAutoZwGetDevicePowerState
1631 stdcall -version=0x600+ ZwGetMUIRegistryInfo(long ptr ptr) ChpeStubZwGetMUIRegistryInfo
1632 stdcall -version=0x600+ ZwGetNextProcess(ptr long long long ptr) ChpeStubZwGetNextProcess
1633 stdcall -version=0x600+ ZwGetNextThread(ptr ptr long long long ptr) ChpeAutoZwGetNextThread
1634 stdcall -version=0x600+ ZwGetNlsSectionPtr(long long ptr ptr ptr) ChpeAutoZwGetNlsSectionPtr
1635 stdcall -version=0x600+ ZwGetNotificationResourceManager(ptr ptr long ptr ptr long ptr) ChpeAutoZwGetNotificationResourceManager
1636 stdcall ZwGetPlugPlayEvent(long long ptr long) ChpeAutoZwGetPlugPlayEvent
1637 stdcall ZwGetWriteWatch(long long ptr long ptr ptr ptr) ChpeAutoZwGetWriteWatch
1638 stdcall ZwImpersonateAnonymousToken(ptr) ChpeAutoZwImpersonateAnonymousToken
1639 stdcall ZwImpersonateClientOfPort(ptr ptr) ChpeAutoZwImpersonateClientOfPort
1640 stdcall ZwImpersonateThread(ptr ptr ptr) ChpeAutoZwImpersonateThread
1641 stdcall -version=0x600+ ZwInitializeNlsFiles(ptr ptr ptr ptr) ChpeStubZwInitializeNlsFiles
1642 stdcall ZwInitializeRegistry(long) ChpeAutoZwInitializeRegistry
1643 stdcall ZwInitiatePowerAction(long long long long) ChpeAutoZwInitiatePowerAction
1644 stdcall ZwIsProcessInJob(long long) ChpeAutoZwIsProcessInJob
1645 stdcall ZwIsSystemResumeAutomatic() ChpeAutoZwIsSystemResumeAutomatic
1646 stdcall -version=0x600+ ZwIsUILanguageComitted() ChpeStubZwIsUILanguageComitted
1647 stdcall ZwListenPort(ptr ptr) ChpeAutoZwListenPort
1648 stdcall ZwLoadDriver(ptr) ChpeAutoZwLoadDriver
1649 stdcall ZwLoadKey2(ptr ptr long) ChpeAutoZwLoadKey2
1650 stdcall ZwLoadKey(ptr ptr) ChpeAutoZwLoadKey
1651 stdcall ZwLoadKeyEx(ptr ptr long ptr ptr long ptr ptr) ChpeAutoZwLoadKeyEx
1652 stdcall ZwLockFile(long long ptr ptr ptr ptr ptr ptr long long) ChpeAutoZwLockFile
1653 stdcall ZwLockProductActivationKeys(ptr ptr) ChpeAutoZwLockProductActivationKeys
1654 stdcall ZwLockRegistryKey(ptr) ChpeAutoZwLockRegistryKey
1655 stdcall ZwLockVirtualMemory(long ptr ptr long) ChpeAutoZwLockVirtualMemory
1656 stdcall ZwMakePermanentObject(ptr) ChpeAutoZwMakePermanentObject
1657 stdcall ZwMakeTemporaryObject(long) ChpeAutoZwMakeTemporaryObject
1658 stdcall -version=0x600+ ZwMapCMFModule(long long ptr ptr ptr) ChpeStubZwMapCMFModule
1659 stdcall ZwMapUserPhysicalPages(ptr ptr ptr) ChpeAutoZwMapUserPhysicalPages
1660 stdcall ZwMapUserPhysicalPagesScatter(ptr ptr ptr) ChpeAutoZwMapUserPhysicalPagesScatter
1661 stdcall ZwMapViewOfSection(long long ptr long long ptr ptr long long long) ChpeAutoZwMapViewOfSection
1662 stdcall ZwModifyBootEntry(ptr) ChpeAutoZwModifyBootEntry
1663 stdcall ZwModifyDriverEntry(ptr) ChpeAutoZwModifyDriverEntry
1664 stdcall ZwNotifyChangeDirectoryFile(long long ptr ptr ptr ptr long long long) ChpeAutoZwNotifyChangeDirectoryFile
1665 stdcall ZwNotifyChangeDirectoryFileEx(long long ptr ptr ptr ptr long long long long) ChpeAutoZwNotifyChangeDirectoryFileEx
1666 stdcall ZwNotifyChangeKey(long long ptr ptr ptr long long ptr long long) ChpeAutoZwNotifyChangeKey
1667 stdcall ZwNotifyChangeMultipleKeys(ptr long ptr ptr ptr ptr ptr long long ptr long long) ChpeAutoZwNotifyChangeMultipleKeys
1668 stdcall ZwOpenDirectoryObject(long long long) ChpeAutoZwOpenDirectoryObject
1669 stdcall -version=0x600+ ZwOpenEnlistment(ptr long ptr ptr ptr) ChpeAutoZwOpenEnlistment
1670 stdcall ZwOpenEvent(long long long) ChpeAutoZwOpenEvent
1671 stdcall ZwOpenEventPair(ptr long ptr) ChpeAutoZwOpenEventPair
1672 stdcall ZwOpenFile(ptr long ptr ptr long long) ChpeAutoZwOpenFile
1673 stdcall ZwOpenIoCompletion(ptr long ptr) ChpeAutoZwOpenIoCompletion
1674 stdcall ZwOpenJobObject(ptr long ptr) ChpeAutoZwOpenJobObject
1675 stdcall ZwOpenKey(ptr long ptr) ChpeAutoZwOpenKey
1676 stdcall ZwOpenKeyEx(ptr long ptr long) ChpeAutoZwOpenKeyEx
1677 stdcall -version=0x600+ ZwOpenKeyTransacted(ptr long ptr ptr) ChpeAutoZwOpenKeyTransacted
1678 stdcall ZwOpenKeyedEvent(ptr long ptr) ChpeAutoZwOpenKeyedEvent
1679 stdcall ZwOpenMutant(ptr long ptr) ChpeAutoZwOpenMutant
1680 stdcall ZwOpenObjectAuditAlarm(ptr ptr ptr ptr ptr ptr long long ptr long long ptr) ChpeAutoZwOpenObjectAuditAlarm
1681 stdcall -version=0x600+ ZwOpenPrivateNamespace(ptr long ptr ptr) ChpeAutoZwOpenPrivateNamespace
1682 stdcall ZwOpenProcess(ptr long ptr ptr) ChpeAutoZwOpenProcess
1683 stdcall ZwOpenProcessToken(long long ptr) ChpeAutoZwOpenProcessToken
1684 stdcall ZwOpenProcessTokenEx(long long long ptr) ChpeAutoZwOpenProcessTokenEx
1685 stdcall -version=0x600+ ZwOpenResourceManager(ptr long ptr ptr ptr) ChpeAutoZwOpenResourceManager
1686 stdcall ZwOpenSection(ptr long ptr) ChpeAutoZwOpenSection
1687 stdcall ZwOpenSemaphore(long long ptr) ChpeAutoZwOpenSemaphore
1688 stdcall -version=0x600+ ZwOpenSession(ptr long ptr) ChpeStubZwOpenSession
1689 stdcall ZwOpenSymbolicLinkObject(ptr long ptr) ChpeAutoZwOpenSymbolicLinkObject
1690 stdcall ZwOpenThread(ptr long ptr ptr) ChpeAutoZwOpenThread
1691 stdcall ZwOpenThreadToken(long long long ptr) ChpeAutoZwOpenThreadToken
1692 stdcall ZwOpenThreadTokenEx(long long long long ptr) ChpeAutoZwOpenThreadTokenEx
1693 stdcall ZwOpenTimer(ptr long ptr) ChpeAutoZwOpenTimer
1694 stdcall -version=0x600+ ZwOpenTransaction(ptr long ptr ptr ptr) ChpeAutoZwOpenTransaction
1695 stdcall -version=0x600+ ZwOpenTransactionManager(ptr long ptr ptr ptr long) ChpeAutoZwOpenTransactionManager
1696 stdcall ZwPlugPlayControl(ptr ptr long) ChpeAutoZwPlugPlayControl
1697 stdcall ZwPowerInformation(long ptr long ptr long) ChpeAutoZwPowerInformation
1698 stdcall -version=0x600+ ZwPrePrepareComplete(ptr ptr) ChpeAutoZwPrePrepareComplete
1699 stdcall -version=0x600+ ZwPrePrepareEnlistment(ptr ptr) ChpeAutoZwPrePrepareEnlistment
1700 stdcall -version=0x600+ ZwPrepareComplete(ptr ptr) ChpeAutoZwPrepareComplete
1701 stdcall -version=0x600+ ZwPrepareEnlistment(ptr ptr) ChpeAutoZwPrepareEnlistment
1702 stdcall ZwPrivilegeCheck(ptr ptr ptr) ChpeAutoZwPrivilegeCheck
1703 stdcall ZwPrivilegeObjectAuditAlarm(ptr ptr ptr long ptr long) ChpeAutoZwPrivilegeObjectAuditAlarm
1704 stdcall ZwPrivilegedServiceAuditAlarm(ptr ptr ptr ptr long) ChpeAutoZwPrivilegedServiceAuditAlarm
1705 stdcall -version=0x600+ ZwPropagationComplete(ptr long long ptr) ChpeAutoZwPropagationComplete
1706 stdcall -version=0x600+ ZwPropagationFailed(ptr long long) ChpeAutoZwPropagationFailed
1707 stdcall ZwProtectVirtualMemory(long ptr ptr long ptr) ChpeAutoZwProtectVirtualMemory
1708 stdcall ZwPulseEvent(long ptr) ChpeAutoZwPulseEvent
1709 stdcall ZwQueryAttributesFile(ptr ptr) ChpeAutoZwQueryAttributesFile
1710 stdcall ZwQueryBootEntryOrder(ptr ptr) ChpeAutoZwQueryBootEntryOrder
1711 stdcall ZwQueryBootOptions(ptr ptr) ChpeAutoZwQueryBootOptions
1712 stdcall ZwQueryDebugFilterState(long long) ChpeAutoZwQueryDebugFilterState
1713 stdcall ZwQueryDefaultLocale(long ptr) ChpeAutoZwQueryDefaultLocale
1714 stdcall ZwQueryDefaultUILanguage(ptr) ChpeAutoZwQueryDefaultUILanguage
1715 stdcall ZwQueryDirectoryFile(long long ptr ptr ptr ptr long long long ptr long) ChpeAutoZwQueryDirectoryFile
1716 stdcall ZwQueryDirectoryFileEx(long long ptr ptr ptr ptr long long long ptr) ChpeAutoZwQueryDirectoryFileEx
1717 stdcall ZwQueryDirectoryObject(long ptr long long long ptr ptr) ChpeAutoZwQueryDirectoryObject
1718 stdcall ZwQueryDriverEntryOrder(ptr ptr) ChpeAutoZwQueryDriverEntryOrder
1719 stdcall ZwQueryEaFile(long ptr ptr long long ptr long ptr long) ChpeAutoZwQueryEaFile
1720 stdcall ZwQueryEvent(long long ptr long ptr) ChpeAutoZwQueryEvent
1721 stdcall ZwQueryFullAttributesFile(ptr ptr) ChpeAutoZwQueryFullAttributesFile
1722 stdcall ZwQueryInformationAtom(long long ptr long ptr) ChpeAutoZwQueryInformationAtom
1723 stdcall ZwQueryInformationByName(ptr ptr ptr long long) ChpeAutoZwQueryInformationByName
1724 stdcall -version=0x600+ ZwQueryInformationEnlistment(ptr long ptr long ptr) ChpeAutoZwQueryInformationEnlistment
1725 stdcall ZwQueryInformationFile(long ptr ptr long long) ChpeAutoZwQueryInformationFile
1726 stdcall ZwQueryInformationJobObject(long long ptr long ptr) ChpeAutoZwQueryInformationJobObject
1727 stdcall ZwQueryInformationPort(ptr long ptr long ptr) ChpeAutoZwQueryInformationPort
1728 stdcall ZwQueryInformationProcess(long long ptr long ptr) ChpeAutoZwQueryInformationProcess
1729 stdcall -version=0x600+ ZwQueryInformationResourceManager(ptr long ptr long ptr) ChpeAutoZwQueryInformationResourceManager
1730 stdcall ZwQueryInformationThread(long long ptr long ptr) ChpeAutoZwQueryInformationThread
1731 stdcall ZwQueryInformationToken(long long ptr long ptr) ChpeAutoZwQueryInformationToken
1732 stdcall -version=0x600+ ZwQueryInformationTransaction(ptr long ptr long ptr) ChpeAutoZwQueryInformationTransaction
1733 stdcall -version=0x600+ ZwQueryInformationTransactionManager(ptr long ptr long ptr) ChpeAutoZwQueryInformationTransactionManager
1734 stdcall -version=0x600+ ZwQueryInformationWorkerFactory(ptr long ptr long ptr) ChpeStubZwQueryInformationWorkerFactory
1735 stdcall ZwQueryInstallUILanguage(ptr) ChpeAutoZwQueryInstallUILanguage
1736 stdcall ZwQueryIntervalProfile(long ptr) ChpeAutoZwQueryIntervalProfile
1737 stdcall ZwQueryIoCompletion(long long ptr long ptr) ChpeAutoZwQueryIoCompletion
1738 stdcall ZwQueryKey(long long ptr long ptr) ChpeAutoZwQueryKey
1739 stdcall -version=0x600+ ZwQueryLicenseValue(ptr ptr ptr long ptr) ChpeAutoZwQueryLicenseValue
1740 stdcall ZwQueryMultipleValueKey(long ptr long ptr long ptr) ChpeAutoZwQueryMultipleValueKey
1741 stdcall ZwQueryMutant(long long ptr long ptr) ChpeAutoZwQueryMutant
1742 stdcall ZwQueryObject(long long long long long) ChpeAutoZwQueryObject
1743 stdcall ZwQueryOpenSubKeys(ptr ptr) ChpeAutoZwQueryOpenSubKeys
1744 stdcall ZwQueryOpenSubKeysEx(ptr long ptr ptr) ChpeAutoZwQueryOpenSubKeysEx
1745 stdcall ZwQueryPerformanceCounter(long long) ChpeAutoZwQueryPerformanceCounter
1746 stdcall ZwQueryPortInformationProcess() ChpeAutoZwQueryPortInformationProcess
1747 stdcall ZwQueryQuotaInformationFile(ptr ptr ptr long long ptr long ptr long) ChpeAutoZwQueryQuotaInformationFile
1748 stdcall ZwQuerySection(long long long long long) ChpeAutoZwQuerySection
1749 stdcall ZwQuerySecurityAttributesToken(ptr ptr long ptr long ptr) ChpeAutoZwQuerySecurityAttributesToken
1750 stdcall ZwQuerySecurityObject(long long long long long) ChpeAutoZwQuerySecurityObject
1751 stdcall ZwQuerySemaphore(long long long long long) ChpeAutoZwQuerySemaphore
1752 stdcall ZwQuerySymbolicLinkObject(long ptr ptr) ChpeAutoZwQuerySymbolicLinkObject
1753 stdcall ZwQuerySystemEnvironmentValue(ptr ptr long ptr) ChpeAutoZwQuerySystemEnvironmentValue
1754 stdcall ZwQuerySystemEnvironmentValueEx(ptr ptr ptr ptr ptr) ChpeAutoZwQuerySystemEnvironmentValueEx
1755 stdcall ZwQuerySystemInformation(long long long long) ChpeAutoZwQuerySystemInformation
1756 stdcall -version=0x601+ ZwQuerySystemInformationEx(long ptr long ptr long ptr) ChpeAutoZwQuerySystemInformationEx
1757 stdcall ZwQuerySystemTime(ptr) ChpeAutoZwQuerySystemTime
1758 stdcall ZwQueryTimer(ptr long ptr long ptr) ChpeAutoZwQueryTimer
1759 stdcall ZwQueryTimerResolution(long long long) ChpeAutoZwQueryTimerResolution
1760 stdcall ZwQueryValueKey(long ptr long ptr long ptr) ChpeAutoZwQueryValueKey
1761 stdcall ZwQueryVirtualMemory(long ptr long ptr long ptr) ChpeAutoZwQueryVirtualMemory
1762 stdcall ZwQueryVolumeInformationFile(long ptr ptr long long) ChpeAutoZwQueryVolumeInformationFile
1763 stdcall -version=0x602+ ZwQueryWnfStateData(ptr ptr ptr ptr ptr ptr) ChpeAutoZwQueryWnfStateData
1764 stdcall -version=0x602+ ZwQueryWnfStateNameInformation(ptr long ptr ptr long) ChpeAutoZwQueryWnfStateNameInformation
1765 stdcall ZwQueueApcThread(long ptr long long long) ChpeAutoZwQueueApcThread
1766 stdcall ZwRaiseException(ptr ptr long) ChpeAutoZwRaiseException
1767 stdcall ZwRaiseHardError(long long long ptr long ptr) ChpeAutoZwRaiseHardError
1768 stdcall ZwReadFile(long long ptr ptr ptr ptr long ptr ptr) ChpeAutoZwReadFile
1769 stdcall ZwReadFileScatter(long long ptr ptr ptr ptr long ptr ptr) ChpeAutoZwReadFileScatter
1770 stdcall -version=0x600+ ZwReadOnlyEnlistment(ptr ptr) ChpeAutoZwReadOnlyEnlistment
1771 stdcall ZwReadRequestData(ptr ptr long ptr long ptr) ChpeAutoZwReadRequestData
1772 stdcall ZwReadVirtualMemory(long ptr ptr long ptr) ChpeAutoZwReadVirtualMemory
1773 stdcall -version=0x600+ ZwRecoverEnlistment(ptr ptr) ChpeAutoZwRecoverEnlistment
1774 stdcall -version=0x600+ ZwRecoverResourceManager(ptr) ChpeAutoZwRecoverResourceManager
1775 stdcall -version=0x600+ ZwRecoverTransactionManager(ptr) ChpeAutoZwRecoverTransactionManager
1776 stdcall -version=0x600+ ZwRegisterProtocolAddressInformation(ptr ptr long ptr long) ChpeAutoZwRegisterProtocolAddressInformation
1777 stdcall ZwRegisterThreadTerminatePort(ptr) ChpeAutoZwRegisterThreadTerminatePort
1778 stdcall -version=0x600+ ZwReleaseCMFViewOwnership() ChpeStubZwReleaseCMFViewOwnership
1779 stdcall ZwReleaseKeyedEvent(ptr ptr long ptr) ChpeAutoZwReleaseKeyedEvent
1780 stdcall ZwReleaseMutant(long ptr) ChpeAutoZwReleaseMutant
1781 stdcall ZwReleaseSemaphore(long long ptr) ChpeAutoZwReleaseSemaphore
1782 stdcall -version=0x600+ ZwReleaseWorkerFactoryWorker(ptr) ChpeStubZwReleaseWorkerFactoryWorker
1783 stdcall ZwRemoveIoCompletion(ptr ptr ptr ptr ptr) ChpeAutoZwRemoveIoCompletion
1784 stdcall -version=0x600+ ZwRemoveIoCompletionEx(ptr ptr long ptr ptr long) ChpeAutoZwRemoveIoCompletionEx
1785 stdcall ZwRemoveProcessDebug(ptr ptr) ChpeAutoZwRemoveProcessDebug
1786 stdcall ZwRenameKey(ptr ptr) ChpeAutoZwRenameKey
1787 stdcall -version=0x600+ ZwRenameTransactionManager(ptr ptr) ChpeAutoZwRenameTransactionManager
1788 stdcall ZwReplaceKey(ptr long ptr) ChpeAutoZwReplaceKey
1789 stdcall -version=0x600+ ZwReplacePartitionUnit(wstr wstr long) ChpeStubZwReplacePartitionUnit
1790 stdcall ZwReplyPort(ptr ptr) ChpeAutoZwReplyPort
1791 stdcall ZwReplyWaitReceivePort(ptr ptr ptr ptr) ChpeAutoZwReplyWaitReceivePort
1792 stdcall ZwReplyWaitReceivePortEx(ptr ptr ptr ptr ptr) ChpeAutoZwReplyWaitReceivePortEx
1793 stdcall ZwReplyWaitReplyPort(ptr ptr) ChpeAutoZwReplyWaitReplyPort
1794 stdcall ZwRequestDeviceWakeup(ptr) ChpeAutoZwRequestDeviceWakeup
1795 stdcall ZwRequestPort(ptr ptr) ChpeAutoZwRequestPort
1796 stdcall ZwRequestWaitReplyPort(ptr ptr ptr) ChpeAutoZwRequestWaitReplyPort
1797 stdcall ZwRequestWakeupLatency(long) ChpeAutoZwRequestWakeupLatency
1798 stdcall ZwResetEvent(long ptr) ChpeAutoZwResetEvent
1799 stdcall ZwResetWriteWatch(long ptr long) ChpeAutoZwResetWriteWatch
1800 stdcall ZwRestoreKey(long long long) ChpeAutoZwRestoreKey
1801 stdcall ZwResumeProcess(ptr) ChpeAutoZwResumeProcess
1802 stdcall ZwResumeThread(long long) ChpeAutoZwResumeThread
1803 stdcall -version=0x600+ ZwRollbackComplete(ptr ptr) ChpeAutoZwRollbackComplete
1804 stdcall -version=0x600+ ZwRollbackEnlistment(ptr ptr) ChpeAutoZwRollbackEnlistment
1805 stdcall -version=0x600+ ZwRollbackTransaction(ptr long) ChpeAutoZwRollbackTransaction
1806 stdcall -version=0x600+ ZwRollforwardTransactionManager(ptr ptr) ChpeAutoZwRollforwardTransactionManager
1807 stdcall ZwSaveKey(long long) ChpeAutoZwSaveKey
1808 stdcall ZwSaveKeyEx(ptr ptr long) ChpeAutoZwSaveKeyEx
1809 stdcall ZwSaveMergedKeys(ptr ptr ptr) ChpeAutoZwSaveMergedKeys
1810 stdcall ZwSecureConnectPort(ptr ptr ptr ptr ptr ptr ptr ptr ptr) ChpeAutoZwSecureConnectPort
1811 stdcall ZwSetBootEntryOrder(ptr ptr) ChpeAutoZwSetBootEntryOrder
1812 stdcall ZwSetBootOptions(ptr long) ChpeAutoZwSetBootOptions
1813 stdcall ZwSetContextThread(long ptr) ChpeAutoZwSetContextThread
1814 stdcall ZwSetDebugFilterState(long long long) ChpeAutoZwSetDebugFilterState
1815 stdcall ZwSetDefaultHardErrorPort(ptr) ChpeAutoZwSetDefaultHardErrorPort
1816 stdcall ZwSetDefaultLocale(long long) ChpeAutoZwSetDefaultLocale
1817 stdcall ZwSetDefaultUILanguage(long) ChpeAutoZwSetDefaultUILanguage
1818 stdcall ZwSetDriverEntryOrder(ptr ptr) ChpeAutoZwSetDriverEntryOrder
1819 stdcall ZwSetEaFile(long ptr ptr long) ChpeAutoZwSetEaFile
1820 stdcall ZwSetEvent(long long) ChpeAutoZwSetEvent
1821 stdcall ZwSetEventBoostPriority(ptr) ChpeAutoZwSetEventBoostPriority
1822 stdcall ZwSetHighEventPair(ptr) ChpeAutoZwSetHighEventPair
1823 stdcall ZwSetHighWaitLowEventPair(ptr) ChpeAutoZwSetHighWaitLowEventPair
1824 stdcall ZwSetInformationDebugObject(ptr long ptr long ptr) ChpeAutoZwSetInformationDebugObject
1825 stdcall -version=0x600+ ZwSetInformationEnlistment(ptr long ptr long) ChpeAutoZwSetInformationEnlistment
1826 stdcall ZwSetInformationFile(long long long long long) ChpeAutoZwSetInformationFile
1827 stdcall ZwSetInformationJobObject(long long ptr long) ChpeAutoZwSetInformationJobObject
1828 stdcall ZwSetInformationKey(long long ptr long) ChpeAutoZwSetInformationKey
1829 stdcall ZwSetInformationObject(long long ptr long) ChpeAutoZwSetInformationObject
1830 stdcall ZwSetInformationProcess(long long long long) ChpeAutoZwSetInformationProcess
1831 stdcall -version=0x600+ ZwSetInformationResourceManager(ptr long ptr long) ChpeAutoZwSetInformationResourceManager
1832 stdcall ZwSetInformationThread(long long ptr long) ChpeAutoZwSetInformationThread
1833 stdcall ZwSetInformationToken(long long ptr long) ChpeAutoZwSetInformationToken
1834 stdcall -version=0x600+ ZwSetInformationTransaction(ptr long ptr long) ChpeAutoZwSetInformationTransaction
1835 stdcall -version=0x600+ ZwSetInformationTransactionManager(ptr long ptr long) ChpeAutoZwSetInformationTransactionManager
1836 stdcall ZwSetInformationVirtualMemory(ptr long ptr ptr ptr long) ChpeAutoZwSetInformationVirtualMemory
1837 stdcall -version=0x600+ ZwSetInformationWorkerFactory(ptr long ptr long) ChpeStubZwSetInformationWorkerFactory
1838 stdcall ZwSetIntervalProfile(long long) ChpeAutoZwSetIntervalProfile
1839 stdcall ZwSetIoCompletion(ptr long ptr long long) ChpeAutoZwSetIoCompletion
1840 stdcall ZwSetLdtEntries(long int64 long int64) ChpeAutoZwSetLdtEntries
1841 stdcall ZwSetLowEventPair(ptr) ChpeAutoZwSetLowEventPair
1842 stdcall ZwSetLowWaitHighEventPair(ptr) ChpeAutoZwSetLowWaitHighEventPair
1843 stdcall ZwSetQuotaInformationFile(ptr ptr ptr long) ChpeAutoZwSetQuotaInformationFile
1844 stdcall ZwSetSecurityObject(long long ptr) ChpeAutoZwSetSecurityObject
1845 stdcall ZwSetSystemEnvironmentValue(ptr ptr) ChpeAutoZwSetSystemEnvironmentValue
1846 stdcall ZwSetSystemEnvironmentValueEx(ptr ptr ptr ptr ptr) ChpeAutoZwSetSystemEnvironmentValueEx
1847 stdcall ZwSetSystemInformation(long ptr long) ChpeAutoZwSetSystemInformation
1848 stdcall ZwSetSystemPowerState(long long long) ChpeAutoZwSetSystemPowerState
1849 stdcall ZwSetSystemTime(ptr ptr) ChpeAutoZwSetSystemTime
1850 stdcall ZwSetThreadExecutionState(long ptr) ChpeAutoZwSetThreadExecutionState
1851 stdcall ZwSetTimer(long ptr ptr ptr long long ptr) ChpeAutoZwSetTimer
1852 stdcall ZwSetTimerEx(long long ptr long) ChpeAutoZwSetTimerEx
1853 stdcall ZwSetTimerResolution(long long ptr) ChpeAutoZwSetTimerResolution
1854 stdcall ZwSetUuidSeed(ptr) ChpeAutoZwSetUuidSeed
1855 stdcall ZwSetValueKey(long long long long long long) ChpeAutoZwSetValueKey
1856 stdcall ZwSetVolumeInformationFile(long ptr ptr long long) ChpeAutoZwSetVolumeInformationFile
1857 stdcall ZwShutdownSystem(long) ChpeAutoZwShutdownSystem
1858 stdcall -version=0x600+ ZwShutdownWorkerFactory(ptr ptr) ChpeStubZwShutdownWorkerFactory
1859 stdcall ZwSignalAndWaitForSingleObject(long long long ptr) ChpeAutoZwSignalAndWaitForSingleObject
1860 stdcall -version=0x600+ ZwSinglePhaseReject(ptr ptr) ChpeAutoZwSinglePhaseReject
1861 stdcall ZwStartProfile(ptr) ChpeAutoZwStartProfile
1862 stdcall ZwStopProfile(ptr) ChpeAutoZwStopProfile
1863 stdcall -version=0x602+ ZwSubscribeWnfStateChange(ptr long long ptr) ChpeAutoZwSubscribeWnfStateChange
1864 stdcall ZwSuspendProcess(ptr) ChpeAutoZwSuspendProcess
1865 stdcall ZwSuspendThread(long ptr) ChpeAutoZwSuspendThread
1866 stdcall ZwSystemDebugControl(long ptr long ptr long ptr) ChpeAutoZwSystemDebugControl
1867 stdcall ZwTerminateJobObject(ptr long) ChpeAutoZwTerminateJobObject
1868 stdcall ZwTerminateProcess(ptr long) ChpeAutoZwTerminateProcess
1869 stdcall ZwTerminateThread(ptr long) ChpeAutoZwTerminateThread
1870 stdcall ZwTestAlert() ChpeAutoZwTestAlert
1871 stdcall -version=0x600+ ZwThawRegistry() ChpeStubZwThawRegistry
1872 stdcall -version=0x600+ ZwThawTransactions() ChpeStubZwThawTransactions
1873 stdcall -version=0x600+ ZwTraceControl(long ptr long ptr long ptr) ChpeAutoZwTraceControl
1874 stdcall ZwTraceEvent(ptr long long ptr) ChpeAutoZwTraceEvent
1875 stdcall ZwTranslateFilePath(ptr long ptr long) ChpeAutoZwTranslateFilePath
1876 stdcall ZwUnloadDriver(ptr) ChpeAutoZwUnloadDriver
1877 stdcall ZwUnloadKey2(ptr long) ChpeAutoZwUnloadKey2
1878 stdcall ZwUnloadKey(long) ChpeAutoZwUnloadKey
1879 stdcall ZwUnloadKeyEx(ptr ptr) ChpeAutoZwUnloadKeyEx
1880 stdcall ZwUnlockFile(long ptr ptr ptr ptr) ChpeAutoZwUnlockFile
1881 stdcall ZwUnlockVirtualMemory(long ptr ptr long) ChpeAutoZwUnlockVirtualMemory
1882 stdcall ZwUnmapViewOfSection(long ptr) ChpeAutoZwUnmapViewOfSection
1883 stdcall -version=0x602+ ZwUnsubscribeWnfStateChange(ptr) ChpeAutoZwUnsubscribeWnfStateChange
1884 stdcall -version=0x602+ ZwUpdateWnfStateData(ptr ptr long ptr ptr long long) ChpeAutoZwUpdateWnfStateData
1885 stdcall ZwVdmControl(long ptr) ChpeAutoZwVdmControl
1886 stdcall ZwWaitForDebugEvent(ptr long ptr ptr) ChpeAutoZwWaitForDebugEvent
1887 stdcall ZwWaitForKeyedEvent(ptr ptr long ptr) ChpeAutoZwWaitForKeyedEvent
1888 stdcall ZwWaitForAlertByThreadId(ptr ptr) ChpeAutoZwWaitForAlertByThreadId
1889 stdcall ZwWaitForMultipleObjects32(long ptr long long ptr) ChpeAutoZwWaitForMultipleObjects32
1890 stdcall ZwWaitForMultipleObjects(long ptr long long ptr) ChpeAutoZwWaitForMultipleObjects
1891 stdcall ZwWaitForSingleObject(long long long) ChpeAutoZwWaitForSingleObject
1892 stdcall -version=0x600+ ZwWaitForWorkViaWorkerFactory(ptr ptr long ptr ptr) ChpeStubZwWaitForWorkViaWorkerFactory
1893 stdcall ZwWaitHighEventPair(ptr) ChpeAutoZwWaitHighEventPair
1894 stdcall ZwWaitLowEventPair(ptr) ChpeAutoZwWaitLowEventPair
1895 stdcall -version=0x600+ ZwWorkerFactoryWorkerReady(ptr) ChpeStubZwWorkerFactoryWorkerReady
1896 stdcall ZwWriteFile(long long ptr ptr ptr ptr long ptr ptr) ChpeAutoZwWriteFile
1897 stdcall ZwWriteFileGather(long long ptr ptr ptr ptr long ptr ptr) ChpeAutoZwWriteFileGather
1898 stdcall ZwWriteRequestData(ptr ptr long ptr long ptr) ChpeAutoZwWriteRequestData
1899 stdcall ZwWriteVirtualMemory(long ptr ptr long ptr) ChpeAutoZwWriteVirtualMemory
1900 stdcall ZwYieldExecution() ChpeAutoZwYieldExecution
1903 cdecl __isascii(long) ChpeAuto__isascii
1904 cdecl __iscsym(long) ChpeAuto__iscsym
1905 cdecl __iscsymf(long) ChpeAuto__iscsymf
1906 cdecl -version=0x600+ __misaligned_access() ChpeStub__misaligned_access
1907 cdecl __toascii(long) ChpeAuto__toascii
1908 cdecl -ret64 _atoi64(str) ChpeAuto_atoi64
1910 extern _fltused ntdll._fltused
1911 cdecl _i64toa(double ptr long) ChpeAuto_i64toa
1912 cdecl _i64tow(double ptr long) ChpeAuto_i64tow
1913 cdecl _itoa(long ptr long) ChpeAuto_itoa
1914 cdecl _itow(long ptr long) ChpeAuto_itow
1917 cdecl _ltoa(long ptr long) ChpeAuto_ltoa
1918 cdecl _ltow(long ptr long) ChpeAuto_ltow
1919 cdecl _memccpy(ptr ptr long long) ChpeAuto_memccpy
1920 cdecl _memicmp(str str long) ChpeAuto_memicmp
1928 cdecl _splitpath(str ptr ptr ptr ptr) ChpeAuto_splitpath
1929 cdecl _strcmpi(str str) ChpeAuto_strcmpi
1930 cdecl _stricmp(str str) ChpeAuto_stricmp
1931 cdecl _strlwr(str) ChpeAuto_strlwr
1932 cdecl _strnicmp(str str long) ChpeAuto_strnicmp
1933 cdecl _strupr(str) ChpeAuto_strupr
1935 cdecl _ui64toa(double ptr long) ChpeAuto_ui64toa
1936 cdecl _ui64tow(double ptr long) ChpeAuto_ui64tow
1937 cdecl _ultoa(long ptr long) ChpeAuto_ultoa
1938 cdecl _ultow(long ptr long) ChpeAuto_ultow
1939 cdecl _vscwprintf(wstr ptr) ChpeAuto_vscwprintf
1940 cdecl _vsnprintf(ptr long str ptr) ChpeAuto_vsnprintf
1941 cdecl _vsnprintf_s(ptr long long str ptr) ChpeAuto_vsnprintf_s
1942 cdecl _vsnwprintf(ptr long wstr ptr) ChpeAuto_vsnwprintf
1943 cdecl _vsnwprintf_s(ptr long long wstr ptr) ChpeAuto_vsnwprintf_s
1944 cdecl -version=0x600+ _vswprintf(ptr wstr ptr) ChpeAuto_vswprintf
1945 cdecl _wcsicmp(wstr wstr) ChpeAuto_wcsicmp
1946 cdecl _wcslwr(wstr) ChpeAuto_wcslwr
1947 cdecl _wcsnicmp(wstr wstr long) ChpeAuto_wcsnicmp
1948 cdecl _wcstoui64(wstr ptr long) ChpeAuto_wcstoui64
1949 cdecl _wcsupr(wstr) ChpeAuto_wcsupr
1950 cdecl _wtoi(wstr) ChpeAuto_wtoi
1951 cdecl _wtoi64(wstr) ChpeAuto_wtoi64
1952 cdecl _wtol(wstr) ChpeAuto_wtol
1953 cdecl abs(long) ChpeAutoabs
1954 cdecl atan(double) ChpeAutoatan
1955 cdecl atan2(double double) ChpeAutoatan2
1956 cdecl atoi(str) ChpeAutoatoi
1957 cdecl atol(str) ChpeAutoatol
1959 cdecl ceil(double) ChpeAutoceil
1960 cdecl cos(double) ChpeAutocos
1961 cdecl fabs(double) ChpeAutofabs
1962 cdecl floor(double) ChpeAutofloor
1963 cdecl isalnum(long) ChpeAutoisalnum
1964 cdecl isalpha(long) ChpeAutoisalpha
1965 cdecl iscntrl(long) ChpeAutoiscntrl
1966 cdecl isdigit(long) ChpeAutoisdigit
1967 cdecl isgraph(long) ChpeAutoisgraph
1968 cdecl islower(long) ChpeAutoislower
1969 cdecl isprint(long) ChpeAutoisprint
1970 cdecl ispunct(long) ChpeAutoispunct
1971 cdecl isspace(long) ChpeAutoisspace
1972 cdecl isupper(long) ChpeAutoisupper
1973 cdecl iswalpha(long) ChpeAutoiswalpha
1974 cdecl iswctype(long long) ChpeAutoiswctype
1975 cdecl iswdigit(long) ChpeAutoiswdigit
1976 cdecl iswlower(long) ChpeAutoiswlower
1977 cdecl iswspace(long) ChpeAutoiswspace
1978 cdecl iswxdigit(long) ChpeAutoiswxdigit
1979 cdecl isxdigit(long) ChpeAutoisxdigit
1980 cdecl labs(long) ChpeAutolabs
1981 cdecl log(double) ChpeAutolog
1983 cdecl mbstowcs(ptr str long) ChpeAutombstowcs
1984 cdecl memchr(ptr long long) ChpeAutomemchr
1985 cdecl memcmp(ptr ptr long) ChpeAutomemcmp
1987 cdecl memmove(ptr ptr long) ChpeAutomemmove
1988 cdecl memset(ptr long long) ChpeAutomemset
1989 cdecl pow(double double) ChpeAutopow
1991 cdecl sin(double) ChpeAutosin
1993 cdecl sqrt(double) ChpeAutosqrt
1996 cdecl strcat(str str) ChpeAutostrcat
1997 cdecl strchr(str long) ChpeAutostrchr
1998 cdecl strcmp(str str) ChpeAutostrcmp
1999 cdecl strcpy(ptr str) ChpeAutostrcpy
2000 cdecl -version=0x600+ strcpy_s(ptr long str) ChpeAutostrcpy_s
2001 cdecl -version=0x600+ strcat_s(ptr long str) ChpeAutostrcat_s
2002 cdecl -version=0x600+ strncpy_s(ptr long str long) ChpeAutostrncpy_s
2003 cdecl strcspn(str str) ChpeAutostrcspn
2004 cdecl strlen(str) ChpeAutostrlen
2005 cdecl strncat(str str long) ChpeAutostrncat
2006 cdecl strncmp(str str long) ChpeAutostrncmp
2007 cdecl strncpy(ptr str long) ChpeAutostrncpy
2008 cdecl strpbrk(str str) ChpeAutostrpbrk
2009 cdecl strrchr(str long) ChpeAutostrrchr
2010 cdecl strspn(str str) ChpeAutostrspn
2011 cdecl strstr(str str) ChpeAutostrstr
2012 cdecl strtol(str ptr long) ChpeAutostrtol
2013 cdecl strtoul(str ptr long) ChpeAutostrtoul
2016 cdecl tan(double) ChpeAutotan
2017 cdecl tolower(long) ChpeAutotolower
2018 cdecl toupper(long) ChpeAutotoupper
2019 cdecl towlower(long) ChpeAutotowlower
2020 cdecl towupper(long) ChpeAutotowupper
2023 cdecl vsprintf(ptr str ptr) ChpeAutovsprintf
2024 cdecl wcscat(wstr wstr) ChpeAutowcscat
2025 cdecl wcschr(wstr long) ChpeAutowcschr
2026 cdecl wcscmp(wstr wstr) ChpeAutowcscmp
2027 cdecl wcscpy(ptr wstr) ChpeAutowcscpy
2028 cdecl wcscspn(wstr wstr) ChpeAutowcscspn
2029 cdecl wcslen(wstr) ChpeAutowcslen
2030 cdecl wcsncat(wstr wstr long) ChpeAutowcsncat
2031 cdecl wcsncmp(wstr wstr long) ChpeAutowcsncmp
2032 cdecl wcsncpy(ptr wstr long) ChpeAutowcsncpy
2033 cdecl wcsnlen(wstr long) ChpeAutowcsnlen
2034 cdecl wcspbrk(wstr wstr) ChpeAutowcspbrk
2035 cdecl wcsrchr(wstr long) ChpeAutowcsrchr
2036 cdecl wcsspn(wstr wstr) ChpeAutowcsspn
2037 cdecl wcsstr(wstr wstr) ChpeAutowcsstr
2038 cdecl wcstol(wstr ptr long) ChpeAutowcstol
2039 cdecl wcstombs(ptr ptr long) ChpeAutowcstombs
2040 cdecl wcstoul(wstr ptr long) ChpeAutowcstoul
2046 stdcall -version=0x602+ -ret64 RtlGetSystemTimePrecise() ChpeAutoRtlGetSystemTimePrecise
2071 stdcall RtlEthernetAddressToStringA(ptr ptr) ChpeAutoRtlEthernetAddressToStringA
2072 stdcall RtlEthernetAddressToStringW(ptr ptr) ChpeAutoRtlEthernetAddressToStringW
2073 stdcall RtlEthernetStringToAddressA(str ptr ptr) ChpeAutoRtlEthernetStringToAddressA
2074 stdcall RtlEthernetStringToAddressW(wstr ptr ptr) ChpeAutoRtlEthernetStringToAddressW
# END typed bridge wrappers
