@ stdcall -version=0x600+ AcquireSRWLockExclusive(ptr) ntdll.RtlAcquireSRWLockExclusive
@ stdcall -version=0x600+ AcquireSRWLockShared(ptr) ntdll.RtlAcquireSRWLockShared
@ stdcall -thunk ActivateActCtx(ptr ptr) kernelbase.ActivateActCtx
@ stdcall -version=0x601+ AddDllDirectory(wstr)
@ stdcall AddAtomA(str)
@ stdcall AddAtomW(wstr)
@ stdcall -thunk AddConsoleAliasA(str str str) kernelbase.AddConsoleAliasA
@ stdcall -thunk AddConsoleAliasW(wstr wstr wstr) kernelbase.AddConsoleAliasW
@ stdcall AddLocalAlternateComputerNameA(str long)
@ stdcall AddLocalAlternateComputerNameW(wstr long)
@ stdcall -thunk -version=0xA00+ AddDependencyToProcessPackageGraph(wstr ptr ptr ptr) kernelbase.AddDependencyToProcessPackageGraph
@ stdcall -thunk AddRefActCtx(ptr) kernelbase.AddRefActCtx
@ stdcall -version=0x600+ AddSIDToBoundaryDescriptor(ptr ptr)
@ stdcall -version=0x600+ BasepAdjustObjectAttributesForPrivateNamespace(ptr)
@ stdcall -version=0x600+ AddIntegrityLabelToBoundaryDescriptor(ptr ptr)
@ stdcall AddSecureMemoryCacheCallback(ptr)
@ stdcall AddVectoredContinueHandler(long ptr) ntdll.RtlAddVectoredContinueHandler
@ stdcall AddVectoredExceptionHandler(long ptr) ntdll.RtlAddVectoredExceptionHandler
@ stdcall -version=0x600+ AdjustCalendarDate(ptr long long)
@ stdcall -thunk AllocConsole() kernelbase.AllocConsole
@ stdcall -thunk AllocateUserPhysicalPages(long ptr ptr) kernelbase.AllocateUserPhysicalPages
@ stdcall -thunk -version=0x600+ AllocateUserPhysicalPagesNuma(ptr ptr ptr long) kernelbase.AllocateUserPhysicalPagesNuma
@ stdcall -thunk -version=0x602+ AppXFreeMemory(ptr) kernelbase.AppXFreeMemory
@ stdcall -thunk -version=0x602+ AppXGetPackageSid(wstr ptr) kernelbase.AppXGetPackageSid
@ stdcall -version=0x600+ ApplicationRecoveryFinished(long)
@ stdcall -version=0x600+ ApplicationRecoveryInProgress(ptr)
@ stdcall -thunk AreFileApisANSI() kernelbase.AreFileApisANSI
@ stdcall AssignProcessToJobObject(ptr ptr)
@ stdcall -thunk AttachConsole(long) kernelbase.AttachConsole
@ stdcall BackupRead(ptr ptr long ptr long long ptr)
@ stdcall BackupSeek(ptr long long ptr ptr ptr)
@ stdcall BackupWrite(ptr ptr long ptr long long ptr)
@ stdcall -thunk BaseCheckAppcompatCache(wstr ptr wstr ptr) kernelbase.BaseCheckAppcompatCache
@ stdcall -thunk BaseCleanupAppcompatCacheSupport(ptr) kernelbase.BaseCleanupAppcompatCacheSupport
@ stdcall -thunk BaseDumpAppcompatCache() kernelbase.BaseDumpAppcompatCache
@ stdcall -thunk BaseFlushAppcompatCache() kernelbase.BaseFlushAppcompatCache
@ stub -version=0x600+ BaseGenerateAppCompatData
@ stdcall BaseGetNamedObjectDirectory(ptr)
@ stdcall -thunk BaseInitAppcompatCacheSupport() kernelbase.BaseInitAppcompatCacheSupport
@ stdcall -thunk BaseIsAppcompatInfrastructureDisabled() kernelbase.BaseIsAppcompatInfrastructureDisabled
@ stdcall -version=0x501-0x502 BaseProcessInitPostImport()
@ stdcall -version=0x600+ BaseProcessInitPostImport() # HACK: This export is dynamicaly imported by ntdll
;@ stdcall -version=0x502 -arch=x86_64 BaseProcessStart()
@ stdcall BaseQueryModuleData(str str ptr ptr ptr) ;check
@ stdcall BaseSetLastNTError(long)
@ fastcall -version=0x600+ BaseThreadInitThunk(long ptr ptr)
;@ stdcall -version=0x502 -arch=x86_64 BaseThreadStart()
@ stdcall -thunk BaseUpdateAppcompatCache(long long long) kernelbase.BaseUpdateAppcompatCache
@ stdcall BasepCheckWinSaferRestrictions(long long long long long long)
@ stdcall BasepFreeAppCompatData(ptr ptr)
@ stdcall Beep(long long)
@ stdcall BeginUpdateResourceA(str long)
@ stdcall BeginUpdateResourceW(wstr long)
@ stdcall BindIoCompletionCallback(long ptr long)
@ stdcall BuildCommDCBA(str ptr)
@ stdcall BuildCommDCBAndTimeoutsA(str ptr ptr)
@ stdcall BuildCommDCBAndTimeoutsW(wstr ptr ptr)
@ stdcall BuildCommDCBW(wstr ptr)
@ stdcall CallNamedPipeA(str ptr long ptr long ptr long)
@ stdcall -thunk CallNamedPipeW(wstr ptr long ptr long ptr long) kernelbase.CallNamedPipeW
@ stdcall -thunk -version=0x600+ CallbackMayRunLong(ptr) kernelbase.CallbackMayRunLong
@ stdcall CancelDeviceWakeupRequest(long)
@ stdcall CancelIo(long)
@ stdcall -version=0x600+ CancelIoEx(ptr ptr)
@ stdcall -thunk -version=0x600+ CancelSynchronousIo(ptr) kernelbase.CancelSynchronousIo
@ stdcall -version=0x600+ CancelThreadpoolIo(ptr) ntdll.TpCancelAsyncIoOperation
@ stdcall CancelTimerQueueTimer(long long)
@ stdcall -thunk CancelWaitableTimer(long) kernelbase.CancelWaitableTimer
@ stdcall -thunk ChangeTimerQueueTimer(ptr ptr long long) kernelbase.ChangeTimerQueueTimer
@ stdcall -stub -version=0x600+ CheckElevation(ptr ptr ptr ptr ptr)
@ stdcall -version=0x600+ CheckElevationEnabled(ptr)
@ stdcall -version=0x600+ CheckForReadOnlyResource(ptr long)
@ stdcall CheckNameLegalDOS8Dot3A(str str long long long)
@ stdcall CheckNameLegalDOS8Dot3W(wstr str long long long)
@ stdcall CheckRemoteDebuggerPresent(long ptr)
@ stdcall -thunk -version=0x602+ CheckTokenCapability(ptr ptr ptr) kernelbase.CheckTokenCapability
@ stdcall ClearCommBreak(long)
@ stdcall ClearCommError(long ptr ptr)
@ stdcall -thunk CloseConsoleHandle(long) kernelbase.CloseConsoleHandle
@ stdcall CloseHandle(long)
@ stdcall -thunk -version=0xA00+ ClosePseudoConsole(ptr) kernelbase.ClosePseudoConsole
@ stdcall -version=0x600+ ClosePrivateNamespace(ptr long)
@ stdcall CloseProfileUserMapping()
@ stdcall -version=0x602+ CloseState(ptr)
@ stdcall -version=0x600+ CloseThreadpool(ptr) ntdll.TpReleasePool
@ stdcall -version=0x600+ CloseThreadpoolCleanupGroup(ptr) ntdll.TpReleaseCleanupGroup
@ stdcall -version=0x600+ CloseThreadpoolCleanupGroupMembers(ptr long ptr) ntdll.TpReleaseCleanupGroupMembers
@ stdcall -version=0x600+ CloseThreadpoolIo(ptr) ntdll.TpReleaseIoCompletion
@ stdcall -version=0x600+ CloseThreadpoolTimer(ptr) ntdll.TpReleaseTimer
@ stdcall -version=0x600+ CloseThreadpoolWait(ptr) ntdll.TpReleaseWait
@ stdcall -version=0x600+ CloseThreadpoolWork(ptr) ntdll.TpReleaseWork
@ stdcall CmdBatNotification(long)
@ stdcall CommConfigDialogA(str long ptr)
@ stdcall CommConfigDialogW(wstr long ptr)
@ stdcall -stub -version=0x600+ CompareCalendarDates(ptr ptr ptr)
@ stdcall CompareFileTime(ptr ptr)
@ stdcall -version=0xA00+ CompareObjectHandles(ptr ptr)
@ stdcall -thunk CompareStringA(long long str long str long) kernelbase.CompareStringA
@ stdcall -thunk -version=0x600+ CompareStringEx(wstr long wstr long wstr long ptr ptr ptr) kernelbase.CompareStringEx
@ stdcall -thunk -version=0x600+ CompareStringOrdinal(wstr long wstr long long) kernelbase.CompareStringOrdinal
@ stdcall -thunk CompareStringW(long long wstr long wstr long) kernelbase.CompareStringW
@ stdcall -thunk ConnectNamedPipe(long ptr) kernelbase.ConnectNamedPipe
@ stdcall -version=0x502-0x600 -arch=win64 ConsoleIMERoutine(ptr) kernelbase.ConsoleIMERoutine
@ stdcall -thunk ConsoleMenuControl(long long long) kernelbase.ConsoleMenuControl
@ stdcall ContinueDebugEvent(long long long)
@ stdcall -version=0x600+ ConvertCalDateTimeToSystemTime(ptr ptr)
@ stdcall -thunk ConvertDefaultLocale(long) kernelbase.ConvertDefaultLocale
@ stdcall ConvertFiberToThread()
@ stdcall -stub -version=0x600+ ConvertNLSDayOfWeekToWin32DayOfWeek(long)
@ stdcall -version=0x600+ ConvertSystemTimeToCalDateTime(ptr long ptr)
@ stdcall ConvertThreadToFiber(ptr)
@ stdcall ConvertThreadToFiberEx(ptr long)
@ stdcall -thunk -version=0x601+ CopyContext(ptr long ptr) kernelbase.CopyContext
@ stdcall CopyFileA(str str long)
@ stdcall CopyFileExA(str str ptr ptr ptr long)
@ stdcall CopyFileExW(wstr wstr ptr ptr ptr long)
@ stdcall -version=0x602+ CopyFile2(wstr wstr ptr)
@ stdcall -version=0x600+ CopyFileTransactedA(str str ptr ptr ptr long ptr)
@ stdcall -version=0x600+ CopyFileTransactedW(wstr wstr ptr ptr ptr long ptr)
@ stdcall CopyFileW(wstr wstr long)
@ stdcall CopyLZFile(long long) LZCopy
@ stdcall CreateActCtxA(ptr)
@ stdcall -thunk CreateActCtxW(ptr) kernelbase.CreateActCtxW
@ stdcall -version=0x600+ CreateBoundaryDescriptorA(str long)
@ stdcall -version=0x600+ CreateBoundaryDescriptorW(wstr long)
@ stdcall -thunk CreateConsoleScreenBuffer(long long ptr long ptr) kernelbase.CreateConsoleScreenBuffer
@ stdcall CreateDirectoryA(str ptr)
@ stdcall CreateDirectoryExA(str str ptr)
@ stdcall CreateDirectoryExW(wstr wstr ptr)
@ stdcall -version=0x600+ CreateDirectoryTransactedA(str str ptr ptr)
@ stdcall -version=0x600+ CreateDirectoryTransactedW(wstr wstr ptr ptr)
@ stdcall CreateDirectoryW(wstr ptr)
@ stdcall -thunk CreateEventA(ptr long long str) kernelbase.CreateEventA
@ stdcall -thunk -version=0x600+ CreateEventExA(ptr str long long) kernelbase.CreateEventExA
@ stdcall -thunk -version=0x600+ CreateEventExW(ptr wstr long long) kernelbase.CreateEventExW
@ stdcall -thunk CreateEventW(ptr long long wstr) kernelbase.CreateEventW
@ stdcall CreateFiber(long ptr ptr)
@ stdcall CreateFiberEx(long long long ptr ptr)
@ stdcall CreateFileA(str long long ptr long long long)
@ stdcall CreateFileMappingA(long ptr long long long str)
@ stdcall -version=0x600+ CreateFileMappingNumaA(ptr ptr long long long str long)
@ stdcall -version=0x600+ CreateFileMappingNumaW(ptr ptr long long long wstr long)
@ stdcall -thunk CreateFileMappingW(long ptr long long long wstr) kernelbase.CreateFileMappingW
@ stdcall -version=0x600+ CreateFileTransactedA(str long long ptr long long ptr ptr ptr ptr)
@ stdcall -version=0x600+ CreateFileTransactedW(wstr long long ptr long long ptr ptr ptr ptr)
@ stdcall CreateFileW(wstr long long ptr long long long)
@ stdcall -version=0x602+ CreateFile2(wstr long long long ptr)
@ stdcall CreateHardLinkA(str str ptr)
@ stdcall -version=0x600+ CreateHardLinkTransactedA(str str ptr ptr)
@ stdcall -version=0x600+ CreateHardLinkTransactedW(wstr wstr ptr ptr)
@ stdcall CreateHardLinkW(wstr wstr ptr)
@ stdcall CreateIoCompletionPort(long long long long)
@ stdcall CreateJobObjectA(ptr str)
@ stdcall CreateJobObjectW(ptr wstr)
@ stdcall CreateJobSet(long ptr long)
@ stdcall CreateMailslotA(ptr long long ptr)
@ stdcall CreateMailslotW(ptr long long ptr)
@ stdcall CreateMemoryResourceNotification(long)
@ stdcall -thunk CreateMutexA(ptr long str) kernelbase.CreateMutexA
@ stdcall -thunk -version=0x600+ CreateMutexExA(ptr str long long) kernelbase.CreateMutexExA
@ stdcall -thunk -version=0x600+ CreateMutexExW(ptr wstr long long) kernelbase.CreateMutexExW
@ stdcall -thunk CreateMutexW(ptr long wstr) kernelbase.CreateMutexW
@ stdcall CreateNamedPipeA(str long long long long long long ptr)
@ stdcall -thunk CreateNamedPipeW(wstr long long long long long long ptr) kernelbase.CreateNamedPipeW
@ stdcall -thunk CreatePipe(ptr ptr ptr long) kernelbase.CreatePipe
@ stdcall -version=0x600+ CreatePrivateNamespaceA(ptr ptr str)
@ stdcall -version=0x600+ CreatePrivateNamespaceW(ptr ptr wstr)
@ stdcall CreateProcessA(str str ptr ptr long long ptr str ptr ptr)
@ stdcall CreateProcessInternalA(ptr str str ptr ptr long long ptr str ptr ptr long)
@ stdcall CreateProcessInternalW(ptr wstr wstr ptr ptr long long ptr wstr ptr ptr long)
@ stdcall CreateProcessW(wstr wstr ptr ptr long long ptr wstr ptr ptr)
@ stdcall -thunk -version=0xA00+ CreatePseudoConsole(long long long long ptr) kernelbase.CreatePseudoConsole
@ stdcall CreateRemoteThread(long ptr long ptr long long ptr)
@ stdcall CreateRemoteThreadEx(long ptr long ptr long long ptr ptr)
@ stdcall CreateSemaphoreA(ptr long long str)
@ stdcall -version=0x600+ CreateSemaphoreExA(ptr long long str long long)
@ stdcall -thunk -version=0x600+ CreateSemaphoreExW(ptr long long wstr long long) kernelbase.CreateSemaphoreExW
@ stdcall -thunk CreateSemaphoreW(ptr long long wstr) kernelbase.CreateSemaphoreW
@ stdcall -i386 CreateSocketHandle()
@ stdcall -version=0x600+ CreateSymbolicLinkA(str str long)
@ stdcall -version=0x600+ CreateSymbolicLinkTransactedA(str str long ptr)
@ stdcall -version=0x600+ CreateSymbolicLinkTransactedW(wstr wstr long ptr)
@ stdcall -version=0x600+ CreateSymbolicLinkW(wstr wstr long)
@ stdcall CreateTapePartition(long long long long)
@ stdcall CreateThread(ptr long ptr long long ptr)
@ stdcall -thunk -version=0x600+ CreateThreadpool(ptr) kernelbase.CreateThreadpool
@ stdcall -thunk -version=0x600+ CreateThreadpoolCleanupGroup() kernelbase.CreateThreadpoolCleanupGroup
@ stdcall -thunk -version=0x600+ CreateThreadpoolIo(ptr ptr ptr ptr) kernelbase.CreateThreadpoolIo
@ stdcall -thunk -version=0x600+ CreateThreadpoolTimer(ptr ptr ptr) kernelbase.CreateThreadpoolTimer
@ stdcall -thunk -version=0x600+ CreateThreadpoolWait(ptr ptr ptr) kernelbase.CreateThreadpoolWait
@ stdcall -thunk -version=0x600+ CreateThreadpoolWork(ptr ptr ptr) kernelbase.CreateThreadpoolWork
@ stdcall -thunk CreateTimerQueue() kernelbase.CreateTimerQueue
@ stdcall -thunk CreateTimerQueueTimer(ptr long ptr ptr long long long) kernelbase.CreateTimerQueueTimer
@ stdcall CreateToolhelp32Snapshot(long long)
@ stdcall -arch=win64 CreateUmsCompletionList(ptr)
@ stdcall -arch=win64 CreateUmsThreadContext(ptr)
@ stdcall CreateWaitableTimerA(ptr long str)
@ stdcall -version=0x600+ CreateWaitableTimerExA(ptr str long long)
@ stdcall -thunk -version=0x600+ CreateWaitableTimerExW(ptr wstr long long) kernelbase.CreateWaitableTimerExW
@ stdcall -thunk CreateWaitableTimerW(ptr long wstr) kernelbase.CreateWaitableTimerW
@ stdcall CtrlRoutine(ptr) kernelbase.CtrlRoutine
@ stdcall -thunk DeactivateActCtx(long ptr) kernelbase.DeactivateActCtx
@ stdcall DebugActiveProcess(long)
@ stdcall DebugActiveProcessStop(long)
@ stdcall -thunk DebugBreak() ntdll.DbgBreakPoint
@ stdcall DebugBreakProcess(long)
@ stdcall DebugSetProcessKillOnExit(long)
@ stdcall DecodePointer(ptr) ntdll.RtlDecodePointer
@ stdcall DecodeSystemPointer(ptr) ntdll.RtlDecodeSystemPointer
@ stdcall DefineDosDeviceA(long str str)
@ stdcall DefineDosDeviceW(long wstr wstr)
@ stdcall DelayLoadFailureHook(str str)
@ stdcall DeleteAtom(long)
@ stdcall -version=0x600+ DeleteBoundaryDescriptor(ptr)
@ stdcall DeleteCriticalSection(ptr) ntdll.RtlDeleteCriticalSection
@ stdcall DeleteFiber(ptr)
@ stdcall DeleteFileA(str)
@ stdcall -version=0x600+ DeleteFileTransactedA(str ptr)
@ stdcall -version=0x600+ DeleteFileTransactedW(wstr ptr)
@ stdcall DeleteFileW(wstr)
@ stdcall -version=0x600+ DeleteProcThreadAttributeList(ptr)
@ stdcall -thunk DeleteSynchronizationBarrier(ptr) kernelbase.DeleteSynchronizationBarrier
@ stdcall DeleteTimerQueue(long)
@ stdcall -thunk DeleteTimerQueueEx(long long) kernelbase.DeleteTimerQueueEx
@ stdcall -thunk DeleteTimerQueueTimer(long long long) kernelbase.DeleteTimerQueueTimer
@ stdcall -arch=win64 DeleteUmsCompletionList(ptr)
@ stdcall -arch=win64 DeleteUmsThreadContext(ptr)
@ stdcall DeleteVolumeMountPointA(str) ;check
@ stdcall DeleteVolumeMountPointW(wstr) ;check
@ stdcall -arch=win64 DequeueUmsCompletionListItems(ptr long ptr)
@ stdcall DeviceIoControl(long long ptr long ptr long ptr ptr)
@ stdcall -thunk DisableThreadLibraryCalls(ptr) kernelbase.DisableThreadLibraryCalls
@ stdcall -version=0x600+ DisassociateCurrentThreadFromCallback(ptr) ntdll.TpDisassociateCallback
@ stdcall -version=0x603+ DiscardVirtualMemory(ptr long)
@ stdcall -thunk DisconnectNamedPipe(long) kernelbase.DisconnectNamedPipe
@ stdcall DnsHostnameToComputerNameA(str ptr ptr)
@ stdcall DnsHostnameToComputerNameW(wstr ptr ptr)
@ stdcall DosDateTimeToFileTime(long long ptr)
@ stdcall DosPathToSessionPathA(long str str)
@ stdcall DosPathToSessionPathW(long wstr wstr)
@ stdcall -thunk DuplicateConsoleHandle(long long long long) kernelbase.DuplicateConsoleHandle
@ stdcall DuplicateHandle(long long long ptr long long long)
@ stdcall EncodePointer(ptr) ntdll.RtlEncodePointer
@ stdcall EncodeSystemPointer(ptr) ntdll.RtlEncodeSystemPointer
@ stdcall EndUpdateResourceA(long long)
@ stdcall EndUpdateResourceW(long long)
@ stdcall EnterCriticalSection(ptr) ntdll.RtlEnterCriticalSection
@ stdcall -thunk EnterSynchronizationBarrier(ptr long) kernelbase.EnterSynchronizationBarrier
@ stdcall -arch=win64 EnterUmsSchedulingMode(ptr)
@ stdcall EnumCalendarInfoA(ptr long long long)
@ stdcall EnumCalendarInfoExA(ptr long long long)
@ stdcall -thunk -version=0x600+ EnumCalendarInfoExEx(ptr wstr long wstr long long) kernelbase.EnumCalendarInfoExEx
@ stdcall -thunk EnumCalendarInfoExW(ptr long long long) kernelbase.EnumCalendarInfoExW
@ stdcall -thunk EnumCalendarInfoW(ptr long long long) kernelbase.EnumCalendarInfoW
@ stdcall EnumDateFormatsA(ptr long long)
@ stdcall EnumDateFormatsExA(ptr long long)
@ stdcall -thunk -version=0x600+ EnumDateFormatsExEx(ptr wstr long long) kernelbase.EnumDateFormatsExEx
@ stdcall -thunk EnumDateFormatsExW(ptr long long) kernelbase.EnumDateFormatsExW
@ stdcall -thunk EnumDateFormatsW(ptr long long) kernelbase.EnumDateFormatsW
@ stdcall EnumLanguageGroupLocalesA(ptr long long ptr)
@ stdcall -thunk EnumLanguageGroupLocalesW(ptr long long ptr) kernelbase.EnumLanguageGroupLocalesW
@ stdcall EnumResourceLanguagesA(long str str ptr long)
@ stdcall -version=0x600+ EnumResourceLanguagesExA(long str str ptr long long long)
@ stdcall -version=0x600+ EnumResourceLanguagesExW(long wstr wstr ptr long long long)
@ stdcall EnumResourceLanguagesW(long wstr wstr ptr long)
@ stdcall EnumResourceNamesA(long str ptr long)
@ stdcall -version=0x600+ EnumResourceNamesExA(long str ptr long long long)
@ stdcall -version=0x600+ EnumResourceNamesExW(long wstr ptr long long long)
@ stdcall EnumResourceNamesW(long wstr ptr long)
@ stdcall EnumResourceTypesA(long ptr long)
@ stdcall -version=0x600+ EnumResourceTypesExA(long ptr long long long)
@ stdcall -version=0x600+ EnumResourceTypesExW(long ptr long long long)
@ stdcall EnumResourceTypesW(long ptr long)
@ stdcall EnumSystemCodePagesA(ptr long)
@ stdcall -thunk EnumSystemCodePagesW(ptr long) kernelbase.EnumSystemCodePagesW
@ stdcall EnumSystemFirmwareTables(long ptr long)
@ stdcall -thunk EnumSystemGeoID(long long ptr) kernelbase.EnumSystemGeoID
@ stdcall EnumSystemLanguageGroupsA(ptr long ptr)
@ stdcall -thunk EnumSystemLanguageGroupsW(ptr long ptr) kernelbase.EnumSystemLanguageGroupsW
@ stdcall -thunk EnumSystemLocalesA(ptr long) kernelbase.EnumSystemLocalesA
@ stdcall -thunk -version=0x600+ EnumSystemLocalesEx(ptr long long ptr) kernelbase.EnumSystemLocalesEx
@ stdcall -thunk EnumSystemLocalesW(ptr long) kernelbase.EnumSystemLocalesW
@ stdcall EnumTimeFormatsA(ptr long long)
@ stdcall -thunk -version=0x600+ EnumTimeFormatsEx(ptr wstr long long) kernelbase.EnumTimeFormatsEx
@ stdcall -thunk EnumTimeFormatsW(ptr long long) kernelbase.EnumTimeFormatsW
@ stdcall EnumUILanguagesA(ptr long long)
@ stdcall -thunk EnumUILanguagesW(ptr long long) kernelbase.EnumUILanguagesW
@ stdcall EnumerateLocalComputerNamesA(ptr long str ptr)
@ stdcall EnumerateLocalComputerNamesW(ptr long wstr ptr)
@ stdcall EraseTape(ptr long long)
@ stdcall EscapeCommFunction(long long)
@ stdcall -thunk -version=0x600+ EventActivityIdControl(long ptr) kernelbase.EventActivityIdControl
@ stdcall -thunk -version=0x600+ EventEnabled(int64 ptr) kernelbase.EventEnabled
@ stdcall -thunk -version=0x600+ EventProviderEnabled(int64 long int64) kernelbase.EventProviderEnabled
@ stdcall -thunk -version=0x600+ EventRegister(ptr ptr ptr ptr) kernelbase.EventRegister
@ stdcall -thunk -version=0x600+ EventSetInformation(int64 long ptr long) kernelbase.EventSetInformation
@ stdcall -thunk -version=0x600+ EventUnregister(int64) kernelbase.EventUnregister
@ stdcall -thunk -version=0x600+ EventWrite(int64 ptr long ptr) kernelbase.EventWrite
@ stdcall -thunk -version=0x601+ EventWriteEx(int64 ptr int64 long ptr ptr long ptr) kernelbase.EventWriteEx
@ stdcall -thunk -version=0x600+ EventWriteString(int64 long int64 wstr) kernelbase.EventWriteString
@ stdcall -thunk -version=0x600+ EventWriteTransfer(int64 ptr ptr ptr long ptr) kernelbase.EventWriteTransfer
@ stdcall -arch=win64 ExecuteUmsThread(ptr)
@ stdcall ExitProcess(long) ; FIXME: ntdll.RtlExitUserProcess
@ stdcall ExitThread(long) ; FIXME: ntdll.RtlExitUserThread
@ stdcall ExitVDM(long long)
@ stdcall ExpandEnvironmentStringsA(str ptr long)
@ stdcall ExpandEnvironmentStringsW(wstr ptr long)
@ stdcall -thunk ExpungeConsoleCommandHistoryA(long) kernelbase.ExpungeConsoleCommandHistoryA
@ stdcall -thunk ExpungeConsoleCommandHistoryW(long) kernelbase.ExpungeConsoleCommandHistoryW
@ stdcall FatalAppExitA(long str)
@ stdcall FatalAppExitW(long wstr)
@ stdcall FatalExit(long)
@ stdcall FileTimeToDosDateTime(ptr ptr ptr)
@ stdcall FileTimeToLocalFileTime(ptr ptr)
@ stdcall FileTimeToSystemTime(ptr ptr)
@ stdcall -thunk FillConsoleOutputAttribute(long long long long ptr) kernelbase.FillConsoleOutputAttribute
@ stdcall -thunk FillConsoleOutputCharacterA(long long long long ptr) kernelbase.FillConsoleOutputCharacterA
@ stdcall -thunk FillConsoleOutputCharacterW(long long long long ptr) kernelbase.FillConsoleOutputCharacterW
@ stdcall -thunk FindActCtxSectionGuid(long ptr long ptr ptr) kernelbase.FindActCtxSectionGuid
@ stdcall FindActCtxSectionStringA(long ptr long str ptr)
@ stdcall -thunk FindActCtxSectionStringW(long ptr long wstr ptr) kernelbase.FindActCtxSectionStringW
@ stdcall FindAtomA(str)
@ stdcall FindAtomW(wstr)
@ stdcall FindClose(long)
@ stdcall FindCloseChangeNotification(long)
@ stdcall FindFirstChangeNotificationA(str long long)
@ stdcall FindFirstChangeNotificationW(wstr long long)
@ stdcall FindFirstFileA(str ptr)
@ stdcall FindFirstFileExA(str long ptr long ptr long)
@ stdcall FindFirstFileExW(wstr long ptr long ptr long)
@ stdcall -version=0x600+ FindFirstFileNameTransactedW(wstr long ptr ptr ptr)
@ stdcall -version=0x600+ FindFirstFileNameW(wstr long ptr ptr)
@ stdcall -version=0x600+ FindFirstFileTransactedA(str long ptr long ptr long ptr)
@ stdcall -version=0x600+ FindFirstFileTransactedW(wstr long ptr long ptr long ptr)
@ stdcall FindFirstFileW(wstr ptr)
@ stdcall -version=0x600+ FindFirstStreamTransactedW(wstr long ptr long ptr)
@ stdcall FindFirstStreamW(wstr ptr ptr long)
@ stdcall FindFirstVolumeA(ptr long)
@ stdcall FindFirstVolumeMountPointA(str ptr long)
@ stdcall FindFirstVolumeMountPointW(wstr ptr long)
@ stdcall FindFirstVolumeW(ptr long)
@ stdcall -thunk -version=0x600+ FindNLSString(long long wstr long wstr long ptr) kernelbase.FindNLSString
@ stdcall -thunk -version=0x600+ FindNLSStringEx(wstr long wstr long wstr long ptr ptr ptr long) kernelbase.FindNLSStringEx
@ stdcall FindNextChangeNotification(long)
@ stdcall FindNextFileA(long ptr)
@ stdcall -version=0x600+ FindNextFileNameW(ptr ptr ptr)
@ stdcall FindNextFileW(long ptr)
@ stdcall FindNextStreamW(ptr ptr)
@ stdcall FindNextVolumeA(long ptr long)
@ stdcall FindNextVolumeMountPointA(long str long)
@ stdcall FindNextVolumeMountPointW(long wstr long)
@ stdcall FindNextVolumeW(long ptr long)
@ stdcall -version=0x602+ FindPackagesByPackageFamily(wstr long ptr ptr ptr ptr ptr) kernelbase.FindPackagesByPackageFamily
@ stdcall -thunk -version=0xA00+ DeriveCapabilitySidsFromName(wstr ptr ptr ptr ptr) kernelbase.DeriveCapabilitySidsFromName
@ stdcall FindResourceA(long str str)
@ stdcall FindResourceExA(long str str long)
@ stdcall FindResourceExW(long wstr wstr long)
@ stdcall FindResourceW(long wstr wstr)
@ stdcall -thunk FindStringOrdinal(long wstr long wstr long long) kernelbase.FindStringOrdinal
@ stdcall FindVolumeClose(ptr)
@ stdcall FindVolumeMountPointClose(ptr)
@ stdcall -thunk FlsAlloc(ptr) kernelbase.FlsAlloc
@ stdcall -thunk FlsFree(long) kernelbase.FlsFree
@ stdcall -thunk FlsGetValue(long) kernelbase.FlsGetValue
@ stdcall -thunk FlsSetValue(long ptr) kernelbase.FlsSetValue
@ stdcall -thunk FlushConsoleInputBuffer(long) kernelbase.FlushConsoleInputBuffer
@ stdcall FlushFileBuffers(long)
@ stdcall FlushInstructionCache(long long long)
@ stdcall -version=0x600+ FlushProcessWriteBuffers()
@ stdcall -thunk FlushViewOfFile(ptr long) kernelbase.FlushViewOfFile
@ stdcall FoldStringA(long str long ptr long)
@ stdcall -thunk FoldStringW(long wstr long ptr long) kernelbase.FoldStringW
@ stdcall -thunk FormatMessageA(long ptr long long ptr long ptr) kernelbase.FormatMessageA
@ stdcall -thunk FormatMessageW(long ptr long long ptr long ptr) kernelbase.FormatMessageW
@ stdcall -thunk FreeConsole() kernelbase.FreeConsole
@ stdcall FreeEnvironmentStringsA(ptr)
@ stdcall FreeEnvironmentStringsW(ptr)
@ stdcall -thunk FreeLibrary(long) kernelbase.FreeLibrary
@ stdcall -thunk FreeLibraryAndExitThread(long long) kernelbase.FreeLibraryAndExitThread
@ stdcall -version=0x600+ FreeLibraryWhenCallbackReturns(ptr ptr) ntdll.TpCallbackUnloadDllOnCompletion
@ stdcall FreeResource(long)
@ stdcall -thunk FreeUserPhysicalPages(long long long) kernelbase.FreeUserPhysicalPages
@ stdcall -thunk GenerateConsoleCtrlEvent(long long) kernelbase.GenerateConsoleCtrlEvent
@ stdcall -thunk GetACP() kernelbase.GetACP
@ stdcall -version=0x601+ GetActiveProcessorCount(long)
@ stdcall -version=0x601+ GetActiveProcessorGroupCount()
@ stdcall -version=0x600+ GetApplicationRecoveryCallback(ptr ptr ptr ptr ptr)
@ stdcall -version=0x600+ GetApplicationRestartSettings(ptr ptr ptr ptr)
@ stdcall GetAtomNameA(long ptr long)
@ stdcall GetAtomNameW(long ptr long)
@ stdcall GetBinaryType(str ptr) GetBinaryTypeA
@ stdcall GetBinaryTypeA(str ptr)
@ stdcall GetBinaryTypeW(wstr ptr)
@ stdcall -thunk GetCPInfo(long ptr) kernelbase.GetCPInfo
@ stdcall GetCPInfoExA(long long ptr)
@ stdcall -thunk GetCPInfoExW(long long ptr) kernelbase.GetCPInfoExW
@ stub -version=0x600+ GetCalendarDateFormat
@ stdcall -version=0x600+ GetCalendarDateFormatEx(wstr long ptr wstr ptr long)
@ stub -version=0x600+ GetCalendarDaysInMonth
@ stub -version=0x600+ GetCalendarDifferenceInDays
@ stdcall GetCalendarInfoA(long long long ptr long ptr)
@ stdcall -thunk -version=0x600+ GetCalendarInfoEx(wstr long wstr long wstr long ptr) kernelbase.GetCalendarInfoEx
@ stdcall -thunk GetCalendarInfoW(long long long ptr long ptr) kernelbase.GetCalendarInfoW
@ stub -version=0x600+ GetCalendarMonthsInYear
@ stdcall -version=0x600+ GetCalendarSupportedDateRange(long ptr ptr)
@ stub -version=0x600+ GetCalendarWeekNumber
@ stdcall GetComPlusPackageInstallStatus()
@ stdcall GetCommConfig(long ptr long)
@ stdcall GetCommMask(long ptr)
@ stdcall GetCommModemStatus(long ptr)
@ stdcall GetCommProperties(long ptr)
@ stdcall GetCommState(long ptr)
@ stdcall GetCommTimeouts(long ptr)
@ stdcall GetCommandLineA()
@ stdcall GetCommandLineW()
@ stdcall GetCompressedFileSizeA(long ptr)
@ stdcall -version=0x600+ GetCompressedFileSizeTransactedA(str ptr ptr)
@ stdcall -version=0x600+ GetCompressedFileSizeTransactedW(wstr ptr ptr)
@ stdcall GetCompressedFileSizeW(long ptr)
@ stdcall GetComputerNameA(ptr ptr)
@ stdcall GetComputerNameExA(long ptr ptr)
@ stdcall GetComputerNameExW(long ptr ptr)
@ stdcall GetComputerNameW(ptr ptr)
@ stdcall -thunk GetConsoleAliasA(str str long str) kernelbase.GetConsoleAliasA
@ stdcall -thunk GetConsoleAliasExesA(str long) kernelbase.GetConsoleAliasExesA
@ stdcall -thunk GetConsoleAliasExesLengthA() kernelbase.GetConsoleAliasExesLengthA
@ stdcall -thunk GetConsoleAliasExesLengthW() kernelbase.GetConsoleAliasExesLengthW
@ stdcall -thunk GetConsoleAliasExesW(wstr long) kernelbase.GetConsoleAliasExesW
@ stdcall -thunk GetConsoleAliasW(wstr ptr long wstr) kernelbase.GetConsoleAliasW
@ stdcall -thunk GetConsoleAliasesA(str long str) kernelbase.GetConsoleAliasesA
@ stdcall -thunk GetConsoleAliasesLengthA(str) kernelbase.GetConsoleAliasesLengthA
@ stdcall -thunk GetConsoleAliasesLengthW(wstr) kernelbase.GetConsoleAliasesLengthW
@ stdcall -thunk GetConsoleAliasesW(wstr long wstr) kernelbase.GetConsoleAliasesW
@ stdcall -thunk GetConsoleCP() kernelbase.GetConsoleCP
@ stdcall -thunk GetConsoleCharType(long long ptr) kernelbase.GetConsoleCharType
@ stdcall -thunk GetConsoleCommandHistoryA(long long long) kernelbase.GetConsoleCommandHistoryA
@ stdcall -thunk GetConsoleCommandHistoryLengthA(long) kernelbase.GetConsoleCommandHistoryLengthA
@ stdcall -thunk GetConsoleCommandHistoryLengthW(long) kernelbase.GetConsoleCommandHistoryLengthW
@ stdcall -thunk GetConsoleCommandHistoryW(long long long) kernelbase.GetConsoleCommandHistoryW
@ stdcall -thunk GetConsoleCursorInfo(long ptr) kernelbase.GetConsoleCursorInfo
@ stdcall -thunk GetConsoleCursorMode(long ptr ptr) kernelbase.GetConsoleCursorMode
@ stdcall -thunk GetConsoleDisplayMode(ptr) kernelbase.GetConsoleDisplayMode
@ stdcall -thunk GetConsoleFontInfo(long long long ptr) kernelbase.GetConsoleFontInfo
@ stdcall -thunk GetConsoleFontSize(long long) kernelbase.GetConsoleFontSize
@ stdcall -thunk GetConsoleHardwareState(long long ptr) kernelbase.GetConsoleHardwareState
@ stdcall -thunk -version=0x600+ GetConsoleHistoryInfo(ptr) kernelbase.GetConsoleHistoryInfo
@ stdcall GetConsoleInputExeNameA(long ptr) kernelbase.GetConsoleInputExeNameA
@ stdcall GetConsoleInputExeNameW(long ptr) kernelbase.GetConsoleInputExeNameW
@ stdcall -thunk GetConsoleInputWaitHandle() kernelbase.GetConsoleInputWaitHandle
@ stdcall -thunk GetConsoleKeyboardLayoutNameA(ptr) kernelbase.GetConsoleKeyboardLayoutNameA
@ stdcall -thunk GetConsoleKeyboardLayoutNameW(ptr) kernelbase.GetConsoleKeyboardLayoutNameW
@ stdcall -thunk GetConsoleMode(long ptr) kernelbase.GetConsoleMode
@ stdcall -thunk GetConsoleNlsMode(long ptr) kernelbase.GetConsoleNlsMode
@ stdcall -thunk -version=0x600+ GetConsoleOriginalTitleA(ptr long) kernelbase.GetConsoleOriginalTitleA
@ stdcall -thunk -version=0x600+ GetConsoleOriginalTitleW(ptr long) kernelbase.GetConsoleOriginalTitleW
@ stdcall -thunk GetConsoleOutputCP() kernelbase.GetConsoleOutputCP
@ stdcall -thunk GetConsoleProcessList(ptr long) kernelbase.GetConsoleProcessList
@ stdcall -thunk GetConsoleScreenBufferInfo(long ptr) kernelbase.GetConsoleScreenBufferInfo
@ stdcall -thunk -version=0x600+ GetConsoleScreenBufferInfoEx(ptr ptr) kernelbase.GetConsoleScreenBufferInfoEx
@ stdcall -thunk GetConsoleSelectionInfo(ptr) kernelbase.GetConsoleSelectionInfo
@ stdcall -thunk GetConsoleTitleA(ptr long) kernelbase.GetConsoleTitleA
@ stdcall -thunk GetConsoleTitleW(ptr long) kernelbase.GetConsoleTitleW
@ stdcall -thunk GetConsoleWindow() kernelbase.GetConsoleWindow
@ stdcall GetCurrencyFormatA(long long str ptr str long)
@ stdcall -thunk -version=0x600+ GetCurrencyFormatEx(wstr long wstr ptr wstr long) kernelbase.GetCurrencyFormatEx
@ stdcall -thunk GetCurrencyFormatW(long long wstr ptr wstr long) kernelbase.GetCurrencyFormatW
@ stdcall -thunk GetCurrentActCtx(ptr) kernelbase.GetCurrentActCtx
@ stdcall -thunk GetCurrentConsoleFont(long long ptr) kernelbase.GetCurrentConsoleFont
@ stdcall -thunk -version=0x600+ GetCurrentConsoleFontEx(ptr long ptr) kernelbase.GetCurrentConsoleFontEx
@ stdcall GetCurrentDirectoryA(long ptr)
@ stdcall GetCurrentDirectoryW(long ptr)
@ stdcall -version=0x602+ GetCurrentApplicationUserModelId(ptr ptr) kernelbase.GetCurrentApplicationUserModelId
@ stdcall -version=0x602+ GetCurrentPackageFamilyName(ptr ptr) kernelbase.GetCurrentPackageFamilyName
@ stdcall -version=0x602+ GetCurrentPackageFullName(ptr ptr)
@ stdcall -version=0x602+ GetCurrentPackageId(ptr ptr) kernelbase.GetCurrentPackageId
@ stdcall -version=0x602+ GetCurrentPackageInfo(long ptr ptr ptr) kernelbase.GetCurrentPackageInfo
@ stdcall -version=0x602+ GetCurrentPackagePath(ptr ptr) kernelbase.GetCurrentPackagePath
@ stdcall -norelay GetCurrentProcess()
@ stdcall -norelay GetCurrentProcessId()
@ stdcall GetCurrentProcessorNumber() ntdll.RtlGetCurrentProcessorNumber
@ stdcall -version=0x601+ GetCurrentProcessorNumberEx(ptr) ntdll.RtlGetCurrentProcessorNumberEx
@ stdcall -norelay GetCurrentThread()
@ stdcall -norelay GetCurrentThreadId()
@ stdcall -version=0x602+ GetCurrentThreadStackLimits(ptr ptr) kernelbase.GetCurrentThreadStackLimits
@ stdcall -arch=win64 GetCurrentUmsThread()
@ stdcall -thunk GetDateFormatA(long long ptr str ptr long) kernelbase.GetDateFormatA
@ stdcall -thunk -version=0x600+ GetDateFormatEx(wstr long ptr wstr wstr long wstr) kernelbase.GetDateFormatEx
@ stdcall -thunk GetDateFormatW(long long ptr wstr ptr long) kernelbase.GetDateFormatW
@ stdcall GetDefaultCommConfigA(str ptr long)
@ stdcall GetDefaultCommConfigW(wstr ptr long)
@ stdcall GetDevicePowerState(long ptr)
@ stdcall GetDiskFreeSpaceA(str ptr ptr ptr ptr)
@ stdcall GetDiskFreeSpaceExA(str ptr ptr ptr)
@ stdcall GetDiskFreeSpaceExW(wstr ptr ptr ptr)
@ stdcall GetDiskFreeSpaceW(wstr ptr ptr ptr ptr)
@ stdcall GetDllDirectoryA(long ptr)
@ stdcall GetDllDirectoryW(long ptr)
@ stdcall GetDriveTypeA(str)
@ stdcall GetDriveTypeW(wstr)
@ stdcall -version=0xA00+ GetEffectivePackageStatusForUserSid(ptr ptr ptr)
@ stdcall -version=0x601+ -ret64 GetEnabledXStateFeatures()
@ stdcall -version=0x600+ GetDurationFormat(long long ptr int64 wstr ptr long)
@ stdcall -thunk -version=0x600+ GetDurationFormatEx(wstr long ptr int64 wstr ptr long) kernelbase.GetDurationFormatEx
@ stdcall -version=0x600+ GetDynamicTimeZoneInformation(ptr)
@ stdcall -version=0x602+ GetDynamicTimeZoneInformationEffectiveYears(ptr ptr ptr)
@ stdcall GetEnvironmentStrings()
@ stdcall GetEnvironmentStringsA() GetEnvironmentStrings
@ stdcall GetEnvironmentStringsW()
@ stdcall GetEnvironmentVariableA(str ptr long)
@ stdcall GetEnvironmentVariableW(wstr ptr long)
@ stdcall -version=0x600+ GetErrorMode()
@ stdcall GetExitCodeProcess(long ptr)
@ stdcall -thunk GetExitCodeThread(long ptr) kernelbase.GetExitCodeThread
@ stdcall GetExpandedNameA(str ptr)
@ stdcall GetExpandedNameW(wstr ptr)
@ stdcall GetFileAttributesA(str)
@ stdcall GetFileAttributesExA(str long ptr)
@ stdcall GetFileAttributesExW(wstr long ptr)
@ stdcall -version=0x600+ GetFileAttributesTransactedA(str long ptr ptr)
@ stdcall -version=0x600+ GetFileAttributesTransactedW(wstr long ptr ptr)
@ stdcall GetFileAttributesW(wstr)
@ stdcall -version=0x600+ GetFileBandwidthReservation(ptr ptr ptr ptr ptr ptr)
@ stdcall GetFileInformationByHandle(long ptr)
@ stdcall -thunk -version=0x600+ GetFileInformationByHandleEx(ptr long ptr long) kernelbase.GetFileInformationByHandleEx
@ stdcall -thunk -version=0x600+ GetFileMUIInfo(long wstr ptr ptr) kernelbase.GetFileMUIInfo
@ stdcall -version=0x600+ GetFileMUIPath(long wstr wstr ptr wstr ptr ptr)
@ stdcall GetFileSize(long ptr)
@ stdcall GetFileSizeEx(long ptr)
@ stdcall GetFileTime(long ptr ptr ptr)
@ stdcall GetFileType(long)
@ stdcall -version=0x600+ GetFinalPathNameByHandleA(ptr str long long)
@ stdcall -version=0x600+ GetFinalPathNameByHandleW(ptr wstr long long)
@ stdcall GetFirmwareEnvironmentVariableA(str str ptr long)
@ stdcall -version=0x602+ GetFirmwareEnvironmentVariableExA(str str ptr long long)
@ stdcall -version=0x602+ GetFirmwareEnvironmentVariableExW(wstr wstr ptr long long)
@ stdcall GetFirmwareEnvironmentVariableW(wstr wstr ptr long)
@ stdcall -version=0x602+ GetFirmwareType(ptr)
@ stdcall GetFullPathNameA(str long ptr ptr)
@ stdcall -version=0x600+ GetFullPathNameTransactedA(str long ptr ptr ptr)
@ stdcall -version=0x600+ GetFullPathNameTransactedW(wstr long ptr ptr ptr)
@ stdcall GetFullPathNameW(wstr long ptr ptr)
@ stdcall GetGeoInfoA(long long ptr long long)
@ stdcall -thunk -version=0xA00+ GetGeoInfoEx(ptr long ptr long) kernelbase.GetGeoInfoEx
@ stdcall -thunk GetGeoInfoW(long long ptr long long) kernelbase.GetGeoInfoW
@ stdcall -i386 GetHandleContext(long) ; missing on x64
@ stdcall GetHandleInformation(long ptr)
@ stdcall GetLargePageMinimum()
@ stdcall -thunk GetLargestConsoleWindowSize(long) kernelbase.GetLargestConsoleWindowSize
@ stdcall -thunk GetLastError() ntdll.RtlGetLastWin32Error
@ stdcall GetLocalTime(ptr)
@ stdcall -thunk GetLocaleInfoA(long long ptr long) kernelbase.GetLocaleInfoA
@ stdcall -thunk -version=0x600+ GetLocaleInfoEx(wstr long ptr long) kernelbase.GetLocaleInfoEx
@ stdcall -thunk GetLocaleInfoW(long long ptr long) kernelbase.GetLocaleInfoW
@ stdcall -arch=win64 GetNextUmsListItem(ptr)
@ stdcall -version=0x602+ GetOsSafeBootMode(ptr)
@ stdcall -version=0x603+ GetPackageApplicationIds(ptr ptr ptr ptr)
@ stdcall -version=0x602+ GetPackageFullName(long ptr ptr) kernelbase.GetPackageFullName
@ stdcall -version=0x602+ GetStateSettingsFolder(ptr ptr ptr)
@ stdcall -version=0xA00+ GetSystemMetadataPathForPackage(ptr ptr ptr)
@ stdcall -arch=win64 GetUmsCompletionListEvent(ptr ptr)
@ stdcall -thunk -version=0x600+ IsValidLocaleName(wstr) kernelbase.IsValidLocaleName
@ stdcall GetLogicalDriveStringsA(long ptr)
@ stdcall GetLogicalDriveStringsW(long ptr)
@ stdcall GetLogicalDrives()
@ stdcall GetLogicalProcessorInformation(ptr ptr)
@ stdcall -version=0x601+ GetLogicalProcessorInformationEx(long ptr ptr)
@ stdcall GetLongPathNameA(str long long)
@ stdcall -version=0x600+ GetLongPathNameTransactedA(str ptr long ptr)
@ stdcall -version=0x600+ GetLongPathNameTransactedW(wstr ptr long ptr)
@ stdcall GetLongPathNameW(wstr long long)
@ stdcall -version=0xA00+ GetMachineTypeAttributes(long ptr)
@ stdcall GetMailslotInfo(long ptr ptr ptr ptr)
@ stdcall -version=0x601+ GetMaximumProcessorCount(long)
@ stdcall -version=0x601+ GetMaximumProcessorGroupCount()
@ stdcall -thunk GetModuleFileNameA(long ptr long) kernelbase.GetModuleFileNameA
@ stdcall -thunk GetModuleFileNameW(long ptr long) kernelbase.GetModuleFileNameW
@ stdcall -thunk GetModuleHandleA(str) kernelbase.GetModuleHandleA
@ stdcall -thunk GetModuleHandleExA(long ptr ptr) kernelbase.GetModuleHandleExA
@ stdcall -thunk GetModuleHandleExW(long ptr ptr) kernelbase.GetModuleHandleExW
@ stdcall -thunk GetModuleHandleW(wstr) kernelbase.GetModuleHandleW
@ stdcall -thunk GetNLSVersion(long long ptr) kernelbase.GetNLSVersion
@ stdcall -thunk GetNLSVersionEx(long wstr ptr) kernelbase.GetNLSVersionEx
@ stdcall -version=0x600+ GetNamedPipeAttribute(ptr long str ptr ptr)
@ stdcall -version=0x600+ GetNamedPipeClientComputerNameA(ptr ptr long)
@ stdcall -version=0x600+ GetNamedPipeClientComputerNameW(ptr ptr long)
@ stdcall -version=0x600+ GetNamedPipeClientProcessId(ptr ptr)
@ stdcall -version=0x600+ GetNamedPipeClientSessionId(ptr ptr)
@ stdcall GetNamedPipeHandleStateA(long ptr ptr ptr ptr str long)
@ stdcall -thunk GetNamedPipeHandleStateW(long ptr ptr ptr ptr wstr long) kernelbase.GetNamedPipeHandleStateW
@ stdcall -thunk GetNamedPipeInfo(long ptr ptr ptr ptr) kernelbase.GetNamedPipeInfo
@ stdcall -version=0x600+ GetNamedPipeServerProcessId(ptr ptr)
@ stdcall -version=0x600+ GetNamedPipeServerSessionId(ptr ptr)
@ stdcall GetNativeSystemInfo(ptr)
@ stdcall GetNextVDMCommand(long)
@ stdcall GetNumaAvailableMemoryNode(long ptr)
@ stdcall -version=0x601+ GetNumaAvailableMemoryNodeEx(long ptr)
@ stdcall GetNumaHighestNodeNumber(ptr)
@ stdcall -version=0x601+ GetNumaNodeNumberFromHandle(ptr ptr)
@ stdcall GetNumaNodeProcessorMask(long ptr)
@ stdcall -version=0x601+ GetNumaNodeProcessorMaskEx(long ptr)
@ stdcall -version=0xA00+ GetNumaNodeProcessorMask2(long ptr long ptr)
@ stdcall GetNumaProcessorNode(long ptr)
@ stdcall GetNumaProcessorNodeEx(ptr ptr)
@ stdcall -version=0x600+ GetNumaProximityNode(long ptr)
@ stdcall -version=0x601+ GetNumaProximityNodeEx(long ptr)
@ stdcall GetNumberFormatA(long long str ptr ptr long)
@ stdcall -thunk -version=0x600+ GetNumberFormatEx(wstr long wstr ptr wstr long) kernelbase.GetNumberFormatEx
@ stdcall -thunk GetNumberFormatW(long long wstr ptr ptr long) kernelbase.GetNumberFormatW
@ stdcall -thunk GetNumberOfConsoleFonts() kernelbase.GetNumberOfConsoleFonts
@ stdcall -thunk GetNumberOfConsoleInputEvents(long ptr) kernelbase.GetNumberOfConsoleInputEvents
@ stdcall -thunk GetNumberOfConsoleMouseButtons(ptr) kernelbase.GetNumberOfConsoleMouseButtons
@ stdcall -thunk GetOEMCP() kernelbase.GetOEMCP
@ stdcall GetOverlappedResult(long ptr ptr long)
@ stdcall -version=0x602+ GetOverlappedResultEx(long ptr ptr long long)
@ stdcall -version=0x602+ GetPackageFamilyName(long ptr ptr) kernelbase.GetPackageFamilyName
@ stdcall -thunk -version=0x602+ GetPackageFamilyNameFromToken(ptr ptr ptr) kernelbase.GetPackageFamilyNameFromToken
@ stdcall -thunk -version=0x602+ GetPackageFullNameFromToken(ptr ptr ptr) kernelbase.GetPackageFullNameFromToken
@ stdcall -version=0x602+ GetPackageId(ptr ptr ptr) kernelbase.GetPackageId
@ stdcall -thunk -version=0x602+ GetApplicationUserModelId(ptr ptr ptr) kernelbase.GetApplicationUserModelId
@ stdcall -thunk -version=0x602+ GetApplicationUserModelIdFromToken(ptr ptr ptr) kernelbase.GetApplicationUserModelIdFromToken
@ stdcall -version=0x602+ GetPackagePathByFullName(wstr ptr ptr) kernelbase.GetPackagePathByFullName
@ stdcall -version=0x602+ GetPackagesByPackageFamily(wstr ptr ptr ptr ptr) kernelbase.GetPackagesByPackageFamily
@ stdcall -version=0x600+ GetPhysicallyInstalledSystemMemory(ptr)
@ stdcall GetPriorityClass(long)
@ stdcall GetPrivateProfileIntA(str str long str)
@ stdcall GetPrivateProfileIntW(wstr wstr long wstr)
@ stdcall GetPrivateProfileSectionA(str ptr long str)
@ stdcall GetPrivateProfileSectionNamesA(ptr long str)
@ stdcall GetPrivateProfileSectionNamesW(ptr long wstr)
@ stdcall GetPrivateProfileSectionW(wstr ptr long wstr)
@ stdcall GetPrivateProfileStringA(str str str ptr long str)
@ stdcall GetPrivateProfileStringW(wstr wstr wstr ptr long wstr)
@ stdcall GetPrivateProfileStructA(str str ptr long str)
@ stdcall GetPrivateProfileStructW(wstr wstr ptr long wstr)
@ stdcall -thunk GetProcAddress(long str) kernelbase.GetProcAddress
@ stdcall GetProcessAffinityMask(long ptr ptr)
@ stdcall -version=0x601+ GetProcessGroupAffinity(long ptr ptr)
@ stdcall -version=0x600+ GetProcessDEPPolicy(ptr ptr ptr)
@ stdcall -version=0xA00+ GetProcessDefaultCpuSets(ptr ptr long ptr) kernelbase.GetProcessDefaultCpuSets
@ stdcall GetProcessHandleCount(long ptr)
@ stdcall -thunk -norelay GetProcessHeap() kernelbase.GetProcessHeap
@ stdcall -thunk GetProcessHeaps(long ptr) kernelbase.GetProcessHeaps
@ stdcall GetProcessId(long)
@ stdcall -thunk GetProcessIdOfThread(ptr) kernelbase.GetProcessIdOfThread
@ stdcall GetProcessIoCounters(long ptr)
@ stdcall -thunk -version=0x601+ GetProcessPreferredUILanguages(long ptr ptr ptr) kernelbase.GetProcessPreferredUILanguages
@ stdcall -version=0x602+ GetProcessInformation(long long ptr long)
@ stdcall -thunk -version=0x602+ GetAppContainerNamedObjectPath(ptr ptr long ptr ptr) kernelbase.GetAppContainerNamedObjectPath
@ stdcall -version=0x602+ GetProcessMitigationPolicy(long long ptr long)
@ stdcall GetProcessPriorityBoost(long ptr)
@ stdcall GetProcessShutdownParameters(ptr ptr)
@ stdcall GetProcessTimes(long ptr ptr ptr ptr)
@ stdcall GetProcessVersion(long)
@ stdcall GetProcessWorkingSetSize(long ptr ptr)
@ stdcall GetProcessWorkingSetSizeEx(long ptr ptr long)
@ stdcall -thunk -version=0x600+ GetProductInfo(long long long long ptr) kernelbase.GetProductInfo
@ stdcall GetProfileIntA(str str long)
@ stdcall GetProfileIntW(wstr wstr long)
@ stdcall GetProfileSectionA(str ptr long)
@ stdcall GetProfileSectionW(wstr ptr long)
@ stdcall GetProfileStringA(str str str ptr long)
@ stdcall GetProfileStringW(wstr wstr wstr ptr long)
@ stdcall GetQueuedCompletionStatus(long ptr ptr ptr long)
@ stdcall -version=0x600+ GetQueuedCompletionStatusEx(ptr ptr long ptr long long)
@ stdcall GetShortPathNameA(str ptr long)
@ stdcall GetShortPathNameW(wstr ptr long)
@ stdcall GetStartupInfoA(ptr)
@ stdcall GetStartupInfoW(ptr)
@ stdcall -thunk GetStdHandle(long) kernelbase.GetStdHandle
@ stdcall -thunk -version=0x600+ GetStringScripts(long wstr long ptr long) kernelbase.GetStringScripts
@ stdcall -thunk GetStringTypeA(long long str long ptr) kernelbase.GetStringTypeA
@ stdcall GetStringTypeExA(long long str long ptr)
@ stdcall -thunk GetStringTypeExW(long long wstr long ptr) kernelbase.GetStringTypeExW
@ stdcall -thunk GetStringTypeW(long wstr long ptr) kernelbase.GetStringTypeW
@ stdcall -version=0xA00+ GetSystemCpuSetInformation(ptr long ptr ptr long) kernelbase.GetSystemCpuSetInformation
@ stdcall -version=0x600+ GetSystemDEPPolicy()
@ stdcall -thunk GetSystemDefaultLCID() kernelbase.GetSystemDefaultLCID
@ stdcall -thunk GetSystemDefaultLangID() kernelbase.GetSystemDefaultLangID
@ stdcall -thunk -version=0x600+ GetSystemDefaultLocaleName(ptr long) kernelbase.GetSystemDefaultLocaleName
@ stdcall -thunk GetSystemDefaultUILanguage() kernelbase.GetSystemDefaultUILanguage
@ stdcall GetSystemDirectoryA(ptr long)
@ stdcall GetSystemDirectoryW(ptr long)
@ stdcall GetSystemFileCacheSize(ptr ptr ptr)
@ stdcall GetSystemFirmwareTable(long long ptr long)
@ stdcall GetSystemInfo(ptr)
@ stdcall GetSystemPowerStatus(ptr)
@ stdcall -thunk -version=0x600+ GetSystemPreferredUILanguages(long ptr wstr ptr) kernelbase.GetSystemPreferredUILanguages
@ stdcall GetSystemRegistryQuota(ptr ptr)
@ stdcall GetSystemTime(ptr)
@ stdcall GetSystemTimeAdjustment(ptr ptr ptr)
@ stdcall GetSystemTimeAsFileTime(ptr)
@ stdcall -version=0x602+ GetSystemTimePreciseAsFileTime(ptr)
@ stdcall GetSystemTimes(ptr ptr ptr)
@ stdcall GetSystemWindowsDirectoryA(ptr long)
@ stdcall GetSystemWindowsDirectoryW(ptr long)
@ stdcall GetSystemWow64DirectoryA(ptr long)
@ stdcall GetSystemWow64DirectoryW(ptr long)
@ stdcall GetTapeParameters(ptr long ptr ptr)
@ stdcall GetTapePosition(ptr long ptr ptr ptr)
@ stdcall GetTapeStatus(ptr)
@ stdcall GetTempFileNameA(str str long ptr)
@ stdcall GetTempFileNameW(wstr wstr long ptr)
@ stdcall GetTempPathA(long ptr)
@ stdcall GetTempPathW(long ptr)
@ stdcall -version=0xA00+ GetTempPath2A(long ptr)
@ stdcall -version=0xA00+ GetTempPath2W(long ptr)
@ stdcall -thunk GetThreadContext(long ptr) kernelbase.GetThreadContext
@ stdcall -thunk -version=0x602+ GetThreadInformation(long long ptr long) kernelbase.GetThreadInformation
@ stdcall -thunk -version=0x600+ GetThreadErrorMode() kernelbase.GetThreadErrorMode
@ stdcall -version=0x601+ GetThreadGroupAffinity(long ptr)
@ stdcall -thunk GetThreadIOPendingFlag(long ptr) kernelbase.GetThreadIOPendingFlag
@ stdcall -thunk GetThreadId(ptr) kernelbase.GetThreadId
@ stdcall -thunk GetThreadLocale() kernelbase.GetThreadLocale
@ stdcall -thunk -version=0x600+ GetThreadPreferredUILanguages(long ptr wstr ptr) kernelbase.GetThreadPreferredUILanguages
@ stdcall GetThreadPriority(long)
@ stdcall -thunk GetThreadPriorityBoost(long ptr) kernelbase.GetThreadPriorityBoost
@ stdcall -version=0xA00+ GetThreadSelectedCpuSets(ptr ptr long ptr) kernelbase.GetThreadSelectedCpuSets
@ stdcall GetThreadSelectorEntry(long long ptr)
@ stdcall -thunk GetThreadTimes(long ptr ptr ptr ptr) kernelbase.GetThreadTimes
@ stdcall -version=0x600+ GetThreadUILanguage()
@ stdcall GetTickCount()
@ stdcall -version=0x600+ -ret64 GetTickCount64()
@ stdcall -thunk GetTimeFormatA(long long ptr str ptr long) kernelbase.GetTimeFormatA
@ stdcall -thunk -version=0x600+ GetTimeFormatEx(wstr long ptr wstr wstr long) kernelbase.GetTimeFormatEx
@ stdcall -thunk GetTimeFormatW(long long ptr wstr ptr long) kernelbase.GetTimeFormatW
@ stdcall GetTimeZoneInformation(ptr)
@ stdcall -version=0x600+ GetTimeZoneInformationForYear(long ptr ptr)
@ stdcall -version=0x600+ GetUILanguageInfo(long wstr wstr ptr ptr)
@ stdcall -thunk GetUserDefaultGeoName(ptr long) kernelbase.GetUserDefaultGeoName
@ stdcall -thunk GetUserDefaultLCID() kernelbase.GetUserDefaultLCID
@ stdcall -thunk GetUserDefaultLangID() kernelbase.GetUserDefaultLangID
@ stdcall -thunk -version=0x600+ GetUserDefaultLocaleName(wstr long) kernelbase.GetUserDefaultLocaleName
@ stdcall -thunk GetUserDefaultUILanguage() kernelbase.GetUserDefaultUILanguage
@ stdcall -thunk GetUserGeoID(long) kernelbase.GetUserGeoID
@ stdcall -thunk -version=0x600+ GetUserPreferredUILanguages(long ptr wstr ptr) kernelbase.GetUserPreferredUILanguages
@ stdcall GetVDMCurrentDirectories(long long)
@ stdcall -thunk GetVersion() kernelbase.GetVersion
@ stdcall -thunk GetVersionExA(ptr) kernelbase.GetVersionExA
@ stdcall -thunk GetVersionExW(ptr) kernelbase.GetVersionExW
@ stdcall GetVolumeInformationA(str ptr long ptr ptr ptr ptr long)
@ stdcall -thunk -version=0x600+ GetVolumeInformationByHandleW(ptr ptr long ptr ptr ptr ptr long) kernelbase.GetVolumeInformationByHandleW
@ stdcall GetVolumeInformationW(wstr ptr long ptr ptr ptr ptr long)
@ stdcall GetVolumeNameForVolumeMountPointA(str ptr long)
@ stdcall GetVolumeNameForVolumeMountPointW(wstr ptr long)
@ stdcall GetVolumePathNameA(str ptr long)
@ stdcall GetVolumePathNameW(wstr ptr long)
@ stdcall GetVolumePathNamesForVolumeNameA(str str long ptr)
@ stdcall GetVolumePathNamesForVolumeNameW(wstr wstr long ptr)
@ stdcall GetWindowsDirectoryA(ptr long)
@ stdcall GetWindowsDirectoryW(ptr long)
@ stdcall -thunk GetWriteWatch(long ptr long ptr ptr ptr) kernelbase.GetWriteWatch
@ stdcall -thunk -version=0x601+ -arch=i386,x86_64,arm64,arm64ec GetXStateFeaturesMask(ptr ptr) kernelbase.GetXStateFeaturesMask
@ stdcall GlobalAddAtomA(str)
@ stdcall GlobalAddAtomW(wstr)
@ stdcall -thunk GlobalAlloc(long long) kernelbase.GlobalAlloc
@ stdcall GlobalCompact(long)
@ stdcall GlobalDeleteAtom(long)
@ stdcall GlobalFindAtomA(str)
@ stdcall GlobalFindAtomW(wstr)
@ stdcall GlobalFix(long)
@ stdcall GlobalFlags(long)
@ stdcall -thunk GlobalFree(long) kernelbase.GlobalFree
@ stdcall GlobalGetAtomNameA(long ptr long)
@ stdcall GlobalGetAtomNameW(long ptr long)
@ stdcall GlobalHandle(ptr)
@ stdcall GlobalLock(long)
@ stdcall GlobalMemoryStatus(ptr)
@ stdcall -thunk GlobalMemoryStatusEx(ptr) kernelbase.GlobalMemoryStatusEx
@ stdcall GlobalReAlloc(long long long)
@ stdcall GlobalSize(long)
@ stdcall GlobalUnWire(long)
@ stdcall GlobalUnfix(long)
@ stdcall GlobalUnlock(long)
@ stdcall GlobalWire(long)
@ stdcall Heap32First(ptr long ptr)
@ stdcall Heap32ListFirst(long ptr)
@ stdcall Heap32ListNext(long ptr)
@ stdcall Heap32Next(ptr)
@ stdcall HeapAlloc(long long long) ntdll.RtlAllocateHeap
@ stdcall -thunk HeapCompact(long long) kernelbase.HeapCompact
@ stdcall -thunk HeapCreate(long long long) kernelbase.HeapCreate
@ stdcall -version=0x351-0x502 HeapCreateTagsW(ptr long wstr wstr)
@ stdcall -thunk HeapDestroy(long) kernelbase.HeapDestroy
@ stdcall -version=0x351-0x502 HeapExtend(long long ptr long)
@ stdcall -thunk HeapFree(long long long) ntdll.RtlFreeHeap
@ stdcall -thunk HeapLock(long) kernelbase.HeapLock
@ stdcall -thunk HeapQueryInformation(long long ptr long ptr) kernelbase.HeapQueryInformation
@ stdcall -version=0x351-0x502 HeapQueryTagW(long long long long ptr)
@ stdcall HeapReAlloc(long long ptr long) ntdll.RtlReAllocateHeap
@ stdcall -thunk HeapSetInformation(ptr long ptr long) kernelbase.HeapSetInformation
@ stdcall HeapSize(long long ptr) ntdll.RtlSizeHeap
@ stdcall -thunk HeapSummary(long long ptr) kernelbase.HeapSummary
@ stdcall -thunk HeapUnlock(long) kernelbase.HeapUnlock
@ stdcall -version=0x351-0x502 HeapUsage(long long long long ptr)
@ stdcall -thunk HeapValidate(long long ptr) kernelbase.HeapValidate
@ stdcall -thunk HeapWalk(long ptr) kernelbase.HeapWalk
@ stdcall -thunk -version=0x600+ IdnToAscii(long wstr long ptr long) kernelbase.IdnToAscii
@ stdcall -thunk -version=0x600+ IdnToNameprepUnicode(long wstr long ptr long) kernelbase.IdnToNameprepUnicode
@ stdcall -thunk -version=0x600+ IdnToUnicode(long wstr long ptr long) kernelbase.IdnToUnicode
@ stdcall InitAtomTable(long)
@ stdcall -version=0x600+ InitOnceBeginInitialize(ptr long ptr ptr)
@ stdcall -version=0x600+ InitOnceComplete(ptr long ptr)
@ stdcall -version=0x600+ InitOnceExecuteOnce(ptr ptr ptr ptr)
@ stdcall -version=0x600+ InitOnceInitialize(ptr) ntdll.RtlRunOnceInitialize
@ stdcall -version=0x600+ InitializeConditionVariable(ptr) ntdll.RtlInitializeConditionVariable
@ stdcall -thunk -version=0x601+ InitializeContext(ptr long ptr ptr) kernelbase.InitializeContext
@ stdcall -thunk -version=0xA00+ InitializeContext2(ptr long ptr ptr int64) kernelbase.InitializeContext2
@ stdcall InitializeCriticalSection(ptr)
@ stdcall -thunk InitializeCriticalSectionAndSpinCount(ptr long) kernelbase.InitializeCriticalSectionAndSpinCount
@ stdcall -thunk -version=0x600+ InitializeCriticalSectionEx(ptr long long) kernelbase.InitializeCriticalSectionEx
@ stdcall -version=0x600+ InitializeProcThreadAttributeList(ptr long long ptr)
@ stdcall InitializeSListHead(ptr) ntdll.RtlInitializeSListHead
@ stdcall -version=0x600+ InitializeSRWLock(ptr) ntdll.RtlInitializeSRWLock
@ stdcall -thunk InitializeSynchronizationBarrier(ptr long long) kernelbase.InitializeSynchronizationBarrier
@ stdcall -thunk -arch=i386 -ret64 InterlockedCompareExchange64(ptr double double) ntdll.RtlInterlockedCompareExchange64
@ stdcall -arch=i386,ppc InterlockedCompareExchange(ptr long long)
@ stdcall -arch=i386,ppc InterlockedDecrement(ptr)
@ stdcall -arch=i386,ppc InterlockedExchange(ptr long)
@ stdcall -arch=i386,ppc InterlockedExchangeAdd(ptr long)
@ stdcall InterlockedFlushSList(ptr) ntdll.RtlInterlockedFlushSList
@ stdcall -arch=i386,ppc InterlockedIncrement(ptr)
@ stdcall InterlockedPopEntrySList(ptr) ntdll.RtlInterlockedPopEntrySList
@ stdcall InterlockedPushEntrySList(ptr ptr) ntdll.RtlInterlockedPushEntrySList
@ fastcall -version=0x600+ InterlockedPushListSList(ptr ptr ptr long) ntdll.RtlInterlockedPushListSList
@ stdcall -version=0x602+ InterlockedPushListSListEx(ptr ptr ptr long) ntdll.RtlInterlockedPushListSListEx
@ stdcall -thunk InvalidateConsoleDIBits(long long) kernelbase.InvalidateConsoleDIBits
@ stdcall IsBadCodePtr(ptr)
@ stdcall IsBadHugeReadPtr(ptr long)
@ stdcall IsBadHugeWritePtr(ptr long)
@ stdcall IsBadReadPtr(ptr long)
@ stdcall IsBadStringPtrA(ptr long)
@ stdcall IsBadStringPtrW(ptr long)
@ stdcall IsBadWritePtr(ptr long)
@ stub -version=0x600+ IsCalendarLeapDay
@ stub -version=0x600+ IsCalendarLeapMonth
@ stdcall -version=0x600+ IsCalendarLeapYear(long long long)
@ stdcall -thunk IsDBCSLeadByte(long) kernelbase.IsDBCSLeadByte
@ stdcall -thunk IsDBCSLeadByteEx(long long) kernelbase.IsDBCSLeadByteEx
@ stdcall IsDebuggerPresent()
@ stdcall -thunk IsNLSDefinedString(long long ptr long long) kernelbase.IsNLSDefinedString
@ stdcall -thunk -version=0x600+ IsNormalizedString(long wstr long) kernelbase.IsNormalizedString
@ stdcall -version=0x603+ IsProcessCritical(ptr ptr)
@ stdcall IsProcessInJob(long long ptr)
@ stdcall IsProcessorFeaturePresent(long)
@ stdcall IsSystemResumeAutomatic()
@ stdcall -version=0x600+ IsThreadAFiber()
@ stdcall -version=0x600+ IsThreadpoolTimerSet(ptr) ntdll.TpIsTimerSet
@ stdcall IsTimeZoneRedirectionEnabled()
@ stub -version=0x600+ IsValidCalDateTime
@ stdcall -thunk IsValidCodePage(long) kernelbase.IsValidCodePage
@ stdcall -thunk IsValidLanguageGroup(long long) kernelbase.IsValidLanguageGroup
@ stdcall -thunk IsValidLocale(long long) kernelbase.IsValidLocale
@ stdcall -thunk -version=0x600+ IsValidNLSVersion(long wstr ptr) kernelbase.IsValidNLSVersion
@ stdcall IsWow64Process(ptr ptr)
@ stdcall -version=0xA00+ IsWow64Process2(ptr ptr ptr)
@ stdcall -version=0xA00+ IsWow64GuestMachineSupported(long ptr)
@ stdcall -version=0x601+ K32EmptyWorkingSet(long) EmptyWorkingSet
@ stdcall -version=0x601+ K32EnumDeviceDrivers(ptr long ptr) EnumDeviceDrivers
@ stdcall -version=0x601+ K32EnumPageFilesA(ptr ptr) EnumPageFilesA
@ stdcall -version=0x601+ K32EnumPageFilesW(ptr ptr) EnumPageFilesW
@ stdcall -version=0x601+ K32EnumProcessModules(long ptr long ptr) EnumProcessModules
@ stdcall -version=0x601+ K32EnumProcessModulesEx(long ptr long ptr long) EnumProcessModulesEx
@ stdcall -version=0x601+ K32EnumProcesses(ptr long ptr) EnumProcesses
@ stdcall -version=0x601+ K32GetDeviceDriverBaseNameA(ptr ptr long) GetDeviceDriverBaseNameA
@ stdcall -version=0x601+ K32GetDeviceDriverBaseNameW(ptr ptr long) GetDeviceDriverBaseNameW
@ stdcall -version=0x601+ K32GetDeviceDriverFileNameA(ptr ptr long) GetDeviceDriverFileNameA
@ stdcall -version=0x601+ K32GetDeviceDriverFileNameW(ptr ptr long) GetDeviceDriverFileNameW
@ stdcall -version=0x601+ K32GetMappedFileNameA(long ptr ptr long) GetMappedFileNameA
@ stdcall -version=0x601+ K32GetMappedFileNameW(long ptr ptr long) GetMappedFileNameW
@ stdcall -version=0x601+ K32GetModuleBaseNameA(long long ptr long) GetModuleBaseNameA
@ stdcall -version=0x601+ K32GetModuleBaseNameW(long long ptr long) GetModuleBaseNameW
@ stdcall -version=0x601+ K32GetModuleFileNameExA(long long ptr long) GetModuleFileNameExA
@ stdcall -version=0x601+ K32GetModuleFileNameExW(long long ptr long) GetModuleFileNameExW
@ stdcall -version=0x601+ K32GetModuleInformation(long long ptr long) GetModuleInformation
@ stdcall -version=0x601+ K32GetPerformanceInfo(ptr long) GetPerformanceInfo
@ stdcall -version=0x601+ K32GetProcessImageFileNameA(long ptr long) GetProcessImageFileNameA
@ stdcall -version=0x601+ K32GetProcessImageFileNameW(long ptr long) GetProcessImageFileNameW
@ stdcall -version=0x601+ K32GetProcessMemoryInfo(long ptr long) GetProcessMemoryInfo
@ stdcall -version=0x601+ K32GetWsChanges(long ptr long) GetWsChanges
@ stdcall -version=0x601+ K32GetWsChangesEx(long ptr ptr) GetWsChangesEx
@ stdcall -version=0x601+ K32InitializeProcessForWsWatch(long) InitializeProcessForWsWatch
@ stdcall -version=0x601+ K32QueryWorkingSet(long ptr long) QueryWorkingSet
@ stdcall -version=0x601+ K32QueryWorkingSetEx(long ptr long) QueryWorkingSetEx
@ stdcall -thunk -version=0x600+ LCIDToLocaleName(long wstr long long) kernelbase.LCIDToLocaleName
@ stdcall -thunk LCMapStringA(long long str long ptr long) kernelbase.LCMapStringA
@ stdcall -thunk -version=0x600+ LCMapStringEx(long long wstr long ptr long ptr ptr long) kernelbase.LCMapStringEx
@ stdcall -thunk LCMapStringW(long long wstr long ptr long) kernelbase.LCMapStringW
@ stdcall LZClose(long)
@ stdcall LZCloseFile(long)
@ stdcall LZCopy(long long)
@ stdcall LZCreateFileW(ptr long long long ptr)
@ stdcall LZDone()
@ stdcall LZInit(long)
@ stdcall LZOpenFileA(str ptr long)
@ stdcall LZOpenFileW(wstr ptr long)
@ stdcall LZRead(long str long)
@ stdcall LZSeek(long long long)
@ stdcall LZStart()
@ stdcall LeaveCriticalSection(ptr) ntdll.RtlLeaveCriticalSection
@ stdcall -version=0x600+ LeaveCriticalSectionWhenCallbackReturns(ptr ptr) ntdll.TpCallbackLeaveCriticalSectionOnCompletion
@ stdcall -thunk -version=0x601+ LoadAppInitDlls() kernelbase.LoadAppInitDlls
@ stdcall -thunk LoadLibraryA(str) kernelbase.LoadLibraryA
@ stdcall -thunk LoadLibraryExA(str long long) kernelbase.LoadLibraryExA
@ stdcall -thunk LoadLibraryExW(wstr long long) kernelbase.LoadLibraryExW
@ stdcall -thunk LoadLibraryW(wstr) kernelbase.LoadLibraryW
@ stdcall LoadModule(str ptr)
@ stdcall -thunk -version=0x602+ LoadPackagedLibrary(wstr long) kernelbase.LoadPackagedLibrary
@ stdcall LoadResource(long long)
@ stdcall -version=0x600+ LoadStringBaseExW(ptr long ptr long long)
@ stdcall -version=0x600+ LoadStringBaseW(ptr long ptr long)
@ stdcall -thunk LocalAlloc(long long) kernelbase.LocalAlloc
@ stdcall LocalCompact(long)
@ stdcall LocalFileTimeToFileTime(ptr ptr)
@ stdcall LocalFlags(long)
@ stdcall -thunk LocalFree(long) kernelbase.LocalFree
@ stdcall LocalHandle(ptr)
@ stdcall -thunk LocalLock(long) kernelbase.LocalLock
@ stdcall -thunk LocalReAlloc(long long long) kernelbase.LocalReAlloc
@ stdcall LocalShrink(long long)
@ stdcall LocalSize(long)
@ stdcall -thunk LocalUnlock(long) kernelbase.LocalUnlock
@ stdcall -thunk -version=0x600+ LocaleNameToLCID(wstr long) kernelbase.LocaleNameToLCID
@ stdcall -thunk -version=0x601+ -arch=i386,x86_64,arm64,arm64ec LocateXStateFeature(ptr long ptr) kernelbase.LocateXStateFeature
@ stdcall LockFile(long long long long long)
@ stdcall LockFileEx(long long long long long ptr)
@ stdcall LockResource(long)
@ stdcall -version=0xA00+ LogUnexpectedCodepath(ptr) ntdll.RtlLogUnexpectedCodepath
@ stdcall -thunk MapUserPhysicalPages(ptr long ptr) kernelbase.MapUserPhysicalPages
@ stdcall MapUserPhysicalPagesScatter(ptr long ptr)
@ stdcall -thunk MapViewOfFile(long long long long long) kernelbase.MapViewOfFile
@ stdcall -thunk MapViewOfFileEx(long long long long long ptr) kernelbase.MapViewOfFileEx
@ stdcall -version=0x600+ MapViewOfFileExNuma(long long long long long ptr long)
@ stdcall Module32First(long ptr)
@ stdcall Module32FirstW(long ptr)
@ stdcall Module32Next(long ptr)
@ stdcall Module32NextW(long ptr)
@ stdcall MoveFileA(str str)
@ stdcall MoveFileExA(str str long)
@ stdcall MoveFileExW(wstr wstr long)
@ stdcall -version=0x600+ MoveFileTransactedA(str str ptr ptr long ptr)
@ stdcall -version=0x600+ MoveFileTransactedW(wstr wstr ptr ptr long ptr)
@ stdcall MoveFileW(wstr wstr)
@ stdcall MoveFileWithProgressA(str str ptr ptr long)
@ stdcall MoveFileWithProgressW(wstr wstr ptr ptr long)
@ stdcall MulDiv(long long long)
@ stdcall -thunk MultiByteToWideChar(long long str long ptr long) kernelbase.MultiByteToWideChar
@ stdcall NeedCurrentDirectoryForExePathA(str)
@ stdcall NeedCurrentDirectoryForExePathW(wstr)
@ stub -version=0x600+ NlsCheckPolicy
@ stub -version=0x600+ NlsEventDataDescCreate
@ stdcall NlsGetCacheUpdateCount()
@ stub -version=0x600+ NlsUpdateLocale
@ stub -version=0x600+ NlsUpdateSystemLocale
@ stub -version=0x600+ NlsWriteEtwEvent
@ stdcall -thunk -version=0x600+ NormalizeString(long wstr long ptr long) kernelbase.NormalizeString
@ stdcall -stub -version=0x600+ NotifyUILanguageChange(long wstr wstr long ptr)
@ stdcall -thunk OpenConsoleW(wstr long long long) kernelbase.OpenConsoleW
@ stdcall -thunk OpenEventA(long long str) kernelbase.OpenEventA
@ stdcall -thunk OpenEventW(long long wstr) kernelbase.OpenEventW
@ stdcall OpenFile(str ptr long)
@ stdcall -version=0x600+ OpenFileById(ptr ptr long long ptr long)
@ stdcall OpenFileMappingA(long long str)
@ stdcall -thunk OpenFileMappingW(long long wstr) kernelbase.OpenFileMappingW
@ stdcall OpenJobObjectA(long long str)
@ stdcall OpenJobObjectW(long long wstr)
@ stdcall OpenMutexA(long long str)
@ stdcall -thunk OpenMutexW(long long wstr) kernelbase.OpenMutexW
@ stdcall -version=0x600+ OpenPrivateNamespaceA(ptr str)
@ stdcall -version=0x600+ OpenPrivateNamespaceW(ptr wstr)
@ stdcall OpenProcess(long long long)
@ stdcall -version=0x602+ OpenProcessToken(long long ptr) kernelbase.OpenProcessToken
@ stdcall OpenProfileUserMapping()
@ stdcall OpenSemaphoreA(long long str)
@ stdcall -thunk OpenSemaphoreW(long long wstr) kernelbase.OpenSemaphoreW
@ stdcall -version=0x602+ OpenStateExplicit(ptr ptr)
@ stdcall -thunk OpenThread(long long long) kernelbase.OpenThread
@ stdcall -version=0x602+ OpenThreadToken(long long long ptr) kernelbase.OpenThreadToken
@ stdcall OpenWaitableTimerA(long long str)
@ stdcall -thunk OpenWaitableTimerW(long long wstr) kernelbase.OpenWaitableTimerW
@ stdcall OutputDebugStringA(str)
@ stdcall OutputDebugStringW(wstr)
@ stdcall -version=0x602+ PackageFamilyNameFromFullName(wstr ptr ptr) kernelbase.PackageFamilyNameFromFullName
@ stdcall -version=0x602+ PackageFamilyNameFromId(ptr ptr ptr) kernelbase.PackageFamilyNameFromId
@ stdcall -version=0x602+ PackageIdFromFullName(wstr long ptr ptr) kernelbase.PackageIdFromFullName
@ stdcall -version=0x602+ ParseApplicationUserModelId(wstr ptr ptr ptr ptr) kernelbase.ParseApplicationUserModelId
@ stdcall -thunk PeekConsoleInputA(ptr ptr long ptr) kernelbase.PeekConsoleInputA
@ stdcall -thunk PeekConsoleInputW(ptr ptr long ptr) kernelbase.PeekConsoleInputW
@ stdcall -thunk PeekNamedPipe(long ptr long ptr ptr ptr) kernelbase.PeekNamedPipe
@ stdcall PostQueuedCompletionStatus(long long ptr ptr)
@ stdcall -version=0x602+ PrefetchVirtualMemory(ptr ptr ptr long)
@ stdcall PrepareTape(ptr long long)
@ stdcall -version=0x601+ PowerClearRequest(long long)
@ stdcall -version=0x601+ PowerCreateRequest(ptr)
@ stdcall -version=0x601+ PowerSetRequest(long long)
@ stdcall PrivCopyFileExW(wstr wstr ptr ptr long long)
@ stdcall PrivMoveFileIdentityW(long long long)
@ stdcall Process32First(ptr ptr)
@ stdcall Process32FirstW(ptr ptr)
@ stdcall Process32Next(ptr ptr)
@ stdcall Process32NextW(ptr ptr)
@ stdcall ProcessIdToSessionId(long ptr)
@ stdcall -thunk -version=0x603+ PssCaptureSnapshot(ptr long long ptr) kernelbase.PssCaptureSnapshot
@ stdcall -thunk -version=0x603+ PssDuplicateSnapshot(ptr ptr ptr ptr long) kernelbase.PssDuplicateSnapshot
@ stdcall -thunk -version=0x603+ PssFreeSnapshot(ptr ptr) kernelbase.PssFreeSnapshot
@ stdcall -thunk -version=0x603+ PssQuerySnapshot(ptr long ptr long) kernelbase.PssQuerySnapshot
@ stdcall -thunk -version=0x603+ PssWalkMarkerCreate(ptr ptr) kernelbase.PssWalkMarkerCreate
@ stdcall -thunk -version=0x603+ PssWalkMarkerFree(ptr) kernelbase.PssWalkMarkerFree
@ stdcall -thunk -version=0x603+ PssWalkMarkerGetPosition(ptr ptr) kernelbase.PssWalkMarkerGetPosition
@ stdcall -thunk -version=0x603+ PssWalkMarkerSeekToBeginning(ptr) kernelbase.PssWalkMarkerSeekToBeginning
@ stdcall -thunk -version=0x603+ PssWalkMarkerSetPosition(ptr long) kernelbase.PssWalkMarkerSetPosition
@ stdcall -thunk -version=0x603+ PssWalkSnapshot(ptr long ptr ptr long) kernelbase.PssWalkSnapshot
@ stdcall -thunk PulseEvent(long) kernelbase.PulseEvent
@ stdcall PurgeComm(long long)
@ stdcall -thunk -version=0x600+ QueryActCtxSettingsW(long ptr wstr wstr ptr long ptr) kernelbase.QueryActCtxSettingsW
@ stdcall -thunk QueryActCtxW(long ptr ptr long ptr long ptr) kernelbase.QueryActCtxW
@ stdcall QueryDepthSList(ptr) ntdll.RtlQueryDepthSList
@ stdcall QueryDosDeviceA(str ptr long)
@ stdcall QueryDosDeviceW(wstr ptr long)
@ stdcall -version=0x600+ QueryFullProcessImageNameA(ptr long ptr ptr)
@ stdcall -version=0x600+ QueryFullProcessImageNameW(ptr long ptr ptr)
@ stdcall -version=0x600+ QueryIdleProcessorCycleTime(ptr ptr)
@ stdcall -version=0x601+ QueryIdleProcessorCycleTimeEx(long ptr ptr)
@ stdcall -version=0x601+ GetProcessorSystemCycleTime(long ptr ptr)
@ stdcall QueryInformationJobObject(long long ptr long ptr)
@ stdcall QueryMemoryResourceNotification(ptr ptr)
@ stdcall QueryPerformanceCounter(ptr)
@ stdcall QueryPerformanceFrequency(ptr)
@ stdcall -version=0x600+ QueryProcessAffinityUpdateMode(ptr ptr)
@ stdcall -version=0x600+ QueryProcessCycleTime(ptr ptr)
@ stdcall -version=0x600+ QueryThreadCycleTime(ptr ptr)
@ stdcall -thunk -version=0x600+ QueryThreadpoolStackInformation(ptr ptr) kernelbase.QueryThreadpoolStackInformation
@ stdcall -arch=win64 QueryUmsThreadInformation(ptr long ptr long ptr)
@ stdcall -version=0x600+ QueryUnbiasedInterruptTime(ptr)
@ stdcall -version=0x602+ QueryUnbiasedInterruptTimePrecise(ptr)
@ stdcall QueueUserAPC(ptr long long)
@ stdcall -thunk QueueUserWorkItem(ptr ptr long) kernelbase.QueueUserWorkItem
@ stdcall -thunk RaiseException(long long long ptr) kernelbase.RaiseException
@ stdcall -version=0x602+ RaiseFailFastException(ptr ptr long) kernelbase.RaiseFailFastException
@ stdcall ReOpenFile(ptr long long long)
@ stdcall -thunk ReadConsoleA(long ptr long ptr ptr) kernelbase.ReadConsoleA
@ stdcall -thunk ReadConsoleInputA(long ptr long ptr) kernelbase.ReadConsoleInputA
@ stdcall ReadConsoleInputExA(long ptr long ptr long) kernelbase.ReadConsoleInputExA
@ stdcall ReadConsoleInputExW(long ptr long ptr long) kernelbase.ReadConsoleInputExW
@ stdcall -thunk ReadConsoleInputW(long ptr long ptr) kernelbase.ReadConsoleInputW
@ stdcall -thunk ReadConsoleOutputA(long ptr long long ptr) kernelbase.ReadConsoleOutputA
@ stdcall -thunk ReadConsoleOutputAttribute(long ptr long long ptr) kernelbase.ReadConsoleOutputAttribute
@ stdcall -thunk ReadConsoleOutputCharacterA(long ptr long long ptr) kernelbase.ReadConsoleOutputCharacterA
@ stdcall -thunk ReadConsoleOutputCharacterW(long ptr long long ptr) kernelbase.ReadConsoleOutputCharacterW
@ stdcall -thunk ReadConsoleOutputW(long ptr long long ptr) kernelbase.ReadConsoleOutputW
@ stdcall -thunk ReadConsoleW(long ptr long ptr ptr) kernelbase.ReadConsoleW
@ stdcall ReadDirectoryChangesW(long ptr long long long ptr ptr ptr)
@ stdcall ReadFile(long ptr long ptr ptr)
@ stdcall ReadFileEx(long ptr long ptr ptr)
@ stdcall ReadFileScatter(long ptr long ptr ptr)
@ stdcall ReadProcessMemory(long ptr ptr long ptr)
@ stdcall -thunk RegCloseKey(long) kernelbase.RegCloseKey
@ stdcall -thunk RegCopyTreeW(long wstr long) kernelbase.RegCopyTreeW
@ stdcall -thunk RegCreateKeyExA(long str long ptr long long ptr ptr ptr) kernelbase.RegCreateKeyExA
@ stdcall -thunk RegCreateKeyExW(long wstr long ptr long long ptr ptr ptr) kernelbase.RegCreateKeyExW
@ stdcall -thunk RegDeleteKeyExA(long str long long) kernelbase.RegDeleteKeyExA
@ stdcall -thunk RegDeleteKeyExW(long wstr long long) kernelbase.RegDeleteKeyExW
@ stdcall -thunk RegDeleteTreeA(long str) kernelbase.RegDeleteTreeA
@ stdcall -thunk RegDeleteTreeW(long wstr) kernelbase.RegDeleteTreeW
@ stdcall -thunk RegDeleteValueA(long str) kernelbase.RegDeleteValueA
@ stdcall -thunk RegDeleteValueW(long wstr) kernelbase.RegDeleteValueW
@ stdcall RegDisablePredefinedCacheEx() advapi32.RegDisablePredefinedCacheEx
@ stdcall -thunk RegEnumKeyExA(long long ptr ptr ptr ptr ptr ptr) kernelbase.RegEnumKeyExA
@ stdcall -thunk RegEnumKeyExW(long long ptr ptr ptr ptr ptr ptr) kernelbase.RegEnumKeyExW
@ stdcall -thunk RegEnumValueA(long long ptr ptr ptr ptr ptr ptr) kernelbase.RegEnumValueA
@ stdcall -thunk RegEnumValueW(long long ptr ptr ptr ptr ptr ptr) kernelbase.RegEnumValueW
@ stdcall -thunk RegFlushKey(long) kernelbase.RegFlushKey
@ stdcall -thunk RegGetKeySecurity(long long ptr ptr) kernelbase.RegGetKeySecurity
@ stdcall -thunk RegGetValueA(long str str long ptr ptr ptr) kernelbase.RegGetValueA
@ stdcall -thunk RegGetValueW(long wstr wstr long ptr ptr ptr) kernelbase.RegGetValueW
@ stdcall -thunk RegLoadKeyA(long str str) kernelbase.RegLoadKeyA
@ stdcall -thunk RegLoadKeyW(long wstr wstr) kernelbase.RegLoadKeyW
@ stdcall -thunk RegLoadMUIStringA(long str str long ptr long str) kernelbase.RegLoadMUIStringA
@ stdcall -thunk RegLoadMUIStringW(long wstr wstr long ptr long wstr) kernelbase.RegLoadMUIStringW
@ stdcall -thunk RegNotifyChangeKeyValue(long long long long long) kernelbase.RegNotifyChangeKeyValue
@ stdcall RegOpenCurrentUser(long ptr) advapi32.RegOpenCurrentUser
@ stdcall -thunk RegOpenKeyExA(long str long long ptr) kernelbase.RegOpenKeyExA
@ stdcall -thunk RegOpenKeyExW(long wstr long long ptr) kernelbase.RegOpenKeyExW
@ stdcall -thunk RegOpenUserClassesRoot(ptr long long ptr) kernelbase.RegOpenUserClassesRoot
@ stdcall -thunk RegQueryInfoKeyA(long ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr) kernelbase.RegQueryInfoKeyA
@ stdcall -thunk RegQueryInfoKeyW(long ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr) kernelbase.RegQueryInfoKeyW
@ stdcall -thunk RegQueryValueExA(long str ptr ptr ptr ptr) kernelbase.RegQueryValueExA
@ stdcall -thunk RegQueryValueExW(long wstr ptr ptr ptr ptr) kernelbase.RegQueryValueExW
@ stdcall -thunk RegRestoreKeyA(long str long) kernelbase.RegRestoreKeyA
@ stdcall -thunk RegRestoreKeyW(long wstr long) kernelbase.RegRestoreKeyW
@ stdcall -thunk RegSaveKeyExA(long str ptr long) kernelbase.RegSaveKeyExA
@ stdcall -thunk RegSaveKeyExW(long wstr ptr long) kernelbase.RegSaveKeyExW
@ stdcall -thunk RegSetKeySecurity(long long ptr) kernelbase.RegSetKeySecurity
@ stdcall -thunk RegSetValueExA(long str long long ptr long) kernelbase.RegSetValueExA
@ stdcall -thunk RegSetValueExW(long wstr long long ptr long) kernelbase.RegSetValueExW
@ stdcall -thunk RegUnLoadKeyA(long str) kernelbase.RegUnLoadKeyA
@ stdcall -thunk RegUnLoadKeyW(long wstr) kernelbase.RegUnLoadKeyW
@ stdcall -version=0x600+ RegisterApplicationRecoveryCallback(ptr ptr long long)
@ stdcall -version=0x600+ RegisterApplicationRestart(wstr long)
@ stdcall -thunk RegisterConsoleIME(ptr ptr) kernelbase.RegisterConsoleIME
@ stdcall -thunk RegisterConsoleOS2(long) kernelbase.RegisterConsoleOS2
@ stdcall RegisterConsoleVDM(long long long long long long long long long long long)
@ stdcall RegisterWaitForInputIdle(ptr)
@ stdcall RegisterWaitForSingleObject(ptr long ptr ptr long long)
@ stdcall -thunk RegisterWaitForSingleObjectEx(long ptr ptr long long) kernelbase.RegisterWaitForSingleObjectEx
@ stdcall RegisterWowBaseHandlers(long)
@ stdcall RegisterWowExec(long)
@ stdcall -thunk ReleaseActCtx(ptr) kernelbase.ReleaseActCtx
@ stdcall -thunk ReleaseMutex(long) kernelbase.ReleaseMutex
@ stdcall -version=0x600+ ReleaseMutexWhenCallbackReturns(ptr ptr) ntdll.TpCallbackReleaseMutexOnCompletion
@ stdcall -version=0x600+ ReleaseSRWLockExclusive(ptr) ntdll.RtlReleaseSRWLockExclusive
@ stdcall -version=0x600+ ReleaseSRWLockShared(ptr) ntdll.RtlReleaseSRWLockShared
@ stdcall -thunk ReleaseSemaphore(long long ptr) kernelbase.ReleaseSemaphore
@ stdcall -version=0x600+ ReleaseSemaphoreWhenCallbackReturns(ptr ptr long) ntdll.TpCallbackReleaseSemaphoreOnCompletion
@ stdcall RemoveDirectoryA(str)
@ stdcall -version=0x600+ RemoveDirectoryTransactedA(str ptr)
@ stdcall -version=0x600+ RemoveDirectoryTransactedW(wstr ptr)
@ stdcall RemoveDirectoryW(wstr)
@ stdcall -version=0x601+ RemoveDllDirectory(ptr)
@ stdcall RemoveLocalAlternateComputerNameA(str long)
@ stdcall RemoveLocalAlternateComputerNameW(wstr long)
@ stdcall RemoveSecureMemoryCacheCallback(ptr)
@ stdcall RemoveVectoredContinueHandler(ptr) ntdll.RtlRemoveVectoredContinueHandler
@ stdcall RemoveVectoredExceptionHandler(ptr) ntdll.RtlRemoveVectoredExceptionHandler
@ stdcall ReplaceFile(wstr wstr wstr long ptr ptr) ReplaceFileW
@ stdcall ReplaceFileA(str str str long ptr ptr)
@ stdcall ReplaceFileW(wstr wstr wstr long ptr ptr)
@ stdcall -version=0x600+ ReplacePartitionUnit(wstr wstr long)
@ stdcall RequestDeviceWakeup(long)
@ stdcall RequestWakeupLatency(long)
@ stdcall -version=0x602+ ResolveDelayLoadedAPI(ptr ptr ptr ptr ptr long) ntdll.LdrResolveDelayLoadedAPI
@ stdcall -version=0x602+ ResolveDelayLoadsFromDll(ptr str long) ntdll.LdrResolveDelayLoadsFromDll
@ stdcall -thunk ResetEvent(long) kernelbase.ResetEvent
@ stdcall -thunk ResetWriteWatch(ptr long) kernelbase.ResetWriteWatch
@ stdcall -thunk -version=0xA00+ ResizePseudoConsole(ptr long) kernelbase.ResizePseudoConsole
@ stdcall -thunk -version=0x601+ ResolveLocaleName(wstr ptr long) kernelbase.ResolveLocaleName
@ stdcall RestoreLastError(long) ntdll.RtlRestoreLastWin32Error
@ stdcall -thunk ResumeThread(long) kernelbase.ResumeThread
@ stdcall -thunk -arch=win64 RtlAddFunctionTable(ptr long long) ntdll.RtlAddFunctionTable
@ stdcall -thunk -register RtlCaptureContext(ptr) ntdll.RtlCaptureContext
@ stdcall RtlCaptureStackBackTrace(long long ptr ptr) ntdll.RtlCaptureStackBackTrace
@ stdcall -thunk -arch=win64 RtlCompareMemory(ptr ptr ptr) ntdll.RtlCompareMemory
@ stdcall -thunk -arch=win64,ppc RtlCopyMemory(ptr ptr ptr) ntdll.memcpy
@ stdcall -thunk -arch=win64 RtlDeleteFunctionTable(ptr) ntdll.RtlDeleteFunctionTable
@ stdcall -thunk RtlFillMemory(ptr long long) ntdll.RtlFillMemory
@ stdcall -arch=arm64 RtlIsEcCode(ptr) ntdll.RtlIsEcCode
@ stdcall -thunk -arch=win64 RtlInstallFunctionTableCallback(double double long ptr ptr ptr) ntdll.RtlInstallFunctionTableCallback
@ stdcall -thunk -arch=win64,ppc RtlLookupFunctionEntry(ptr ptr ptr) ntdll.RtlLookupFunctionEntry
@ stdcall -thunk RtlMoveMemory(ptr ptr long) ntdll.RtlMoveMemory
@ stdcall -thunk -arch=win64 RtlPcToFileHeader(ptr ptr) ntdll.RtlPcToFileHeader
@ stdcall -thunk -arch=x86_64,arm64ec,riscv64 RtlRaiseException(ptr) ntdll.RtlRaiseException
@ stdcall -thunk -arch=win64 RtlRestoreContext(ptr ptr) ntdll.RtlRestoreContext
@ stdcall -thunk RtlUnwind(ptr ptr ptr ptr) ntdll.RtlUnwind
@ stdcall -thunk -arch=win64 RtlUnwindEx(ptr ptr ptr ptr ptr ptr) ntdll.RtlUnwindEx
@ stdcall -thunk -arch=win64,ppc RtlVirtualUnwind(long int64 int64 ptr ptr ptr ptr ptr) ntdll.RtlVirtualUnwind
@ stdcall RtlZeroMemory(ptr long) ntdll.RtlZeroMemory
@ stdcall -thunk ScrollConsoleScreenBufferA(long ptr ptr ptr ptr) kernelbase.ScrollConsoleScreenBufferA
@ stdcall -thunk ScrollConsoleScreenBufferW(long ptr ptr ptr ptr) kernelbase.ScrollConsoleScreenBufferW
@ stdcall SearchPathA(str str str long ptr ptr)
@ stdcall SearchPathW(wstr wstr wstr long ptr ptr)
@ stdcall SetSearchPathMode(long)
@ stdcall SetCalendarInfoA(long long long str)
@ stdcall -thunk SetCalendarInfoW(long long long wstr) kernelbase.SetCalendarInfoW
@ stdcall SetClientTimeZoneInformation(ptr)
@ stdcall SetComPlusPackageInstallStatus(long)
@ stdcall SetCommBreak(long)
@ stdcall SetCommConfig(long ptr long)
@ stdcall SetCommMask(long ptr)
@ stdcall SetCommState(long ptr)
@ stdcall SetCommTimeouts(long ptr)
@ stdcall SetComputerNameA(str)
@ stdcall SetComputerNameExA(long str)
@ stdcall SetComputerNameExW(long wstr)
@ stdcall SetComputerNameW(wstr)
@ stdcall -thunk SetConsoleActiveScreenBuffer(long) kernelbase.SetConsoleActiveScreenBuffer
@ stdcall -thunk SetConsoleCP(long) kernelbase.SetConsoleCP
@ stdcall -version=0x351-0x502 SetConsoleCommandHistoryMode(long) kernelbase.SetConsoleCommandHistoryMode
@ stdcall -thunk SetConsoleCtrlHandler(ptr long) kernelbase.SetConsoleCtrlHandler
@ stdcall -thunk SetConsoleCursor(long long) kernelbase.SetConsoleCursor
@ stdcall -thunk SetConsoleCursorInfo(long ptr) kernelbase.SetConsoleCursorInfo
@ stdcall -thunk SetConsoleCursorMode(long long long) kernelbase.SetConsoleCursorMode
@ stdcall -thunk SetConsoleCursorPosition(long long) kernelbase.SetConsoleCursorPosition
@ stdcall -thunk SetConsoleDisplayMode(long long ptr) kernelbase.SetConsoleDisplayMode
@ stdcall -thunk SetConsoleFont(long long) kernelbase.SetConsoleFont
@ stdcall -thunk SetConsoleHardwareState(long long long) kernelbase.SetConsoleHardwareState
@ stdcall -thunk -version=0x600+ SetConsoleHistoryInfo(ptr) kernelbase.SetConsoleHistoryInfo
@ stdcall -thunk SetConsoleIcon(ptr) kernelbase.SetConsoleIcon
@ stdcall SetConsoleInputExeNameA(ptr) kernelbase.SetConsoleInputExeNameA
@ stdcall SetConsoleInputExeNameW(ptr) kernelbase.SetConsoleInputExeNameW
@ stdcall -thunk SetConsoleKeyShortcuts(long long long long) kernelbase.SetConsoleKeyShortcuts
@ stdcall -thunk SetConsoleLocalEUDC(long long long long) kernelbase.SetConsoleLocalEUDC
@ stdcall -thunk SetConsoleMaximumWindowSize(long long) kernelbase.SetConsoleMaximumWindowSize
@ stdcall -thunk SetConsoleMenuClose(long) kernelbase.SetConsoleMenuClose
@ stdcall -thunk SetConsoleMode(long long) kernelbase.SetConsoleMode
@ stdcall -thunk SetConsoleNlsMode(long long) kernelbase.SetConsoleNlsMode
@ stdcall -thunk SetConsoleNumberOfCommandsA(long long) kernelbase.SetConsoleNumberOfCommandsA
@ stdcall -thunk SetConsoleNumberOfCommandsW(long long) kernelbase.SetConsoleNumberOfCommandsW
@ stdcall -thunk SetConsoleOS2OemFormat(long) kernelbase.SetConsoleOS2OemFormat
@ stdcall -thunk SetConsoleOutputCP(long) kernelbase.SetConsoleOutputCP
@ stdcall -thunk SetConsolePalette(long long long) kernelbase.SetConsolePalette
@ stdcall -thunk -version=0x600+ SetConsoleScreenBufferInfoEx(ptr ptr) kernelbase.SetConsoleScreenBufferInfoEx
@ stdcall -thunk SetConsoleScreenBufferSize(long long) kernelbase.SetConsoleScreenBufferSize
@ stdcall -thunk SetConsoleTextAttribute(long long) kernelbase.SetConsoleTextAttribute
@ stdcall -thunk SetConsoleTitleA(str) kernelbase.SetConsoleTitleA
@ stdcall -thunk SetConsoleTitleW(wstr) kernelbase.SetConsoleTitleW
@ stdcall -thunk SetConsoleWindowInfo(long long ptr) kernelbase.SetConsoleWindowInfo
@ stdcall SetCriticalSectionSpinCount(ptr long) ntdll.RtlSetCriticalSectionSpinCount
@ stdcall -thunk -version=0x600+ SetCurrentConsoleFontEx(ptr long ptr) kernelbase.SetCurrentConsoleFontEx
@ stdcall SetCurrentDirectoryA(str)
@ stdcall SetCurrentDirectoryW(wstr)
@ stdcall SetDefaultCommConfigA(str ptr long)
@ stdcall SetDefaultCommConfigW(wstr ptr long)
@ stdcall -version=0x602+ SetDefaultDllDirectories(long)
@ stdcall SetDllDirectoryA(str)
@ stdcall SetDllDirectoryW(wstr)
@ stdcall -version=0x600+ SetDynamicTimeZoneInformation(ptr)
@ stdcall SetEndOfFile(long)
@ stdcall SetEnvironmentStringsA(ptr)
@ stdcall SetEnvironmentStringsW(ptr)
@ stdcall SetEnvironmentVariableA(str str)
@ stdcall SetEnvironmentVariableW(wstr wstr)
@ stdcall SetErrorMode(long)
@ stdcall -thunk SetEvent(long) kernelbase.SetEvent
@ stdcall -version=0x600+ SetEventWhenCallbackReturns(ptr ptr) ntdll.TpCallbackSetEventOnCompletion
@ stdcall -thunk SetFileApisToANSI() kernelbase.SetFileApisToANSI
@ stdcall -thunk SetFileApisToOEM() kernelbase.SetFileApisToOEM
@ stdcall SetFileAttributesA(str long)
@ stdcall -version=0x600+ SetFileAttributesTransactedA(str long ptr)
@ stdcall -version=0x600+ SetFileAttributesTransactedW(wstr long ptr)
@ stdcall SetFileAttributesW(wstr long)
@ stdcall -version=0x600+ SetFileBandwidthReservation(ptr long long long ptr ptr)
@ stdcall SetFileCompletionNotificationModes(ptr long)
@ stdcall -version=0x600+ SetFileInformationByHandle(ptr long ptr long)
@ stdcall -version=0x600+ SetFileIoOverlappedRange(ptr ptr long)
@ stdcall SetFilePointer(long long ptr long)
@ stdcall SetFilePointerEx(long double ptr long)
@ stdcall SetFileShortNameA(long str)
@ stdcall SetFileShortNameW(long wstr)
@ stdcall SetFileTime(long ptr ptr ptr)
@ stdcall SetFileValidData(long double)
@ stdcall SetFirmwareEnvironmentVariableA(str str ptr long)
@ stdcall -version=0x602+ SetFirmwareEnvironmentVariableExA(str str ptr long long)
@ stdcall -version=0x602+ SetFirmwareEnvironmentVariableExW(str str ptr long long)
@ stdcall SetFirmwareEnvironmentVariableW(wstr wstr ptr long)
@ stdcall -i386 SetHandleContext(long long)
@ stdcall SetHandleCount(long)
@ stdcall SetHandleInformation(long long long)
@ stdcall SetInformationJobObject(long long ptr long)
@ stdcall SetLastConsoleEventActive() kernelbase.SetLastConsoleEventActive
@ stdcall -thunk SetLastError(long) ntdll.RtlSetLastWin32Error
@ stdcall SetLocalPrimaryComputerNameA(str long)
@ stdcall SetLocalPrimaryComputerNameW(wstr long)
@ stdcall SetLocalTime(ptr)
@ stdcall SetLocaleInfoA(long long str)
@ stdcall -thunk SetLocaleInfoW(long long wstr) kernelbase.SetLocaleInfoW
@ stdcall SetMailslotInfo(long long)
@ stdcall SetMessageWaitingIndicator(ptr long)
@ stdcall -version=0x600+ SetNamedPipeAttribute(ptr long str ptr long)
@ stdcall -thunk SetNamedPipeHandleState(long ptr ptr ptr) kernelbase.SetNamedPipeHandleState
@ stdcall SetPriorityClass(long long)
@ stdcall SetProcessAffinityMask(long long)
@ stdcall -version=0x600+ SetProcessAffinityUpdateMode(ptr long)
@ stdcall -version=0x600+ SetProcessDEPPolicy(long)
@ stdcall -version=0xA00+ SetProcessDefaultCpuSets(ptr ptr long) kernelbase.SetProcessDefaultCpuSets
@ stdcall -version=0x602+ SetProcessInformation(long long ptr long)
@ stdcall -version=0x602+ SetProcessMitigationPolicy(long ptr long)
@ stdcall -version=0xA00+ SetProcessValidCallTargets(ptr ptr ptr long ptr)
@ stdcall -thunk -version=0x601+ SetProcessPreferredUILanguages(long ptr ptr) kernelbase.SetProcessPreferredUILanguages
@ stdcall SetProcessPriorityBoost(long long)
@ stdcall SetProcessShutdownParameters(long long)
@ stdcall SetProcessWorkingSetSize(long long long)
@ stdcall SetProcessWorkingSetSizeEx(long long long long)
@ stdcall -thunk SetStdHandle(long long) kernelbase.SetStdHandle
@ stdcall -thunk -version=0x600+ SetStdHandleEx(long long ptr) kernelbase.SetStdHandleEx
@ stdcall SetSystemFileCacheSize(long long long)
@ stdcall SetSystemPowerState(long long)
@ stdcall SetSystemTime(ptr)
@ stdcall SetSystemTimeAdjustment(long long)
@ stdcall SetTapeParameters(ptr long ptr)
@ stdcall SetTapePosition(ptr long long long long long)
@ stdcall SetTermsrvAppInstallMode(long)
@ stdcall SetThreadAffinityMask(long long)
@ stdcall -version=0x601+ SetThreadGroupAffinity(long ptr ptr)
@ stdcall -thunk SetThreadContext(long ptr) kernelbase.SetThreadContext
@ stdcall -thunk -version=0x600+ SetThreadErrorMode(long ptr) kernelbase.SetThreadErrorMode
@ stdcall SetThreadExecutionState(long)
@ stdcall -thunk SetThreadIdealProcessor(long long) kernelbase.SetThreadIdealProcessor
@ stdcall -thunk GetThreadIdealProcessorEx(ptr ptr) kernelbase.GetThreadIdealProcessorEx
@ stdcall SetThreadIdealProcessorEx(ptr ptr ptr)
@ stdcall -thunk -version=0x602+ SetThreadInformation(long long ptr long) kernelbase.SetThreadInformation
@ stdcall -thunk SetThreadLocale(long) kernelbase.SetThreadLocale
@ stdcall -thunk -version=0x600+ SetThreadPreferredUILanguages(long wstr ptr) kernelbase.SetThreadPreferredUILanguages
@ stdcall SetThreadPriority(long long)
@ stdcall -thunk SetThreadPriorityBoost(long long) kernelbase.SetThreadPriorityBoost
@ stdcall -version=0xA00+ SetThreadSelectedCpuSets(ptr ptr long) kernelbase.SetThreadSelectedCpuSets
@ stdcall SetThreadStackGuarantee(ptr)
@ stdcall -version=0x602+ SetThreadToken(ptr ptr) kernelbase.SetThreadToken
@ stdcall SetThreadUILanguage(long)
@ stdcall -thunk -version=0x600+ SetThreadpoolStackInformation(ptr ptr) kernelbase.SetThreadpoolStackInformation
@ stdcall -version=0x600+ SetThreadpoolThreadMaximum(ptr long) ntdll.TpSetPoolMaxThreads
@ stdcall -thunk -version=0x600+ SetThreadpoolThreadMinimum(ptr long) ntdll.TpSetPoolMinThreads
@ stdcall -version=0x600+ SetThreadpoolTimer(ptr ptr long long) ntdll.TpSetTimer
@ stdcall -version=0x602+ SetThreadpoolTimerEx(ptr ptr long long) ntdll.TpSetTimerEx
@ stdcall -version=0x600+ SetThreadpoolWait(ptr long ptr) ntdll.TpSetWait
@ stdcall -version=0x602+ SetThreadpoolWaitEx(ptr long ptr ptr) ntdll.TpSetWaitEx
@ stdcall SetTimeZoneInformation(ptr)
@ stdcall SetTimerQueueTimer(long ptr ptr long long long)
@ stdcall -arch=win64 SetUmsThreadInformation(ptr long ptr long)
@ stdcall SetUnhandledExceptionFilter(ptr)
@ stdcall -thunk SetUserGeoID(long) kernelbase.SetUserGeoID
@ stdcall -thunk SetUserGeoName(wstr) kernelbase.SetUserGeoName
@ stdcall SetVDMCurrentDirectories(long long)
@ stdcall SetVolumeLabelA(str str)
@ stdcall SetVolumeLabelW(wstr wstr)
@ stdcall SetVolumeMountPointA(str str)
@ stdcall SetVolumeMountPointW(wstr wstr)
@ stdcall -thunk SetWaitableTimer(long ptr long ptr ptr long) kernelbase.SetWaitableTimer
@ stdcall -version=0x601+ SetWaitableTimerEx(long ptr long ptr ptr ptr long)
@ stdcall -thunk -version=0x601+ -arch=i386,x86_64,arm64,arm64ec SetXStateFeaturesMask(ptr int64) kernelbase.SetXStateFeaturesMask
@ stdcall SetupComm(long long long)
@ stdcall -thunk ShowConsoleCursor(long long) kernelbase.ShowConsoleCursor
@ stdcall -thunk SignalObjectAndWait(long long long long) kernelbase.SignalObjectAndWait
@ stdcall SizeofResource(long long)
@ stdcall -thunk Sleep(long) kernelbase.Sleep
@ stdcall -thunk -version=0x600+ SleepConditionVariableCS(ptr ptr long) kernelbase.SleepConditionVariableCS
@ stdcall -thunk -version=0x600+ SleepConditionVariableSRW(ptr ptr long long) kernelbase.SleepConditionVariableSRW
@ stdcall -thunk SleepEx(long long) kernelbase.SleepEx
@ stdcall -version=0x600+ StartThreadpoolIo(ptr) ntdll.TpStartAsyncIoOperation
@ stdcall -version=0x600+ SubmitThreadpoolWork(ptr) ntdll.TpPostWork
@ stdcall -thunk SuspendThread(long) kernelbase.SuspendThread
@ stdcall SwitchToFiber(ptr)
@ stdcall -thunk SwitchToThread() kernelbase.SwitchToThread
@ stdcall SystemTimeToFileTime(ptr ptr)
@ stdcall SystemTimeToTzSpecificLocalTime(ptr ptr ptr)
@ stdcall -version=0x602+ SystemTimeToTzSpecificLocalTimeEx(ptr ptr ptr)
@ stdcall TerminateJobObject(ptr long)
@ stdcall TerminateProcess(ptr long)
@ stdcall -thunk TerminateThread(ptr long) kernelbase.TerminateThread
@ stdcall TermsrvAppInstallMode()
@ stdcall Thread32First(long ptr)
@ stdcall Thread32Next(long ptr)
@ stdcall -thunk TlsAlloc() kernelbase.TlsAlloc
@ stdcall -thunk TlsFree(long) kernelbase.TlsFree
@ stdcall -thunk -norelay TlsGetValue(long) kernelbase.TlsGetValue
@ stdcall -thunk -norelay TlsSetValue(long ptr) kernelbase.TlsSetValue
@ stdcall Toolhelp32ReadProcessMemory(long ptr ptr long ptr)
@ stdcall -thunk TransactNamedPipe(long ptr long ptr long ptr ptr) kernelbase.TransactNamedPipe
@ stdcall TransmitCommChar(long long)
@ stdcall -version=0x601+ TryAcquireSRWLockExclusive(ptr) ntdll.RtlTryAcquireSRWLockExclusive
@ stdcall -version=0x601+ TryAcquireSRWLockShared(ptr) ntdll.RtlTryAcquireSRWLockShared
@ stdcall TryEnterCriticalSection(ptr) ntdll.RtlTryEnterCriticalSection
@ stdcall -thunk -version=0x600+ TrySubmitThreadpoolCallback(ptr ptr ptr) kernelbase.TrySubmitThreadpoolCallback
@ stdcall TzSpecificLocalTimeToSystemTime(ptr ptr ptr)
@ stdcall -version=0x602+ TzSpecificLocalTimeToSystemTimeEx(ptr ptr ptr)
@ stdcall -arch=win64 UmsThreadYield(ptr)
@ stdcall UTRegister(long str str str ptr ptr ptr)
@ stdcall UTUnRegister(long)
@ stdcall UnhandledExceptionFilter(ptr)
@ stdcall UnlockFile(long long long long long)
@ stdcall UnlockFileEx(long long long long ptr)
@ stdcall -thunk UnmapViewOfFile(ptr) kernelbase.UnmapViewOfFile
@ stdcall -thunk -version=0x602+ UnmapViewOfFileEx(ptr long) kernelbase.UnmapViewOfFileEx
@ stdcall -version=0x600+ UnregisterApplicationRecoveryCallback()
@ stdcall -version=0x600+ UnregisterApplicationRestart()
@ stdcall -thunk UnregisterConsoleIME() kernelbase.UnregisterConsoleIME
@ stdcall UnregisterWait(long)
@ stdcall -thunk UnregisterWaitEx(long long) kernelbase.UnregisterWaitEx
@ stdcall -version=0x600+ UpdateCalendarDayOfWeek(ptr)
@ stdcall -version=0x600+ UpdateProcThreadAttribute(ptr long ptr ptr ptr ptr ptr)
@ stdcall UpdateResourceA(long str str long ptr long)
@ stdcall UpdateResourceW(long wstr wstr long ptr long)
@ stdcall VDMConsoleOperation(long long)
@ stdcall VDMOperationStarted(long)
@ stdcall -thunk VerLanguageNameA(long str long) kernelbase.VerLanguageNameA
@ stdcall -thunk VerLanguageNameW(long wstr long) kernelbase.VerLanguageNameW
@ stdcall -ret64 VerSetConditionMask(long long long long) ntdll.VerSetConditionMask
@ stdcall -thunk VerifyConsoleIoHandle(long) kernelbase.VerifyConsoleIoHandle
@ stdcall -thunk -version=0x600+ VerifyScripts(long wstr long wstr long) kernelbase.VerifyScripts
@ stdcall VerifyVersionInfoA(long long double)
@ stdcall VerifyVersionInfoW(long long double)
@ stdcall -thunk VirtualAlloc(ptr long long long) kernelbase.VirtualAlloc
@ stdcall -thunk VirtualAllocEx(long ptr long long long) kernelbase.VirtualAllocEx
@ stdcall -thunk -version=0x600+ VirtualAllocExNuma(long ptr long long long long) kernelbase.VirtualAllocExNuma
@ stdcall -thunk VirtualFree(ptr long long) kernelbase.VirtualFree
@ stdcall -thunk VirtualFreeEx(long ptr long long) kernelbase.VirtualFreeEx
@ stdcall -thunk VirtualLock(ptr long) kernelbase.VirtualLock
@ stdcall -thunk VirtualProtect(ptr long long ptr) kernelbase.VirtualProtect
@ stdcall -thunk VirtualProtectEx(long ptr long long ptr) kernelbase.VirtualProtectEx
@ stdcall -thunk VirtualQuery(ptr ptr long) kernelbase.VirtualQuery
@ stdcall -thunk VirtualQueryEx(long ptr ptr long) kernelbase.VirtualQueryEx
@ stdcall -thunk VirtualUnlock(ptr long) kernelbase.VirtualUnlock
@ stdcall WTSGetActiveConsoleSessionId()
@ stdcall WaitCommEvent(long ptr ptr)
@ stdcall WaitForDebugEvent(ptr long)
@ stdcall -version=0xA00+ WaitForDebugEventEx(ptr long)
@ stdcall -thunk WaitForMultipleObjects(long ptr long long) kernelbase.WaitForMultipleObjects
@ stdcall -thunk WaitForMultipleObjectsEx(long ptr long long long) kernelbase.WaitForMultipleObjectsEx
@ stdcall -thunk WaitForSingleObject(long long) kernelbase.WaitForSingleObject
@ stdcall -thunk WaitForSingleObjectEx(long long long) kernelbase.WaitForSingleObjectEx
@ stdcall -version=0x600+ WaitForThreadpoolIoCallbacks(ptr long) ntdll.TpWaitForIoCompletion
@ stdcall -version=0x600+ WaitForThreadpoolTimerCallbacks(ptr long) ntdll.TpWaitForTimer
@ stdcall -version=0x600+ WaitForThreadpoolWaitCallbacks(ptr long) ntdll.TpWaitForWait
@ stdcall -version=0x600+ WaitForThreadpoolWorkCallbacks(ptr long) ntdll.TpWaitForWork
@ stdcall WaitNamedPipeA(str long)
@ stdcall -thunk WaitNamedPipeW(wstr long) kernelbase.WaitNamedPipeW
@ stdcall -version=0x600+ WakeAllConditionVariable(ptr) ntdll.RtlWakeAllConditionVariable
@ stdcall -version=0x600+ WakeConditionVariable(ptr) ntdll.RtlWakeConditionVariable
@ stdcall -thunk -version=0x600+ WerGetFlags(ptr ptr) kernelbase.WerGetFlags
@ stdcall -thunk -version=0x600+ WerRegisterCustomMetadata(wstr wstr) kernelbase.WerRegisterCustomMetadata
@ stdcall -thunk -version=0x600+ WerRegisterFile(wstr long long) kernelbase.WerRegisterFile
@ stdcall -thunk -version=0x600+ WerRegisterMemoryBlock(ptr long) kernelbase.WerRegisterMemoryBlock
@ stdcall -thunk -version=0x601+ WerRegisterRuntimeExceptionModule(wstr ptr) kernelbase.WerRegisterRuntimeExceptionModule
@ stdcall -thunk -version=0x600+ WerSetFlags(long) kernelbase.WerSetFlags
@ stdcall -thunk -version=0x600+ WerUnregisterCustomMetadata(wstr) kernelbase.WerUnregisterCustomMetadata
@ stdcall -thunk -version=0x600+ WerUnregisterFile(wstr) kernelbase.WerUnregisterFile
@ stdcall -thunk -version=0x600+ WerUnregisterMemoryBlock(ptr) kernelbase.WerUnregisterMemoryBlock
@ stdcall -thunk -version=0x601+ WerUnregisterRuntimeExceptionModule(wstr ptr) kernelbase.WerUnregisterRuntimeExceptionModule
@ stub -version=0x600+ WerpCleanupMessageMapping
@ stub -version=0x600+ WerpInitiateRemoteRecovery
@ stub -version=0x600+ WerpNotifyLoadStringResource
@ stub -version=0x600+ WerpNotifyLoadStringResourceEx
@ stub -version=0x600+ WerpNotifyUseStringResource
@ stub -version=0x600+ WerpStringLookup
@ stdcall -thunk WideCharToMultiByte(long long wstr long ptr long ptr ptr) kernelbase.WideCharToMultiByte
@ stdcall WinExec(str long)
@ stdcall -thunk Wow64DisableWow64FsRedirection(ptr) kernelbase.Wow64DisableWow64FsRedirection
@ stdcall -thunk Wow64EnableWow64FsRedirection(long) kernelbase.Wow64EnableWow64FsRedirection
@ stdcall -thunk -version=0x600+ Wow64GetThreadContext(ptr ptr) kernelbase.Wow64GetThreadContext
@ stdcall -thunk Wow64RevertWow64FsRedirection(ptr) kernelbase.Wow64RevertWow64FsRedirection
@ stdcall -thunk -version=0x600+ Wow64SetThreadContext(ptr ptr) kernelbase.Wow64SetThreadContext
@ stdcall -version=0x600+ Wow64SuspendThread(ptr)
@ stdcall -thunk WriteConsoleA(long ptr long ptr ptr) kernelbase.WriteConsoleA
@ stdcall -thunk WriteConsoleInputA(long ptr long ptr) kernelbase.WriteConsoleInputA
@ stdcall -thunk WriteConsoleInputVDMA(long long long long) kernelbase.WriteConsoleInputVDMA
@ stdcall -thunk WriteConsoleInputVDMW(long long long long) kernelbase.WriteConsoleInputVDMW
@ stdcall -thunk WriteConsoleInputW(long ptr long ptr) kernelbase.WriteConsoleInputW
@ stdcall -thunk WriteConsoleOutputA(long ptr long long ptr) kernelbase.WriteConsoleOutputA
@ stdcall -thunk WriteConsoleOutputAttribute(long ptr long long ptr) kernelbase.WriteConsoleOutputAttribute
@ stdcall -thunk WriteConsoleOutputCharacterA(long ptr long long ptr) kernelbase.WriteConsoleOutputCharacterA
@ stdcall -thunk WriteConsoleOutputCharacterW(long ptr long long ptr) kernelbase.WriteConsoleOutputCharacterW
@ stdcall -thunk WriteConsoleOutputW(long ptr long long ptr) kernelbase.WriteConsoleOutputW
@ stdcall -thunk WriteConsoleW(long ptr long ptr ptr) kernelbase.WriteConsoleW
@ stdcall WriteFile(long ptr long ptr ptr)
@ stdcall WriteFileEx(long ptr long ptr ptr)
@ stdcall WriteFileGather(long ptr long ptr ptr)
@ stdcall WritePrivateProfileSectionA(str str str)
@ stdcall WritePrivateProfileSectionW(wstr wstr wstr)
@ stdcall WritePrivateProfileStringA(str str str str)
@ stdcall WritePrivateProfileStringW(wstr wstr wstr wstr)
@ stdcall WritePrivateProfileStructA(str str ptr long str)
@ stdcall WritePrivateProfileStructW(wstr wstr ptr long wstr)
@ stdcall WriteProcessMemory(long ptr ptr long ptr)
@ stdcall WriteProfileSectionA(str str)
@ stdcall WriteProfileSectionW(str str)
@ stdcall WriteProfileStringA(str str str)
@ stdcall WriteProfileStringW(wstr wstr wstr)
@ stdcall WriteTapemark(ptr long long long)
@ stdcall -thunk ZombifyActCtx(ptr) kernelbase.ZombifyActCtx
@ stdcall -arch=win64 __C_specific_handler() ntdll.__C_specific_handler
@ stdcall -arch=x86_64,arm64ec __chkstk() ntdll.__chkstk
@ cdecl -arch=arm64ec __chkstk_arm64ec() ntdll.__chkstk_arm64ec
;@ stdcall -arch=x86_64 __misaligned_access() ntdll.__misaligned_access
@ stdcall _hread(long ptr long)
@ stdcall _hwrite(long ptr long)
@ stdcall _lclose(long)
@ stdcall _lcreat(str long)
@ stdcall _llseek(long long long)
@ stdcall -arch=win64 _local_unwind() ntdll._local_unwind
@ stdcall _lopen(str long)
@ stdcall _lread(long ptr long) _hread
@ stdcall _lwrite(long ptr long) _hwrite
@ stdcall lstrcat(str str) lstrcatA
@ stdcall lstrcatA(str str)
@ stdcall lstrcatW(wstr wstr)
@ stdcall -thunk lstrcmp(str str) kernelbase.lstrcmpA
@ stdcall -thunk lstrcmpA(str str) kernelbase.lstrcmpA
@ stdcall -thunk lstrcmpW(wstr wstr) kernelbase.lstrcmpW
@ stdcall -thunk lstrcmpi(str str) kernelbase.lstrcmpiA
@ stdcall -thunk lstrcmpiA(str str) kernelbase.lstrcmpiA
@ stdcall -thunk lstrcmpiW(wstr wstr) kernelbase.lstrcmpiW
@ stdcall lstrcpy(ptr str) lstrcpyA
@ stdcall lstrcpyA(ptr str)
@ stdcall lstrcpyW(ptr wstr)
@ stdcall lstrcpyn(ptr str long) lstrcpynA
@ stdcall lstrcpynA(ptr str long)
@ stdcall lstrcpynW(ptr wstr long)
@ stdcall lstrlen(str) lstrlenA
@ stdcall lstrlenA(str)
@ stdcall lstrlenW(wstr)
@ stdcall timeBeginPeriod(long)
@ stdcall timeEndPeriod(long)
@ stdcall timeGetDevCaps(ptr long)
@ stdcall timeGetSystemTime(ptr long)
@ stdcall timeGetTime()
;@ stdcall -arch=x86_64 uaw_lstrcmpW(wstr wstr)
;@ stdcall -arch=x86_64 uaw_lstrcmpiW(wstr wstr)
;@ stdcall -arch=x86_64 uaw_lstrlenW(wstr)
;@ stdcall -arch=x86_64 uaw_wcschr(wstr long)
;@ stdcall -arch=x86_64 uaw_wcscpy(ptr wstr)
;@ stdcall -arch=x86_64 uaw_wcsicmp(wstr wstr)
;@ stdcall -arch=x86_64 uaw_wcslen(wstr)
;@ stdcall -arch=x86_64 uaw_wcsrchr(wstr long)
@ stdcall QueryInterruptTime(ptr)
@ stdcall QueryInterruptTimePrecise(ptr)
@ stdcall -thunk GetThreadDescription(ptr ptr) kernelbase.GetThreadDescription
@ stdcall -thunk SetThreadDescription(ptr wstr) kernelbase.SetThreadDescription
@ stdcall AddResourceAttributeAce(ptr long long long ptr ptr ptr) kernelbase.AddResourceAttributeAce
@ stdcall AddScopedPolicyIDAce(ptr long long long ptr) kernelbase.AddScopedPolicyIDAce
@ stdcall AppPolicyGetMediaFoundationCodecLoading(ptr ptr) kernelbase.AppPolicyGetMediaFoundationCodecLoading
@ stdcall AppPolicyGetProcessTerminationMethod(ptr ptr) kernelbase.AppPolicyGetProcessTerminationMethod
@ stdcall AppPolicyGetShowDeveloperDiagnostic(ptr ptr) kernelbase.AppPolicyGetShowDeveloperDiagnostic
@ stdcall AppPolicyGetThreadInitializationType(ptr ptr) kernelbase.AppPolicyGetThreadInitializationType
@ stdcall AppPolicyGetWindowingModel(ptr ptr) kernelbase.AppPolicyGetWindowingModel
@ stdcall CheckTokenMembershipEx(ptr ptr long ptr) kernelbase.CheckTokenMembershipEx
@ stdcall CreateFileMappingFromApp(long ptr long int64 wstr) kernelbase.CreateFileMappingFromApp
@ stdcall DnsHostnameToComputerNameExW(wstr ptr ptr) kernelbase.DnsHostnameToComputerNameExW
@ stdcall GetAppContainerAce(ptr long ptr ptr) kernelbase.GetAppContainerAce
@ stdcall MapViewOfFileFromApp(long long int64 long) kernelbase.MapViewOfFileFromApp
@ stdcall SetCachedSigningLevel(ptr long long long) kernelbase.SetCachedSigningLevel
@ stdcall -version=0x602+ ClosePackageInfo(ptr) kernelbase.ClosePackageInfo
@ stdcall -version=0x602+ GetPackageInfo(ptr long ptr ptr ptr) kernelbase.GetPackageInfo
@ stdcall -version=0x602+ OpenPackageInfoByFullName(wstr long ptr) kernelbase.OpenPackageInfoByFullName
@ stdcall -version=0xA00+ FormatApplicationUserModelId(wstr wstr ptr ptr) kernelbase.FormatApplicationUserModelId
@ stdcall -version=0xA00+ IsDeveloperModeEnabled(ptr) kernelbase.IsDeveloperModeEnabled
@ stdcall -version=0xA00+ OfferVirtualMemory(ptr long long) kernelbase.OfferVirtualMemory
@ stdcall -version=0xA00+ ReclaimVirtualMemory(ptr long) kernelbase.ReclaimVirtualMemory
@ stdcall -version=0xA00+ TerminateProcessOnMemoryExhaustion(long) kernelbase.TerminateProcessOnMemoryExhaustion
@ stdcall -version=0xA00+ VerifyApplicationUserModelId(wstr) kernelbase.VerifyApplicationUserModelId
@ stdcall -version=0xA00+ VerifyPackageFamilyName(wstr) kernelbase.VerifyPackageFamilyName
@ stdcall -version=0xA00+ VerifyPackageFullName(wstr) kernelbase.VerifyPackageFullName
@ stdcall -version=0xA00+ VerifyPackageRelativeApplicationId(wstr) kernelbase.VerifyPackageRelativeApplicationId
