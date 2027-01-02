
add_subdirectory(load_notifications)
add_subdirectory(empty_dll)
add_subdirectory(ldrfwd)
add_subdirectory(ldrinit)
add_subdirectory(cwdchild)

include_directories($<TARGET_FILE_DIR:load_notifications>)
include_directories($<TARGET_FILE_DIR:empty_dll>)
include_directories($<TARGET_FILE_DIR:ldrfwd_a>)
include_directories($<TARGET_FILE_DIR:ldrinit_a>)
include_directories(${LIBERNT_SOURCE_DIR}/ntos/include)
spec2def(ntdll_apitest.exe ntdll_apitest.spec)

list(APPEND SOURCE_CRT_TESTS
    ../crt/_i64toa.c
    ../crt/isascii.c
    ../crt/isctype.c
    ../crt/_snprintf.c
    ../crt/_snwprintf.c
    ../crt/_stricmp.c
    ../crt/_strlwr.c
    ../crt/_strnicmp.c
    ../crt/_strupr.c
    ../crt/_vscwprintf.c
    ../crt/_vsnprintf.c
    ../crt/_vsnwprintf.c
    ../crt/_vswprintf.c
    ../crt/_wcsicmp.c
    ../crt/_wcslwr.c
    ../crt/_wcsnicmp.c
    ../crt/_wcsupr.c
    ../crt/_memicmp.c
    ../crt/mbstowcs.c
    ../crt/setjmp.c
    ../crt/sprintf.c
    ../crt/strcpy.c
    ../crt/strlen.c
    ../crt/strtoul.c
    ../crt/wcstombs.c
    ../crt/wcsstr.c
    ../crt/wcstoul.c
)

add_library(ntdll_crt_test_lib ${SOURCE_CRT_TESTS})
target_compile_definitions(ntdll_crt_test_lib PRIVATE TEST_NTDLL TEST_DLL_NAME="ntdll.dll")
target_link_libraries(ntdll_crt_test_lib ${PSEH_LIB})
add_dependencies(ntdll_crt_test_lib psdk)

set(ALPC_SOURCE
    AlpcCompletionList.c
    AlpcMessageAttribute.c
    NtAlpcCallback.c
    NtAlpcConnectMatrix.c
    NtAlpcImpersonateConnection.c
    NtAlpcInformation.c
    NtAlpcLifecycle.c
    NtAlpcMessageAttributes.c
    NtAlpcMessageBoundary.c
    NtAlpcPort.c
    NtAlpcPortAttributes.c
    NtAlpcResources.c
    NtAlpcValidation.c
    NtAlpcWow64.c
    TpAlpc.c)

