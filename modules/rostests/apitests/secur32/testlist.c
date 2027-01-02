#define STANDALONE
#include <apitest.h>

extern void func_BlankPassword(void);
extern void func_AppDllNames(void);
extern void func_CurrentUser(void);
extern void func_LocalGroupsBounds(void);
extern void func_LogonAliasGroups(void);
extern void func_LogonBuffers(void);
extern void func_LogonFailure(void);
extern void func_LogonLocalGroups(void);
extern void func_LogonRights(void);
extern void func_LogonTypes(void);
extern void func_LsaConnection(void);
extern void func_MessageBuffers(void);
extern void func_Negotiate(void);
extern void func_S4ULogon(void);
extern void func_SchannelAlgs(void);
extern void func_SchannelThreads(void);
extern void func_TargetInfo(void);
extern void func_UnboundRequests(void);

const struct test winetest_testlist[] =
{
    { "BlankPassword", func_BlankPassword },
    { "AppDllNames", func_AppDllNames },
    { "CurrentUser", func_CurrentUser },
    { "LocalGroupsBounds", func_LocalGroupsBounds },
    { "LogonAliasGroups", func_LogonAliasGroups },
    { "LogonBuffers", func_LogonBuffers },
    { "LogonFailure", func_LogonFailure },
    { "LogonLocalGroups", func_LogonLocalGroups },
    { "LogonRights", func_LogonRights },
    { "LogonTypes", func_LogonTypes },
    { "LsaConnection", func_LsaConnection },
    { "MessageBuffers", func_MessageBuffers },
    { "Negotiate", func_Negotiate },
    { "S4ULogon", func_S4ULogon },
    { "SchannelAlgs", func_SchannelAlgs },
    { "SchannelThreads", func_SchannelThreads },
    { "TargetInfo", func_TargetInfo },
    { "UnboundRequests", func_UnboundRequests },
    { 0, 0 }
};
