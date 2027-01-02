
#define STANDALONE
#include <apitest.h>

extern void func_GrowFunctionTable(void);
extern void func_LdrSystemDllRelocation(void);
extern void func_LdrTlsVector(void);
extern void func_InformationClassWin11(void);
extern void func_CurrentDirectoryBlock(void);
extern void func_RtlCreateUserProcessCurrentDirectory(void);
extern void func_ThreadLastSystemCall(void);
extern void func_NtNotifyChangeKey(void);
extern void func__i64toa(void);
extern void func_isascii(void);
extern void func_isctype(void);
extern void func__snprintf(void);
extern void func__snwprintf(void);
extern void func__stricmp(void);
extern void func__strlwr(void);
extern void func__strnicmp(void);
extern void func__strupr(void);
extern void func__vscwprintf(void);
extern void func__vsnprintf(void);
extern void func__vsnwprintf(void);
extern void func__vswprintf(void);
extern void func__wcsicmp(void);
extern void func__wcslwr(void);
extern void func__wcsnicmp(void);
extern void func__wcsupr(void);
extern void func__memicmp(void);
extern void func_mbstowcs(void);
extern void func_setjmp(void);
extern void func_sprintf(void);
extern void func_strcpy(void);
extern void func_strlen(void);
extern void func_strtoul(void);
extern void func_wcstoul(void);
extern void func_wcstombs(void);
extern void func_wcsstr(void);

