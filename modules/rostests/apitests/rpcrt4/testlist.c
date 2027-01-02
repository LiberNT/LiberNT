/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Test list for rpcrt4.dll
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#define STANDALONE
#include <apitest.h>

extern void func_EndpointSecurity(void);
extern void func_AsyncCall(void);
extern void func_BindingCopy(void);
extern void func_CertPrincipal(void);
extern void func_ClientLocal(void);
extern void func_ContextBinding(void);
extern void func_CustomMarshal(void);
extern void func_EmbeddedPointers(void);
extern void func_ErrorRecords(void);
extern void func_GenericHandle(void);
extern void func_HttpChallenge(void);
extern void func_InterfaceGroup(void);
extern void func_InterfaceIid(void);
extern void func_Linger(void);
extern void func_Ndr64Exports(void);
extern void func_ProxyFactory(void);
extern void func_RpcMisc(void);
extern void func_RpcSsAllocate(void);
extern void func_ServerRestart(void);
extern void func_TypePickling(void);

const struct test winetest_testlist[] =
{
    { "EndpointSecurity", func_EndpointSecurity },
    { "AsyncCall", func_AsyncCall },
    { "BindingCopy", func_BindingCopy },
    { "CertPrincipal", func_CertPrincipal },
    { "ClientLocal", func_ClientLocal },
    { "ContextBinding", func_ContextBinding },
    { "CustomMarshal", func_CustomMarshal },
    { "EmbeddedPointers", func_EmbeddedPointers },
    { "ErrorRecords", func_ErrorRecords },
    { "GenericHandle", func_GenericHandle },
    { "HttpChallenge", func_HttpChallenge },
    { "InterfaceGroup", func_InterfaceGroup },
    { "InterfaceIid", func_InterfaceIid },
    { "Linger", func_Linger },
    { "Ndr64Exports", func_Ndr64Exports },
    { "ProxyFactory", func_ProxyFactory },
    { "RpcMisc", func_RpcMisc },
    { "RpcSsAllocate", func_RpcSsAllocate },
    { "ServerRestart", func_ServerRestart },
    { "TypePickling", func_TypePickling },
    { 0, 0 }
};
