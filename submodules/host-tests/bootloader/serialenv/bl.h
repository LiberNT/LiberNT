/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Boot loader type environment for serial writer tests
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#pragma once

#include <assert.h>
#include <ctype.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef void VOID, *PVOID;
typedef uint8_t UCHAR, *PUCHAR, BOOLEAN, *PBOOLEAN, UINT8;
typedef char CHAR, *PCHAR, *PSTR;
typedef const char *PCSTR, *PCCH;
typedef uint16_t USHORT, WCHAR, CHAR16, *PWCHAR, UINT16;
typedef const WCHAR *PCWSTR;
typedef uint32_t ULONG, *PULONG, UINT32;
typedef int32_t LONG, NTSTATUS, INT32;
typedef uint64_t ULONGLONG, ULONG64, UINT64, *PULONGLONG;
typedef int64_t LONGLONG, INT64;
typedef size_t SIZE_T;
typedef uintptr_t ULONG_PTR, UINTN;
typedef intptr_t INTN;

#define TRUE 1
#define FALSE 0
#define ANSI_NULL ((CHAR)0)
#define UNICODE_NULL ((WCHAR)0)
#ifndef NULL
#define NULL ((VOID*)0)
#endif

#define NTAPI
#define UNREFERENCED_PARAMETER(Parameter) ((VOID)(Parameter))
#define NT_SUCCESS(Status) (((NTSTATUS)(Status)) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_NOT_FOUND ((NTSTATUS)-1)
#define UlongToPtr(Value) ((PVOID)(ULONG_PTR)(Value))

#define ASSERT(Condition) assert(Condition)
#define RTL_NUMBER_OF(Array) (sizeof(Array) / sizeof((Array)[0]))
#define RtlCopyMemory(Destination, Source, Length) memcpy((Destination), (Source), (Length))
#define RtlZeroMemory(Destination, Length) memset((Destination), 0, (Length))

#define _In_
#define _In_opt_
#define _In_z_
#define _In_reads_bytes_(Size)
#define _In_reads_bytes_opt_(Size)
#define _Inout_
#define _Out_
#define _Out_writes_z_(Size)

static inline int
_wcsnicmp(
    const WCHAR* First,
    const WCHAR* Second,
    SIZE_T Count)
{
    SIZE_T i;

    for (i = 0; i < Count; i++)
    {
        int a = First[i] <= 0x7f ? tolower(First[i]) : First[i];
        int b = Second[i] <= 0x7f ? tolower(Second[i]) : Second[i];

        if (a != b || First[i] == 0 || Second[i] == 0)
            return a - b;
    }

    return 0;
}

static inline int
RtlStringCchPrintfA(
    PSTR Destination,
    SIZE_T Chars,
    PCSTR Format,
    ...)
{
    va_list Arguments;
    int Result;

    va_start(Arguments, Format);
    Result = vsnprintf(Destination, Chars, Format, Arguments);
    va_end(Arguments);
    return Result < 0 ? -1 : 0;
}

static inline int
RtlStringCchCopyA(
    PSTR Destination,
    SIZE_T Chars,
    PCSTR Source)
{
    int Result = snprintf(Destination, Chars, "%s", Source);

    return Result < 0 ? -1 : 0;
}

extern BOOLEAN FwDebugScreen;
extern BOOLEAN FwDebugEnabled;

BOOLEAN
FwArchDebugPutChar(
    _In_ UCHAR Character);

BOOLEAN
FwArchHasDirectSerial(VOID);