extern void func_ApiSetMap(void);
extern void func_AppendOnlyWrite(void);
extern void func_BootLog(void);
extern void func_ConDrvRelativeOpen(void);
extern void func_CsrPortHeapState(void);
extern void func_CsrProcessCommit(void);
extern void func_DbgCommandString(void);
extern void func_DebugRegisters(void);
extern void func_DllLoadNotification(void);
extern void func_DpcBehaviorRegistry(void);
extern void func_ExFatRename(void);
extern void func_CutCachedFile(void);
extern void func_ExFatOverwrite(void);
extern void func_FileStatInformation(void);
extern void func_arm64_chpe(void);
extern void func_arm64ec_stack_probe(void);
extern void func_wow64_startup(void);
extern void func_Wow64Transition(void);
extern void func_wow64_native_process(void);
extern void func_KnownDlls(void);
extern void func_FilterManagerErrors(void);
extern void func_ImpersonationPrivilege(void);
extern void func_CreatorSacl(void);
extern void func_JobAffinity(void);
extern void func_JobLimits(void);
extern void func_TraceControl(void);
extern void func_LdrBaseAddressIndex(void);
extern void func_LdrBoundImports(void);
extern void func_LdrEnumResources(void);
extern void func_LdrFindResource_U(void);
extern void func_LdrResources(void);
extern void func_LongObjectNames(void);
extern void func_LdrForwarderPath(void);
extern void func_LdrInitOrder(void);
extern void func_LdrGetProcedureAddress(void);
extern void func_LdrGetDllHandleByName(void);
extern void func_LdrImageFileOptions(void);
extern void func_LdrLoadDll(void);
extern void func_LdrLoadILonlyEntryPoint(void);
extern void func_LdrLoadILonlyLegacyStamp(void);
extern void func_LdrArguments(void);
extern void func_LdrLoadedModules(void);
extern void func_LdrLongNames(void);
extern void func_LdrModuleLockFileOpen(void);
extern void func_LdrModuleEntry(void);
extern void func_LdrOptionValues(void);
extern void func_LdrQueryProcessModuleInformation(void);
extern void func_LdrTlsSlots(void);
extern void func_load_notifications(void);
extern void func_LegacyDisplayDrivers(void);
extern void func_LoadAppHive(void);
extern void func_LoadKeyTarget(void);
extern void func_LoaderLockTerminatedThread(void);
extern void func_memmove(void);
extern void func_memset(void);
extern void func_Breakpoint(void);
extern void func_BusyProcessorInterrupts(void);
extern void func_DriverLoadSignature(void);
extern void func_ExceptionLoaderList(void);
extern void func_ExceptionTrapFlag(void);
extern void func_FastFail(void);
extern void func_FatXSupport(void);
extern void func_FileSystemRecognizers(void);
extern void func_ImageFileCache(void);
extern void func_ImageRelocation(void);
extern void func_IoCounters(void);
extern void func_MemoryAccounting(void);
extern void func_NtAcceptConnectPort(void);
extern void func_NtAccessCheck(void);
extern void func_NtAccessCheckByType(void);
extern void func_AccessCheckAuditByHandle(void);
extern void func_NtAccessCheckByTypeResultList(void);
extern void func_NtAdjustGroupsToken(void);
extern void func_ActivityIdControl(void);
extern void func_NtAdjustPrivilegesToken(void);
extern void func_EtwActivityId(void);
extern void func_NtAllocateUuids(void);
extern void func_NtAllocateVirtualMemory(void);
extern void func_NtAllocateVirtualMemoryProtect(void);
extern void func_NtAllocateVirtualMemoryReset(void);
extern void func_NtApphelpCacheControl(void);
extern void func_NtCompareTokens(void);
#if defined(_M_IX86) || defined(_M_AMD64)
extern void func_NtContinue(void);
#endif
extern void func_NtConvertAuxiliaryCounter(void);
extern void func_NtCopyFileChunk(void);
#ifdef _M_AMD64
extern void func_ExceptionXState(void);
extern void func_LdrScp(void);
extern void func_NullGsSelector(void);
extern void func_RtlAceHelpers(void);
extern void func_RtlRestoreContextConsolidate(void);
extern void func_RtlLookupFunctionEntryIndirect(void);
extern void func_RtlVirtualUnwindEpilog(void);
extern void func_RtlVirtualUnwindFragment(void);
extern void func_RtlVirtualUnwindTailJump(void);
extern void func_SyscallDirectCall(void);
extern void func_SyscallStub(void);
extern void func_x87Exception(void);
#endif
#ifdef _M_ARM64
extern void func_RtlRestoreContextArm64(void);
extern void func_RtlVirtualUnwindEcContext(void);
#endif
#ifdef _M_RISCV64
extern void func_InstructionCacheMigration(void);
#endif
extern void func_KernelDebuggerSwitch(void);
extern void func_NtCreateFile(void);
extern void func_NtDeleteReadOnly(void);
extern void func_NtCreateTrailingSlash(void);
extern void func_NtDeleteFile(void);
extern void func_NtCreateKey(void);
extern void func_NtCreateKeyCached(void);
extern void func_NtCreateNamedPipeFile(void);
extern void func_NtCreateProcessEx(void);
extern void func_NtCreateProfile(void);
extern void func_NtCreateSection(void);
extern void func_NtCreateSection_CachedRead(void);
extern void func_NtCreateSection_ConcurrentImage(void);
extern void func_NtCreateThread(void);
extern void func_PsAttributeProbe(void);
extern void func_NtCreateThreadWin32(void);
extern void func_NtDeleteKey(void);
extern void func_NtDuplicateObject(void);
extern void func_NtDuplicateToken(void);
extern void func_NtFilterToken(void);
extern void func_NtFilterTokenLua(void);
extern void func_NtFlushInstructionCache(void);
extern void func_NtFreeVirtualMemory(void);
extern void func_NtGetContextThread(void);
extern void func_NtGetNlsSectionPtr(void);
extern void func_NtImpersonateAnonymousToken(void);
extern void func_NtInitializeRegistry(void);
extern void func_NtLoadUnloadKey(void);
extern void func_NtMapViewOfSection(void);
extern void func_NtMapViewOfSection_ImageZeroBits(void);
extern void func_NtKeDispatcherTransitions(void);
extern void func_NtKeHandoff(void);
extern void func_NtKeyedEvent(void);
extern void func_NtMutant(void);
extern void func_NtNotifyChangeMultipleKeys(void);
extern void func_NtOpenKey(void);
extern void func_NtOpenKeyEx(void);
extern void func_NtOpenProcessToken(void);
extern void func_NtOpenThreadToken(void);
extern void func_NtOpenTransactionManager(void);
extern void func_NtPowerInformation(void);
extern void func_NtProtectVirtualMemory(void);
extern void func_NtOpenMaximumAllowed(void);
extern void func_ObDosDevicesLuid(void);
extern void func_ObCreateAccess(void);
extern void func_ObTraverse(void);
extern void func_DbgPrintEx(void);
extern void func_NtOpenFileBackupIntent(void);
extern void func_NtQueryAttributesFile(void);
extern void func_NtQueryInformationFile(void);
extern void func_NtQueryDirectoryFile(void);
extern void func_NtQueryInformationProcess(void);
extern void func_NtRaiseHardErrorMode(void);
extern void func_NtQueryInformationThread(void);
extern void func_QueryInformationBufferProtect(void);
extern void func_NtQueryInformationToken(void);
extern void func_NtQueryKey(void);
extern void func_ObjectTypeIndex(void);
extern void func_Win32kObjectTypes(void);
extern void func_ObjectHandleTotal(void);
extern void func_MemoryImageInformation(void);
extern void func_PartialImageMap(void);
extern void func_ObjectTypeIndex(void);
extern void func_NtQueryObject(void);
extern void func_NtQueryObjectName(void);
extern void func_NtQueryOpenSubKeys(void);
extern void func_NtQuerySection(void);
extern void func_NtQuerySectionImageNoExecute(void);
extern void func_NtQuerySecurityAttributesToken(void);
extern void func_NtSectionAndSigningServices(void);
extern void func_NtQuerySecurityObject(void);
extern void func_NtSetSecurityObjectOwner(void);
extern void func_NtSetSecurityObjectStatus(void);
extern void func_PageFileReadAhead(void);
extern void func_PipeMailslotSecurity(void);
extern void func_NtQuerySystemEnvironmentValue(void);
extern void func_NtQueryLicenseValue(void);
extern void func_NtQuerySystemInformation(void);
extern void func_NativeProcessorArchitecture(void);
extern void func_FullPhysicalPages(void);
extern void func_BasicMemoryPerformance(void);
extern void func_NtQuerySystemMemoryInformation(void);
extern void func_NtQueryValueKey(void);
extern void func_NtQueryVolumeInformationFile(void);
extern void func_FileFsFullSizeInformationEx(void);
extern void func_VolumeDeviceOpen(void);
extern void func_QueryPadding(void);
extern void func_NtRaiseException(void);
extern void func_NtReadFile(void);
extern void func_NtReadFileAsync(void);
extern void func_NtReadFileLockWait(void);
extern void func_NtSaveKey(void);
extern void func_NtSerializeBoot(void);
extern void func_NtSetDefaultLocale(void);
extern void func_NtSetInformationFile(void);
extern void func_NtSetInformationFile_Rename(void);
extern void func_NtSetInformationProcess(void);
extern void func_NtSetInformationThread(void);
extern void func_NtSetInformationToken(void);
extern void func_NtSetInformationTokenTcb(void);
extern void func_LinkedToken(void);
extern void func_BnoIsolation(void);
extern void func_LowBoxCapabilities(void);
extern void func_LowBoxHandles(void);
extern void func_TokenDynamicSpace(void);
extern void func_TokenLongSids(void);
extern void func_TokenPrivileges(void);
extern void func_TokenSidHash(void);
extern void func_NtSetTimerEx(void);
extern void func_NtSetValueKey(void);
extern void func_NtSetVolumeInformationFile(void);
extern void func_NtStartProfile(void);
extern void func_NtSystemInformation(void);
extern void func_NtTerminateProcess(void);
extern void func_NtTerminateThread(void);
extern void func_NtUnloadDriver(void);
extern void func_NtWnfState(void);
extern void func_NtWriteFile(void);
extern void func_NtWriteFileNonCached(void);
extern void func_NtWriteFileNonCachedLarge(void);
extern void func_NtWriteVirtualMemory(void);
extern void func_NtdllDefWindowProc(void);
extern void func_RtlAllocateHeap(void);
extern void func_RtlCreateTagHeap(void);
extern void func_RtlAvlTable(void);
extern void func_RtlBitmapApi(void);
extern void func_RtlBarrier(void);
extern void func_RtlSList(void);
extern void func_RtlSListHeader(void);
extern void func_RtlCaptureContext(void);
extern void func_RtlComputePrivatizedDllName_U(void);
extern void func_RtlConditionVariable(void);
extern void func_RtlCopyMappedMemory(void);
extern void func_RtlCopyString(void);
extern void func_RtlCopyUnicodeString(void);
extern void func_RtlCreateProcessReflection(void);
extern void func_RtlCreateServiceSid(void);
extern void func_RtlCriticalSection(void);
extern void func_RtlCurrentTransaction(void);
extern void func_RtlDebugInformation(void);
extern void func_RtlDeleteAce(void);
extern void func_RtlDetermineDosPathNameType(void);
extern void func_RtlIsDosDeviceName_U(void);
extern void func_RtlDosApplyFileIsolationRedirection_Ustr(void);
extern void func_RtlDoesFileExists(void);
extern void func_RtlDosPathNameToNtPathName_U(void);
extern void func_RtlDosPathNameToNtPathName_U_PebLock(void);
extern void func_RtlTimeToSecondsSince1970(void);
extern void func_RtlDosSearchPath_U(void);
extern void func_RtlDosSearchPath_Ustr(void);
extern void func_RtlExecutableHeap(void);
extern void func_RtlExitUserProcess(void);
extern void func_RtlFirstFreeAce(void);
extern void func_RtlGenerate8dot3Name(void);
extern void func_RtlGUIDFromString(void);
extern void func_RtlStringFromGUID(void);
extern void func_RtlGetCurrentProcessorNumber(void);
extern void func_RtlGetFullPathName_U(void);
extern void func_RtlGetFullPathName_UEx(void);
extern void func_RtlGetFullPathName_Ustr(void);
extern void func_RtlGetFullPathName_UstrEx(void);
extern void func_RtlGetLengthWithoutLastFullDosOrNtPathElement(void);
extern void func_RtlGetLengthWithoutTrailingPathSeperators(void);
extern void func_RtlGetLongestNtPathLength(void);
extern void func_RtlGetActiveConsoleId(void);
extern void func_RtlGetNtProductType(void);
extern void func_RtlGetPersistedStateLocation(void);
extern void func_RtlStrongEnumerationHashTable(void);
extern void func_SecureCrt(void);
extern void func_RtlGetVersion(void);
extern void func_RtlTimeToElapsedTimeFields(void);
extern void func_RtlTimeFieldsToTime(void);
extern void func_RtlTimeToTimeFields(void);
extern void func_RtlTimeToSecondsSince1980(void);
extern void func_RtlTimeZoneConversion(void);
extern void func_RtlCutoverTimeToSystemTime(void);
extern void func_RtlGetProcessHeaps(void);
extern void func_RtlHeapApis(void);
extern void func_RtlGetProductInfo(void);
extern void func_RtlGetThreadErrorMode(void);
extern void func_RtlSetLastWin32Error(void);
extern void func_RtlNtStatusToDosErrorNoTeb(void);
extern void func_RtlSetLastWin32ErrorAndNtStatusFromNtStatus(void);
extern void func_RtlSetSearchPathMode(void);
extern void func_RtlPlaceholderCompatibilityMode(void);
extern void func_RtlGetUnloadEventTrace(void);
extern void func_RtlTryAcquirePebLock(void);
extern void func_RtlHandle(void);
extern void func_RtlHeapDecommit(void);
extern void func_RtlHeapFreeCoalesce(void);
extern void func_RtlImageDirectoryEntryToData(void);
extern void func_RtlImageRvaToVa(void);
extern void func_RtlGuidStringRoundTrip(void);
extern void func_RtlIntSafe(void);
extern void func_RtlIntegerMath(void);
extern void func_RtlIsNameInExpression(void);
extern void func_RtlIsNameLegalDOS8Dot3(void);
extern void func_RtlLocale(void);
extern void func_RtlLocaleNames(void);
extern void func_RtlLocateExtendedFeature(void);
extern void func_RtlMemoryStream(void);
extern void func_RtlCopyMappedMemoryError(void);
extern void func_PfxPrefixTable(void);
extern void func_RtlSetTimeZoneInformation(void);
extern void func_RtlApplicationVerifierStop(void);
extern void func_RtlRunEncodeUnicodeString(void);
extern void func_RtlLuid(void);
extern void func_RtlAccessMask(void);
extern void func_RtlAddressInSectionTable(void);
extern void func_RtlAddMandatoryAce(void);
extern void func_RtlAtomNames(void);
extern void func_RtlCompareAltitudes(void);
extern void func_RtlCountedText(void);
extern void func_CountedUnicodeCompare(void);
extern void func_RtlHashUnicodeString(void);
extern void func_RtlCopyMemoryNonTemporal(void);
extern void func_RtlMemoryOperations(void);
extern void func_RtlEnumerateGenericTableLikeADirectory(void);
extern void func_RtlSplayLinks(void);
extern void func_RtlOrderedTable(void);
extern void func_RtlUtfConversion(void);
extern void func_RtlMemIoResource(void);
extern void func_RtlMultipleAllocateHeap(void);
extern void func_RtlNtPathNameToDosPathName(void);
extern void func_RtlPortableOperatingSystem(void);
extern void func_PortableWorkspaceHibernate(void);
extern void func_RtlpApplyLengthFunction(void);
extern void func_RtlpEnsureBufferSize(void);
extern void func_RtlEnvironmentBlock(void);
extern void func_RtlQueryEnvironmentVariable(void);
extern void func_RtlQueryEnvironmentVariable_U(void);
extern void func_RtlQueryPackageClaims(void);
extern void func_RtlQueryRegistryValues(void);
extern void func_RtlQueryTimeZoneInformation(void);
extern void func_RtlSecondsSince1980ToTime(void);
extern void func_RtlReAllocateHeap(void);
extern void func_RtlSRWLock(void);
extern void func_RtlRemovePrivileges(void);
extern void func_RtlReportSilentProcessExit(void);
extern void func_RtlUnhandledExceptionFilter(void);
extern void func_RtlInitUTF8String(void);
extern void func_RtlPrefixUnicodeString(void);
extern void func_RtlUnicodeStringToAnsiString(void);
extern void func_RtlUnicodeStringToCountedOemString(void);
extern void func_RtlUnicodeToOemN(void);
extern void func_RtlIsTextUnicode(void);
extern void func_RtlUTF8StringToUnicodeString(void);
extern void func_RtlUnwind(void);
extern void func_RtlUpcaseUnicodeStringToCountedOemString(void);
extern void func_RtlValidateUnicodeString(void);
extern void func_RtlWaitOnAddress(void);
extern void func_RtlWaitOnAddressPriority(void);
extern void func_RtlWow64EnableFsRedirectionEx(void);
extern void func_RtlVirtualUnwind(void);
extern void func_RtlVirtualUnwindChainedHandler(void);
extern void func_RtlxUnicodeStringToAnsiSize(void);
extern void func_RtlxUnicodeStringToOemSize(void);
extern void func_ChildDeviceMap(void);
extern void func_NtProcessDeviceMap(void);
extern void func_NtQueryDirectoryObject(void);
extern void func_QueryDirectoryBufferProtect(void);
extern void func_NtDuplicateTokenQos(void);
extern void func_NtWaitForObjects(void);
extern void func_SatisfiedWait(void);
extern void func_SharedUserData(void);
extern void func_StackOverflow(void);
extern void func_SuspendedPageWriter(void);
extern void func_SystemProcessAccess(void);
extern void func_SystemProcessCounters(void);
extern void func_SystemProcessProtection(void);
extern void func_ThreadStackRelease(void);
extern void func_ScanfSecure(void);
extern void func_StackProbe(void);
extern void func_UserStackGuard(void);
extern void func_SystemProcessExtension(void);
extern void func_SystemProcessNames(void);
extern void func_SystemTimeAtBoot(void);
extern void func_RtlSecondsSince1970ToTime(void);
extern void func_TimerResolution(void);
extern void func_SectionCommitRelease(void);
extern void func_SectionReserveCommit(void);
extern void func_SehHandlerLocals(void);
extern void func_ThreadStackReserve(void);
extern void func_UserAddressLayout(void);
extern void func_UserHiveLinks(void);
extern void func_UserProcessImageAccess(void);
extern void func_WorkingSetWatch(void);
extern void func_WorkingSetWatchRecords(void);
extern void func_ViewCommitCharge(void);
extern void func_Wow64ProcessParameters(void);
#if defined(_M_IX86) || defined(_M_AMD64)
extern void func_RtlInitializeContext(void);
extern void func_UserModeException(void);
#endif

