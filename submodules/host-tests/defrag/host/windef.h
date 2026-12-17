/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Windows types for the drive optimization engine on the host
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#ifdef __cplusplus
#include <ntfslib_new.h>
#else
#include <stddef.h>
#include <stdint.h>

typedef uint8_t UCHAR, *PUCHAR;
typedef int32_t LONG;
typedef uint32_t ULONG, *PULONG;
typedef uint64_t ULONGLONG, *PULONGLONG;
typedef wchar_t WCHAR, *PWSTR;
typedef const WCHAR *PCWSTR;
typedef void *PVOID;
#define _In_
#define _Inout_
#define _Out_
#endif

#undef _Outptr_
#undef _Outptr_result_maybenull_
#define _Outptr_
#define _Outptr_result_maybenull_

#ifndef VOID
#define VOID void
#endif
#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif

typedef uint32_t DWORD;
typedef int BOOL, *PBOOL;

#define ERROR_SUCCESS 0
#define ERROR_INVALID_FUNCTION 1
#define ERROR_FILE_NOT_FOUND 2
#define ERROR_ACCESS_DENIED 5
#define ERROR_NOT_ENOUGH_MEMORY 8
#define ERROR_WRITE_PROTECT 19
#define ERROR_NOT_READY 21
#define ERROR_GEN_FAILURE 31
#define ERROR_NOT_SUPPORTED 50
#define ERROR_INVALID_PARAMETER 87
#define ERROR_CANCELLED 1223

#ifndef __cplusplus
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
#define max(a, b) ((a) > (b) ? (a) : (b))
#define min(a, b) ((a) < (b) ? (a) : (b))
#endif
