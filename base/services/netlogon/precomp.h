/*
 * PROJECT:     ReactOS NetLogon Service
 * LICENSE:     GPL-2.0+ (https://spdx.org/licenses/GPL-2.0+)
 * PURPOSE:     NetLogon service RPC server
 * COPYRIGHT:   Eric Kohl 2019 <eric.kohl@reactos.org>
 */

#ifndef _NETLOGON_PCH_
#define _NETLOGON_PCH_

#define WIN32_NO_STATUS
#define _INC_WINDOWS
#define COM_NO_WINDOWS_H
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <windef.h>
#include <winbase.h>
#include <winreg.h>
#include <winsvc.h>
#include <lmerr.h>
#include <ntsecapi.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <dsgetdc.h>

#include <netlogon_s.h>

#include <wine/debug.h>

extern HINSTANCE hDllInstance;

RPC_STATUS
StartRpcServer(VOID);

VOID
StopRpcServer(VOID);

DWORD
FindDomainController(
    _In_opt_ PCWSTR DomainName,
    _In_opt_ const GUID *DomainGuid,
    _In_opt_ PCWSTR SiteName,
    _In_ ULONG Flags,
    _Outptr_ PDOMAIN_CONTROLLER_INFOW *DomainControllerInfo);

DWORD
FindOwnSite(
    _Outptr_ PWSTR *SiteName);

DWORD
FindAnyController(
    _In_opt_ PCWSTR DomainName,
    _Outptr_ PWSTR *ControllerName);

DWORD
ListTrustedDomains(
    _In_ ULONG Flags,
    _Out_ PNETLOGON_TRUSTED_DOMAIN_ARRAY Domains);

#endif /* _NETLOGON_PCH_ */
