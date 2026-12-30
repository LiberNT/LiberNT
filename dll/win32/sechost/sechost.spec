@ stdcall I_ScSetServiceBitsA(ptr long long long str) advapi32.I_ScSetServiceBitsA
@ stdcall I_ScSetServiceBitsW(ptr long long long wstr) advapi32.I_ScSetServiceBitsW
@ stdcall AuditComputeEffectivePolicyBySid(ptr ptr long ptr)
@ stdcall AuditEnumerateCategories(ptr ptr)
@ stdcall AuditEnumeratePerUserPolicy(ptr)
@ stdcall AuditEnumerateSubCategories(ptr long ptr ptr)
@ stdcall AuditFree(ptr)
@ stdcall AuditLookupCategoryNameW(ptr ptr)
@ stdcall AuditLookupSubCategoryNameW(ptr ptr)
@ stdcall AuditQueryGlobalSaclW(wstr ptr)
@ stdcall AuditQueryPerUserPolicy(ptr ptr long ptr)
@ stdcall AuditQuerySecurity(long ptr)
@ stdcall AuditQuerySystemPolicy(ptr long ptr)
@ stdcall AuditSetGlobalSaclW(wstr ptr)
@ stdcall AuditSetPerUserPolicy(ptr ptr long)
@ stdcall AuditSetSecurity(long ptr)
@ stdcall AuditSetSystemPolicy(ptr long)
@ stub BuildSecurityDescriptorForSharingAccess
@ stub BuildSecurityDescriptorForSharingAccessEx
@ stub CapabilityCheck
@ stub CapabilityCheckForSingleSessionSku
@ stdcall ChangeServiceConfig2A(long long ptr) advapi32.ChangeServiceConfig2A
@ stdcall ChangeServiceConfig2W(long long ptr) advapi32.ChangeServiceConfig2W
@ stdcall ChangeServiceConfigA(long long long long str str ptr str str str str) advapi32.ChangeServiceConfigA
@ stdcall ChangeServiceConfigW(long long long long wstr wstr ptr wstr wstr wstr wstr) advapi32.ChangeServiceConfigW
@ stdcall CloseServiceHandle(long) advapi32.CloseServiceHandle
@ stdcall CloseTrace(int64)
@ stdcall ControlService(long long ptr) advapi32.ControlService
@ stdcall ControlServiceExA(long long long ptr) advapi32.ControlServiceExA
@ stdcall ControlServiceExW(long long long ptr) advapi32.ControlServiceExW
@ stdcall ControlTraceA(int64 str ptr long) advapi32.ControlTraceA
@ stdcall ControlTraceW(int64 wstr ptr long) advapi32.ControlTraceW
@ stub ConvertSDToStringSDRootDomainW
@ stdcall ConvertSecurityDescriptorToStringSecurityDescriptorW(ptr long long ptr ptr)
@ stdcall ConvertSidToStringSidW(ptr ptr)
@ stub ConvertStringSDToSDDomainA
@ stub ConvertStringSDToSDDomainW
@ stub ConvertStringSDToSDRootDomainW
@ stdcall ConvertStringSecurityDescriptorToSecurityDescriptorW(wstr long ptr ptr)
@ stdcall ConvertStringSidToSidW(wstr ptr)
@ stdcall CreateServiceA(long str str long long long long str str ptr str str str) advapi32.CreateServiceA
@ stub CreateServiceEx
@ stdcall CreateServiceW(long wstr wstr long long long long wstr wstr ptr wstr wstr wstr) advapi32.CreateServiceW
@ stub CredBackupCredentials
@ stdcall CredDeleteA(str long long) advapi32.CredDeleteA
@ stdcall CredDeleteW(wstr long long) advapi32.CredDeleteW
@ stub CredEncryptAndMarshalBinaryBlob
@ stdcall CredEnumerateA(str long ptr ptr) advapi32.CredEnumerateA
@ stdcall CredEnumerateW(wstr long ptr ptr) advapi32.CredEnumerateW
@ stdcall CredFindBestCredentialA(str long long ptr) advapi32.CredFindBestCredentialA
@ stdcall CredFindBestCredentialW(wstr long long ptr) advapi32.CredFindBestCredentialW
@ stdcall CredFree(ptr) advapi32.CredFree
@ stdcall CredGetSessionTypes(long ptr) advapi32.CredGetSessionTypes
@ stdcall CredGetTargetInfoA(str long ptr) advapi32.CredGetTargetInfoA
@ stdcall CredGetTargetInfoW(wstr long ptr) advapi32.CredGetTargetInfoW
@ stdcall CredIsMarshaledCredentialW(wstr) advapi32.CredIsMarshaledCredentialW
@ stdcall CredIsProtectedA(str ptr) advapi32.CredIsProtectedA
@ stdcall CredIsProtectedW(wstr ptr) advapi32.CredIsProtectedW
@ stdcall CredMarshalCredentialA(long ptr ptr) advapi32.CredMarshalCredentialA
@ stdcall CredMarshalCredentialW(long ptr ptr) advapi32.CredMarshalCredentialW
@ stub CredParseUserNameWithType
@ stub CredProfileLoaded
@ stub CredProfileLoadedEx
@ stub CredProfileUnloaded
@ stdcall CredProtectA(long str long ptr ptr ptr) advapi32.CredProtectA
@ stdcall CredProtectW(long wstr long ptr ptr ptr) advapi32.CredProtectW
@ stdcall CredReadA(str long long ptr) advapi32.CredReadA
@ stub CredReadByTokenHandle
@ stdcall CredReadDomainCredentialsA(ptr long ptr ptr) advapi32.CredReadDomainCredentialsA
@ stdcall CredReadDomainCredentialsW(ptr long ptr ptr) advapi32.CredReadDomainCredentialsW
@ stdcall CredReadW(wstr long long ptr) advapi32.CredReadW
@ stub CredRestoreCredentials
@ stdcall CredUnmarshalCredentialA(str ptr ptr) advapi32.CredUnmarshalCredentialA
@ stdcall CredUnmarshalCredentialW(wstr ptr ptr) advapi32.CredUnmarshalCredentialW
@ stdcall CredUnprotectA(long str long ptr ptr) advapi32.CredUnprotectA
@ stdcall CredUnprotectW(long wstr long ptr ptr) advapi32.CredUnprotectW
@ stdcall CredWriteA(ptr long) advapi32.CredWriteA
@ stdcall CredWriteDomainCredentialsA(ptr ptr long) advapi32.CredWriteDomainCredentialsA
@ stdcall CredWriteDomainCredentialsW(ptr ptr long) advapi32.CredWriteDomainCredentialsW
@ stdcall CredWriteW(ptr long) advapi32.CredWriteW
@ stub CredpConvertCredential
@ stub CredpConvertOneCredentialSize
@ stub CredpConvertTargetInfo
@ stub CredpDecodeCredential
@ stub CredpEncodeCredential
@ stub CredpEncodeSecret
@ stdcall DeleteService(long) advapi32.DeleteService
@ stdcall EnableTraceEx2(int64 ptr long long int64 int64 long ptr) advapi32.EnableTraceEx2
@ stdcall EnumDependentServicesW(long long ptr long ptr ptr) advapi32.EnumDependentServicesW
@ stdcall EnumServicesStatusExW(long long long long ptr long ptr ptr ptr wstr) advapi32.EnumServicesStatusExW
@ stub EnumerateIdentityProviders
@ stdcall EnumerateTraceGuidsEx(long ptr long ptr long ptr)
@ stub EtwQueryRealtimeConsumer
@ stdcall EventAccessControl(ptr long ptr long long)
@ stdcall EventAccessQuery(ptr ptr ptr)
@ stdcall EventAccessRemove(ptr)
@ stdcall FreeTransientObjectSecurityDescriptor(ptr)
@ stub GetDefaultIdentityProvider
@ stub GetIdentityProviderInfoByGUID
@ stub GetIdentityProviderInfoByName
@ stdcall GetServiceDirectory(ptr long ptr long ptr) advapi32.#1001
@ stdcall GetServiceDisplayNameW(ptr wstr ptr ptr) advapi32.GetServiceDisplayNameW
@ stdcall GetServiceKeyNameW(long wstr ptr ptr) advapi32.GetServiceKeyNameW
@ stdcall GetServiceRegistryStateKey(ptr long long ptr) advapi32.#1000
@ stdcall I_QueryTagInformation(ptr long ptr) advapi32.I_QueryTagInformation
@ stub I_RegisterSvchostNotificationCallback
@ stub I_ScBroadcastServiceControlMessage
@ stdcall I_ScIsSecurityProcess() advapi32.I_ScIsSecurityProcess
@ stdcall I_ScPnPGetServiceName(ptr wstr long) advapi32.I_ScPnPGetServiceName
@ stub I_ScQueryServiceConfig
@ stdcall I_ScRegisterDeviceNotification(ptr ptr long)
@ stub I_ScRegisterPreshutdownRestart
@ stub I_ScReparseServiceDatabase
@ stub I_ScRpcBindA
@ stub I_ScRpcBindW
@ stdcall I_ScSendPnPMessage(ptr long long ptr) advapi32.I_ScSendPnPMessage
@ stdcall I_ScSendTSMessage(long long long ptr) advapi32.I_ScSendTSMessage
@ stdcall I_ScUnregisterDeviceNotification(ptr)
@ stub I_ScValidatePnPService
@ stub LocalGetConditionForString
@ stub LocalGetReferencedTokenTypesForCondition
@ stub LocalGetStringForCondition
@ stub LocalRpcBindingCreateWithSecurity
@ stub LocalRpcBindingSetAuthInfoEx
@ stdcall LookupAccountNameLocalA(str ptr ptr ptr ptr ptr) advapi32.LookupAccountNameLocalA
@ stdcall LookupAccountNameLocalW(wstr ptr ptr ptr ptr ptr) advapi32.LookupAccountNameLocalW
@ stdcall LookupAccountSidLocalA(ptr ptr ptr ptr ptr ptr)
@ stdcall LookupAccountSidLocalW(ptr ptr ptr ptr ptr ptr)
@ stdcall LsaAddAccountRights(ptr ptr ptr long) advapi32.LsaAddAccountRights
@ stdcall LsaClose(ptr) advapi32.LsaClose
@ stdcall LsaCreateSecret(ptr ptr long ptr) advapi32.LsaCreateSecret
@ stdcall LsaDelete(ptr) advapi32.LsaDelete
@ stdcall LsaEnumerateAccountRights(ptr ptr ptr ptr) advapi32.LsaEnumerateAccountRights
@ stdcall LsaEnumerateAccountsWithUserRight(ptr ptr ptr ptr) advapi32.LsaEnumerateAccountsWithUserRight
@ stdcall LsaFreeMemory(ptr) advapi32.LsaFreeMemory
@ stub LsaICLookupNames
@ stub LsaICLookupNamesWithCreds
@ stub LsaICLookupSids
@ stub LsaICLookupSidsWithCreds
@ cdecl LsaLookupClose(ptr)
@ cdecl LsaLookupFreeMemory(ptr)
@ cdecl LsaLookupGetDomainInfo(ptr long ptr)
@ stub LsaLookupManageSidNameMapping
@ stdcall LsaLookupNames2(ptr long long ptr ptr ptr) advapi32.LsaLookupNames2
@ cdecl LsaLookupOpenLocalPolicy(ptr long ptr)
@ stdcall LsaLookupSids(ptr long ptr ptr ptr) advapi32.LsaLookupSids
@ stdcall LsaLookupSids2(ptr long long ptr ptr ptr) advapi32.LsaLookupSids2
@ cdecl LsaLookupTranslateNames(ptr long long ptr ptr ptr)
@ cdecl LsaLookupTranslateSids(ptr long ptr ptr ptr)
#@ stub LsaLookupUserAccountType
@ stdcall LsaOpenPolicy(long ptr long long) advapi32.LsaOpenPolicy
@ stdcall LsaOpenSecret(ptr ptr long ptr) advapi32.LsaOpenSecret
@ stdcall LsaQueryInformationPolicy(ptr long ptr) advapi32.LsaQueryInformationPolicy
@ stdcall LsaQuerySecret(ptr ptr ptr ptr ptr) advapi32.LsaQuerySecret
@ stdcall LsaRemoveAccountRights(ptr ptr long ptr long) advapi32.LsaRemoveAccountRights
@ stdcall LsaRetrievePrivateData(ptr ptr ptr) advapi32.LsaRetrievePrivateData
@ stdcall LsaSetInformationPolicy(long long ptr) advapi32.LsaSetInformationPolicy
@ stdcall LsaSetSecret(ptr ptr ptr) advapi32.LsaSetSecret
@ stdcall LsaStorePrivateData(ptr ptr ptr) advapi32.LsaStorePrivateData
@ stdcall NotifyServiceStatusChange(ptr long ptr) NotifyServiceStatusChangeW
@ stdcall NotifyServiceStatusChangeA(ptr long ptr)
@ stdcall NotifyServiceStatusChangeW(ptr long ptr)
@ stdcall OpenSCManagerA(str str long) advapi32.OpenSCManagerA
@ stdcall OpenSCManagerW(wstr wstr long) advapi32.OpenSCManagerW
@ stdcall OpenServiceA(long str long) advapi32.OpenServiceA
@ stdcall OpenServiceW(long wstr long) advapi32.OpenServiceW
@ stdcall -ret64 OpenTraceW(ptr)
@ stdcall ProcessTrace(ptr long ptr ptr)
@ stdcall QueryAllTracesA(ptr long ptr) advapi32.QueryAllTracesA
@ stdcall QueryAllTracesW(ptr long ptr) advapi32.QueryAllTracesW
@ stub QueryLocalUserServiceName
@ stdcall QueryServiceConfig2A(long long ptr long ptr) advapi32.QueryServiceConfig2A
@ stdcall QueryServiceConfig2W(long long ptr long ptr) advapi32.QueryServiceConfig2W
@ stdcall QueryServiceConfigA(long ptr long ptr) advapi32.QueryServiceConfigA
@ stdcall QueryServiceConfigW(long ptr long ptr) advapi32.QueryServiceConfigW
@ stdcall QueryServiceDynamicInformation(ptr long ptr) advapi32.QueryServiceDynamicInformation
@ stdcall QueryServiceObjectSecurity(long long ptr long ptr) advapi32.QueryServiceObjectSecurity
@ stdcall QueryServiceStatus(long ptr) advapi32.QueryServiceStatus
@ stdcall QueryServiceStatusEx(long long ptr long ptr) advapi32.QueryServiceStatusEx
@ stdcall QueryTraceProcessingHandle(int64 long ptr long ptr long ptr) advapi32.QueryTraceProcessingHandle
@ stdcall QueryTransientObjectSecurityDescriptor(long wstr ptr)
@ stub QueryUserServiceName
@ stub QueryUserServiceNameForContext
@ stdcall RegisterServiceCtrlHandlerA(str ptr) advapi32.RegisterServiceCtrlHandlerA
@ stdcall RegisterServiceCtrlHandlerExA(str ptr ptr) advapi32.RegisterServiceCtrlHandlerExA
@ stdcall RegisterServiceCtrlHandlerExW(wstr ptr ptr) advapi32.RegisterServiceCtrlHandlerExW
@ stdcall RegisterServiceCtrlHandlerW(wstr ptr) advapi32.RegisterServiceCtrlHandlerW
@ stdcall RegisterTraceGuidsA(ptr ptr ptr long ptr str str ptr) advapi32.RegisterTraceGuidsA
@ stub ReleaseIdentityProviderEnumContext
@ stdcall RemoveTraceCallback(ptr) advapi32.RemoveTraceCallback
@ stub RpcClientCapabilityCheck
@ stub SetLocalRpcServerInterfaceSecurity
@ stub SetLocalRpcServerProtseqSecurity
@ stdcall SetServiceObjectSecurity(long long ptr) advapi32.SetServiceObjectSecurity
@ stdcall SetServiceStatus(long ptr) advapi32.SetServiceStatus
@ stdcall SetTraceCallback(ptr ptr) advapi32.SetTraceCallback
@ stdcall StartServiceA(long long ptr) advapi32.StartServiceA
@ stdcall StartServiceCtrlDispatcherA(ptr) advapi32.StartServiceCtrlDispatcherA
@ stdcall StartServiceCtrlDispatcherW(ptr) advapi32.StartServiceCtrlDispatcherW
@ stdcall StartServiceW(long long ptr) advapi32.StartServiceW
@ stdcall StartTraceA(ptr str ptr) advapi32.StartTraceA
@ stdcall StartTraceW(ptr wstr ptr) advapi32.StartTraceW
@ stdcall StopTraceW(int64 wstr ptr) advapi32.StopTraceW
@ stdcall SubscribeServiceChangeNotifications(ptr long ptr ptr ptr)
@ stdcall TraceQueryInformation(int64 long ptr long ptr)
@ stdcall TraceSetInformation(int64 long ptr long)
@ stdcall UnsubscribeServiceChangeNotifications(ptr)
@ stdcall WaitServiceState(ptr long long ptr)