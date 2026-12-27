
include_directories(${REACTOS_SOURCE_DIR}/sdk/include/libernt/idl ${CMAKE_CURRENT_BINARY_DIR})
add_rpc_files(client ${REACTOS_SOURCE_DIR}/sdk/include/libernt/idl/seclogon.idl)

list(APPEND SOURCE
    TokenRegLsaAppMgmt.c
    InstallTraceGuids.c
    AuditPolicy.c
    DefaultEnvironment.c
    EventAccess.c
    CredProtect.c
    BcdStoreAccess.c
    SamHiveAccess.c
    AddMandatoryAce.c
    ControlServiceEx.c
    CopySid.c
    FileSecurityOwner.c
    RedistributableFileOwner.c
    CreateProcessAsUserOwner.c
    CreateProcessAsUserToken.c
    CreateProcessWithLogon.c
    CreateProcessWithToken.c
    CreateProcessWithTokenChild.c
    CreateService.c
    CryptCreateHash.c
    CryptSvc.c
    DssSessionKeys.c
    DuplicateTokenEx.c
    EnableTraceEx.c
    EnumerateTraceGuidsEx.c
    LsaAccountRights.c
    LsaLookupPolicy.c
    LsaPipeSecurity.c
    LsaPolicyAccess.c
    SechostExports.c
    WmiInstanceName.c
    ServiceDynamic.c
    ServiceWait.c
    TraceEnable.c
    TraceQueryInformation.c
    TraceCallback.c
    EventLogDefaults.c
    EventSource.c
    eventlog.c
    Hash.c
    HKEY_CLASSES_ROOT.c
    ImportKeySalt.c
    InitiateShutdown.c
    IntegrityLabels.c
    ServiceWinsta.c
    LogonSession.c
    LogonSessionEnd.c
    LogonUserExEx.c
    LogonUserGroups.c
    LogonUserNetwork.c
    IsTextUnicode.c
    LocalSystemPrivileges.c
    LockServiceDatabase.c
    LookupAccountName.c
    LookupAccountSid.c
    TokenLogonSid.c
    MachineGuid.c
    MaximumAllowedServiceAccess.c
    NotifyBootConfigStatus.c
    WindowsVersionValues.c
    OpenTrace.c
    PrivilegeNames.c
    QueryServiceConfig.c
    QueryServiceConfig2.c
    RegCreateKeyBackupRestore.c
    RegCreateKeyEx.c
    RegCreateKeyTransacted.c
    RegDeleteKeyTransacted.c
    RegDamagedHive.c
    RegDisablePredefinedCache.c
    RegEnumKey.c
    RegEnumValueW.c
    RegFlushKey.c
    RegGetValue.c
    RegCreateKeyLink.c
    RegNotifyThreadAgnostic.c
    RegNotifyThreadExit.c
    RegLoadAppKey.c
    RegLoadMUIString.c
    RegOpenKeyExW.c
    RegOpenKeyTransacted.c
    RegOverridePredefKey.c
    RegQueryInfoKey.c
    PerfData.c
    RegQueryValueExW.c
    RegRenameKeySaved.c
    RegSetValueEx.c
    RegUserView.c
    RestrictedTokenUser.c
    RtlEncryptMemory.c
    SaferIdentifyLevel.c
    WaitChain.c
    SaferLevels.c
    SaferRules.c
    SddlNullAcl.c
    SeclogonCaller.c
    SetSecurityClosedFolder.c
    SecurityInheritance.c
    SetSecurityInfoAcl.c
    ServiceArgs.c
    ServiceCrash.c
    ServiceDependents.c
    ServiceDriverStatus.c
    ServiceInitialStatus.c
    ServiceDelayedStart.c
    ServiceControlDuringStart.c
    ServiceProcessAccess.c
    ServiceProcessIsolation.c
    ServiceControlPipe.c
    ServiceDisplay.c
    ServiceEnv.c
    ServiceRegistryState.c
    ServiceRemovalNotify.c
    ServiceNetwork.c
    ServiceManagerObjectSecurity.c
    ServiceObjectSecurity.c
    ServicePowerSetting.c
    ServiceStartTogether.c
    SetSecurityInfoKey.c
    StartServiceCtrlDispatcher.c
    TimeZoneEffectiveYears.c
    TriggerInfo.c
    TokenBnoIsolation.c
    TokenLinkedToken.c
    TraceEvents.c
    TraceGuids.c
    UserHiveAccess.c
    svchlp.c)

list(APPEND PCH_SKIP_SOURCE
    SystemFunction004.c
    testlist.c
    ${CMAKE_CURRENT_BINARY_DIR}/seclogon_c.c)

add_executable(advapi32_apitest
    ${SOURCE}
    ${PCH_SKIP_SOURCE})

target_link_libraries(advapi32_apitest wine ${PSEH_LIB})
set_module_type(advapi32_apitest win32cui)
add_importlibs(advapi32_apitest advapi32 iphlpapi ws2_32 user32 gdi32 netapi32 userenv rpcrt4 secur32 version msvcrt kernel32 ntdll)
add_pch(advapi32_apitest precomp.h "${PCH_SKIP_SOURCE}")
add_rostests_file(TARGET advapi32_apitest)
