/*
 * PROJECT:     LiberNT .NET Framework shim
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Shared declarations of the shim and its architecture forwarders
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <stdarg.h>

#define WIN32_NO_STATUS
#define _INC_WINDOWS
#define COM_NO_WINDOWS_H
#include <windef.h>
#include <winbase.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <corerror.h>
#define NTOS_MODE_USER
#include <ndk/rtlfuncs.h>
#include <ndk/pstypes.h>

#include "resource.h"

#define MSCOREE_RUNTIME_VERSION L"v4.0.30319"
#define MSCOREE_ORDINAL_LIMIT 141

typedef enum _MSCOREE_KIND
{
    MSCOREE_KIND_ERROR = 1,
    MSCOREE_KIND_ZERO,
    MSCOREE_KIND_EXE,
    MSCOREE_KIND_CLASS,
    MSCOREE_KIND_EXIT
} MSCOREE_KIND;

typedef struct _MSCOREE_ENTRY
{
    PCSTR Name;
    USHORT StackBytes;
    UCHAR Kind;
} MSCOREE_ENTRY;

PVOID WINAPI MscoreeResolve(ULONG Ordinal);
PVOID MscoreeArchFallback(MSCOREE_KIND Kind, USHORT StackBytes);
