/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     Boot loader environment for the registry hive test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define _In_
#define _In_opt_
#define _Inout_
#define _Out_
#define _Out_opt_
#define _In_reads_(x)
#define _In_reads_bytes_(x)
#define _Inout_updates_(x)
#define _Inout_updates_bytes_(x)
#define _Out_writes_(x)
#define _Out_writes_z_(x)

#define VOID void
#define TRUE 1
#define FALSE 0
#define ANYSIZE_ARRAY 1
#define UNICODE_NULL ((WCHAR)0)
#define UNICODE_STRING_MAX_BYTES 65534

typedef uint8_t UCHAR, BOOLEAN, *PUCHAR;
typedef uint16_t USHORT, WCHAR, *PWSTR, *PWCHAR;
typedef const uint16_t* PCWSTR;
typedef int32_t LONG, *PLONG, NTSTATUS;
typedef uint32_t ULONG, *PULONG;
typedef void* PVOID;
typedef size_t SIZE_T;

typedef struct _UNICODE_STRING
{
    USHORT Length;
    USHORT MaximumLength;
    PWSTR Buffer;
} UNICODE_STRING, *PUNICODE_STRING;

typedef struct _LIST_ENTRY
{
    struct _LIST_ENTRY* Flink;
    struct _LIST_ENTRY* Blink;
} LIST_ENTRY, *PLIST_ENTRY;

typedef struct _BOOT_DRIVER_LIST_ENTRY
{
    LIST_ENTRY Link;
    UNICODE_STRING FilePath;
    UNICODE_STRING RegistryPath;
    PVOID LdrEntry;
} BOOT_DRIVER_LIST_ENTRY, *PBOOT_DRIVER_LIST_ENTRY;

enum
{
    REG_SZ = 1,
    REG_EXPAND_SZ = 2,
    REG_BINARY = 3,
    REG_DWORD = 4,
    REG_MULTI_SZ = 7,
    SERVICE_BOOT_START = 0,
    SERVICE_KERNEL_DRIVER = 1,
    SERVICE_FILE_SYSTEM_DRIVER = 2,
    SERVICE_RECOGNIZER_DRIVER = 8
};

#define FIELD_OFFSET(Type, Field) ((ULONG)offsetof(Type, Field))
#define C_ASSERT(Condition) _Static_assert(Condition, #Condition)
#define RTL_NUMBER_OF(Array) (sizeof(Array) / sizeof((Array)[0]))
#define NT_SUCCESS(Status) ((Status) >= 0)
#define ASSERT(Condition) \
    do { if (!(Condition)) { printf("ASSERT %s:%d: %s\n", __FILE__, __LINE__, #Condition); abort(); } } while (0)
#define min(a, b) ((a) < (b) ? (a) : (b))
#define max(a, b) ((a) > (b) ? (a) : (b))

#define RtlZeroMemory(Buffer, Length) memset(Buffer, 0, Length)
#define RtlCopyMemory(Target, Source, Length) memcpy(Target, Source, Length)
#define RtlMoveMemory(Target, Source, Length) memmove(Target, Source, Length)
#define InsertTailList(Head, Entry) \
    ((Entry)->Flink = (Head), (Entry)->Blink = (Head)->Blink, (Head)->Blink->Flink = (Entry), (Head)->Blink = (Entry))

static inline ULONG HostRotate(ULONG Value, int Bits) { return (Value << Bits) | (Value >> (32 - Bits)); }
static inline ULONG LeUlong(const UCHAR* Data) { ULONG Value; memcpy(&Value, Data, sizeof(Value)); return Value; }

static inline size_t HostLength(PCWSTR Text)
{
    size_t Length = 0;
    while (Text[Length]) Length++;
    return Length;
}

static inline int HostCompare(PCWSTR First, PCWSTR Second, size_t Count)
{
    for (; Count != 0; Count--, First++, Second++)
    {
        int a = *First >= 'a' && *First <= 'z' ? *First - 32 : *First;
        int b = *Second >= 'a' && *Second <= 'z' ? *Second - 32 : *Second;
        if (a != b) return a - b;
        if (!a) break;
    }
    return 0;
}

static inline NTSTATUS HostPrint(PWSTR Buffer, size_t Bytes, PCWSTR Format, ULONG Number)
{
    char Text[32];
    int i, Length = snprintf(Text, sizeof(Text), "ControlSet%03u", (unsigned)Number);
    (void)Format;
    if ((size_t)Length >= Bytes / sizeof(WCHAR)) return -1;
    for (i = 0; i <= Length; i++) Buffer[i] = (WCHAR)Text[i];
    return 0;
}

static inline NTSTATUS HostCopy(PWSTR Target, size_t Chars, PCWSTR Source, size_t Count)
{
    size_t i;
    for (i = 0; i < Count && Source[i]; i++)
    {
        if (i + 1 >= Chars) { Target[i] = 0; return -1; }
        Target[i] = Source[i];
    }
    Target[i] = 0;
    return 0;
}

#define _rotl HostRotate
#define wcslen HostLength
#define _wcsnicmp HostCompare
#define _wcsicmp(First, Second) HostCompare(First, Second, 0x10000)
#define RtlStringCbPrintfW HostPrint
#define RtlStringCchCopyNW HostCopy

PVOID FwAllocate(SIZE_T Size);
VOID FwFree(PVOID Memory);
PVOID MmHeapAllocate(SIZE_T Size);