list(APPEND SOURCE
    RtlEncodableLength.c
    RtlUserHeapBoundary.c
    ThreadLastSystemCall.c
    LdrSystemDllRelocation.c
    CurrentDirectoryBlock.c
    RtlCreateUserProcessCurrentDirectory.c
    ApiSetMap.c
    AppendOnlyWrite.c
    BootLog.c
    ConDrvRelativeOpen.c
    CsrPortHeapState.c
    CsrProcessCommit.c
    DbgPrintEx.c
    DllLoadNotification.c
    DbgCommandString.c
    DpcBehaviorRegistry.c
    DebugRegisters.c
    ImpersonationPrivilege.c
    CreatorSacl.c
    JobAffinity.c
    JobLimits.c
    TraceControl.c
    KernelDebuggerSwitch.c
    ExFatRename.c
    CutCachedFile.c
    ExFatOverwrite.c
    FileStatInformation.c
    arm64_chpe.c
    wow64_startup.c
    wow64_native_process.c
    Wow64Transition.c
    KnownDlls.c
    FilterManagerErrors.c
    LdrBaseAddressIndex.c
    LdrBoundImports.c
    LdrEnumResources.c
    LdrFindResource_U.c
    LdrResources.c
    LongObjectNames.c
    LdrForwarderPath.c
    LdrInitOrder.c
    LdrGetProcedureAddress.c
    LdrGetDllHandleByName.c
    LdrImageFileOptions.c
    LdrLoadDll.c
    LdrLoadILonlyEntryPoint.c
    LdrLoadILonlyLegacyStamp.c
    LdrArguments.c
    LdrLoadedModules.c
    LdrLongNames.c
    LdrOptionValues.c
    LdrModuleLockFileOpen.c
    LdrQueryProcessModuleInformation.c
    LdrTlsSlots.c
    LdrTlsVector.c
    LoaderLockTerminatedThread.c
    ResourceFile.c
    Breakpoint.c
    BusyProcessorInterrupts.c
    DriverLoadSignature.c
    ExceptionLoaderList.c
    ExceptionTrapFlag.c
    FastFail.c
    load_notifications.c
    LegacyDisplayDrivers.c
    LoadAppHive.c
    LoadKeyTarget.c
    locale.c
    memmove.c
    memset.c
    FatXSupport.c
    FileSystemRecognizers.c
    ImageFileCache.c
    ImageRelocation.c
    IoCounters.c
    MemoryAccounting.c
    NtAcceptConnectPort.c
    NtAccessCheck.c
    NtAccessCheckByType.c
    AccessCheckAuditByHandle.c
    NtAccessCheckByTypeResultList.c
    NtAdjustGroupsToken.c
    ActivityIdControl.c
    NtAdjustPrivilegesToken.c
    EtwActivityId.c
    NtAllocateUuids.c
    NtAllocateVirtualMemory.c
    NtAllocateVirtualMemoryProtect.c
    NtAllocateVirtualMemoryReset.c
    NtApphelpCacheControl.c
    NtCompareTokens.c
    NtConvertAuxiliaryCounter.c
    NtCopyFileChunk.c
    NtCreateFile.c
    NtDeleteReadOnly.c
    NtCreateTrailingSlash.c
    NtCreateKey.c
    NtCreateKeyCached.c
    NtCreateNamedPipeFile.c
    NtCreateProcessEx.c
    NtCreateProfile.c
    NtCreateSection.c
    NtCreateSection_CachedRead.c
    NtCreateSection_ConcurrentImage.c
    NtCreateThread.c
    NtDeleteKey.c
    NtDeleteFile.c
    NtDuplicateObject.c
    NtDuplicateToken.c
    NtFilterToken.c
    NtFilterTokenLua.c
    NtFlushInstructionCache.c
    NtFreeVirtualMemory.c
    NtGetContextThread.c
    NtGetNlsSectionPtr.c
    NtGetCurrentProcessorNumberEx.c
    NtImpersonateAnonymousToken.c
    NtInitializeRegistry.c
    NtLoadUnloadKey.c
    NtMapViewOfSection.c
    NtMapViewOfSection_ImageZeroBits.c
    NtKeDispatcherTransitions.c
    NtKeHandoff.c
    NtKeyedEvent.c
    ChildDeviceMap.c
    ${LIBERNT_SOURCE_DIR}/dll/win32/syssetup/childproc.c
    NtProcessDeviceMap.c
    NtQueryDirectoryObject.c
    QueryDirectoryBufferProtect.c
    NtDuplicateTokenQos.c
    NtWaitForObjects.c
    NtMutant.c
    NtNotifyChangeMultipleKeys.c
    NtOpenKey.c
    NtOpenKeyEx.c
    NtOpenProcessToken.c
    NtOpenTransactionManager.c
    NtOpenThreadToken.c
    NtPowerInformation.c
    NtProtectVirtualMemory.c
    NtOpenMaximumAllowed.c
    ObDosDevicesLuid.c
    ObCreateAccess.c
    ObTraverse.c
    NtOpenFileBackupIntent.c
    NtQueryAttributesFile.c
    NtQueryInformationFile.c
    NtQueryDirectoryFile.c
    InformationClassWin11.c
    NtQueryInformationProcess.c
    NtRaiseHardErrorMode.c
    NtQueryInformationThread.c
    QueryInformationBufferProtect.c
    NtQueryInformationToken.c
    NtQueryKey.c
    NtQueryObject.c
    NtQueryObjectName.c
    NtQueryOpenSubKeys.c
    NtQuerySection.c
    NtQuerySectionImageNoExecute.c
    NtQuerySecurityAttributesToken.c
    NtSectionAndSigningServices.c
    NtQuerySecurityObject.c
    NtSetSecurityObjectOwner.c
    NtSetSecurityObjectStatus.c
    PageFileReadAhead.c
    SectionCommitRelease.c
    SectionReserveCommit.c
    PipeMailslotSecurity.c
    NtQuerySystemEnvironmentValue.c
    NtQueryLicenseValue.c
    NtQuerySystemInformation.c
    NativeProcessorArchitecture.c
    SystemMemoryStatistics.c
    NtQuerySystemMemoryInformation.c
    NtQueryValueKey.c
    NtQueryVolumeInformationFile.c
    VolumeDeviceOpen.c
    NtRaiseException.c
    NtReadFile.c
    NtReadFileLockWait.c
    NtSaveKey.c
    NtSerializeBoot.c
    NtSetDefaultLocale.c
    NtSetInformationFile.c
    NtSetInformationFile_Rename.c
    NtSetInformationProcess.c
    NtSetInformationThread.c
    NtSetInformationToken.c
    NtSetInformationTokenTcb.c
    LinkedToken.c
    BnoIsolation.c
    LowBoxCapabilities.c
    LowBoxHandles.c
    TokenDynamicSpace.c
    TokenLongSids.c
    TokenPrivileges.c
    TokenSidHash.c
    NtSetValueKey.c
    NtSetTimerEx.c
    NtSetVolumeInformationFile.c
    NtStartProfile.c
    NtTerminateProcess.c
    NtTerminateThread.c
    NtUnloadDriver.c
    NtWnfState.c
    NtWriteFile.c
    NtWriteFileNonCached.c
    NtWriteFileNonCachedLarge.c
    NtWriteVirtualMemory.c
    NtdllDefWindowProc.c
    PsAttributeProbe.c
    probelib.c
    QueryPadding.c
    RtlAceHelpers.c
    RtlAllocateHeap.c
    RtlCreateTagHeap.c
    RtlAvlTable.c
    RtlBitmap.c
    RtlBarrier.c
    RtlSList.c
    RtlSListHeader.c
    RtlComputePrivatizedDllName_U.c
    RtlConditionVariable.c
    RtlCopyMappedMemory.c
    RtlCreateProcessReflection.c
    RtlCreateServiceSid.c
    RtlCriticalSection.c
    RtlCurrentTransaction.c
    RtlDebugInformation.c
    RtlDeleteAce.c
    RtlDetermineDosPathNameType.c
    RtlIsDosDeviceName_U.c
    ProcessPoolQuota.c
    ProcessUserModeIopl.c
    ProcessVirtualSize.c
    MemoryImageInformation.c
    PartialImageMap.c
    ObjectQuotaLimit.c
    ObjectAceInheritance.c
    ObjectTypeIndex.c
    Win32kObjectTypes.c
    ObjectHandleTotal.c
    ObHandleRace.c
    LinkReparseLimit.c
    RtlWnfAndSqm.c
    ThreadStackRelease.c
    WinSqmSession.c
    RtlCheckPortableOperatingSystem.c
    RtlDoesFileExists.c
    RtlDosApplyFileIsolationRedirection_Ustr.c
    RtlDosPathNameToNtPathName_U.c
    RtlDosPathNameToNtPathName_U_PebLock.c
    RtlDosSearchPath_U.c
    RtlDosSearchPath_Ustr.c
    RtlExecutableHeap.c
    RtlExitUserProcess.c
    RtlFirstFreeAce.c
    RtlGenerate8dot3Name.c
    RtlGetCurrentProcessorNumber.c
    RtlGetFullPathName_U.c
    RtlGetFullPathName_UEx.c
    RtlGetFullPathName_Ustr.c
    RtlGetFullPathName_UstrEx.c
    RtlGetLengthWithoutLastFullDosOrNtPathElement.c
    RtlGetLengthWithoutTrailingPathSeperators.c
    RtlGetLongestNtPathLength.c
    RtlGetActiveConsoleId.c
    RtlGetNtProductType.c
    RtlGetPersistedStateLocation.c
    RtlStrongEnumerationHashTable.c
    SecureCrt.c
    RtlGetVersion.c
    RtlTimeToSecondsSince1980.c
    RtlGetProcessHeaps.c
    RtlHeapApis.c
    RtlGetProductInfo.c
    RtlGetThreadErrorMode.c
    RtlSetSearchPathMode.c
    RtlPlaceholderCompatibilityMode.c
    RtlGetUnloadEventTrace.c
    RtlTryAcquirePebLock.c
    RtlHandle.c
    RtlHeapDecommit.c
    RtlHeapFreeCoalesce.c
    RtlImageDirectoryEntryToData.c
    RtlImageRvaToVa.c
    RtlIntegerMath.c
    RtlIsNameInExpression.c
    RtlIsNameLegalDOS8Dot3.c
    RtlLocale.c
    RtlLocaleNames.c
    RtlLocateExtendedFeature.c
    RtlMemoryStream.c
    PfxPrefixTable.c
    RtlApplicationVerifierStop.c
    RtlSmallHelpers.c
    RtlAddressInSectionTable.c
    RtlAddMandatoryAce.c
    RtlAtomNames.c
    RtlCompareAltitudes.c
    RtlCountedText.c
    RtlCopyMemoryNonTemporal.c
    RtlMemoryOperations.c
    RtlEnumerateGenericTableLikeADirectory.c
    RtlSplayLinks.c
    RtlOrderedTable.c
    RtlUtfConversion.c
    RtlIpv6StringToAddressEx.c
    RtlNetworkAddress.c
    RtlRunOnce.c
    RtlRandom.c
    RtlResource.c
    RtlStatusErrors.c
    RtlChecksum.c
    RtlCompression.c
    RtlSecurityObjects.c
    RtlSystemVolumeFolder.c
    RtlRXact.c
    RtlPathNames.c
    RtlPrivileges.c
    RtlSecurityDescriptor.c
    RtlAcl.c
    RtlSid.c
    RtlImportTableHash.c
    RtlFileIsolation.c
    RtlHeapBlocks.c
    RtlCodePageTables.c
    RtlBootStatus.c
    RtlFormatMessage.c
    DebugPrintState.c
    RtlCreateUserProcess.c
    RtlEncodePointer.c
    RtlProcessParameters.c
    RtlRemoteCall.c
    ThreadPoolExit.c
    TpActivationContext.c
    UserStackLayout.c
    RtlImageHeaders.c
    LdrVerifyImageMatchesChecksum.c
    RtlFunctionTables.c
    GrowFunctionTable.c
    RtlRaiseException.c
    RtlVectoredHandlers.c
    RtlCriticalSectionState.c
    RtlWorkItems.c
    RtlUnloadEvents.c
    RtlTraceDatabase.c
    RtlRegistryKeys.c
    RtlMemIoResource.c
    RtlMultipleAllocateHeap.c
    RtlNtPathNameToDosPathName.c
    RtlPortableOperatingSystem.c
    RtlpApplyLengthFunction.c
    RtlpEnsureBufferSize.c
    RtlEnvironmentBlock.c
    RtlQueryEnvironmentVariable.c
    RtlQueryPackageClaims.c
    RtlQueryRegistryValues.c
    RtlQueryEnvironmentVariable_U.c
    RtlQueryTimeZoneInfo.c
    RtlSecondsSince1980ToTime.c
    RtlReAllocateHeap.c
    RtlSRWLock.c
    RtlRemovePrivileges.c
    RtlReportSilentProcessExit.c
    SehHandlerLocals.c
    RtlUnhandledExceptionFilter.c
    RtlUnicodeStringToAnsiString.c
    RtlUnicodeStringToCountedOemString.c
    RtlUnicodeToOemN.c
    RtlIsTextUnicode.c
    RtlUpcaseUnicodeStringToCountedOemString.c
    RtlValidateUnicodeString.c
    RtlWaitOnAddress.c
    RtlWow64EnableFsRedirectionEx.c
    RtlxUnicodeStringToAnsiSize.c
    RtlxUnicodeStringToOemSize.c
    SatisfiedWait.c
    ScanfSecure.c
    SharedUserData.c
    ThreadStackReserve.c
    UserAddressLayout.c
    WorkingSetWatch.c
    WorkingSetWatchRecords.c
    StackOverflow.c
    SuspendedPageWriter.c
    StackProbe.c
    UserStackGuard.c
    SystemInfo.c
    SystemProcessAccess.c
    SystemProcessCounters.c
    SystemProcessProtection.c
    SystemProcessExtension.c
    SystemProcessNames.c
    SystemTimeAtBoot.c
    Timer.c
    UserHiveLinks.c
    UserProcessImageAccess.c
    ViewCommitCharge.c
    Wow64ProcessParameters.c
    precomp.h)

