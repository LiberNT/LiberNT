@ stub DsAddSidHistoryA
@ stub DsAddSidHistoryW
@ stdcall DsBindA(str str ptr)
@ stdcall DsBindW(wstr wstr ptr)
@ stub DsBindWithCredA
@ stub DsBindWithCredW
@ stub DsBindWithSpnA
@ stub DsBindWithSpnW
@ stub DsClientMakeSpnForTargetServerA
@ stdcall DsClientMakeSpnForTargetServerW(wstr wstr ptr ptr)
@ stdcall DsCrackNamesA(ptr long long long long ptr ptr)
@ stdcall DsCrackNamesW(ptr long long long long ptr ptr)
@ stdcall DsCrackSpn2A(ptr long ptr ptr ptr ptr ptr ptr ptr)
@ stdcall DsCrackSpn2W(ptr long ptr ptr ptr ptr ptr ptr ptr)
@ stub DsCrackSpn3W
@ stdcall DsCrackSpnA(str ptr ptr ptr ptr ptr ptr ptr)
@ stdcall DsCrackSpnW(wstr ptr ptr ptr ptr ptr ptr ptr)
@ stub DsCrackUnquotedMangledRdnA
@ stub DsCrackUnquotedMangledRdnW
@ stub DsFreeDomainControllerInfoA
@ stub DsFreeDomainControllerInfoW
@ stdcall DsFreeNameResultA(ptr)
@ stdcall DsFreeNameResultW(ptr)
@ stdcall DsFreePasswordCredentials(ptr)
@ stub DsFreeSchemaGuidMapA
@ stub DsFreeSchemaGuidMapW
@ stub DsFreeSpnArrayA
@ stub DsFreeSpnArrayW
@ stub DsGetDomainControllerInfoA
@ stub DsGetDomainControllerInfoW
@ stdcall DsGetRdnW(ptr ptr ptr ptr ptr ptr)
@ stdcall DsGetSpnA(long str str long long ptr ptr ptr ptr)
@ stub DsGetSpnW
@ stub DsInheritSecurityIdentityA
@ stub DsInheritSecurityIdentityW
@ stub DsIsMangledDnA
@ stub DsIsMangledDnW
@ stub DsIsMangledRdnValueA
@ stub DsIsMangledRdnValueW
@ stub DsListDomainsInSiteA
@ stub DsListDomainsInSiteW
@ stub DsListInfoForServerA
@ stub DsListInfoForServerW
@ stub DsListRolesA
@ stub DsListRolesW
@ stub DsListServersForDomainInSiteA
@ stub DsListServersForDomainInSiteW
@ stub DsListServersInSiteA
@ stub DsListServersInSiteW
@ stub DsListSitesA
@ stub DsListSitesW
@ stub DsLogEntry
@ stdcall DsMakePasswordCredentialsA(str str str ptr)
@ stdcall DsMakePasswordCredentialsW(wstr wstr wstr ptr)
@ stdcall DsMakeSpnA(str str str long str ptr ptr)
@ stdcall DsMakeSpnW(wstr wstr wstr long wstr ptr ptr)
@ stub DsMapSchemaGuidsA
@ stub DsMapSchemaGuidsW
@ stub DsQuoteRdnValueA
@ stub DsQuoteRdnValueW
@ stub DsRemoveDsDomainA
@ stub DsRemoveDsDomainW
@ stub DsRemoveDsServerA
@ stub DsRemoveDsServerW
@ stub DsReplicaAddA
@ stub DsReplicaAddW
@ stub DsReplicaConsistencyCheck
@ stub DsReplicaDelA
@ stub DsReplicaDelW
@ stub DsReplicaFreeInfo
@ stub DsReplicaGetInfo2W
@ stub DsReplicaGetInfoW
@ stub DsReplicaModifyA
@ stub DsReplicaModifyW
@ stub DsReplicaSyncA
@ stub DsReplicaSyncAllA
@ stub DsReplicaSyncAllW
@ stub DsReplicaSyncW
@ stub DsReplicaUpdateRefsA
@ stub DsReplicaUpdateRefsW
@ stub DsReplicaVerifyObjectsA
@ stub DsReplicaVerifyObjectsW
@ stdcall DsServerRegisterSpnA(long str str)
@ stdcall DsServerRegisterSpnW(long wstr wstr)
@ stdcall DsUnBindA(ptr)
@ stdcall DsUnBindW(ptr)
@ stub DsUnquoteRdnValueA
@ stub DsUnquoteRdnValueW
@ stub DsWriteAccountSpnA
@ stub DsWriteAccountSpnW
@ stub DsaopBind
@ stub DsaopBindWithCred
@ stub DsaopBindWithSpn
@ stub DsaopExecuteScript
@ stub DsaopPrepareScript
@ stub DsaopUnBind
