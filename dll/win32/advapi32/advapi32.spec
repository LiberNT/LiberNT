1 stdcall I_ScGetCurrentGroupStateW(ptr wstr ptr)
@ stdcall -version=0x502 A_SHAFinal(ptr ptr)
@ stdcall -version=0x600+ A_SHAFinal(ptr ptr) ntdll.A_SHAFinal
@ stdcall -version=0x502 A_SHAInit(ptr)
@ stdcall -version=0x600+ A_SHAInit(ptr) ntdll.A_SHAInit
@ stdcall -version=0x502 A_SHAUpdate(ptr ptr long)
@ stdcall -version=0x600+ A_SHAUpdate(ptr ptr long) ntdll.A_SHAUpdate
@ stdcall AbortSystemShutdownA(ptr)
@ stdcall AbortSystemShutdownW(ptr)
@ stdcall -thunk AccessCheck(ptr long long ptr ptr ptr ptr ptr) kernelbase.AccessCheck
@ stdcall AccessCheckAndAuditAlarmA(str ptr str str ptr long ptr long ptr ptr ptr)
@ stdcall -thunk AccessCheckAndAuditAlarmW(wstr ptr wstr wstr ptr long ptr long ptr ptr ptr) kernelbase.AccessCheckAndAuditAlarmW
@ stdcall -thunk AccessCheckByType(ptr ptr long long ptr long ptr ptr ptr ptr ptr) kernelbase.AccessCheckByType
@ stdcall AccessCheckByTypeAndAuditAlarmA(str ptr str str ptr ptr long long long ptr long ptr long ptr ptr ptr)
@ stdcall AccessCheckByTypeAndAuditAlarmW(wstr ptr wstr wstr ptr ptr long long long ptr long ptr long ptr ptr ptr)
@ stdcall -thunk AccessCheckByTypeResultList(ptr ptr long long ptr long ptr ptr ptr ptr ptr) kernelbase.AccessCheckByTypeResultList
@ stdcall AccessCheckByTypeResultListAndAuditAlarmA(str ptr str str ptr long long long long ptr long ptr long ptr ptr ptr)
@ stdcall AccessCheckByTypeResultListAndAuditAlarmByHandleA(str ptr ptr str str ptr long long long long ptr long ptr long ptr ptr ptr)
@ stdcall AccessCheckByTypeResultListAndAuditAlarmByHandleW(wstr ptr ptr wstr wstr ptr long long long long ptr long ptr long ptr ptr ptr)
@ stdcall AccessCheckByTypeResultListAndAuditAlarmW(wstr ptr wstr wstr ptr long long long long ptr long ptr long ptr ptr ptr)
@ stdcall -thunk AddAccessAllowedAce(ptr long long ptr) kernelbase.AddAccessAllowedAce
@ stdcall -thunk AddAccessAllowedAceEx(ptr long long long ptr) kernelbase.AddAccessAllowedAceEx
@ stdcall -thunk AddAccessAllowedObjectAce(ptr long long long ptr ptr ptr) kernelbase.AddAccessAllowedObjectAce
@ stdcall -thunk AddAccessDeniedAce(ptr long long ptr) kernelbase.AddAccessDeniedAce
@ stdcall -thunk AddAccessDeniedAceEx(ptr long long long ptr) kernelbase.AddAccessDeniedAceEx
@ stdcall -thunk AddAccessDeniedObjectAce(ptr long long long ptr ptr ptr) kernelbase.AddAccessDeniedObjectAce
@ stdcall -thunk AddAce(ptr long long ptr long) kernelbase.AddAce
@ stdcall -thunk AddAuditAccessAce(ptr long long ptr long long) kernelbase.AddAuditAccessAce
@ stdcall -thunk AddAuditAccessAceEx(ptr long long long ptr long long) kernelbase.AddAuditAccessAceEx
@ stdcall -thunk AddAuditAccessObjectAce(ptr long long long ptr ptr ptr long long) kernelbase.AddAuditAccessObjectAce
@ stdcall -version=0x602+ AddConditionalAce(ptr long long long long ptr wstr ptr)
@ stdcall -version=0x600+ AddMandatoryAce(ptr long long long ptr) kernelbase.AddMandatoryAce
@ stdcall AddUsersToEncryptedFile(wstr ptr)
@ stdcall -thunk AdjustTokenGroups(long long ptr long ptr ptr) kernelbase.AdjustTokenGroups
@ stdcall -thunk AdjustTokenPrivileges(long long ptr long ptr ptr) kernelbase.AdjustTokenPrivileges
@ stdcall -thunk AllocateAndInitializeSid(ptr long long long long long long long long long ptr) kernelbase.AllocateAndInitializeSid
@ stdcall -thunk AllocateLocallyUniqueId(ptr) kernelbase.AllocateLocallyUniqueId
@ stdcall -thunk AreAllAccessesGranted(long long) kernelbase.AreAllAccessesGranted
@ stdcall -thunk AreAnyAccessesGranted(long long) kernelbase.AreAnyAccessesGranted
@ stdcall -version=0x600+ AuditComputeEffectivePolicyBySid(ptr ptr long ptr) sechost.AuditComputeEffectivePolicyBySid
@ stdcall -version=0x600+ AuditEnumerateCategories(ptr ptr) sechost.AuditEnumerateCategories
@ stdcall -version=0x600+ AuditEnumeratePerUserPolicy(ptr) sechost.AuditEnumeratePerUserPolicy
@ stdcall -version=0x600+ AuditEnumerateSubCategories(ptr long ptr ptr) sechost.AuditEnumerateSubCategories
@ stdcall -version=0x600+ AuditFree(ptr) sechost.AuditFree
@ stdcall -version=0x600+ AuditLookupCategoryNameW(ptr ptr) sechost.AuditLookupCategoryNameW
@ stdcall -version=0x600+ AuditLookupSubCategoryNameW(ptr ptr) sechost.AuditLookupSubCategoryNameW
@ stdcall -version=0x600+ AuditQueryGlobalSaclW(wstr ptr) sechost.AuditQueryGlobalSaclW
@ stdcall -version=0x600+ AuditQueryPerUserPolicy(ptr ptr long ptr) sechost.AuditQueryPerUserPolicy
@ stdcall -version=0x600+ AuditQuerySecurity(long ptr) sechost.AuditQuerySecurity
@ stdcall -version=0x600+ AuditQuerySystemPolicy(ptr long ptr) sechost.AuditQuerySystemPolicy
@ stdcall -version=0x600+ AuditSetGlobalSaclW(wstr ptr) sechost.AuditSetGlobalSaclW
@ stdcall -version=0x600+ AuditSetPerUserPolicy(ptr ptr long) sechost.AuditSetPerUserPolicy
@ stdcall -version=0x600+ AuditSetSecurity(long ptr) sechost.AuditSetSecurity
@ stdcall -version=0x600+ AuditSetSystemPolicy(ptr long) sechost.AuditSetSystemPolicy
@ stdcall BackupEventLogA(long str)
@ stdcall BackupEventLogW(long wstr)
@ stdcall BuildExplicitAccessWithNameA(ptr str long long long)
@ stdcall BuildExplicitAccessWithNameW(ptr wstr long long long)
@ stdcall BuildImpersonateExplicitAccessWithNameA(ptr str ptr long long long)
@ stdcall BuildImpersonateExplicitAccessWithNameW(ptr wstr ptr long long long)
@ stdcall BuildImpersonateTrusteeA(ptr ptr)
@ stdcall BuildImpersonateTrusteeW(ptr ptr)
@ stdcall BuildSecurityDescriptorA(ptr ptr long ptr long ptr ptr ptr ptr)
@ stdcall BuildSecurityDescriptorW(ptr ptr long ptr long ptr ptr ptr ptr)
@ stdcall BuildTrusteeWithNameA(ptr str)
@ stdcall BuildTrusteeWithNameW(ptr wstr)
@ stdcall BuildTrusteeWithObjectsAndNameA(ptr ptr long str str str)
@ stdcall BuildTrusteeWithObjectsAndNameW(ptr ptr long wstr wstr wstr)
@ stdcall BuildTrusteeWithObjectsAndSidA(ptr ptr ptr ptr ptr)
@ stdcall BuildTrusteeWithObjectsAndSidW(ptr ptr ptr ptr ptr)
@ stdcall BuildTrusteeWithSidA(ptr ptr)
@ stdcall BuildTrusteeWithSidW(ptr ptr)
@ stub CancelOverlappedAccess
@ stdcall ChangeServiceConfig2A(long long ptr)
@ stdcall ChangeServiceConfig2W(long long ptr)
@ stdcall ChangeServiceConfigA(long long long long wstr str ptr str str str str)
@ stdcall ChangeServiceConfigW(long long long long wstr wstr ptr wstr wstr wstr wstr)
@ stdcall -thunk CheckTokenMembership(long ptr ptr) kernelbase.CheckTokenMembership
@ stdcall ClearEventLogA(long str)
@ stdcall ClearEventLogW(long wstr)
@ stub CloseCodeAuthzLevel
@ stdcall CloseEncryptedFileRaw(ptr)
@ stdcall CloseEventLog(long)
@ stdcall CloseServiceHandle(long)
@ stdcall CloseThreadWaitChainSession(ptr)
@ stdcall CloseTrace(int64)
@ stdcall CommandLineFromMsiDescriptor(wstr ptr ptr)
@ stub ComputeAccessTokenFromCodeAuthzLevel
@ stdcall ControlService(long long ptr)
@ stdcall -version=0x600+ ControlServiceExA(long long long ptr)
@ stdcall -version=0x600+ ControlServiceExW(long long long ptr)
@ stdcall -version=0x502 ControlTraceA(double str ptr long) ntdll.EtwControlTraceA
@ stdcall -version=0x600+ ControlTraceA(double str ptr long) EtwControlTraceA
@ stdcall -version=0x502 ControlTraceW(double wstr ptr long) ntdll.EtwControlTraceW
@ stdcall -version=0x600+ ControlTraceW(double wstr ptr long) EtwControlTraceW
@ stub ConvertAccessToSecurityDescriptorA
@ stub ConvertAccessToSecurityDescriptorW
@ stub ConvertSDToStringSDRootDomainA
@ stub ConvertSDToStringSDRootDomainW
@ stub ConvertSecurityDescriptorToAccessA
@ stub ConvertSecurityDescriptorToAccessNamedA #ConvertSecurityDescriptorToAccessA
@ stub ConvertSecurityDescriptorToAccessNamedW #ConvertSecurityDescriptorToAccessW
@ stub ConvertSecurityDescriptorToAccessW
@ stdcall ConvertSecurityDescriptorToStringSecurityDescriptorA(ptr long long ptr ptr)
@ stdcall -thunk ConvertSecurityDescriptorToStringSecurityDescriptorW(ptr long long ptr ptr) sechost.ConvertSecurityDescriptorToStringSecurityDescriptorW
@ stdcall ConvertSidToStringSidA(ptr ptr)
@ stdcall -thunk ConvertSidToStringSidW(ptr ptr) sechost.ConvertSidToStringSidW
@ stub ConvertStringSDToSDDomainA
@ stub ConvertStringSDToSDDomainW
@ stub ConvertStringSDToSDRootDomainA
@ stub ConvertStringSDToSDRootDomainW
@ stdcall ConvertStringSecurityDescriptorToSecurityDescriptorA(str long ptr ptr)
@ stdcall -thunk ConvertStringSecurityDescriptorToSecurityDescriptorW(wstr long ptr ptr) sechost.ConvertStringSecurityDescriptorToSecurityDescriptorW
@ stdcall ConvertStringSidToSidA(ptr ptr)
@ stdcall -thunk ConvertStringSidToSidW(wstr ptr) sechost.ConvertStringSidToSidW
@ stdcall -thunk ConvertToAutoInheritPrivateObjectSecurity(ptr ptr ptr ptr long ptr) kernelbase.ConvertToAutoInheritPrivateObjectSecurity
@ stdcall -thunk CopySid(long ptr ptr) kernelbase.CopySid
@ stub CreateCodeAuthzLevel
@ stdcall -thunk CreatePrivateObjectSecurity(ptr ptr ptr long long ptr) kernelbase.CreatePrivateObjectSecurity
@ stdcall -thunk CreatePrivateObjectSecurityEx(ptr ptr ptr ptr long long ptr ptr) kernelbase.CreatePrivateObjectSecurityEx
@ stdcall -thunk CreatePrivateObjectSecurityWithMultipleInheritance(ptr ptr ptr ptr long long long ptr ptr) kernelbase.CreatePrivateObjectSecurityWithMultipleInheritance
@ stdcall CreateProcessAsUserA(long str str ptr ptr long long ptr str ptr ptr)
@ stdcall CreateProcessAsUserW(long str str ptr ptr long long ptr str ptr ptr)
@ stdcall CreateProcessWithLogonW(wstr wstr wstr long wstr wstr long ptr wstr ptr ptr)
@ stdcall CreateProcessWithTokenW(ptr long wstr wstr long ptr wstr ptr ptr)
@ stdcall -thunk CreateRestrictedToken(long long long ptr long ptr long ptr ptr) kernelbase.CreateRestrictedToken
@ stdcall CreateServiceA(long str str long long long long str str ptr str str str)
@ stdcall CreateServiceW(long wstr wstr long long long long wstr wstr ptr wstr wstr wstr)
@ stdcall CreateTraceInstanceId(ptr ptr) ntdll.EtwCreateTraceInstanceId
@ stdcall -thunk CreateWellKnownSid(long ptr ptr ptr) kernelbase.CreateWellKnownSid
@ stdcall CredDeleteA(str long long)
@ stdcall CredDeleteW(wstr long long)
@ stdcall CredEnumerateA(str long ptr ptr)
@ stdcall CredEnumerateW(wstr long ptr ptr)
@ stdcall CredFindBestCredentialA(str long long ptr)
@ stdcall CredFindBestCredentialW(wstr long long ptr)
@ stdcall CredFree(ptr)
@ stdcall CredGetSessionTypes(long ptr)
@ stdcall CredGetTargetInfoA(str long ptr)
@ stdcall CredGetTargetInfoW(wstr long ptr)
@ stdcall CredIsMarshaledCredentialA(str)
@ stdcall CredIsProtectedA(str ptr)
@ stdcall CredIsProtectedW(wstr ptr)
@ stdcall CredIsMarshaledCredentialW(wstr)
@ stdcall CredMarshalCredentialA(long ptr str)
@ stdcall CredMarshalCredentialW(long ptr wstr)
@ stub CredProfileLoaded
@ stdcall CredReadA(str long long ptr)
@ stdcall CredReadDomainCredentialsA(ptr long ptr ptr)
@ stdcall CredReadDomainCredentialsW(ptr long ptr ptr)
@ stdcall CredProtectA(long str long ptr ptr ptr)
@ stdcall CredProtectW(long wstr long ptr ptr ptr)
@ stdcall CredReadW(wstr long long ptr)
@ stdcall CredRenameA(str str long long)
@ stdcall CredRenameW(wstr wstr long long)
@ stdcall CredUnmarshalCredentialA(str ptr ptr)
@ stdcall CredUnmarshalCredentialW(wstr ptr ptr)
@ stdcall CredUnprotectA(long str long ptr ptr)
@ stdcall CredUnprotectW(long wstr long ptr ptr)
@ stdcall CredWriteA(ptr long)
@ stdcall CredWriteDomainCredentialsA(ptr ptr long)
@ stdcall CredWriteDomainCredentialsW(ptr ptr long)
@ stdcall CredWriteW(ptr long)
@ stub CredpConvertCredential
@ stub CredpConvertTargetInfo
@ stub CredpDecodeCredential
@ stub CredpEncodeCredential
@ stdcall CryptAcquireContextA(ptr str str long long)
@ stdcall CryptAcquireContextW(ptr wstr wstr long long)
@ stdcall CryptContextAddRef(long ptr long)
@ stdcall CryptCreateHash(long long long long ptr)
@ stdcall CryptDecrypt(long long long long ptr ptr)
@ stdcall CryptDeriveKey(long long long long ptr)
@ stdcall CryptDestroyHash(long)
@ stdcall CryptDestroyKey(long)
@ stdcall CryptDuplicateHash(long ptr long ptr)
@ stdcall CryptDuplicateKey(long ptr long ptr)
@ stdcall CryptEncrypt(long long long long ptr ptr long)
@ stdcall CryptEnumProviderTypesA(long ptr long ptr ptr ptr)
@ stdcall CryptEnumProviderTypesW(long ptr long ptr ptr ptr)
@ stdcall CryptEnumProvidersA(long ptr long ptr ptr ptr)
@ stdcall CryptEnumProvidersW(long ptr long ptr ptr ptr)
@ stdcall CryptExportKey(long long long long ptr ptr)
@ stdcall CryptGenKey(long long long ptr)
@ stdcall CryptGenRandom(long long ptr)
@ stdcall CryptGetDefaultProviderA(long ptr long ptr ptr)
@ stdcall CryptGetDefaultProviderW(long ptr long ptr ptr)
@ stdcall CryptGetHashParam(long long ptr ptr long)
@ stdcall CryptGetKeyParam(long long ptr ptr long)
@ stdcall CryptGetProvParam(long long ptr ptr long)
@ stdcall CryptGetUserKey(long long ptr)
@ stdcall CryptHashData(long ptr long long)
@ stdcall CryptHashSessionKey(long long long)
@ stdcall CryptImportKey(long ptr long long long ptr)
@ stdcall CryptReleaseContext(long long)
@ stdcall CryptSetHashParam(long long ptr long)
@ stdcall CryptSetKeyParam(long long ptr long)
@ stdcall CryptSetProvParam(long long ptr long)
@ stdcall CryptSetProviderA(str long)
@ stdcall CryptSetProviderExA(str long ptr long)
@ stdcall CryptSetProviderExW(wstr long ptr long)
@ stdcall CryptSetProviderW(wstr long)
@ stdcall CryptSignHashA(long long ptr long ptr ptr)
@ stdcall CryptSignHashW(long long ptr long ptr ptr)
@ stdcall CryptVerifySignatureA(long ptr long long ptr long)
@ stdcall CryptVerifySignatureW(long ptr long long ptr long)
@ stdcall DecryptFileA(str long)
@ stdcall DecryptFileW(wstr long)
@ stdcall -thunk DeleteAce(ptr long) kernelbase.DeleteAce
@ stdcall DeleteService(long)
@ stdcall DeregisterEventSource(long)
@ stdcall -thunk DestroyPrivateObjectSecurity(ptr) kernelbase.DestroyPrivateObjectSecurity
@ stub DuplicateEncryptionInfoFile
@ stdcall -thunk DuplicateToken(long long ptr) kernelbase.DuplicateToken
@ stdcall -thunk DuplicateTokenEx(long long ptr long long ptr) kernelbase.DuplicateTokenEx
@ stdcall ElfBackupEventLogFileA(long ptr)
@ stdcall ElfBackupEventLogFileW(long ptr)
@ stdcall ElfChangeNotify(long long)
@ stdcall ElfClearEventLogFileA(long ptr)
@ stdcall ElfClearEventLogFileW(long ptr)
@ stdcall ElfCloseEventLog(long)
@ stdcall ElfDeregisterEventSource(long)
@ stdcall ElfFlushEventLog(long)
@ stdcall ElfNumberOfRecords(long ptr)
@ stdcall ElfOldestRecord(long ptr)
@ stdcall ElfOpenBackupEventLogA(ptr ptr ptr)
@ stdcall ElfOpenBackupEventLogW(ptr ptr ptr)
@ stdcall ElfOpenEventLogA(ptr ptr ptr)
@ stdcall ElfOpenEventLogW(ptr ptr ptr)
@ stdcall ElfReadEventLogA(long long long ptr long ptr ptr)
@ stdcall ElfReadEventLogW(long long long ptr long ptr ptr)
@ stdcall ElfRegisterEventSourceA(ptr ptr ptr)
@ stdcall ElfRegisterEventSourceW(ptr ptr ptr)
@ stdcall ElfReportEventA(long long long long ptr long long ptr ptr long ptr ptr)
@ stdcall ElfReportEventAndSourceW(long long ptr long long long ptr ptr long long ptr ptr long ptr ptr)
@ stdcall ElfReportEventW(long long long long ptr long long ptr ptr long ptr ptr)
@ stdcall -version=0x502 EnableTrace(long long long ptr double) ntdll.EtwEnableTrace
@ stdcall -version=0x600+ EnableTrace(long long long ptr double) EtwEnableTrace
@ stdcall -version=0x600+ EnableTraceEx(ptr ptr int64 long long int64 int64 long ptr)
@ stdcall -version=0x601+ EnableTraceEx2(int64 ptr long long int64 int64 long ptr)
@ stdcall EncryptFileA(str)
@ stdcall EncryptFileW(wstr)
@ stub EncryptedFileKeyInfo
@ stdcall EncryptionDisable(wstr long)
@ stdcall EnumDependentServicesA(long long ptr long ptr ptr)
@ stdcall EnumDependentServicesW(long long ptr long ptr ptr)
@ stdcall EnumServiceGroupW(ptr long long ptr long ptr ptr ptr wstr)
@ stdcall -thunk EnumDynamicTimeZoneInformation(long ptr) kernelbase.EnumDynamicTimeZoneInformation
@ stdcall EnumServicesStatusA(long long long ptr long ptr ptr ptr)
@ stdcall EnumServicesStatusExA(long long long long ptr long ptr ptr ptr str)
@ stdcall EnumServicesStatusExW(long long long long ptr long ptr ptr ptr wstr)
@ stdcall EnumServicesStatusW(long long long ptr long ptr ptr ptr)
@ stdcall -version=0x502 EnumerateTraceGuids(ptr long ptr) ntdll.EtwEnumerateTraceGuids
@ stdcall -version=0x600+ EnumerateTraceGuids(ptr long ptr)
@ stdcall -thunk -version=0x600+ EnumerateTraceGuidsEx(long ptr long ptr long ptr) sechost.EnumerateTraceGuidsEx
@ stdcall -thunk EqualDomainSid(ptr ptr ptr) kernelbase.EqualDomainSid
@ stdcall -thunk EqualPrefixSid(ptr ptr) kernelbase.EqualPrefixSid
@ stdcall -thunk EqualSid(ptr ptr) kernelbase.EqualSid
@ stdcall -version=0x600+ EventAccessControl(ptr long ptr long long) sechost.EventAccessControl
@ stdcall -version=0x600+ EventAccessQuery(ptr ptr ptr) sechost.EventAccessQuery
@ stdcall -version=0x600+ EventAccessRemove(ptr) sechost.EventAccessRemove
@ stdcall -version=0x600+ EventActivityIdControl(long ptr) ntdll.EtwEventActivityIdControl
@ stdcall -version=0x600+ EventEnabled(int64 ptr) ntdll.EtwEventEnabled
@ stdcall -version=0x600+ EventProviderEnabled(int64 long int64) ntdll.EtwEventProviderEnabled
@ stdcall -version=0x600+ EventRegister(ptr ptr ptr ptr) ntdll.EtwEventRegister
@ stdcall -version=0x600+ EventSetInformation(int64 long ptr long) ntdll.EtwEventSetInformation
@ stdcall -version=0x600+ EventUnregister(int64) ntdll.EtwEventUnregister
@ stdcall -version=0x600+ EventWrite(int64 ptr long ptr) ntdll.EtwEventWrite
@ stdcall -version=0x601+ EventWriteEx(int64 ptr int64 long ptr ptr long ptr) ntdll.EtwEventWriteEx
@ stdcall -version=0x600+ EventWriteString(int64 long int64 wstr) ntdll.EtwEventWriteString
@ stdcall -version=0x600+ EventWriteTransfer(int64 ptr ptr ptr long ptr) ntdll.EtwEventWriteTransfer
@ stdcall FileEncryptionStatusA(str ptr)
@ stdcall FileEncryptionStatusW(wstr ptr)
@ stdcall -thunk FindFirstFreeAce(ptr ptr) kernelbase.FindFirstFreeAce
@ stdcall -version=0x502 FlushTraceA(double str ptr) ntdll.EtwFlushTraceA
@ stdcall -version=0x600+ FlushTraceA(double str ptr) EtwFlushTraceA
@ stdcall -version=0x502 FlushTraceW(double wstr ptr) ntdll.EtwFlushTraceW
@ stdcall -version=0x600+ FlushTraceW(double wstr ptr) EtwFlushTraceW
@ stub FreeEncryptedFileKeyInfo
@ stdcall FreeEncryptionCertificateHashList(ptr)
@ stdcall FreeInheritedFromArray(ptr long ptr)
@ stdcall -thunk FreeSid(ptr) kernelbase.FreeSid
@ stub GetAccessPermissionsForObjectA
@ stub GetAccessPermissionsForObjectW
@ stdcall -thunk GetAce(ptr long ptr) kernelbase.GetAce
@ stdcall -thunk GetAclInformation(ptr ptr long long) kernelbase.GetAclInformation
@ stdcall GetAuditedPermissionsFromAclA(ptr ptr ptr ptr)
@ stdcall GetAuditedPermissionsFromAclW(ptr ptr ptr ptr)
@ stdcall GetCurrentHwProfileA(ptr)
@ stdcall GetCurrentHwProfileW(ptr)
@ stdcall -thunk GetDynamicTimeZoneInformationEffectiveYears(ptr ptr ptr) kernel32.GetDynamicTimeZoneInformationEffectiveYears
@ stdcall GetEffectiveRightsFromAclA(ptr ptr ptr)
@ stdcall GetEffectiveRightsFromAclW(ptr ptr ptr)
@ stdcall GetEventLogInformation(long long ptr long ptr)
@ stdcall GetExplicitEntriesFromAclA(ptr ptr ptr) advapi32.GetExplicitEntriesFromAclW
@ stdcall GetExplicitEntriesFromAclW(ptr ptr ptr)
@ stdcall GetFileSecurityA(str long ptr long ptr)
@ stdcall -thunk GetFileSecurityW(wstr long ptr long ptr) kernelbase.GetFileSecurityW
@ stub GetInformationCodeAuthzLevelW
@ stub GetInformationCodeAuthzPolicyW
@ stdcall GetInheritanceSourceA(str long long long ptr long ptr ptr ptr ptr)
@ stdcall GetInheritanceSourceW(wstr long long long ptr long ptr ptr ptr ptr)
@ stdcall -thunk GetKernelObjectSecurity(long long ptr long ptr) kernelbase.GetKernelObjectSecurity
@ stdcall -thunk GetLengthSid(ptr) kernelbase.GetLengthSid
@ stdcall GetLocalManagedApplicationData(wstr ptr ptr)
@ stdcall GetLocalManagedApplications(long ptr ptr)
@ stdcall GetManagedApplicationCategories(long ptr)
@ stdcall GetManagedApplications(ptr long long ptr ptr)
@ stdcall GetMultipleTrusteeA(ptr)
@ stdcall GetMultipleTrusteeOperationA(ptr)
@ stdcall GetMultipleTrusteeOperationW(ptr)
@ stdcall GetMultipleTrusteeW(ptr)
@ stdcall GetNamedSecurityInfoA(str long long ptr ptr ptr ptr ptr)
@ stdcall GetNamedSecurityInfoExA(str long long str str ptr ptr ptr ptr)
@ stdcall GetNamedSecurityInfoExW(wstr long long wstr wstr ptr ptr ptr ptr)
@ stdcall GetNamedSecurityInfoW(wstr long long ptr ptr ptr ptr ptr)
@ stdcall GetNumberOfEventLogRecords(long ptr)
@ stdcall GetOldestEventLogRecord(long ptr)
@ stub GetOverlappedAccessResults
@ stdcall -thunk GetPrivateObjectSecurity(ptr long ptr long ptr) kernelbase.GetPrivateObjectSecurity
@ stdcall -thunk GetSecurityDescriptorControl(ptr ptr ptr) kernelbase.GetSecurityDescriptorControl
@ stdcall -thunk GetSecurityDescriptorDacl(ptr ptr ptr ptr) kernelbase.GetSecurityDescriptorDacl
@ stdcall -thunk GetSecurityDescriptorGroup(ptr ptr ptr) kernelbase.GetSecurityDescriptorGroup
@ stdcall -thunk GetSecurityDescriptorLength(ptr) kernelbase.GetSecurityDescriptorLength
@ stdcall -thunk GetSecurityDescriptorOwner(ptr ptr ptr) kernelbase.GetSecurityDescriptorOwner
@ stdcall GetSecurityDescriptorRMControl(ptr ptr)
@ stdcall -thunk GetSecurityDescriptorSacl(ptr ptr ptr ptr) kernelbase.GetSecurityDescriptorSacl
@ stdcall GetSecurityInfo(long long long ptr ptr ptr ptr ptr)
@ stdcall GetSecurityInfoExA(long long long str str ptr ptr ptr ptr)
@ stdcall GetSecurityInfoExW(long long long wstr wstr ptr ptr ptr ptr)
@ stdcall GetServiceDisplayNameA(ptr str ptr ptr)
@ stdcall GetServiceDisplayNameW(ptr wstr ptr ptr)
@ stdcall GetServiceKeyNameA(long str ptr ptr)
@ stdcall GetServiceKeyNameW(long wstr ptr ptr)
@ stdcall -thunk GetSidIdentifierAuthority(ptr) kernelbase.GetSidIdentifierAuthority
@ stdcall -thunk GetSidLengthRequired(long) kernelbase.GetSidLengthRequired
@ stdcall -thunk GetSidSubAuthority(ptr long) kernelbase.GetSidSubAuthority
@ stdcall -thunk GetSidSubAuthorityCount(ptr) kernelbase.GetSidSubAuthorityCount
@ stdcall -thunk GetTokenInformation(long long ptr long ptr) kernelbase.GetTokenInformation
@ stdcall GetThreadWaitChain(ptr ptr long long ptr ptr ptr)
@ stdcall GetTraceEnableFlags(double) ntdll.EtwGetTraceEnableFlags
@ stdcall GetTraceEnableLevel(double) ntdll.EtwGetTraceEnableLevel
@ stdcall GetTraceLoggerHandle(ptr) ntdll.EtwGetTraceLoggerHandle
@ stdcall GetTrusteeFormA(ptr)
@ stdcall GetTrusteeFormW(ptr)
@ stdcall GetTrusteeNameA(ptr)
@ stdcall GetTrusteeNameW(ptr)
@ stdcall GetTrusteeTypeA(ptr)
@ stdcall GetTrusteeTypeW(ptr)
@ stdcall GetUserNameA(ptr ptr)
@ stdcall GetUserNameW(ptr ptr)
@ stdcall -thunk GetWindowsAccountDomainSid(ptr ptr ptr) kernelbase.GetWindowsAccountDomainSid
@ stdcall I_QueryTagInformation(ptr long ptr)
@ stdcall I_ScIsSecurityProcess()
@ stdcall I_ScPnPGetServiceName(ptr wstr long)
@ stdcall I_ScSendPnPMessage(ptr long long ptr)
@ stdcall I_ScSendTSMessage(long long long ptr)
@ stdcall I_ScSetServiceBitsA(ptr long long long str)
@ stdcall I_ScSetServiceBitsW(ptr long long long wstr)
@ stdcall I_ScValidatePnpService(wstr wstr ptr)
@ stub IdentifyCodeAuthzLevelW
@ stdcall -thunk ImpersonateAnonymousToken(ptr) kernelbase.ImpersonateAnonymousToken
@ stdcall -thunk ImpersonateLoggedOnUser(long) kernelbase.ImpersonateLoggedOnUser
@ stdcall -thunk ImpersonateNamedPipeClient(long) kernelbase.ImpersonateNamedPipeClient
@ stdcall -thunk ImpersonateSelf(long) kernelbase.ImpersonateSelf
@ stdcall -thunk InitializeAcl(ptr long long) kernelbase.InitializeAcl
@ stdcall -thunk InitializeSecurityDescriptor(ptr long) kernelbase.InitializeSecurityDescriptor
@ stdcall -thunk InitializeSid(ptr ptr long) kernelbase.InitializeSid
@ stdcall InitiateShutdownA(str str long long long)
@ stdcall InitiateShutdownW(wstr wstr long long long)
@ stdcall InitiateSystemShutdownA(str str long long long)
@ stdcall InitiateSystemShutdownExA(str str long long long long)
@ stdcall InitiateSystemShutdownExW(wstr wstr long long long long)
@ stdcall InitiateSystemShutdownW(str str long long long)
@ stdcall InstallApplication(ptr)
@ stdcall IsTextUnicode(ptr long ptr)
@ stdcall -thunk IsTokenRestricted(long) kernelbase.IsTokenRestricted
@ stdcall IsTokenUntrusted(long)
@ stdcall -thunk IsValidAcl(ptr) kernelbase.IsValidAcl
@ stdcall -thunk IsValidSecurityDescriptor(ptr) kernelbase.IsValidSecurityDescriptor
@ stdcall -thunk IsValidSid(ptr) kernelbase.IsValidSid
@ stdcall -thunk IsWellKnownSid(ptr long) kernelbase.IsWellKnownSid
@ stdcall LockServiceDatabase(ptr)
@ stdcall LogonUserA(str str str long long ptr)
@ stdcall LogonUserExA(str str str long long ptr ptr ptr ptr ptr)
@ stdcall LogonUserExExW(wstr wstr wstr long long ptr ptr ptr ptr ptr ptr)
@ stdcall LogonUserExW(wstr wstr wstr long long ptr ptr ptr ptr ptr)
@ stdcall LogonUserW(wstr wstr wstr long long ptr)
@ stdcall LookupAccountNameA(str str ptr ptr ptr ptr ptr)
@ stdcall LookupAccountNameW(wstr wstr ptr ptr ptr ptr ptr)
@ stdcall -version=0x600+ LookupAccountNameLocalA(str ptr ptr ptr ptr ptr)
@ stdcall -version=0x600+ LookupAccountNameLocalW(wstr ptr ptr ptr ptr ptr)
@ stdcall LookupAccountSidA(ptr ptr ptr ptr ptr ptr ptr)
@ stdcall LookupAccountSidW(ptr ptr ptr ptr ptr ptr ptr)
@ stdcall LookupPrivilegeDisplayNameA(str str str ptr ptr)
@ stdcall LookupPrivilegeDisplayNameW(wstr wstr wstr ptr ptr)
@ stdcall LookupPrivilegeNameA(str ptr ptr long)
@ stdcall LookupPrivilegeNameW(wstr ptr ptr long)
@ stdcall LookupPrivilegeValueA(ptr ptr ptr)
@ stdcall LookupPrivilegeValueW(ptr ptr ptr)
@ stdcall LookupSecurityDescriptorPartsA(ptr ptr ptr ptr ptr ptr ptr)
@ stdcall LookupSecurityDescriptorPartsW(ptr ptr ptr ptr ptr ptr ptr)
@ stdcall LsaAddAccountRights(ptr ptr ptr long)
@ stdcall LsaAddPrivilegesToAccount(ptr ptr)
@ stdcall LsaClearAuditLog(ptr)
@ stdcall LsaClose(ptr)
@ stdcall LsaCreateAccount(ptr ptr long ptr)
@ stdcall LsaCreateSecret(ptr ptr long ptr)
@ stdcall LsaCreateTrustedDomain(ptr ptr long ptr)
@ stdcall LsaCreateTrustedDomainEx(ptr ptr ptr long ptr)
@ stdcall LsaDelete(ptr)
@ stdcall LsaDeleteTrustedDomain(ptr ptr)
@ stdcall LsaEnumerateAccountRights(ptr ptr ptr ptr)
@ stdcall LsaEnumerateAccounts(ptr ptr ptr long ptr)
@ stdcall LsaEnumerateAccountsWithUserRight(ptr ptr ptr ptr)
@ stdcall LsaEnumeratePrivileges(ptr ptr ptr long ptr)
@ stdcall LsaEnumeratePrivilegesOfAccount(ptr ptr)
@ stdcall LsaEnumerateTrustedDomains(ptr ptr ptr long ptr)
@ stdcall LsaEnumerateTrustedDomainsEx(ptr ptr ptr long ptr)
@ stdcall LsaFreeMemory(ptr)
@ stdcall LsaGetQuotasForAccount(ptr ptr)
@ stdcall LsaGetRemoteUserName(ptr ptr ptr)
@ stdcall LsaGetSystemAccessAccount(ptr ptr)
@ stdcall LsaGetUserName(ptr ptr)
@ stub LsaICLookupNames
@ stub LsaICLookupNamesWithCreds
@ stub LsaICLookupSids
@ stub LsaICLookupSidsWithCreds
@ stdcall LsaLookupNames2(ptr long long ptr ptr ptr)
@ stdcall LsaLookupNames(ptr long ptr ptr ptr)
@ stdcall LsaLookupPrivilegeDisplayName(ptr ptr ptr ptr)
@ stdcall LsaLookupPrivilegeName(ptr ptr ptr)
@ stdcall LsaLookupPrivilegeValue(ptr ptr ptr)
@ stdcall LsaLookupSids(ptr long ptr ptr ptr)
@ stdcall LsaLookupSids2(ptr long long ptr ptr ptr)
@ stdcall LsaManageSidNameMapping(long ptr ptr)
@ stdcall LsaNtStatusToWinError(long)
@ stdcall LsaOpenAccount(ptr ptr long ptr)
@ stdcall LsaOpenPolicy(ptr ptr long ptr)
@ stdcall LsaOpenPolicySce(ptr ptr long ptr)
@ stdcall LsaOpenSecret(ptr ptr long ptr)
@ stdcall LsaOpenTrustedDomain(ptr ptr long ptr)
@ stdcall LsaOpenTrustedDomainByName(ptr ptr long ptr)
@ stdcall LsaQueryDomainInformationPolicy(ptr long ptr)
@ stdcall LsaQueryForestTrustInformation(ptr ptr ptr)
@ stdcall LsaQueryInfoTrustedDomain(ptr long ptr)
@ stdcall LsaQueryInformationPolicy(ptr long ptr)
@ stdcall LsaQuerySecret(ptr ptr ptr ptr ptr)
@ stdcall LsaQuerySecurityObject(ptr long ptr)
@ stdcall LsaQueryTrustedDomainInfo(ptr ptr long ptr)
@ stdcall LsaQueryTrustedDomainInfoByName(ptr ptr long ptr)
@ stdcall LsaRemoveAccountRights(ptr ptr long ptr long)
@ stdcall LsaRemovePrivilegesFromAccount(ptr long ptr)
@ stdcall LsaRetrievePrivateData(ptr ptr ptr)
@ stdcall LsaSetDomainInformationPolicy(ptr long ptr)
@ stdcall LsaSetForestTrustInformation(ptr ptr ptr long ptr)
@ stdcall LsaSetInformationPolicy(ptr long ptr)
@ stdcall LsaSetInformationTrustedDomain(ptr long ptr)
@ stdcall LsaSetQuotasForAccount(ptr ptr)
@ stdcall LsaSetSecret(ptr ptr ptr)
@ stdcall LsaSetSecurityObject(ptr long ptr)
@ stdcall LsaSetSystemAccessAccount(ptr long)
@ stdcall LsaSetTrustedDomainInfoByName(ptr ptr long ptr)
@ stdcall LsaSetTrustedDomainInformation(ptr ptr long ptr)
@ stdcall LsaStorePrivateData(ptr ptr ptr)
@ stdcall -version=0x502 MD4Final(ptr)
@ stdcall -version=0x600+ MD4Final(ptr) ntdll.MD4Final
@ stdcall -version=0x502 MD4Init(ptr)
@ stdcall -version=0x600+ MD4Init(ptr) ntdll.MD4Init
@ stdcall -version=0x502 MD4Update(ptr ptr long)
@ stdcall -version=0x600+ MD4Update(ptr ptr long) ntdll.MD4Update
@ stdcall -version=0x502 MD5Final(ptr)
@ stdcall -version=0x600+ MD5Final(ptr) ntdll.MD5Final
@ stdcall -version=0x502 MD5Init(ptr)
@ stdcall -version=0x600+ MD5Init(ptr) ntdll.MD5Init
@ stdcall -version=0x502 MD5Update(ptr ptr long)
@ stdcall -version=0x600+ MD5Update(ptr ptr long) ntdll.MD5Update
@ stub MSChapSrvChangePassword2
@ stub MSChapSrvChangePassword
@ stdcall MakeAbsoluteSD2(ptr ptr)
@ stdcall -thunk MakeAbsoluteSD(ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr) kernelbase.MakeAbsoluteSD
@ stdcall -thunk MakeSelfRelativeSD(ptr ptr ptr) kernelbase.MakeSelfRelativeSD
@ stdcall -thunk MapGenericMask(ptr ptr) kernelbase.MapGenericMask
@ stdcall NotifyBootConfigStatus(long)
@ stdcall NotifyChangeEventLog(long long)
@ stdcall -thunk -version=0x600+ NotifyServiceStatusChange(ptr long ptr) sechost.NotifyServiceStatusChange
@ stdcall -thunk -version=0x600+ NotifyServiceStatusChangeA(ptr long ptr) sechost.NotifyServiceStatusChangeA
@ stdcall -thunk NotifyServiceStatusChangeW(ptr long ptr) sechost.NotifyServiceStatusChangeW
@ stdcall ObjectCloseAuditAlarmA(str ptr long)
@ stdcall -thunk ObjectCloseAuditAlarmW(wstr ptr long) kernelbase.ObjectCloseAuditAlarmW
@ stdcall ObjectDeleteAuditAlarmA(str ptr long)
@ stdcall -thunk ObjectDeleteAuditAlarmW(wstr ptr long) kernelbase.ObjectDeleteAuditAlarmW
@ stdcall ObjectOpenAuditAlarmA(str ptr str str ptr long long long ptr long long ptr)
@ stdcall -thunk ObjectOpenAuditAlarmW(wstr ptr wstr wstr ptr long long long ptr long long ptr) kernelbase.ObjectOpenAuditAlarmW
@ stdcall ObjectPrivilegeAuditAlarmA(str ptr long long ptr long)
@ stdcall -thunk ObjectPrivilegeAuditAlarmW(wstr ptr long long ptr long) kernelbase.ObjectPrivilegeAuditAlarmW
@ stdcall OpenBackupEventLogA(str str)
@ stdcall OpenBackupEventLogW(wstr wstr)
@ stdcall OpenEncryptedFileRawA(str long ptr)
@ stdcall OpenEncryptedFileRawW(wstr long ptr)
@ stdcall OpenEventLogA(str str)
@ stdcall OpenEventLogW(wstr wstr)
@ stdcall -thunk OpenProcessToken(long long ptr) kernelbase.OpenProcessToken
@ stdcall OpenSCManagerA(str str long)
@ stdcall OpenSCManagerW(wstr wstr long)
@ stdcall OpenServiceA(long str long)
@ stdcall OpenServiceW(long wstr long)
@ stdcall -thunk OpenThreadToken(long long long ptr) kernelbase.OpenThreadToken
@ stdcall OpenThreadWaitChainSession(long ptr)
@ stdcall -ret64 OpenTraceA(ptr)
@ stdcall -ret64 OpenTraceW(ptr)
@ stdcall -version=0x600+ PerfAddCounters(ptr ptr long)
@ stdcall -version=0x600+ PerfCloseQueryHandle(ptr)
@ stdcall -version=0x600+ PerfCreateInstance(long ptr wstr long) kernelbase.PerfCreateInstance
@ stdcall -version=0x600+ PerfDecrementULongCounterValue(long ptr long long) kernelbase.PerfDecrementULongCounterValue
@ stdcall -version=0x600+ PerfDecrementULongLongCounterValue(long ptr long int64) kernelbase.PerfDecrementULongLongCounterValue
@ stdcall -version=0x600+ PerfDeleteCounters(ptr ptr long)
@ stdcall -version=0x600+ PerfDeleteInstance(long ptr) kernelbase.PerfDeleteInstance
@ stdcall -version=0x600+ PerfEnumerateCounterSet(wstr ptr long ptr)
@ stdcall -version=0x600+ PerfEnumerateCounterSetInstances(wstr ptr ptr long ptr)
@ stdcall -version=0x600+ PerfIncrementULongCounterValue(long ptr long long) kernelbase.PerfIncrementULongCounterValue
@ stdcall -version=0x600+ PerfIncrementULongLongCounterValue(long ptr long int64) kernelbase.PerfIncrementULongLongCounterValue
@ stdcall -version=0x600+ PerfOpenQueryHandle(wstr ptr)
@ stdcall -version=0x600+ PerfQueryCounterData(ptr ptr long ptr)
@ stdcall -version=0x600+ PerfQueryCounterInfo(ptr ptr long ptr)
@ stdcall -version=0x600+ PerfQueryCounterSetRegistrationInfo(wstr ptr long long ptr long ptr)
@ stdcall -version=0x600+ PerfQueryInstance(long ptr wstr long) kernelbase.PerfQueryInstance
@ stdcall -version=0x600+ PerfSetCounterRefValue(long ptr long ptr) kernelbase.PerfSetCounterRefValue
@ stdcall -version=0x600+ PerfSetCounterSetInfo(long ptr long) kernelbase.PerfSetCounterSetInfo
@ stdcall -version=0x600+ PerfSetULongCounterValue(long ptr long long) kernelbase.PerfSetULongCounterValue
@ stdcall -version=0x600+ PerfSetULongLongCounterValue(long ptr long int64) kernelbase.PerfSetULongLongCounterValue
@ stdcall -version=0x600+ PerfStartProvider(ptr ptr ptr) kernelbase.PerfStartProvider
@ stdcall -version=0x600+ PerfStartProviderEx(ptr ptr ptr) kernelbase.PerfStartProviderEx
@ stdcall -version=0x600+ PerfStopProvider(long) kernelbase.PerfStopProvider
@ stdcall -thunk PrivilegeCheck(ptr ptr ptr) kernelbase.PrivilegeCheck
@ stdcall PrivilegedServiceAuditAlarmA(str str long ptr long)
@ stdcall -thunk PrivilegedServiceAuditAlarmW(wstr wstr long ptr long) kernelbase.PrivilegedServiceAuditAlarmW
@ stub ProcessIdleTasks
@ stdcall ProcessTrace(ptr long ptr ptr)
@ stdcall -version=0x502 QueryAllTracesA(ptr long ptr) ntdll.EtwQueryAllTracesA
@ stdcall -version=0x600+ QueryAllTracesA(ptr long ptr) EtwQueryAllTracesA
@ stdcall -version=0x502 QueryAllTracesW(ptr long ptr) ntdll.EtwQueryAllTracesW
@ stdcall -version=0x600+ QueryAllTracesW(ptr long ptr) EtwQueryAllTracesW
@ stdcall QueryRecoveryAgentsOnEncryptedFile(wstr ptr)
@ stdcall QueryServiceConfig2A(long long ptr long ptr)
@ stdcall QueryServiceConfig2W(long long ptr long ptr)
@ stdcall QueryServiceConfigA(long ptr long ptr)
@ stdcall QueryServiceConfigW(long ptr long ptr)
@ stdcall QueryServiceDynamicInformation(ptr long ptr)
@ stdcall QueryServiceLockStatusA(long ptr long ptr)
@ stdcall QueryServiceLockStatusW(long ptr long ptr)
@ stdcall QueryServiceObjectSecurity(long long ptr long ptr)
@ stdcall QueryServiceStatus(long ptr)
@ stdcall QueryServiceStatusEx(long long ptr long ptr)
@ stdcall -version=0x502 QueryTraceA(double str ptr) ntdll.EtwQueryTraceA
@ stdcall -version=0x600+ QueryTraceA(double str ptr) EtwQueryTraceA
@ stdcall -version=0x502 QueryTraceW(double str ptr) ntdll.EtwQueryTraceW
@ stdcall -version=0x600+ QueryTraceW(double str ptr) EtwQueryTraceW
@ stdcall QueryTraceProcessingHandle(int64 long ptr long ptr long ptr)
@ stdcall QueryUsersOnEncryptedFile(wstr ptr)
@ stdcall ReadEncryptedFileRaw(ptr ptr ptr)
@ stdcall ReadEventLogA(long long long ptr long ptr ptr)
@ stdcall ReadEventLogW(long long long ptr long ptr ptr)
@ stdcall -thunk RegCloseKey(long) kernelbase.RegCloseKey
@ stdcall RegConnectRegistryA(str long ptr)
@ stdcall RegConnectRegistryExA(str long long ptr)
@ stdcall RegConnectRegistryExW(wstr long long ptr)
@ stdcall RegConnectRegistryW(wstr long ptr)
@ stdcall -version=0x600+ RegCopyTreeA(ptr str ptr)
@ stdcall -thunk -version=0x600+ RegCopyTreeW(ptr wstr ptr) kernelbase.RegCopyTreeW
@ stdcall RegCreateKeyA(long str ptr)
@ stdcall -thunk RegCreateKeyExA(long str long ptr long long ptr ptr ptr) kernelbase.RegCreateKeyExA
@ stdcall -thunk RegCreateKeyExW(long wstr long ptr long long ptr ptr ptr) kernelbase.RegCreateKeyExW
@ stdcall -version=0x600+ RegCreateKeyTransactedA(long str long ptr long long ptr ptr ptr ptr ptr)
@ stdcall -version=0x600+ RegCreateKeyTransactedW(long wstr long ptr long long ptr ptr ptr ptr ptr)
@ stdcall RegCreateKeyW(long wstr ptr)
@ stdcall RegDeleteKeyA(long str)
@ stdcall -thunk RegDeleteKeyExA(long str long long) kernelbase.RegDeleteKeyExA
@ stdcall -thunk RegDeleteKeyExW(long wstr long long) kernelbase.RegDeleteKeyExW
@ stdcall -thunk -version=0x600+ RegDeleteKeyValueA(long str str) kernelbase.RegDeleteKeyValueA
@ stdcall -thunk -version=0x600+ RegDeleteKeyValueW(long wstr wstr) kernelbase.RegDeleteKeyValueW
@ stdcall RegDeleteKeyW(long wstr)
@ stdcall -version=0x600+ RegDeleteKeyTransactedA(long str long long ptr ptr)
@ stdcall -version=0x600+ RegDeleteKeyTransactedW(long wstr long long ptr ptr)
@ stdcall -thunk -version=0x600+ RegDeleteTreeA(long str) kernelbase.RegDeleteTreeA
@ stdcall -thunk -version=0x600+ RegDeleteTreeW(long wstr) kernelbase.RegDeleteTreeW
@ stdcall -thunk RegDeleteValueA(long str) kernelbase.RegDeleteValueA
@ stdcall -thunk RegDeleteValueW(long wstr) kernelbase.RegDeleteValueW
@ stdcall RegDisablePredefinedCache()
@ stdcall -version=0x600+ RegDisablePredefinedCacheEx()
@ stdcall RegDisableReflectionKey(ptr)
@ stdcall RegEnableReflectionKey(ptr)
@ stdcall RegEnumKeyA(long long ptr long)
@ stdcall -thunk RegEnumKeyExA(long long ptr ptr ptr ptr ptr ptr) kernelbase.RegEnumKeyExA
@ stdcall -thunk RegEnumKeyExW(long long ptr ptr ptr ptr ptr ptr) kernelbase.RegEnumKeyExW
@ stdcall RegEnumKeyW(long long ptr long)
@ stdcall -thunk RegEnumValueA(long long ptr ptr ptr ptr ptr ptr) kernelbase.RegEnumValueA
@ stdcall -thunk RegEnumValueW(long long ptr ptr ptr ptr ptr ptr) kernelbase.RegEnumValueW
@ stdcall -thunk RegFlushKey(long) kernelbase.RegFlushKey
@ stdcall -thunk RegGetKeySecurity(long long ptr ptr) kernelbase.RegGetKeySecurity
@ stdcall -thunk RegGetValueA(long str str long ptr ptr ptr) kernelbase.RegGetValueA
@ stdcall -thunk RegGetValueW(long wstr wstr long ptr ptr ptr) kernelbase.RegGetValueW
@ stdcall -thunk -version=0x600+ RegLoadAppKeyA(str ptr long long long) kernelbase.RegLoadAppKeyA
@ stdcall -thunk -version=0x600+ RegLoadAppKeyW(wstr ptr long long long) kernelbase.RegLoadAppKeyW
@ stdcall -thunk RegLoadKeyA(long str str) kernelbase.RegLoadKeyA
@ stdcall -thunk RegLoadKeyW(long wstr wstr) kernelbase.RegLoadKeyW
@ stdcall -thunk RegNotifyChangeKeyValue(long long long long long) kernelbase.RegNotifyChangeKeyValue
@ stdcall RegOpenCurrentUser(long ptr)
@ stdcall RegOpenKeyA(long str ptr)
@ stdcall -thunk RegOpenKeyExA(long str long long ptr) kernelbase.RegOpenKeyExA
@ stdcall -thunk RegOpenKeyExW(long wstr long long ptr) kernelbase.RegOpenKeyExW
@ stdcall -version=0x600+ RegOpenKeyTransactedA(long str long long ptr ptr ptr)
@ stdcall -version=0x600+ RegOpenKeyTransactedW(long wstr long long ptr ptr ptr)
@ stdcall RegOpenKeyW(long wstr ptr)
@ stdcall -thunk RegOpenUserClassesRoot(ptr long long ptr) kernelbase.RegOpenUserClassesRoot
@ stdcall RegOverridePredefKey(long long)
@ stdcall -thunk RegQueryInfoKeyA(long ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr) kernelbase.RegQueryInfoKeyA
@ stdcall -thunk RegQueryInfoKeyW(long ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr ptr) kernelbase.RegQueryInfoKeyW
@ stdcall RegQueryMultipleValuesA(long ptr long ptr ptr)
@ stdcall RegQueryMultipleValuesW(long ptr long ptr ptr)
@ stdcall RegQueryReflectionKey(ptr ptr)
@ stdcall RegQueryValueA(long str ptr ptr)
@ stdcall -thunk RegQueryValueExA(long str ptr ptr ptr ptr) kernelbase.RegQueryValueExA
@ stdcall -thunk RegQueryValueExW(long wstr ptr ptr ptr ptr) kernelbase.RegQueryValueExW
@ stdcall RegQueryValueW(long wstr ptr ptr)
@ stdcall -version=0x600+ RegRenameKey(long wstr wstr)
@ stdcall RegReplaceKeyA(long str str str)
@ stdcall RegReplaceKeyW(long wstr wstr wstr)
@ stdcall -thunk RegRestoreKeyA(long str long) kernelbase.RegRestoreKeyA
@ stdcall -thunk RegRestoreKeyW(long wstr long) kernelbase.RegRestoreKeyW
@ stdcall RegSaveKeyA(long ptr ptr)
@ stdcall -thunk RegSaveKeyExA(long str ptr long) kernelbase.RegSaveKeyExA
@ stdcall -thunk RegSaveKeyExW(long str ptr long) kernelbase.RegSaveKeyExW
@ stdcall RegSaveKeyW(long ptr ptr)
@ stdcall -thunk RegSetKeySecurity(long long ptr) kernelbase.RegSetKeySecurity
@ stdcall -thunk -version=0x600+ RegSetKeyValueA(long str str long ptr long) kernelbase.RegSetKeyValueA
@ stdcall -thunk -version=0x600+ RegSetKeyValueW(long wstr wstr long ptr long) kernelbase.RegSetKeyValueW
@ stdcall RegSetValueA(long str long ptr long)
@ stdcall -thunk RegSetValueExA(long str long long ptr long) kernelbase.RegSetValueExA
@ stdcall -thunk RegSetValueExW(long wstr long long ptr long) kernelbase.RegSetValueExW
@ stdcall RegSetValueW(long wstr long ptr long)
@ stdcall -thunk RegUnLoadKeyA(long str) kernelbase.RegUnLoadKeyA
@ stdcall -thunk RegUnLoadKeyW(long wstr) kernelbase.RegUnLoadKeyW
@ stdcall RegisterEventSourceA(ptr ptr)
@ stdcall RegisterEventSourceW(ptr ptr)
@ stub RegisterIdleTask
@ stdcall RegisterServiceCtrlHandlerA(str ptr)
@ stdcall RegisterServiceCtrlHandlerExA(str ptr ptr)
@ stdcall RegisterServiceCtrlHandlerExW(wstr ptr ptr)
@ stdcall RegisterServiceCtrlHandlerW(wstr ptr)
@ stdcall RegisterTraceGuidsA(ptr ptr ptr long ptr str str ptr) ntdll.EtwRegisterTraceGuidsA
@ stdcall RegisterTraceGuidsW(ptr ptr ptr long ptr wstr wstr ptr) ntdll.EtwRegisterTraceGuidsW
@ stdcall RegisterWaitChainCOMCallback(ptr ptr)
@ stdcall RemoveTraceCallback(ptr)
@ stdcall RemoveUsersFromEncryptedFile(wstr ptr)
@ stdcall ReportEventA(long long long long ptr long long str ptr)
@ stdcall ReportEventW(long long long long ptr long long wstr ptr)
@ stdcall -thunk RevertToSelf() kernelbase.RevertToSelf
@ stdcall SaferCloseLevel(ptr)
@ stdcall SaferComputeTokenFromLevel(ptr ptr ptr long ptr)
@ stdcall SaferCreateLevel(long long long ptr ptr)
@ stdcall SaferGetLevelInformation(ptr long ptr long ptr)
@ stdcall SaferGetPolicyInformation(long long long ptr ptr ptr)
@ stdcall SaferIdentifyLevel(long ptr ptr ptr)
@ stdcall SaferRecordEventLogEntry(ptr wstr ptr)
@ stdcall SaferSetLevelInformation(ptr long ptr long)
@ stdcall SaferSetPolicyInformation(long long long ptr ptr)
@ stub SaferiChangeRegistryScope
@ stub SaferiCompareTokenLevels
@ stdcall SaferiIsExecutableFileType(wstr long)
@ stub SaferiPopulateDefaultsInRegistry
@ stub SaferiRecordEventLogEntry
@ stub SaferiReplaceProcessThreadTokens
@ stdcall SaferiSearchMatchingHashRules(long ptr long long ptr ptr)
@ stdcall -thunk SetAclInformation(ptr ptr long long) kernelbase.SetAclInformation
@ stub SetEntriesInAccessListA
@ stub SetEntriesInAccessListW
@ stdcall SetEntriesInAclA(long ptr ptr ptr)
@ stdcall SetEntriesInAclW(long ptr ptr ptr)
@ stub SetEntriesInAuditListA
@ stub SetEntriesInAuditListW
@ stdcall SetFileSecurityA(str long ptr)
@ stdcall -thunk SetFileSecurityW(wstr long ptr) kernelbase.SetFileSecurityW
@ stub SetInformationCodeAuthzLevelW
@ stub SetInformationCodeAuthzPolicyW
@ stdcall -thunk SetKernelObjectSecurity(long long ptr) kernelbase.SetKernelObjectSecurity
@ stdcall SetNamedSecurityInfoA(str long ptr ptr ptr ptr ptr)
@ stub SetNamedSecurityInfoExA
@ stub SetNamedSecurityInfoExW
@ stdcall SetNamedSecurityInfoW(wstr long ptr ptr ptr ptr ptr)
@ stdcall -thunk SetPrivateObjectSecurity(long ptr ptr ptr long) kernelbase.SetPrivateObjectSecurity
@ stdcall -thunk SetPrivateObjectSecurityEx(long ptr ptr long ptr long) kernelbase.SetPrivateObjectSecurityEx
@ stdcall SetSecurityAccessMask(long ptr)
@ stdcall -thunk SetSecurityDescriptorControl(ptr long long) kernelbase.SetSecurityDescriptorControl
@ stdcall -thunk SetSecurityDescriptorDacl(ptr long ptr long) kernelbase.SetSecurityDescriptorDacl
@ stdcall -thunk SetSecurityDescriptorGroup(ptr ptr long) kernelbase.SetSecurityDescriptorGroup
@ stdcall -thunk SetSecurityDescriptorOwner(ptr ptr long) kernelbase.SetSecurityDescriptorOwner
@ stdcall SetSecurityDescriptorRMControl(ptr ptr)
@ stdcall -thunk SetSecurityDescriptorSacl(ptr long ptr long) kernelbase.SetSecurityDescriptorSacl
@ stdcall SetSecurityInfo(long long long ptr ptr ptr ptr)
@ stub SetSecurityInfoExA
@ stub SetSecurityInfoExW
@ stdcall SetServiceBits(long long long long)
@ stdcall SetServiceObjectSecurity(long long ptr)
@ stdcall SetServiceStatus(long long)
@ stdcall -thunk SetThreadToken(ptr ptr) kernelbase.SetThreadToken
@ stdcall -thunk SetTokenInformation(long long ptr long) kernelbase.SetTokenInformation
@ stdcall SetTraceCallback(ptr ptr)
@ stub SetUserFileEncryptionKey
@ stdcall StartServiceA(long long ptr)
@ stdcall StartServiceCtrlDispatcherA(ptr)
@ stdcall StartServiceCtrlDispatcherW(ptr)
@ stdcall StartServiceW(long long ptr)
@ stdcall -version=0x502 StartTraceA(ptr str ptr) ntdll.EtwStartTraceA
@ stdcall -version=0x600+ StartTraceA(ptr str ptr) EtwStartTraceA
@ stdcall -version=0x502 StartTraceW(ptr wstr ptr) ntdll.EtwStartTraceW
@ stdcall -version=0x600+ StartTraceW(ptr wstr ptr) EtwStartTraceW
@ stdcall -version=0x502 StopTraceA(double str ptr) ntdll.EtwStopTraceA
@ stdcall -version=0x600+ StopTraceA(double str ptr) EtwStopTraceA
@ stdcall -version=0x502 StopTraceW(double wstr ptr) ntdll.EtwStopTraceW
@ stdcall -version=0x600+ StopTraceW(double wstr ptr) EtwStopTraceW
@ stdcall SystemFunction001(ptr ptr ptr)
@ stdcall SystemFunction002(ptr ptr ptr)
@ stdcall SystemFunction003(ptr ptr)
@ stdcall SystemFunction004(ptr ptr ptr)
@ stdcall SystemFunction005(ptr ptr ptr)
@ stdcall SystemFunction006(ptr ptr)
@ stdcall SystemFunction007(ptr ptr)
@ stdcall SystemFunction008(ptr ptr ptr)
@ stdcall SystemFunction009(ptr ptr ptr)
@ stdcall SystemFunction010(ptr ptr ptr)
@ stdcall SystemFunction011(ptr ptr ptr) SystemFunction010
@ stdcall SystemFunction012(ptr ptr ptr)
@ stdcall SystemFunction013(ptr ptr ptr)
@ stdcall SystemFunction014(ptr ptr ptr) SystemFunction012
@ stdcall SystemFunction015(ptr ptr ptr) SystemFunction013
@ stdcall SystemFunction016(ptr ptr ptr) SystemFunction012
@ stdcall SystemFunction017(ptr ptr ptr) SystemFunction013
@ stdcall SystemFunction018(ptr ptr ptr) SystemFunction012
@ stdcall SystemFunction019(ptr ptr ptr) SystemFunction013
@ stdcall SystemFunction020(ptr ptr ptr) SystemFunction012
@ stdcall SystemFunction021(ptr ptr ptr) SystemFunction013
@ stdcall SystemFunction022(ptr ptr ptr) SystemFunction012
@ stdcall SystemFunction023(ptr ptr ptr) SystemFunction013
@ stdcall SystemFunction024(ptr ptr ptr)
@ stdcall SystemFunction025(ptr ptr ptr)
@ stdcall SystemFunction026(ptr ptr ptr) SystemFunction024
@ stdcall SystemFunction027(ptr ptr ptr) SystemFunction025
@ stdcall SystemFunction028(long long)
@ stdcall SystemFunction029(long long)
@ stdcall SystemFunction030(ptr ptr)
@ stdcall SystemFunction031(ptr ptr) SystemFunction030
@ stdcall SystemFunction032(ptr ptr)
@ stdcall SystemFunction033(long long)
@ stdcall SystemFunction034(long long)
@ stdcall SystemFunction035(str)
@ stdcall SystemFunction036(ptr long) # RtlGenRandom
@ stdcall SystemFunction040(ptr long long) # RtlEncryptMemory
@ stdcall SystemFunction041(ptr long long) # RtlDecryptMemory
@ stdcall -version=0x502 TraceEvent(double ptr) ntdll.EtwTraceEvent
@ stdcall -version=0x600+ TraceEvent(int64 ptr) ntdll.EtwLogTraceEvent
@ stdcall TraceEventInstance(double ptr ptr ptr) ntdll.EtwTraceEventInstance
@ varargs TraceMessage() ntdll.EtwTraceMessage
@ stdcall TraceMessageVa() ntdll.EtwTraceMessageVa
@ stdcall TreeResetNamedSecurityInfoA(str long long ptr ptr ptr ptr long ptr long ptr)
@ stdcall TreeResetNamedSecurityInfoW(wstr long long ptr ptr ptr ptr long ptr long ptr)
@ stdcall TreeSetNamedSecurityInfoA(str long long ptr ptr ptr ptr long ptr long ptr)
@ stdcall TreeSetNamedSecurityInfoW(wstr long long ptr ptr ptr ptr long ptr long ptr) ntmarta.TreeSetNamedSecurityInfoW
@ stub TrusteeAccessToObjectA
@ stub TrusteeAccessToObjectW
@ stdcall UninstallApplication(wstr long)
@ stdcall UnlockServiceDatabase(ptr)
@ stub UnregisterIdleTask
@ stdcall UnregisterTraceGuids(double) ntdll.EtwUnregisterTraceGuids
@ stdcall -version=0x502 UpdateTraceA(double str ptr) ntdll.EtwUpdateTraceA
@ stdcall -version=0x600+ UpdateTraceA(double str ptr) EtwUpdateTraceA
@ stdcall -version=0x502 UpdateTraceW(double wstr ptr) ntdll.EtwUpdateTraceW
@ stdcall -version=0x600+ UpdateTraceW(double wstr ptr) EtwUpdateTraceW
@ stub WdmWmiServiceMain
@ stdcall WmiCloseBlock(ptr)
@ stub WmiCloseTraceWithCursor
@ stub WmiConvertTimestamp
@ stdcall WmiDevInstToInstanceNameA(ptr long str long)
@ stdcall WmiDevInstToInstanceNameW(ptr long wstr long)
@ stub WmiEnumerateGuids
@ stdcall WmiExecuteMethodA(ptr str long long ptr ptr ptr)
@ stdcall WmiExecuteMethodW(ptr wstr long long ptr ptr ptr)
@ stub WmiFileHandleToInstanceNameA
@ stub WmiFileHandleToInstanceNameW
@ stub WmiFreeBuffer
@ stub WmiGetFirstTraceOffset
@ stub WmiGetNextEvent
@ stub WmiGetTraceHeader
@ stub WmiMofEnumerateResourcesA
@ stub WmiMofEnumerateResourcesW
@ stdcall -version=0x502 WmiNotificationRegistrationA(ptr long ptr long long) ntdll.EtwNotificationRegistrationA
@ stdcall -stub -version=0x600+ WmiNotificationRegistrationA(ptr long ptr long long) # EtwNotificationRegistrationA
@ stdcall -version=0x502 WmiNotificationRegistrationW(ptr long ptr long long) ntdll.EtwNotificationRegistrationW
@ stdcall -stub -version=0x600+ WmiNotificationRegistrationW(ptr long ptr long long) # EtwNotificationRegistrationW
@ stdcall WmiOpenBlock(ptr long ptr)
@ stub WmiOpenTraceWithCursor
@ stub WmiParseTraceEvent
@ stub WmiQueryAllDataA
@ stub WmiQueryAllDataMultipleA
@ stub WmiQueryAllDataMultipleW
@ stdcall WmiQueryAllDataW(ptr ptr ptr)
@ stub WmiQueryGuidInformation
@ stub WmiQuerySingleInstanceA
@ stub WmiQuerySingleInstanceMultipleA
@ stub WmiQuerySingleInstanceMultipleW
@ stdcall WmiQuerySingleInstanceW(ptr wstr ptr ptr)
@ stdcall -version=0x502 WmiReceiveNotificationsA(long long long long) ntdll.EtwReceiveNotificationsA
@ stdcall -stub -version=0x600+ WmiReceiveNotificationsA(long long long long) # EtwReceiveNotificationsA
@ stdcall -version=0x502 WmiReceiveNotificationsW(long long long long) ntdll.EtwReceiveNotificationsW
@ stdcall -stub -version=0x600+ WmiReceiveNotificationsW(long long long long) # EtwReceiveNotificationsW
@ stdcall WmiSetSingleInstanceA(ptr str long long ptr)
@ stdcall WmiSetSingleInstanceW(ptr wstr long long ptr)
@ stdcall WmiSetSingleItemA(ptr str long long long ptr)
@ stdcall WmiSetSingleItemW(ptr wstr long long long ptr)
@ stub Wow64Win32ApiEntry
@ stdcall WriteEncryptedFileRaw(ptr ptr ptr)
@ stdcall -thunk -version=0x600+ RegLoadMUIStringW(ptr wstr wstr long ptr long wstr) kernelbase.RegLoadMUIStringW
@ stdcall -thunk -version=0x600+ RegLoadMUIStringA(ptr str str long ptr long str) kernelbase.RegLoadMUIStringA
1000 stdcall -noname GetServiceRegistryStateKey(ptr long long ptr)
1001 stdcall -noname GetServiceDirectory(ptr long ptr long ptr)
@ stdcall TraceQueryInformation(int64 long ptr long ptr) sechost.TraceQueryInformation
@ stdcall TraceSetInformation(int64 long ptr long) sechost.TraceSetInformation