if(ARCH STREQUAL "i386" OR ARCH STREQUAL "amd64")
    list(APPEND SOURCE
        NtContinue.c
        RtlInitializeContext.c
        UserModeException.c)
endif()

if(ARCH STREQUAL "i386")
    add_asm_files(ntdll_apitest_asm
        ../crt/i386/setjmp_helper.s
        i386/NtContinue.S
        i386/NtCreateThread.S
    )
elseif(ARCH STREQUAL "amd64")
    list(APPEND SOURCE ExceptionXState.c LdrScp.c NullGsSelector.c RtlLookupFunctionEntryIndirect.c RtlRestoreContextConsolidate.c RtlVirtualUnwindEpilog.c RtlVirtualUnwindFragment.c RtlVirtualUnwindTailJump.c SyscallDirectCall.c SyscallStub.c x87Exception.c)
    add_asm_files(ntdll_apitest_asm
        ../crt/amd64/setjmp_helper.s
        amd64/ExceptionXState.S
        amd64/LdrScp.S
        amd64/NtContinue.S
        amd64/NtCreateThread.S
        amd64/DirectCall.S
        amd64/NullGsSelector.S
        amd64/x87Exception.S
    )
elseif(ARCH STREQUAL "arm64")
    list(APPEND SOURCE RtlRestoreContextArm64.c RtlVirtualUnwindEcContext.c)
    add_asm_files(ntdll_apitest_asm arm64/RtlRestoreContext.S)
