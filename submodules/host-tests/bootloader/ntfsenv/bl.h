/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     The part of the boot library environment the NTFS reader uses, on the host
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <assert.h>
#include <ctype.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef void VOID, *PVOID;
typedef uint8_t UCHAR, *PUCHAR, BOOLEAN, *PBOOLEAN;
typedef char CHAR, *PCHAR, *PSTR;
typedef const char *PCSTR, *PCCH;
typedef uint16_t USHORT, WCHAR, *PWCHAR;
typedef const WCHAR *PCWSTR;
typedef uint32_t ULONG, *PULONG;
typedef int32_t LONG;
typedef uint64_t ULONGLONG, ULONG64, *PULONGLONG;
typedef int64_t LONGLONG;
typedef size_t SIZE_T;

#define TRUE 1
#define ANSI_NULL ((CHAR)0)
#define UNICODE_NULL ((WCHAR)0)
#define FALSE 0
#define MAXULONG 0xFFFFFFFFUL
#define MAXLONGLONG INT64_MAX
#define BM_PATH_CHARS 260
#define RTL_NUMBER_OF(Array) (sizeof(Array) / sizeof((Array)[0]))
#define ASSERT(Condition) assert(Condition)
#define FIELD_OFFSET(Type, Field) ((LONG)offsetof(Type, Field))
#define RtlCopyMemory(Destination, Source, Length) memcpy((Destination), (Source), (Length))
#define RtlZeroMemory(Destination, Length) memset((Destination), 0, (Length))
#define RtlEqualMemory(First, Second, Length) (memcmp((First), (Second), (Length)) == 0)
#ifndef min
#define min(a, b) (((a) < (b)) ? (a) : (b))
#endif
#define _In_
#define _In_opt_
#define _In_reads_bytes_(Size)
#define _Out_
#define _Inout_
#define _Out_writes_bytes_(Size)
#define _Out_writes_z_(Size)

typedef struct _DK_DEVICE
{
    PUCHAR Memory;
    ULONGLONG Offset;
    ULONGLONG Length;
    ULONG BlockSize;
    PVOID Firmware;
} DK_DEVICE, *PDK_DEVICE;

BOOLEAN DkRead(PDK_DEVICE Device, ULONGLONG Offset, ULONG Length, PVOID Buffer);
PVOID FwAllocate(SIZE_T Size);
VOID FwFree(PVOID Memory);
PVOID FwAllocatePages(SIZE_T Size);
VOID FwFreePages(PVOID Memory, SIZE_T Size);
PVOID FsReadFile(PDK_DEVICE Device, PCWSTR Path, PULONG Size);
PVOID FsReadImageFile(PDK_DEVICE Parent, PCWSTR ImagePath, PCWSTR Path, PULONG Size);
BOOLEAN FsReadFileAt(PVOID File, ULONGLONG Offset, PVOID Buffer, ULONG Length);
BOOLEAN ExFatMount(PDK_DEVICE Device);
BOOLEAN CdfsMount(PDK_DEVICE Device);
BOOLEAN CdfsMountFile(PVOID File, ULONGLONG Size);
BOOLEAN ExFatIsExFat(VOID);
PVOID ExFatReadFile(PCSTR Path, PULONG Size);
PVOID CdfsReadFile(PCSTR Path, PULONG Size);
PVOID FwReadBootFile(PCWSTR Path, PULONG Size);
