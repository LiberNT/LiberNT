
#define STANDALONE
#include <apitest.h>

extern void func_LsaLookupMemory(void);
extern void func_TraceCallback(void);
extern void func_TraceClassDelivery(void);
extern void func_BcdStoreAccess(void);
extern void func_SamHiveAccess(void);
extern void func_AddMandatoryAce(void);
extern void func_ControlServiceEx(void);
extern void func_CopySid(void);
extern void func_FileSecurityOwner(void);
extern void func_RedistributableFileOwner(void);
extern void func_CreateProcessAsUserOwner(void);
extern void func_CreateProcessAsUserToken(void);
extern void func_CreateProcessWithLogon(void);
extern void func_CreateProcessWithToken(void);
extern void func_CreateProcessWithTokenChild(void);
extern void func_CreateService(void);
extern void func_CryptCreateHash(void);
extern void func_CryptSvc(void);
extern void func_DssSessionKeys(void);
extern void func_DuplicateTokenEx(void);
extern void func_EnableTraceEx(void);
extern void func_EnumerateTraceGuidsEx(void);
extern void func_EventLogDefaults(void);
extern void func_EventSource(void);
extern void func_eventlog_supp(void);
extern void func_Hash(void);
extern void func_HKEY_CLASSES_ROOT(void);
extern void func_ImportKeySalt(void);
extern void func_InitiateShutdown(void);
extern void func_ImpersonateRestricted(void);
extern void func_IntegrityLabels(void);
extern void func_ServiceWinsta(void);
extern void func_LogonSession(void);
extern void func_LogonSessionEnd(void);
extern void func_TokenLogonSid(void);
extern void func_LogonUserExEx(void);
extern void func_LogonUserGroups(void);
extern void func_LogonUserNetwork(void);
extern void func_IsTextUnicode(void);
extern void func_SystemFunction004(void);
extern void func_SystemFunction005(void);
extern void func_TimeZoneEffectiveYears(void);
extern void func_LocalSystemPrivileges(void);
extern void func_LockServiceDatabase(void);
extern void func_TokenDefaultDacl(void);
extern void func_LookupAccountName(void);
extern void func_ServiceAccountName(void);
extern void func_LookupAccountSid(void);
extern void func_MachineGuid(void);
extern void func_MsdtcKey(void);
extern void func_MaximumAllowedServiceAccess(void);
extern void func_NotifyBootConfigStatus(void);
extern void func_WindowsVersionValues(void);
extern void func_OpenTrace(void);
extern void func_KernelLogger(void);
extern void func_PrivilegeNames(void);
extern void func_QueryServiceConfig(void);
extern void func_QueryServiceConfig2(void);
extern void func_QueryServiceSidType(void);
extern void func_RegCreateKeyBackupRestore(void);
extern void func_RegCreateKeyEx(void);
extern void func_RegCreateKeyTransacted(void);
extern void func_RegDeleteKeyTransacted(void);
extern void func_RegDamagedHive(void);
extern void func_RegDisablePredefinedCache(void);
extern void func_RegEnumKey(void);
extern void func_RegEnumValueW(void);
extern void func_RegFlushKey(void);
extern void func_RegCreateKeyLink(void);
extern void func_RegNotifyThreadAgnostic(void);
extern void func_RegNotifyThreadExit(void);
extern void func_RegLoadAppKey(void);
extern void func_RegLoadMUIString(void);
extern void func_RegOpenKeyExW(void);
extern void func_RegOpenKeyTransacted(void);
extern void func_RegOverridePredefKey(void);
extern void func_RegQueryInfoKey(void);
extern void func_PerfData(void);
extern void func_RegGetValue(void);
extern void func_RegQueryValueExW(void);
extern void func_RegRenameKeySaved(void);
extern void func_RegSetValueEx(void);
extern void func_RegUserView(void);
extern void func_RestrictedTokenUser(void);
extern void func_RtlEncryptMemory(void);
extern void func_SaferIdentifyLevel(void);
extern void func_SaferLevels(void);
extern void func_SaferRules(void);
extern void func_SeclogonCaller(void);
extern void func_SetSecurityClosedFolder(void);
extern void func_SecurityInheritance(void);
extern void func_SetSecurityInfoAcl(void);
extern void func_ServiceArgs(void);
extern void func_ServiceControlDuringStart(void);
extern void func_ServiceProcessAccess(void);
extern void func_ServiceProcessIsolation(void);
extern void func_ServiceControlPipe(void);
extern void func_ServiceCrash(void);
extern void func_ServiceDependents(void);
extern void func_ServiceDriverStart(void);
extern void func_ServiceDriverStatus(void);
extern void func_ServiceInitialStatus(void);
extern void func_ServiceLongArgs(void);
extern void func_ServiceDelayedStart(void);
extern void func_ServiceDisplay(void);
extern void func_LsaAccountRights(void);
extern void func_LsaLookupPolicy(void);
extern void func_LsaPipeSecurity(void);
extern void func_LsaPipeSecurityChild(void);
extern void func_LsaPolicyAccess(void);
extern void func_SechostExports(void);
extern void func_WmiInstanceName(void);
extern void func_WmiOpenBlock(void);
extern void func_ServiceEnv(void);
extern void func_ServiceRegistryState(void);
extern void func_ServiceRemovalNotify(void);
extern void func_ServiceRequiredPrivileges(void);
extern void func_TriggerInfo(void);
extern void func_WaitChain(void);
extern void func_ServiceNetwork(void);
extern void func_ServiceManagerObjectSecurity(void);
extern void func_ServiceObjectSecurity(void);
extern void func_ServicePowerSetting(void);
extern void func_ServiceStartTogether(void);
extern void func_StartServiceCtrlDispatcher(void);
extern void func_TokenBnoIsolation(void);
extern void func_TokenLinkedToken(void);
extern void func_TraceEvents(void);
extern void func_TraceGuids(void);
extern void func_UserHiveAccess(void);