elseif(ARCH STREQUAL "riscv64")
    list(APPEND SOURCE InstructionCacheMigration.c)
endif()

list(APPEND PCH_SKIP_SOURCE
    NtNotifyChangeKey.c
    RtlWaitOnAddressPriority.c
    testlist.c)

add_rc_deps(testdata.rc ${CMAKE_CURRENT_BINARY_DIR}/load_notifications/load_notifications.dll)
add_rc_deps(testdata.rc ${CMAKE_CURRENT_BINARY_DIR}/empty_dll/empty_dll.dll)
add_rc_deps(testdata.rc ${CMAKE_CURRENT_BINARY_DIR}/ldrfwd/ldrfwd_a.dll ${CMAKE_CURRENT_BINARY_DIR}/ldrfwd/ldrfwd_b.dll ${CMAKE_CURRENT_BINARY_DIR}/ldrfwd/ldrfwd_c.dll)
add_rc_deps(testdata.rc ${CMAKE_CURRENT_BINARY_DIR}/ldrinit/ldrinit_a.dll ${CMAKE_CURRENT_BINARY_DIR}/ldrinit/ldrinit_x.dll ${CMAKE_CURRENT_BINARY_DIR}/ldrinit/ldrinit_b.dll ${CMAKE_CURRENT_BINARY_DIR}/ldrinit/ldrinit_c.dll ${CMAKE_CURRENT_BINARY_DIR}/ldrinit/ldrinit_exe.exe)

