/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-only (https://spdx.org/licenses/GPL-3.0-only)
 * PURPOSE:     The part of the boot library environment the NTFS writer uses, on the host
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef void VOID, *PVOID;
typedef uint8_t UCHAR, *PUCHAR, BOOLEAN, *PBOOLEAN;
typedef char CHAR, *PCHAR;
typedef const char *PCSTR;
typedef uint16_t USHORT, WCHAR, *PWCHAR;
typedef const WCHAR *PCWSTR;
typedef int16_t CSHORT;
typedef uint32_t ULONG, *PULONG;
typedef int32_t LONG, NTSTATUS;
typedef uint64_t ULONGLONG, *PULONGLONG;
typedef int64_t LONGLONG;
typedef size_t SIZE_T;

typedef struct _TIME_FIELDS
{
    CSHORT Year;
    CSHORT Month;
    CSHORT Day;
    CSHORT Hour;
    CSHORT Minute;
    CSHORT Second;
    CSHORT Milliseconds;
    CSHORT Weekday;
} TIME_FIELDS, *PTIME_FIELDS;

#define TRUE 1
#define FALSE 0
#define ANSI_NULL ((CHAR)0)
#define UNICODE_NULL ((WCHAR)0)
#define MAXULONG 0xFFFFFFFFU
#define MAXLONGLONG INT64_MAX
#define ASSERT(Condition) assert(Condition)
#define UNREFERENCED_PARAMETER(Parameter) ((void)(Parameter))
#define RTL_NUMBER_OF(Array) (sizeof(Array) / sizeof((Array)[0]))
#define CONTAINING_RECORD(Address, Type, Field) ((Type*)((char*)(Address) - offsetof(Type, Field)))
#define RtlCopyMemory(Destination, Source, Length) memcpy((Destination), (Source), (Length))
#define RtlMoveMemory(Destination, Source, Length) memmove((Destination), (Source), (Length))
#define RtlZeroMemory(Destination, Length) memset((Destination), 0, (Length))
#define RtlFillMemory(Destination, Length, Fill) memset((Destination), (Fill), (Length))
#define RtlEqualMemory(First, Second, Length) (memcmp((First), (Second), (Length)) == 0)
#ifndef min
#define min(a, b) (((a) < (b)) ? (a) : (b))
#define max(a, b) (((a) > (b)) ? (a) : (b))
#endif

#define _In_
#define _In_opt_
#define _Out_
#define _Out_opt_
#define _Inout_
#define _In_reads_bytes_(Size)
#define _In_reads_bytes_opt_(Size)
#define _Out_writes_(Size)
#define _Out_writes_bytes_(Size)
#define _Out_writes_bytes_all_(Size)

#define NT_SUCCESS(Status) ((NTSTATUS)(Status) >= 0)
#define STATUS_SUCCESS                 ((NTSTATUS)0x00000000)
#define STATUS_UNSUCCESSFUL            ((NTSTATUS)0xC0000001)
#define STATUS_INVALID_PARAMETER       ((NTSTATUS)0xC000000D)
#define STATUS_END_OF_FILE             ((NTSTATUS)0xC0000011)
#define STATUS_NO_MEMORY               ((NTSTATUS)0xC0000017)
#define STATUS_ACCESS_DENIED           ((NTSTATUS)0xC0000022)
#define STATUS_OBJECT_NAME_INVALID     ((NTSTATUS)0xC0000033)
#define STATUS_OBJECT_NAME_COLLISION   ((NTSTATUS)0xC0000035)
#define STATUS_DISK_FULL               ((NTSTATUS)0xC000007F)
#define STATUS_INVALID_VOLUME_LABEL    ((NTSTATUS)0xC0000086)
#define STATUS_INSUFFICIENT_RESOURCES  ((NTSTATUS)0xC000009A)
#define STATUS_DEVICE_NOT_READY        ((NTSTATUS)0xC00000A3)
#define STATUS_FILE_IS_A_DIRECTORY     ((NTSTATUS)0xC00000BA)
#define STATUS_NOT_SUPPORTED           ((NTSTATUS)0xC00000BB)
#define STATUS_UNEXPECTED_IO_ERROR     ((NTSTATUS)0xC00000E9)
#define STATUS_DIRECTORY_NOT_EMPTY     ((NTSTATUS)0xC0000101)
#define STATUS_FILE_CORRUPT_ERROR      ((NTSTATUS)0xC0000102)
#define STATUS_NOT_A_DIRECTORY         ((NTSTATUS)0xC0000103)
#define STATUS_NAME_TOO_LONG           ((NTSTATUS)0xC0000106)
#define STATUS_UNRECOGNIZED_VOLUME     ((NTSTATUS)0xC000014F)
#define STATUS_NOT_FOUND               ((NTSTATUS)0xC0000225)
#define STATUS_VOLUME_DIRTY            ((NTSTATUS)0xC0000806)

#define FILE_ATTRIBUTE_READONLY              0x00000001
#define FILE_ATTRIBUTE_HIDDEN                0x00000002
#define FILE_ATTRIBUTE_SYSTEM                0x00000004
#define FILE_ATTRIBUTE_ARCHIVE               0x00000020
#define FILE_ATTRIBUTE_SPARSE_FILE           0x00000200
#define FILE_ATTRIBUTE_REPARSE_POINT         0x00000400
#define FILE_ATTRIBUTE_COMPRESSED            0x00000800
#define FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS 0x00400000

typedef struct _DK_DEVICE
{
    PUCHAR Memory;
    ULONGLONG Offset;
    ULONGLONG Length;
    ULONG BlockSize;
} DK_DEVICE, *PDK_DEVICE;

BOOLEAN DkRead(PDK_DEVICE Device, ULONGLONG Offset, ULONG Length, PVOID Buffer);
BOOLEAN DkWrite(PDK_DEVICE Device, ULONGLONG Offset, ULONG Length, const VOID* Buffer);
BOOLEAN DkFlush(PDK_DEVICE Device);
BOOLEAN FwGetTime(PTIME_FIELDS Time);
PVOID FwAllocate(SIZE_T Size);
VOID FwFree(PVOID Memory);
PVOID FwAllocatePages(SIZE_T Size);
VOID FwFreePages(PVOID Memory, SIZE_T Size);
