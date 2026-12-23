/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Environment for compiling the sign-in screen password decision
 * COPYRIGHT:   Copyright 2026 mikuta0407 <mikuta0407@mikuta0407.net>
 */

#ifndef MSGINA_LOGONUSER_SHIM_H
#define MSGINA_LOGONUSER_SHIM_H

#include <stdint.h>
#include <wchar.h>

#define MSGINA_LOGONUSER_HOST 1

#define _In_
#define _Out_
#define _Out_writes_(x)
#define _Inout_
#define TRUE 1
#define FALSE 0
#define UNLEN 256
#define UNICODE_NULL L'\0'
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
#define ERROR_SUCCESS 0L
#define ERROR_FILE_NOT_FOUND 2L
#define REG_SZ 1
#define REG_DWORD 4
#define KEY_QUERY_VALUE 1
#define HKEY_LOCAL_MACHINE ((HKEY)(intptr_t)0x80000002)
#define _wcsicmp wcscasecmp

typedef void VOID;
typedef int BOOL;
typedef long LONG;
typedef uint32_t DWORD, *PDWORD, *LPDWORD;
typedef uint8_t BYTE, *PBYTE, *LPBYTE;
typedef wchar_t WCHAR, *PWSTR;
typedef const wchar_t *PCWSTR;
typedef void *HKEY, **PHKEY;

LONG RegOpenKeyExW(HKEY Key, PCWSTR SubKey, DWORD Options, DWORD Access, PHKEY Result);
LONG RegQueryValueExW(HKEY Key, PCWSTR Name, LPDWORD Reserved, LPDWORD Type, LPBYTE Data, LPDWORD Size);
LONG RegCloseKey(HKEY Key);
LONG ReadRegDwordValue(HKEY Key, PCWSTR Name, PDWORD Value);
BOOL IsUserPasswordBlank(PCWSTR UserName);
BOOL IsLogonUserPasswordBlank(PCWSTR UserName);

#endif