add_executable(ntdll_apitest
    ${SOURCE}
    ${ntdll_apitest_asm}
    ${PCH_SKIP_SOURCE}
    testdata.rc
    ${CMAKE_CURRENT_BINARY_DIR}/ntdll_apitest.def)

set_target_properties(ntdll_apitest
    PROPERTIES
    ENABLE_EXPORTS TRUE
    DEFINE_SYMBOL "")

target_link_libraries(ntdll_apitest ntdll_crt_test_lib rtl_test_lib wine uuid ${PSEH_LIB})
set_module_type(ntdll_apitest win32cui)
add_importlibs(ntdll_apitest netapi32 msvcrt advapi32 kernel32 ntdll)
add_pch(ntdll_apitest precomp.h "${PCH_SKIP_SOURCE}")
add_dependencies(ntdll_apitest load_notifications empty_dll ldrfwd_a ldrfwd_b ldrfwd_c ldrinit_a ldrinit_x ldrinit_b ldrinit_c ldrinit_exe)

add_rostests_file(TARGET ntdll_apitest)
add_rostests_file(TARGET ntdll_apitest SUBDIR testdata)

# Keep the emulation regressions runnable independently of unrelated NTDLL
# imports in the umbrella executable. Use the same test sources and assertions.
add_executable(emulation_apitest EXCLUDE_FROM_ALL
    arm64_chpe.c wow64_startup.c Wow64AddressLimit.c Wow64Transition.c LdrFindResource_U.c LdrLoadDll.c ResourceFile.c emulation.rc emulation_testlist.c)
