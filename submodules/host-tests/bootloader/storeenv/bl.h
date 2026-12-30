/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The boot library definitions its store, disk and FAT code needs, on top of the host registry library
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#pragma once

#include <stdarg.h>
#include <stdlib.h>
#include "cmlib.h"

#define _In_reads_(Count)
#define _In_reads_bytes_(Count)
#define _In_reads_bytes_opt_(Count)
#define _Inout_
#define _Inout_updates_bytes_(Count)
#define _Out_writes_(Count)
#define _Out_writes_bytes_(Count)
#define _Out_writes_z_(Count)
#define FORCEINLINE static inline
#ifndef MAXULONG
#define MAXULONG 0xFFFFFFFFU
#endif
#ifndef MAXULONGLONG
#define MAXULONGLONG (~0ULL)
#endif
#ifndef max
#define max(First, Second) ((First) > (Second) ? (First) : (Second))
#endif
#ifndef RTL_NUMBER_OF
#define RTL_NUMBER_OF(Array) (sizeof(Array) / sizeof((Array)[0]))
#endif
#ifndef RtlEqualMemory
#define RtlEqualMemory(First, Second, Length) (memcmp((First), (Second), (Length)) == 0)
#endif
#ifndef REG_SZ
#define REG_SZ       1
#endif
#ifndef REG_BINARY
#define REG_BINARY   3
#endif
#ifndef REG_DWORD
#define REG_DWORD    4
#endif
#ifndef REG_MULTI_SZ
#define REG_MULTI_SZ 7
#endif
#ifndef ANSI_NULL
#define ANSI_NULL    '\0'
#endif
#ifndef STATUS_BUFFER_OVERFLOW
#define STATUS_BUFFER_OVERFLOW ((NTSTATUS)0x80000005)
#endif
#define BM_PATH_CHARS 260

typedef ULONGLONG* PULONGLONG;

typedef struct _TIME_FIELDS
{
    SHORT Year, Month, Day, Hour, Minute, Second, Milliseconds, Weekday;
} TIME_FIELDS, *PTIME_FIELDS;

static inline ULONG LeUlong(const UCHAR* Data)
{
    return Data[0] | (Data[1] << 8) | (Data[2] << 16) | ((ULONG)Data[3] << 24);
}

static inline ULONGLONG LeUlonglong(const UCHAR* Data)
{
    return LeUlong(Data) | ((ULONGLONG)LeUlong(Data + 4) << 32);
}

/* The two conversions the sources use: a string of the caller's width and %08lx of a ULONG */
static inline NTSTATUS HostFormat(PVOID Buffer, SIZE_T Chars, const void* Format, BOOLEAN Wide, va_list Arguments)
{
#define HOST_PUT(c) do { if (Used + 1 >= Chars) return STATUS_BUFFER_OVERFLOW; \
    if (Wide) ((PWSTR)Buffer)[Used++] = (WCHAR)(c); else ((PSTR)Buffer)[Used++] = (CHAR)(c); } while (0)
#define HOST_GET(p, i) (Wide ? ((PCWSTR)(p))[i] : (WCHAR)(UCHAR)((PCSTR)(p))[i])
    SIZE_T Used = 0, i, j;
    const void* String;
    ULONG Value;

    for (i = 0; HOST_GET(Format, i); i++)
    {
        if (HOST_GET(Format, i) != '%')
        {
            HOST_PUT(HOST_GET(Format, i));
        }
        else if (HOST_GET(Format, i + 1) == 's')
        {
            String = va_arg(Arguments, const void*);
            for (j = 0; HOST_GET(String, j); j++)
                HOST_PUT(HOST_GET(String, j));
            i++;
        }
        else
        {
            assert(HOST_GET(Format, i + 1) == '0' && HOST_GET(Format, i + 2) == '8' &&
                   HOST_GET(Format, i + 3) == 'l' && HOST_GET(Format, i + 4) == 'x');
            Value = va_arg(Arguments, ULONG);
            for (j = 0; j < 8; j++)
                HOST_PUT("0123456789abcdef"[(Value >> (28 - 4 * j)) & 15]);
            i += 4;
        }
    }
    if (Wide) ((PWSTR)Buffer)[Used] = 0; else ((PSTR)Buffer)[Used] = 0;
    return STATUS_SUCCESS;
#undef HOST_PUT
#undef HOST_GET
}

static inline NTSTATUS RtlStringCbPrintfA(PSTR Buffer, SIZE_T Bytes, PCSTR Format, ...)
{
    va_list Arguments; NTSTATUS Status;
    va_start(Arguments, Format);
    Status = HostFormat(Buffer, Bytes, Format, FALSE, Arguments);
    va_end(Arguments);
    return Status;
}

static inline NTSTATUS RtlStringCchPrintfW(PWSTR Buffer, SIZE_T Chars, const void* Format, ...)
{
    va_list Arguments; NTSTATUS Status;
    va_start(Arguments, Format);
    Status = HostFormat(Buffer, Chars, Format, TRUE, Arguments);
    va_end(Arguments);
    return Status;
}
#define RtlStringCbPrintfW(Buffer, Bytes, ...) RtlStringCchPrintfW((Buffer), (Bytes) / sizeof(WCHAR), __VA_ARGS__)

static inline NTSTATUS RtlStringCchCopyNW(PWSTR Buffer, SIZE_T Chars, PCWSTR Source, SIZE_T Count)
{
    SIZE_T i;
    for (i = 0; i < Count && Source[i]; i++)
    {
        if (i + 1 >= Chars)
            return STATUS_BUFFER_OVERFLOW;
        Buffer[i] = Source[i];
    }
    Buffer[i] = 0;
    return STATUS_SUCCESS;
}
#define RtlStringCchCopyW(Buffer, Chars, Source) RtlStringCchCopyNW((Buffer), (Chars), (Source), MAXULONG)

#include "../../../../bootloader/include/bcd.h"
#include "../../../../bootloader/include/disk.h"

#define FW_ENTROPY_SIZE 32

extern BOOLEAN FwDebugEnabled;
int DbgPrint(const char* Format, ...);
PVOID FwAllocate(SIZE_T Size);
VOID FwFree(PVOID Memory);
PVOID FwAllocatePages(SIZE_T Size);
VOID FwFreePages(PVOID Memory, SIZE_T Size);
BOOLEAN FwReadBlocks(PVOID Firmware, ULONGLONG Block, ULONG Count, PVOID Buffer);
BOOLEAN FwWriteBlocks(PVOID Firmware, ULONGLONG Block, ULONG Count, PVOID Buffer);
BOOLEAN FwFlushBlocks(PVOID Firmware);
BOOLEAN FwBufferAligned(PVOID Firmware, PVOID Buffer);
BOOLEAN FwGetDisk(ULONG Index, PDK_DEVICE Disk);
BOOLEAN FwRescanDisks(void);
BOOLEAN FwGetBootDiskIndex(PULONG Index);
BOOLEAN FwGetBootDevice(PDK_DEVICE Device);
BOOLEAN FwGetBootPartition(PULONG Number, PUCHAR Signature, PBOOLEAN IsGpt);
BOOLEAN FwGetTime(PTIME_FIELDS Time);
VOID FwGetEntropy(PUCHAR Entropy);
PVOID FwReadBootFile(PCWSTR Path, PULONG Size);
PVOID FwReadDeviceFile(PVOID Device, PCWSTR Path, PULONG Size);
BOOLEAN FwRewriteBootFile(PCWSTR Path, const VOID* Data, ULONG Size);
VOID BmMakeBootDiskUnique(VOID);
