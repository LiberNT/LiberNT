@ stdcall DsAddSidHistoryA(ptr long str str str ptr str str)
@ stdcall DsAddSidHistoryW(ptr long wstr wstr wstr ptr wstr wstr)
@ stdcall DsBindA(str str ptr)
@ stdcall DsBindW(wstr wstr ptr)
@ stdcall DsBindWithCredA(str str ptr ptr)
@ stdcall DsBindWithCredW(wstr wstr ptr ptr)
@ stdcall DsBindWithSpnA(str str ptr str ptr)
@ stdcall DsBindWithSpnW(wstr wstr ptr wstr ptr)
@ stdcall DsClientMakeSpnForTargetServerA(str str ptr ptr)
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
@ stdcall DsFreeDomainControllerInfoA(long long ptr)
@ stdcall DsFreeDomainControllerInfoW(long long ptr)
@ stdcall DsFreeNameResultA(ptr)
@ stdcall DsFreeNameResultW(ptr)
@ stdcall DsFreePasswordCredentials(ptr)
@ stdcall DsFreeSchemaGuidMapA(ptr)
@ stdcall DsFreeSchemaGuidMapW(ptr)
@ stdcall DsFreeSpnArrayA(long ptr)
@ stdcall DsFreeSpnArrayW(long ptr)
@ stdcall DsGetDomainControllerInfoA(ptr str long ptr ptr)
@ stdcall DsGetDomainControllerInfoW(ptr wstr long ptr ptr)
@ stdcall DsGetRdnW(ptr ptr ptr ptr ptr ptr)
@ stdcall DsGetSpnA(long str str long long ptr ptr ptr ptr)
@ stdcall DsGetSpnW(long wstr wstr long long ptr ptr ptr ptr)
@ stdcall DsInheritSecurityIdentityA(ptr long str str)
@ stdcall DsInheritSecurityIdentityW(ptr long wstr wstr)
@ stub DsIsMangledDnA
@ stub DsIsMangledDnW
@ stub DsIsMangledRdnValueA
@ stub DsIsMangledRdnValueW
@ stdcall DsListDomainsInSiteA(ptr str ptr)
@ stdcall DsListDomainsInSiteW(ptr wstr ptr)
@ stdcall DsListInfoForServerA(ptr str ptr)
@ stdcall DsListInfoForServerW(ptr wstr ptr)
@ stdcall DsListRolesA(ptr ptr)
@ stdcall DsListRolesW(ptr ptr)
@ stdcall DsListServersForDomainInSiteA(ptr str str ptr)
@ stdcall DsListServersForDomainInSiteW(ptr wstr wstr ptr)
@ stdcall DsListServersInSiteA(ptr str ptr)
@ stdcall DsListServersInSiteW(ptr wstr ptr)
@ stdcall DsListSitesA(ptr ptr)
@ stdcall DsListSitesW(ptr ptr)
@ stub DsLogEntry
@ stdcall DsMakePasswordCredentialsA(str str str ptr)
@ stdcall DsMakePasswordCredentialsW(wstr wstr wstr ptr)
@ stdcall DsMakeSpnA(str str str long str ptr ptr)
@ stdcall DsMakeSpnW(wstr wstr wstr long wstr ptr ptr)
@ stdcall DsMapSchemaGuidsA(ptr long ptr ptr)
@ stdcall DsMapSchemaGuidsW(ptr long ptr ptr)
@ stub DsQuoteRdnValueA
@ stub DsQuoteRdnValueW
@ stdcall DsRemoveDsDomainA(ptr ptr)
@ stdcall DsRemoveDsDomainW(ptr ptr)
@ stdcall DsRemoveDsServerA(ptr ptr ptr ptr long)
@ stdcall DsRemoveDsServerW(ptr ptr ptr ptr long)
@ stdcall DsReplicaAddA(ptr str str str str ptr long)
@ stdcall DsReplicaAddW(ptr wstr wstr wstr wstr ptr long)
@ stdcall DsReplicaConsistencyCheck(ptr long long)
@ stdcall DsReplicaDelA(ptr str str long)
@ stdcall DsReplicaDelW(ptr wstr wstr long)
@ stub DsReplicaFreeInfo
@ stdcall DsReplicaGetInfo2W(ptr long wstr ptr wstr wstr long long ptr)
@ stdcall DsReplicaGetInfoW(ptr long wstr ptr ptr)
@ stdcall DsReplicaModifyA(ptr str ptr str str ptr long long long)
@ stdcall DsReplicaModifyW(ptr wstr ptr wstr wstr ptr long long long)
@ stdcall DsReplicaSyncA(ptr str ptr long)
@ stdcall DsReplicaSyncAllA(ptr str long ptr ptr ptr)
@ stdcall DsReplicaSyncAllW(ptr wstr long ptr ptr ptr)
@ stdcall DsReplicaSyncW(ptr wstr ptr long)
@ stdcall DsReplicaUpdateRefsA(ptr str str ptr long)
@ stdcall DsReplicaUpdateRefsW(ptr wstr wstr ptr long)
@ stdcall DsReplicaVerifyObjectsA(ptr str ptr long)
@ stdcall DsReplicaVerifyObjectsW(ptr wstr ptr long)
@ stdcall DsServerRegisterSpnA(long str str)
@ stdcall DsServerRegisterSpnW(long wstr wstr)
@ stdcall DsUnBindA(ptr)
@ stdcall DsUnBindW(ptr)
@ stub DsUnquoteRdnValueA
@ stub DsUnquoteRdnValueW
@ stdcall DsWriteAccountSpnA(ptr long str long ptr)
@ stdcall DsWriteAccountSpnW(ptr long wstr long ptr)
@ stub DsaopBind
@ stub DsaopBindWithCred
@ stub DsaopBindWithSpn
@ stub DsaopExecuteScript
@ stub DsaopPrepareScript
@ stub DsaopUnBind