extern void func_ProcessPoolQuota(void);
extern void func_ProcessUserModeIopl(void);
extern void func_ProcessVirtualSize(void);
extern void func_LinkReparseLimit(void);
extern void func_ObjectQuotaLimit(void);
extern void func_ObHandleRace(void);
extern void func_ObjectAceInheritance(void);
extern void func_RtlWnfAndSqm(void);
extern void func_WinSqmSession(void);
extern void func_RtlCheckPortableOperatingSystem(void);

extern void func_RtlEncodableLength(void);
extern void func_RtlIpv6StringToAddressEx(void);
extern void func_RtlIpv4StringToAddressEx(void);
extern void func_RtlEthernetAddress(void);
extern void func_RtlRunOnce(void);
extern void func_RtlRandom(void);
extern void func_RtlResource(void);
extern void func_RtlStatusErrors(void);
extern void func_RtlChecksum(void);
extern void func_RtlCompression(void);
extern void func_TpActivationContext(void);
extern void func_RtlSecurityObjects(void);
extern void func_RtlSystemVolumeFolder(void);
extern void func_RtlRXact(void);
extern void func_RtlPathNames(void);
extern void func_RtlPrivileges(void);
extern void func_RtlSecurityDescriptor(void);
extern void func_RtlAcl(void);
extern void func_RtlSid(void);
extern void func_RtlImportTableHash(void);
extern void func_RtlFileIsolation(void);
extern void func_RtlValidateHeap(void);
extern void func_RtlWalkHeap(void);
extern void func_RtlCreateHeap(void);
extern void func_RtlCodePageTables(void);
extern void func_RtlBootStatus(void);
extern void func_RtlFormatMessage(void);
extern void func_RtlCreateUserProcess(void);
extern void func_RtlEncodePointer(void);
extern void func_RtlProcessParameters(void);
extern void func_RtlImageHeaders(void);
extern void func_LdrVerifyImageMatchesChecksum(void);
extern void func_RtlFunctionTables(void);
extern void func_RtlRaiseException(void);
extern void func_RtlVectoredHandlers(void);
extern void func_RtlCriticalSectionState(void);
extern void func_RtlWorkItems(void);
extern void func_RtlUnloadEvents(void);
extern void func_RtlTraceDatabase(void);
extern void func_RtlRegistryKeys(void);
extern void func_RtlUserHeapBoundary(void);
const struct test winetest_testlist[] =
{
    { "GrowFunctionTable", func_GrowFunctionTable },
    { "LdrSystemDllRelocation", func_LdrSystemDllRelocation },
    { "LdrTlsVector", func_LdrTlsVector },
    { "InformationClassWin11", func_InformationClassWin11 },
    { "CurrentDirectoryBlock", func_CurrentDirectoryBlock },
    { "RtlCreateUserProcessCurrentDirectory", func_RtlCreateUserProcessCurrentDirectory },
    { "ThreadLastSystemCall", func_ThreadLastSystemCall },
    { "NtNotifyChangeKey", func_NtNotifyChangeKey },
    // CRT tests from ../crt
    { "_i64toa", func__i64toa },
    { "isascii", func_isascii },
    { "isctype", func_isctype },
    { "_snprintf", func__snprintf },
    { "_snwprintf", func__snwprintf },
    { "_stricmp", func__stricmp },
    { "_strlwr", func__strlwr },
    { "_strnicmp", func__strnicmp },
    { "_strupr", func__strupr },
    { "_vscwprintf", func__vscwprintf },
    { "_vsnprintf", func__vsnprintf },
    { "_vsnwprintf", func__vsnwprintf },
    { "_vswprintf", func__vswprintf },
    { "_wcsicmp", func__wcsicmp },
    { "_wcslwr", func__wcslwr },
    { "_wcsnicmp", func__wcsnicmp },
    { "_wcsupr", func__wcsupr },
    { "_memicmp", func__memicmp },
    { "mbstowcs", func_mbstowcs },
    { "setjmp", func_setjmp },
    { "sprintf", func_sprintf },
    { "strcpy", func_strcpy },
    { "strlen", func_strlen },
    { "strtoul", func_strtoul },
    { "wcstoul", func_wcstoul },
    { "wcstombs", func_wcstombs },
    { "wcsstr", func_wcsstr },

    { "AppendOnlyWrite",                func_AppendOnlyWrite },
    { "BootLog",                        func_BootLog },
    { "ConDrvRelativeOpen",             func_ConDrvRelativeOpen },
    { "CsrPortHeapState",               func_CsrPortHeapState },
    { "CsrProcessCommit",               func_CsrProcessCommit },
    { "DbgCommandString",               func_DbgCommandString },
    { "DebugRegisters",                 func_DebugRegisters },
    { "DllLoadNotification",            func_DllLoadNotification },
    { "DpcBehaviorRegistry",            func_DpcBehaviorRegistry },
    { "ExFatRename",                    func_ExFatRename },
    { "CutCachedFile",                  func_CutCachedFile },
    { "ExFatOverwrite",                 func_ExFatOverwrite },
    { "FileStatInformation",            func_FileStatInformation },
    { "arm64_chpe",                     func_arm64_chpe },
    { "arm64ec_stack_probe",             func_arm64ec_stack_probe },
    { "KnownDlls",                      func_KnownDlls },
    { "FilterManagerErrors",            func_FilterManagerErrors },
    { "ImpersonationPrivilege",         func_ImpersonationPrivilege },
    { "CreatorSacl",                    func_CreatorSacl },
    { "JobAffinity",                    func_JobAffinity },
    { "JobLimits",                      func_JobLimits },
    { "TraceControl",                   func_TraceControl },
    { "LdrBaseAddressIndex",            func_LdrBaseAddressIndex },
    { "LdrBoundImports",                func_LdrBoundImports },
    { "LdrEnumResources",               func_LdrEnumResources },
    { "LdrFindResource_U",              func_LdrFindResource_U },
    { "LdrResources",                   func_LdrResources },
    { "LongObjectNames",                func_LongObjectNames },
    { "LdrForwarderPath",               func_LdrForwarderPath },
    { "LdrInitOrder",                   func_LdrInitOrder },
    { "LdrGetProcedureAddress",         func_LdrGetProcedureAddress },
    { "LdrGetDllHandleByName",          func_LdrGetDllHandleByName },
    { "LdrImageFileOptions",            func_LdrImageFileOptions },
    { "LdrLoadDll",                     func_LdrLoadDll },
    { "LdrLoadILonlyEntryPoint",         func_LdrLoadILonlyEntryPoint },
    { "LdrLoadILonlyLegacyStamp",        func_LdrLoadILonlyLegacyStamp },
    { "LdrArguments",                   func_LdrArguments },
    { "LdrLoadedModules",               func_LdrLoadedModules },
    { "LdrLongNames",                   func_LdrLongNames },
    { "LdrModuleLockFileOpen",          func_LdrModuleLockFileOpen },
    { "LdrModuleEntry",                 func_LdrModuleEntry },
    { "LdrOptionValues",                func_LdrOptionValues },
    { "LdrQueryProcessModuleInformation", func_LdrQueryProcessModuleInformation },
    { "LdrTlsSlots",                    func_LdrTlsSlots },
    { "load_notifications",             func_load_notifications },
    { "LegacyDisplayDrivers",           func_LegacyDisplayDrivers },
    { "LoadAppHive",                    func_LoadAppHive },
    { "LoadKeyTarget",                  func_LoadKeyTarget },
    { "LoaderLockTerminatedThread",     func_LoaderLockTerminatedThread },
    { "memmove",                        func_memmove },
    { "memset",                         func_memset },
    { "ApiSetMap",                      func_ApiSetMap },
    { "Breakpoint",                     func_Breakpoint },
    { "BusyProcessorInterrupts",        func_BusyProcessorInterrupts },
    { "DriverLoadSignature",            func_DriverLoadSignature },
    { "ExceptionLoaderList",            func_ExceptionLoaderList },
    { "ExceptionTrapFlag",              func_ExceptionTrapFlag },
    { "FastFail",                       func_FastFail },
    { "FatXSupport",                    func_FatXSupport },
    { "FileSystemRecognizers",          func_FileSystemRecognizers },
    { "ImageFileCache",                 func_ImageFileCache },
    { "ImageRelocation",                func_ImageRelocation },
    { "IoCounters",                     func_IoCounters },
    { "MemoryAccounting",               func_MemoryAccounting },
    { "NtAcceptConnectPort",            func_NtAcceptConnectPort },
    { "NtAccessCheck",                  func_NtAccessCheck },
    { "NtAccessCheckByType",            func_NtAccessCheckByType },
    { "AccessCheckAuditByHandle",       func_AccessCheckAuditByHandle },
    { "NtAccessCheckByTypeResultList",  func_NtAccessCheckByTypeResultList },
    { "NtAdjustGroupsToken",            func_NtAdjustGroupsToken },
    { "ActivityIdControl",              func_ActivityIdControl },
    { "NtAdjustPrivilegesToken",        func_NtAdjustPrivilegesToken },
    { "EtwActivityId",                  func_EtwActivityId },
    { "NtAllocateUuids",                func_NtAllocateUuids },
    { "NtAllocateVirtualMemory",        func_NtAllocateVirtualMemory },
    { "NtAllocateVirtualMemoryProtect", func_NtAllocateVirtualMemoryProtect },
    { "NtAllocateVirtualMemoryReset",   func_NtAllocateVirtualMemoryReset },
    { "NtApphelpCacheControl",          func_NtApphelpCacheControl },
    { "NtCompareTokens",                func_NtCompareTokens },
#if defined(_M_IX86) || defined(_M_AMD64)
    { "NtContinue",                     func_NtContinue },
#endif
    { "NtConvertAuxiliaryCounter",      func_NtConvertAuxiliaryCounter },
    { "NtCopyFileChunk",                func_NtCopyFileChunk },
#ifdef _M_AMD64
    { "ExceptionXState",                func_ExceptionXState },
    { "LdrScp",                         func_LdrScp },
    { "NullGsSelector",                 func_NullGsSelector },
    { "RtlAceHelpers", func_RtlAceHelpers },
    { "RtlRestoreContextConsolidate",   func_RtlRestoreContextConsolidate },
    { "RtlLookupFunctionEntryIndirect", func_RtlLookupFunctionEntryIndirect },
    { "RtlVirtualUnwindEpilog",         func_RtlVirtualUnwindEpilog },
    { "RtlVirtualUnwindFragment",       func_RtlVirtualUnwindFragment },
    { "RtlVirtualUnwindTailJump",       func_RtlVirtualUnwindTailJump },
    { "SyscallDirectCall",              func_SyscallDirectCall },
    { "SyscallStub",                    func_SyscallStub },
    { "x87Exception",                   func_x87Exception },
#endif
#ifdef _M_ARM64
    { "RtlRestoreContextArm64",          func_RtlRestoreContextArm64 },
    { "RtlVirtualUnwindEcContext",      func_RtlVirtualUnwindEcContext },
#endif
#ifdef _M_RISCV64
    { "InstructionCacheMigration",      func_InstructionCacheMigration },
#endif
    { "KernelDebuggerSwitch",           func_KernelDebuggerSwitch },
    { "NtCreateFile",                   func_NtCreateFile },
    { "NtDeleteReadOnly",               func_NtDeleteReadOnly },
    { "NtCreateTrailingSlash",          func_NtCreateTrailingSlash },
    { "NtDeleteFile",                   func_NtDeleteFile },
    { "NtCreateKey",                    func_NtCreateKey },
    { "NtCreateKeyCached",              func_NtCreateKeyCached },
    { "NtCreateNamedPipeFile",          func_NtCreateNamedPipeFile },
    { "NtCreateProcessEx",              func_NtCreateProcessEx },
    { "NtCreateProfile",                func_NtCreateProfile },
    { "NtCreateSection",                func_NtCreateSection },
    { "NtCreateSection_CachedRead", func_NtCreateSection_CachedRead },
    { "NtCreateSection_ConcurrentImage", func_NtCreateSection_ConcurrentImage },
    { "NtCreateThread",                 func_NtCreateThread },
    { "PsAttributeProbe",               func_PsAttributeProbe },
    { "NtCreateThreadWin32",            func_NtCreateThreadWin32 },
    { "NtDeleteKey",                    func_NtDeleteKey },
    { "NtDuplicateObject",              func_NtDuplicateObject },
    { "NtDuplicateToken",               func_NtDuplicateToken },
    { "NtFilterToken",                  func_NtFilterToken },
    { "NtFilterTokenLua",                  func_NtFilterTokenLua },
    { "NtFlushInstructionCache",        func_NtFlushInstructionCache },
    { "NtFreeVirtualMemory",            func_NtFreeVirtualMemory },
    { "NtGetContextThread",             func_NtGetContextThread },
    { "NtGetNlsSectionPtr",             func_NtGetNlsSectionPtr },
    { "NtImpersonateAnonymousToken",    func_NtImpersonateAnonymousToken },
    { "NtInitializeRegistry",           func_NtInitializeRegistry },
    { "NtLoadUnloadKey",                func_NtLoadUnloadKey },
    { "NtMapViewOfSection",             func_NtMapViewOfSection },
    { "NtMapViewOfSection_ImageZeroBits", func_NtMapViewOfSection_ImageZeroBits },
    { "NtKeDispatcherTransitions",       func_NtKeDispatcherTransitions },
    { "NtKeHandoff",                     func_NtKeHandoff },
    { "NtKeyedEvent",                    func_NtKeyedEvent },
    { "NtMutant",                       func_NtMutant },
    { "NtNotifyChangeMultipleKeys",     func_NtNotifyChangeMultipleKeys },
    { "NtOpenKeyEx",                    func_NtOpenKeyEx },
    { "NtOpenKey",                      func_NtOpenKey },
    { "NtOpenProcessToken",             func_NtOpenProcessToken },
    { "NtOpenThreadToken",              func_NtOpenThreadToken },
    { "NtOpenTransactionManager",       func_NtOpenTransactionManager },
    { "NtPowerInformation",             func_NtPowerInformation },
    { "NtProtectVirtualMemory",         func_NtProtectVirtualMemory },
    { "NtOpenMaximumAllowed",           func_NtOpenMaximumAllowed },
    { "ObDosDevicesLuid",                func_ObDosDevicesLuid },
    { "ObCreateAccess",                  func_ObCreateAccess },
    { "ObTraverse",                     func_ObTraverse },
    { "DbgPrintEx",                     func_DbgPrintEx },
    { "NtOpenFileBackupIntent",         func_NtOpenFileBackupIntent },
    { "NtQueryAttributesFile",          func_NtQueryAttributesFile },
    { "NtQueryInformationFile",         func_NtQueryInformationFile },
    { "NtQueryDirectoryFile",           func_NtQueryDirectoryFile },
    { "NtQueryInformationProcess",      func_NtQueryInformationProcess },
    { "NtRaiseHardErrorMode",           func_NtRaiseHardErrorMode },
    { "NtQueryInformationThread",       func_NtQueryInformationThread },
    { "QueryInformationBufferProtect",  func_QueryInformationBufferProtect },
    { "NtQueryInformationToken",        func_NtQueryInformationToken },
    { "NtQueryKey",                     func_NtQueryKey },
    { "ObjectTypeIndex",                func_ObjectTypeIndex },
    { "Win32kObjectTypes",              func_Win32kObjectTypes },
    { "ObjectHandleTotal",              func_ObjectHandleTotal },
    { "NtQueryObject",                  func_NtQueryObject },
    { "NtQueryObjectName",              func_NtQueryObjectName },
    { "MemoryImageInformation",         func_MemoryImageInformation },
    { "PartialImageMap",                func_PartialImageMap },
    { "NtQueryOpenSubKeys",             func_NtQueryOpenSubKeys },
    { "NtQuerySection",                 func_NtQuerySection },
    { "NtQuerySectionImageNoExecute",   func_NtQuerySectionImageNoExecute },
    { "NtQuerySecurityAttributesToken", func_NtQuerySecurityAttributesToken },
    { "NtSectionAndSigningServices", func_NtSectionAndSigningServices },
    { "NtQuerySecurityObject",          func_NtQuerySecurityObject },
    { "NtSetSecurityObjectOwner",       func_NtSetSecurityObjectOwner },
    { "NtSetSecurityObjectStatus",      func_NtSetSecurityObjectStatus },
    { "PageFileReadAhead",              func_PageFileReadAhead },
    { "PipeMailslotSecurity",           func_PipeMailslotSecurity },
    { "NtQuerySystemEnvironmentValue",  func_NtQuerySystemEnvironmentValue },
    { "NtQueryLicenseValue",            func_NtQueryLicenseValue },
    { "NtQuerySystemInformation",       func_NtQuerySystemInformation },
    { "NativeProcessorArchitecture",   func_NativeProcessorArchitecture },
    { "FullPhysicalPages",              func_FullPhysicalPages },
    { "BasicMemoryPerformance",         func_BasicMemoryPerformance },
    { "NtQuerySystemMemoryInformation", func_NtQuerySystemMemoryInformation },
    { "NtQueryValueKey",                func_NtQueryValueKey },
    { "NtQueryVolumeInformationFile",   func_NtQueryVolumeInformationFile },
    { "FileFsFullSizeInformationEx",    func_FileFsFullSizeInformationEx },
    { "VolumeDeviceOpen",               func_VolumeDeviceOpen },
    { "QueryPadding",                   func_QueryPadding },
    { "NtRaiseException",               func_NtRaiseException },
    { "NtReadFile",                     func_NtReadFile },
    { "NtReadFileAsync",                func_NtReadFileAsync },
    { "NtReadFileLockWait",             func_NtReadFileLockWait },
    { "NtSaveKey",                      func_NtSaveKey},
    { "NtSerializeBoot",                func_NtSerializeBoot },
    { "NtSetDefaultLocale",             func_NtSetDefaultLocale },
    { "NtSetInformationFile",           func_NtSetInformationFile },
    { "NtSetInformationFile_Rename",    func_NtSetInformationFile_Rename },
    { "NtSetInformationProcess",        func_NtSetInformationProcess },
    { "NtSetInformationThread",         func_NtSetInformationThread },
    { "NtSetInformationToken",          func_NtSetInformationToken },
    { "NtSetInformationTokenTcb",          func_NtSetInformationTokenTcb },
    { "LinkedToken",                       func_LinkedToken },
    { "BnoIsolation", func_BnoIsolation },
    { "LowBoxCapabilities", func_LowBoxCapabilities },
    { "LowBoxHandles", func_LowBoxHandles },
    { "TokenDynamicSpace",                 func_TokenDynamicSpace },
    { "TokenLongSids",                     func_TokenLongSids },
    { "TokenPrivileges",                   func_TokenPrivileges },
    { "TokenSidHash",                      func_TokenSidHash },
    { "NtSetTimerEx",                   func_NtSetTimerEx },
    { "NtSetValueKey",                  func_NtSetValueKey},
    { "NtSetVolumeInformationFile",     func_NtSetVolumeInformationFile },
    { "NtStartProfile",                 func_NtStartProfile },
    { "NtSystemInformation",            func_NtSystemInformation },
    { "NtTerminateProcess",             func_NtTerminateProcess },
    { "NtTerminateThread",              func_NtTerminateThread },
    { "ThreadStackRelease",             func_ThreadStackRelease },
    { "NtUnloadDriver",                 func_NtUnloadDriver },
    { "NtWnfState",                     func_NtWnfState },
    { "NtWriteFile",                    func_NtWriteFile },
    { "NtWriteFileNonCached",           func_NtWriteFileNonCached },
    { "NtWriteFileNonCachedLarge",      func_NtWriteFileNonCachedLarge },
    { "NtWriteVirtualMemory",           func_NtWriteVirtualMemory },
    { "NtdllDefWindowProc",             func_NtdllDefWindowProc },
    { "RtlAllocateHeap",                func_RtlAllocateHeap },
    { "RtlCreateTagHeap", func_RtlCreateTagHeap },
    { "RtlAvlTable",                    func_RtlAvlTable },
    { "RtlBitmapApi",                   func_RtlBitmapApi },
    { "RtlBarrier",                     func_RtlBarrier },
    { "RtlSList",                       func_RtlSList },
    { "RtlSListHeader",                 func_RtlSListHeader },
    { "RtlComputePrivatizedDllName_U",  func_RtlComputePrivatizedDllName_U },
    { "RtlConditionVariable",           func_RtlConditionVariable },
    { "RtlCopyMappedMemory",            func_RtlCopyMappedMemory },
    { "RtlCopyString", func_RtlCopyString },
    { "RtlCopyUnicodeString", func_RtlCopyUnicodeString },
    { "RtlCreateProcessReflection",     func_RtlCreateProcessReflection },
    { "RtlCreateServiceSid",            func_RtlCreateServiceSid },
    { "RtlCriticalSection",             func_RtlCriticalSection },
    { "RtlCurrentTransaction",          func_RtlCurrentTransaction },
    { "RtlDebugInformation",            func_RtlDebugInformation },
    { "wow64_startup",                  func_wow64_startup },
    { "Wow64Transition",                func_Wow64Transition },
    { "wow64_native_process",           func_wow64_native_process },
    { "RtlDeleteAce",                   func_RtlDeleteAce },
    { "RtlDetermineDosPathNameType",    func_RtlDetermineDosPathNameType },
    { "RtlIsDosDeviceName_U",           func_RtlIsDosDeviceName_U },
    { "RtlDosApplyFileIsolationRedirection_Ustr", func_RtlDosApplyFileIsolationRedirection_Ustr },
    { "RtlDoesFileExists",              func_RtlDoesFileExists },
    { "RtlDosPathNameToNtPathName_U",   func_RtlDosPathNameToNtPathName_U },
    { "RtlDosPathNameToNtPathName_U_PebLock", func_RtlDosPathNameToNtPathName_U_PebLock },
    { "RtlTimeToSecondsSince1970", func_RtlTimeToSecondsSince1970 },
    { "RtlDosSearchPath_U",             func_RtlDosSearchPath_U },
    { "RtlDosSearchPath_Ustr",          func_RtlDosSearchPath_Ustr },
    { "RtlExecutableHeap",              func_RtlExecutableHeap },
    { "RtlExitUserProcess",             func_RtlExitUserProcess },
    { "RtlFirstFreeAce",                func_RtlFirstFreeAce },
    { "RtlGenerate8dot3Name",           func_RtlGenerate8dot3Name },
    { "RtlGUIDFromString", func_RtlGUIDFromString },
    { "RtlStringFromGUID", func_RtlStringFromGUID },
    { "RtlGetCurrentProcessorNumber",   func_RtlGetCurrentProcessorNumber },
    { "RtlGetFullPathName_U",           func_RtlGetFullPathName_U },
    { "RtlGetFullPathName_UEx",         func_RtlGetFullPathName_UEx },
    { "RtlGetFullPathName_Ustr",        func_RtlGetFullPathName_Ustr },
    { "RtlGetFullPathName_UstrEx",      func_RtlGetFullPathName_UstrEx },
    { "RtlGetLengthWithoutLastFullDosOrNtPathElement", func_RtlGetLengthWithoutLastFullDosOrNtPathElement },
    { "RtlGetLengthWithoutTrailingPathSeperators", func_RtlGetLengthWithoutTrailingPathSeperators },
    { "RtlGetLongestNtPathLength",      func_RtlGetLongestNtPathLength },
    { "RtlGetActiveConsoleId",          func_RtlGetActiveConsoleId },
    { "RtlGetNtProductType",            func_RtlGetNtProductType },
    { "RtlGetPersistedStateLocation",   func_RtlGetPersistedStateLocation },
    { "RtlStrongEnumerationHashTable",  func_RtlStrongEnumerationHashTable },
    { "SecureCrt",                      func_SecureCrt },
    { "RtlGetVersion",                  func_RtlGetVersion },
    { "RtlTimeToElapsedTimeFields", func_RtlTimeToElapsedTimeFields },
    { "RtlTimeFieldsToTime", func_RtlTimeFieldsToTime },
    { "RtlTimeToTimeFields", func_RtlTimeToTimeFields },
    { "RtlTimeToSecondsSince1980", func_RtlTimeToSecondsSince1980 },
    { "RtlTimeZoneConversion", func_RtlTimeZoneConversion },
    { "RtlCutoverTimeToSystemTime", func_RtlCutoverTimeToSystemTime },
    { "RtlGetProcessHeaps",             func_RtlGetProcessHeaps },
    { "RtlHeapApis",                    func_RtlHeapApis },
    { "RtlGetProductInfo",              func_RtlGetProductInfo },
    { "RtlGetThreadErrorMode",          func_RtlGetThreadErrorMode },
    { "RtlSetLastWin32Error", func_RtlSetLastWin32Error },
    { "RtlNtStatusToDosErrorNoTeb", func_RtlNtStatusToDosErrorNoTeb },
    { "RtlSetLastWin32ErrorAndNtStatusFromNtStatus", func_RtlSetLastWin32ErrorAndNtStatusFromNtStatus },
    { "RtlSetSearchPathMode",        func_RtlSetSearchPathMode },
    { "RtlPlaceholderCompatibilityMode", func_RtlPlaceholderCompatibilityMode },
    { "RtlGetUnloadEventTrace",         func_RtlGetUnloadEventTrace },
    { "RtlTryAcquirePebLock",           func_RtlTryAcquirePebLock },
    { "RtlHandle",                      func_RtlHandle },
    { "RtlHeapDecommit",                func_RtlHeapDecommit },
    { "RtlHeapFreeCoalesce",            func_RtlHeapFreeCoalesce },
    { "RtlImageDirectoryEntryToData",   func_RtlImageDirectoryEntryToData },
    { "RtlImageRvaToVa",                func_RtlImageRvaToVa },
    { "RtlGuidStringRoundTrip", func_RtlGuidStringRoundTrip },
    { "RtlIntSafe",                     func_RtlIntSafe },
    { "RtlIntegerMath",                 func_RtlIntegerMath },
    { "RtlIsNameInExpression",          func_RtlIsNameInExpression},
    { "RtlIsNameLegalDOS8Dot3",         func_RtlIsNameLegalDOS8Dot3 },
    { "RtlLocale",                      func_RtlLocale },
    { "RtlLocaleNames",                 func_RtlLocaleNames },
    { "RtlLocateExtendedFeature",       func_RtlLocateExtendedFeature },
    { "RtlMemoryStream",                func_RtlMemoryStream },
    { "RtlCopyMappedMemoryError", func_RtlCopyMappedMemoryError },
    { "PfxPrefixTable", func_PfxPrefixTable },
    { "RtlSetTimeZoneInformation", func_RtlSetTimeZoneInformation },
    { "RtlApplicationVerifierStop", func_RtlApplicationVerifierStop },
    { "RtlRunEncodeUnicodeString", func_RtlRunEncodeUnicodeString },
    { "RtlLuid", func_RtlLuid },
    { "RtlAccessMask", func_RtlAccessMask },
    { "RtlAddressInSectionTable", func_RtlAddressInSectionTable },
    { "RtlAddMandatoryAce", func_RtlAddMandatoryAce },
    { "RtlAtomNames",                 func_RtlAtomNames },
    { "RtlCompareAltitudes", func_RtlCompareAltitudes },
    { "RtlCountedText", func_RtlCountedText },
    { "CountedUnicodeCompare", func_CountedUnicodeCompare },
    { "RtlHashUnicodeString", func_RtlHashUnicodeString },
    { "RtlCopyMemoryNonTemporal", func_RtlCopyMemoryNonTemporal },
    { "RtlMemoryOperations", func_RtlMemoryOperations },
    { "RtlEnumerateGenericTableLikeADirectory", func_RtlEnumerateGenericTableLikeADirectory },
    { "RtlSplayLinks", func_RtlSplayLinks },
    { "RtlOrderedTable", func_RtlOrderedTable },
    { "RtlUtfConversion", func_RtlUtfConversion },
    { "RtlMemIoResource", func_RtlMemIoResource },
    { "RtlMultipleAllocateHeap",        func_RtlMultipleAllocateHeap },
    { "RtlNtPathNameToDosPathName",     func_RtlNtPathNameToDosPathName },
    { "RtlPortableOperatingSystem",     func_RtlPortableOperatingSystem },
    { "PortableWorkspaceHibernate",     func_PortableWorkspaceHibernate },
    { "RtlpApplyLengthFunction",        func_RtlpApplyLengthFunction },
    { "RtlpEnsureBufferSize",           func_RtlpEnsureBufferSize },
    { "RtlEnvironmentBlock",          func_RtlEnvironmentBlock },
    { "RtlQueryEnvironmentVariable",    func_RtlQueryEnvironmentVariable },
    { "RtlQueryEnvironmentVariable_U",  func_RtlQueryEnvironmentVariable_U },
    { "RtlQueryPackageClaims",          func_RtlQueryPackageClaims },
    { "RtlQueryRegistryValues",         func_RtlQueryRegistryValues },
    { "RtlQueryTimeZoneInformation",    func_RtlQueryTimeZoneInformation },
    { "RtlSecondsSince1980ToTime", func_RtlSecondsSince1980ToTime },
    { "RtlReAllocateHeap",              func_RtlReAllocateHeap },
    { "RtlSRWLock",                     func_RtlSRWLock },
    { "RtlRemovePrivileges",            func_RtlRemovePrivileges },
    { "RtlReportSilentProcessExit",     func_RtlReportSilentProcessExit },
    { "RtlUnhandledExceptionFilter",    func_RtlUnhandledExceptionFilter },
    { "RtlUnicodeStringToAnsiSize",     func_RtlxUnicodeStringToAnsiSize }, /* For some reason, starting test name with Rtlx hides it */
    { "RtlInitUTF8String",             func_RtlInitUTF8String },
    { "RtlPrefixUnicodeString",         func_RtlPrefixUnicodeString },
    { "RtlUnicodeStringToAnsiString",   func_RtlUnicodeStringToAnsiString },
    { "RtlUnicodeStringToCountedOemString", func_RtlUnicodeStringToCountedOemString },
    { "RtlUnicodeStringToOemSize",      func_RtlxUnicodeStringToOemSize },
    { "RtlUnicodeToOemN",               func_RtlUnicodeToOemN },
    { "RtlIsTextUnicode",               func_RtlIsTextUnicode },
    { "RtlUTF8StringToUnicodeString", func_RtlUTF8StringToUnicodeString },
    { "RtlUpcaseUnicodeStringToCountedOemString", func_RtlUpcaseUnicodeStringToCountedOemString },
    { "RtlValidateUnicodeString",       func_RtlValidateUnicodeString },
    { "RtlWaitOnAddress",               func_RtlWaitOnAddress },
    { "RtlWaitOnAddressPriority",       func_RtlWaitOnAddressPriority },
    { "RtlWow64EnableFsRedirectionEx",  func_RtlWow64EnableFsRedirectionEx },
    { "ChildDeviceMap",                    func_ChildDeviceMap },
    { "NtProcessDeviceMap",                func_NtProcessDeviceMap },
    { "NtQueryDirectoryObject",            func_NtQueryDirectoryObject },
    { "QueryDirectoryBufferProtect",       func_QueryDirectoryBufferProtect },
    { "NtDuplicateTokenQos",               func_NtDuplicateTokenQos },
    { "NtWaitForObjects",                  func_NtWaitForObjects },
    { "SatisfiedWait",                  func_SatisfiedWait },
    { "SharedUserData",                 func_SharedUserData },
    { "StackOverflow",                  func_StackOverflow },
    { "SuspendedPageWriter",            func_SuspendedPageWriter },
    { "SystemProcessAccess",            func_SystemProcessAccess },
    { "SystemProcessCounters",          func_SystemProcessCounters },
    { "SystemProcessProtection",        func_SystemProcessProtection },
    { "ScanfSecure",                    func_ScanfSecure },
    { "StackProbe",                     func_StackProbe },
    { "UserStackGuard", func_UserStackGuard },
    { "SystemProcessExtension",         func_SystemProcessExtension },
    { "SystemProcessNames",             func_SystemProcessNames },
    { "SystemTimeAtBoot",               func_SystemTimeAtBoot },
    { "RtlSecondsSince1970ToTime", func_RtlSecondsSince1970ToTime },
    { "TimerResolution",                func_TimerResolution },
    { "SectionCommitRelease",           func_SectionCommitRelease },
    { "SectionReserveCommit",           func_SectionReserveCommit },
    { "SehHandlerLocals",               func_SehHandlerLocals },
    { "ThreadStackReserve",             func_ThreadStackReserve },
    { "UserAddressLayout",              func_UserAddressLayout },
    { "UserHiveLinks",                  func_UserHiveLinks },
    { "UserProcessImageAccess",         func_UserProcessImageAccess },
    { "WorkingSetWatch",                func_WorkingSetWatch },
    { "WorkingSetWatchRecords",         func_WorkingSetWatchRecords },
    { "ViewCommitCharge",               func_ViewCommitCharge },
    { "Wow64ProcessParameters",         func_Wow64ProcessParameters },
#if defined(_M_IX86) || defined(_M_AMD64)
    { "RtlInitializeContext",           func_RtlInitializeContext },
    { "UserModeException",              func_UserModeException },
#endif
#ifdef _M_IX86
    { "RtlUnwind",                      func_RtlUnwind },
#endif
#ifdef _M_AMD64
    { "RtlCaptureContext",              func_RtlCaptureContext },
    { "RtlVirtualUnwind",               func_RtlVirtualUnwind },
    { "RtlVirtualUnwindChainedHandler",  func_RtlVirtualUnwindChainedHandler },
#endif

    { "ProcessPoolQuota",               func_ProcessPoolQuota },
    { "ProcessUserModeIopl",            func_ProcessUserModeIopl },
    { "ProcessVirtualSize",             func_ProcessVirtualSize },
    { "LinkReparseLimit",               func_LinkReparseLimit },
    { "ObjectQuotaLimit",               func_ObjectQuotaLimit },
    { "ObHandleRace",                   func_ObHandleRace },
    { "ObjectAceInheritance",           func_ObjectAceInheritance },
    { "RtlWnfAndSqm", func_RtlWnfAndSqm },
    { "WinSqmSession", func_WinSqmSession },
    { "RtlCheckPortableOperatingSystem", func_RtlCheckPortableOperatingSystem },
    { "RtlEncodableLength", func_RtlEncodableLength },
    { "RtlIpv6StringToAddressEx",       func_RtlIpv6StringToAddressEx },
    { "RtlIpv4StringToAddressEx", func_RtlIpv4StringToAddressEx },
    { "RtlEthernetAddress", func_RtlEthernetAddress },
    { "RtlRunOnce", func_RtlRunOnce },
    { "RtlRandom", func_RtlRandom },
    { "RtlResource", func_RtlResource },
    { "RtlStatusErrors", func_RtlStatusErrors },
    { "RtlChecksum", func_RtlChecksum },
    { "RtlCompression", func_RtlCompression },
    { "TpActivationContext", func_TpActivationContext },
    { "RtlSecurityObjects", func_RtlSecurityObjects },
    { "RtlSystemVolumeFolder", func_RtlSystemVolumeFolder },
    { "RtlRXact", func_RtlRXact },
    { "RtlPathNames",                                  func_RtlPathNames },
    { "RtlPrivileges", func_RtlPrivileges },
    { "RtlSecurityDescriptor", func_RtlSecurityDescriptor },
    { "RtlAcl", func_RtlAcl },
    { "RtlSid", func_RtlSid },
    { "RtlImportTableHash", func_RtlImportTableHash },
    { "RtlFileIsolation", func_RtlFileIsolation },
    { "RtlValidateHeap", func_RtlValidateHeap },
    { "RtlWalkHeap", func_RtlWalkHeap },
    { "RtlCreateHeap", func_RtlCreateHeap },
    { "RtlCodePageTables", func_RtlCodePageTables },
    { "RtlBootStatus", func_RtlBootStatus },
    { "RtlFormatMessage", func_RtlFormatMessage },
    { "RtlCreateUserProcess", func_RtlCreateUserProcess },
    { "RtlEncodePointer", func_RtlEncodePointer },
    { "RtlProcessParameters", func_RtlProcessParameters },
    { "RtlImageHeaders", func_RtlImageHeaders },
    { "LdrVerifyImageMatchesChecksum", func_LdrVerifyImageMatchesChecksum },
    { "RtlFunctionTables", func_RtlFunctionTables },
    { "RtlRaiseException", func_RtlRaiseException },
    { "RtlVectoredHandlers", func_RtlVectoredHandlers },
    { "RtlCriticalSectionState", func_RtlCriticalSectionState },
    { "RtlWorkItems", func_RtlWorkItems },
    { "RtlUnloadEvents", func_RtlUnloadEvents },
    { "RtlTraceDatabase", func_RtlTraceDatabase },
    { "RtlRegistryKeys", func_RtlRegistryKeys },
    { "RtlUserHeapBoundary",            func_RtlUserHeapBoundary },
    { 0, 0 }
};