if(ARCH STREQUAL "i386" OR ARCH STREQUAL "amd64")
    add_asm_files(emulation_apitest_asm ${ARCH}/NtContinue.S)
    target_sources(emulation_apitest PRIVATE NtContinue.c UserModeException.c ${emulation_apitest_asm})
elseif(ARCH STREQUAL "arm64")
    add_asm_files(emulation_apitest_asm arm64/RtlRestoreContext.S)
    target_sources(emulation_apitest PRIVATE RtlRestoreContextArm64.c ${emulation_apitest_asm})
endif()
target_link_libraries(emulation_apitest wine ${PSEH_LIB})
set_module_type(emulation_apitest win32cui)
add_importlibs(emulation_apitest msvcrt advapi32 kernel32 ntdll)

add_executable(alpc_apitest ${ALPC_SOURCE} alpc_testlist.c)
target_link_libraries(alpc_apitest wine ${PSEH_LIB})
set_module_type(alpc_apitest win32cui)
add_importlibs(alpc_apitest advapi32 msvcrt kernel32 ntdll)
add_pch(alpc_apitest precomp.h alpc_testlist.c)
add_rostests_file(TARGET alpc_apitest)
# These are empty files
add_rostests_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/ntdll_apitest.exe.local" SUBDIR testdata)
add_rostests_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/shell32.dll" SUBDIR testdata)
# add_rostests_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/test.dll" SUBDIR testdata)
add_rostests_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/ntdlltest.manifest" SUBDIR testdata)
add_rostests_file(FILE "${CMAKE_CURRENT_SOURCE_DIR}/fil1.txt" SUBDIR testdata)

# Convenience target for running from IDE
if(MSVC_IDE)
    set(NTDLL_APITEST_DATADIR $<TARGET_FILE_DIR:ntdll_apitest>/testdata/)
    add_custom_command(TARGET ntdll_apitest
                       POST_BUILD
                       COMMAND "${CMAKE_COMMAND}" -E make_directory ${NTDLL_APITEST_DATADIR}
                       COMMAND "${CMAKE_COMMAND}" -E copy $<TARGET_FILE:ntdll_apitest> ${NTDLL_APITEST_DATADIR}
                       COMMAND "${CMAKE_COMMAND}" -E copy ntdll_apitest.exe.local ${NTDLL_APITEST_DATADIR}
                       COMMAND "${CMAKE_COMMAND}" -E copy shell32.dll ${NTDLL_APITEST_DATADIR}
                       COMMAND "${CMAKE_COMMAND}" -E copy test.dll ${NTDLL_APITEST_DATADIR}
                       COMMAND "${CMAKE_COMMAND}" -E copy ntdlltest.manifest ${NTDLL_APITEST_DATADIR}
                       COMMAND "${CMAKE_COMMAND}" -E copy fil1.txt ${NTDLL_APITEST_DATADIR}
                       WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
endif()