extern void func_AuditPolicy(void);
extern void func_DefaultEnvironment(void);
extern void func_EventAccess(void);
extern void func_InstallTraceGuids(void);
extern void func_ServiceDynamic(void);
extern void func_ServiceWait(void);
extern void func_TraceEnable(void);
extern void func_TraceQueryInformation(void);
extern void func_CredProtect(void);
extern void func_SddlNullAcl(void);
extern void func_SddlObjectAce(void);
extern void func_SetSecurityInfoKey(void);
extern void func_TokenRegLsaAppMgmt(void);
const struct test winetest_testlist[] =
{
    { "LsaLookupMemory", func_LsaLookupMemory },
    { "TraceCallback", func_TraceCallback },
    { "TraceClassDelivery", func_TraceClassDelivery },
    { "BcdStoreAccess", func_BcdStoreAccess },
    { "SamHiveAccess", func_SamHiveAccess },
    { "AddMandatoryAce", func_AddMandatoryAce },
    { "ControlServiceEx", func_ControlServiceEx },
    { "CopySid", func_CopySid },
    { "FileSecurityOwner", func_FileSecurityOwner },
    { "RedistributableFileOwner", func_RedistributableFileOwner },
    { "CreateProcessAsUserOwner", func_CreateProcessAsUserOwner },
    { "CreateProcessAsUserToken", func_CreateProcessAsUserToken },
    { "CreateProcessWithLogon", func_CreateProcessWithLogon },
    { "CreateProcessWithToken", func_CreateProcessWithToken },
    { "CreateProcessWithTokenChild", func_CreateProcessWithTokenChild },
    { "CreateService", func_CreateService },
    { "CryptCreateHash", func_CryptCreateHash },
    { "CryptSvc", func_CryptSvc },
    { "DssSessionKeys", func_DssSessionKeys },
    { "DuplicateTokenEx", func_DuplicateTokenEx },
    { "EnableTraceEx", func_EnableTraceEx },
    { "EnumerateTraceGuidsEx", func_EnumerateTraceGuidsEx },
    { "EventLogDefaults", func_EventLogDefaults },
    { "EventSource", func_EventSource },
    { "eventlog_supp", func_eventlog_supp },
    { "Hash", func_Hash },
    { "HKEY_CLASSES_ROOT", func_HKEY_CLASSES_ROOT },
    { "ImportKeySalt", func_ImportKeySalt },
    { "InitiateShutdown", func_InitiateShutdown },
    { "ImpersonateRestricted", func_ImpersonateRestricted },
    { "IntegrityLabels", func_IntegrityLabels },
    { "ServiceWinsta", func_ServiceWinsta },
    { "LogonSession", func_LogonSession },
    { "LogonSessionEnd", func_LogonSessionEnd },
    { "TokenLogonSid", func_TokenLogonSid },
    { "LogonUserExEx", func_LogonUserExEx },
    { "LogonUserGroups", func_LogonUserGroups },
    { "LogonUserNetwork", func_LogonUserNetwork },
    { "IsTextUnicode" , func_IsTextUnicode },
    { "SystemFunction004", func_SystemFunction004 },
    { "SystemFunction005", func_SystemFunction005 },
    { "TimeZoneEffectiveYears", func_TimeZoneEffectiveYears },
    { "TokenDefaultDacl", func_TokenDefaultDacl },
    { "LocalSystemPrivileges", func_LocalSystemPrivileges },
    { "LockServiceDatabase" , func_LockServiceDatabase },
    { "LookupAccountName", func_LookupAccountName },
    { "ServiceAccountName", func_ServiceAccountName },
    { "LookupAccountSid", func_LookupAccountSid },
    { "MachineGuid", func_MachineGuid },
    { "MsdtcKey", func_MsdtcKey },
    { "MaximumAllowedServiceAccess", func_MaximumAllowedServiceAccess },
    { "NotifyBootConfigStatus", func_NotifyBootConfigStatus },
    { "WindowsVersionValues", func_WindowsVersionValues },
    { "OpenTrace", func_OpenTrace },
    { "KernelLogger", func_KernelLogger },
    { "PrivilegeNames", func_PrivilegeNames },
    { "QueryServiceConfig", func_QueryServiceConfig },
    { "QueryServiceConfig2", func_QueryServiceConfig2 },
    { "QueryServiceSidType", func_QueryServiceSidType },
    { "RegCreateKeyBackupRestore", func_RegCreateKeyBackupRestore },
    { "RegCreateKeyEx", func_RegCreateKeyEx },
    { "RegCreateKeyTransacted", func_RegCreateKeyTransacted },
    { "RegDeleteKeyTransacted", func_RegDeleteKeyTransacted },
    { "RegDamagedHive", func_RegDamagedHive },
    { "RegDisablePredefinedCache", func_RegDisablePredefinedCache },
    { "RegEnumKey", func_RegEnumKey },
    { "RegEnumValueW", func_RegEnumValueW },
    { "RegFlushKey", func_RegFlushKey },
    { "RegCreateKeyLink", func_RegCreateKeyLink },
    { "RegNotifyThreadAgnostic", func_RegNotifyThreadAgnostic },
    { "RegNotifyThreadExit", func_RegNotifyThreadExit },
    { "RegLoadAppKey", func_RegLoadAppKey },
    { "RegLoadMUIString", func_RegLoadMUIString },
    { "RegQueryInfoKey", func_RegQueryInfoKey },
    { "RegOpenKeyExW", func_RegOpenKeyExW },
    { "RegOpenKeyTransacted", func_RegOpenKeyTransacted },
    { "RegOverridePredefKey", func_RegOverridePredefKey },
    { "PerfData", func_PerfData },
    { "RegGetValue", func_RegGetValue },
    { "RegQueryValueExW", func_RegQueryValueExW },
    { "RegRenameKeySaved", func_RegRenameKeySaved },
    { "RegSetValueEx", func_RegSetValueEx },
    { "RegUserView", func_RegUserView },
    { "RestrictedTokenUser", func_RestrictedTokenUser },
    { "RtlEncryptMemory", func_RtlEncryptMemory },
    { "SaferIdentifyLevel", func_SaferIdentifyLevel },
    { "SaferLevels", func_SaferLevels },
    { "SaferRules", func_SaferRules },
    { "SeclogonCaller", func_SeclogonCaller },
    { "SetSecurityClosedFolder", func_SetSecurityClosedFolder },
    { "SecurityInheritance", func_SecurityInheritance },
    { "SetSecurityInfoAcl", func_SetSecurityInfoAcl },
    { "ServiceArgs", func_ServiceArgs },
    { "ServiceControlDuringStart", func_ServiceControlDuringStart },
    { "ServiceProcessAccess", func_ServiceProcessAccess },
    { "ServiceProcessIsolation", func_ServiceProcessIsolation },
    { "ServiceControlPipe", func_ServiceControlPipe },
    { "ServiceCrash", func_ServiceCrash },
    { "ServiceDependents", func_ServiceDependents },
    { "ServiceDriverStart", func_ServiceDriverStart },
    { "ServiceDriverStatus", func_ServiceDriverStatus },
    { "ServiceInitialStatus", func_ServiceInitialStatus },
    { "ServiceLongArgs", func_ServiceLongArgs },
    { "ServiceDelayedStart", func_ServiceDelayedStart },
    { "ServiceDisplay", func_ServiceDisplay },
    { "LsaAccountRights", func_LsaAccountRights },
    { "LsaLookupPolicy", func_LsaLookupPolicy },
    { "LsaPipeSecurity", func_LsaPipeSecurity },
    { "LsaPipeSecurityChild", func_LsaPipeSecurityChild },
    { "LsaPolicyAccess", func_LsaPolicyAccess },
    { "SechostExports", func_SechostExports },
    { "WmiInstanceName", func_WmiInstanceName },
    { "WmiOpenBlock", func_WmiOpenBlock },
    { "ServiceEnv", func_ServiceEnv },
    { "ServiceRegistryState", func_ServiceRegistryState },
    { "ServiceRemovalNotify", func_ServiceRemovalNotify },
    { "ServiceRequiredPrivileges", func_ServiceRequiredPrivileges },
    { "TriggerInfo", func_TriggerInfo },
    { "WaitChain", func_WaitChain },
    { "ServiceNetwork", func_ServiceNetwork },
    { "ServiceManagerObjectSecurity", func_ServiceManagerObjectSecurity },
    { "ServiceObjectSecurity", func_ServiceObjectSecurity },
    { "ServicePowerSetting", func_ServicePowerSetting },
    { "ServiceStartTogether", func_ServiceStartTogether },
    { "StartServiceCtrlDispatcher", func_StartServiceCtrlDispatcher },
    { "TokenBnoIsolation", func_TokenBnoIsolation },
    { "TokenLinkedToken", func_TokenLinkedToken },
    { "TraceEvents", func_TraceEvents },
    { "TraceGuids", func_TraceGuids },
    { "UserHiveAccess", func_UserHiveAccess },
    { "AuditPolicy", func_AuditPolicy },
    { "DefaultEnvironment", func_DefaultEnvironment },
    { "EventAccess", func_EventAccess },
    { "InstallTraceGuids", func_InstallTraceGuids },
    { "ServiceDynamic", func_ServiceDynamic },
    { "ServiceWait", func_ServiceWait },
    { "TraceEnable", func_TraceEnable },
    { "TraceQueryInformation", func_TraceQueryInformation },
    { "CredProtect", func_CredProtect },
    { "SddlNullAcl", func_SddlNullAcl },
    { "SddlObjectAce", func_SddlObjectAce },
    { "SetSecurityInfoKey", func_SetSecurityInfoKey },
    { "TokenRegLsaAppMgmt", func_TokenRegLsaAppMgmt },
    { 0, 0 }
};
