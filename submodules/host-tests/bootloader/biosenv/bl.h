/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The part of the boot library environment the PC/AT BIOS disk access uses, on the host
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#include <assert.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef void VOID, *PVOID;
typedef uint8_t UCHAR, *PUCHAR, BOOLEAN, *PBOOLEAN;
typedef char CHAR, *PCHAR;
typedef const char *PCSTR;
typedef uint16_t USHORT, *PUSHORT, WCHAR, *PWSTR;
typedef const WCHAR *PCWSTR;
typedef uint32_t ULONG, *PULONG;
typedef int32_t LONG;
typedef uint64_t ULONGLONG, *PULONGLONG;
typedef uintptr_t ULONG_PTR, PFN_NUMBER, *PPFN_NUMBER;
typedef size_t SIZE_T;
typedef int TYPE_OF_MEMORY;
typedef BOOLEAN (*PFW_DOWNLOAD_WANTED)(PVOID Context, PUCHAR Start, ULONG Size);

#define TRUE 1
#define FALSE 0
#define UNICODE_NULL ((WCHAR)0)
#define MAXULONG 0xFFFFFFFFUL
#define MAXULONGLONG 0xFFFFFFFFFFFFFFFFULL
#define __cdecl
#define ASSERT(Condition) assert(Condition)
#define C_ASSERT(Condition) _Static_assert(Condition, #Condition)
#define FIELD_OFFSET(Type, Field) ((LONG)offsetof(Type, Field))
#define UNREFERENCED_PARAMETER(Parameter) ((void)(Parameter))
#define RtlCopyMemory(Destination, Source, Length) memcpy((Destination), (Source), (Length))
#define RtlZeroMemory(Destination, Length) memset((Destination), 0, (Length))
#define RtlFillMemory(Destination, Length, Fill) memset((Destination), (Fill), (Length))
#ifndef min
#define min(a, b) (((a) < (b)) ? (a) : (b))
#endif
#define _In_
#define _In_opt_
#define _In_reads_(Count)
#define _In_reads_bytes_(Size)
#define _Inout_
#define _Out_
#define _Out_opt_
#define _Out_writes_bytes_(Size)
#define _Out_writes_z_(Count)

typedef struct _DK_DEVICE
{
    PVOID Firmware;
    PUCHAR Memory;
    ULONGLONG Offset;
    ULONGLONG Length;
    ULONG BlockSize;
    ULONG DiskIndex;
    ULONG PartitionNumber;
} DK_DEVICE, *PDK_DEVICE;

typedef enum _FW_VOLUME_SCAN_STATE
{
    FwVolumeScanConnect,
    FwVolumeScanVolumes,
    FwVolumeScanDone
} FW_VOLUME_SCAN_STATE;

typedef struct _FW_VOLUME_SCAN
{
    FW_VOLUME_SCAN_STATE State;
    PVOID* Handles;
    ULONG HandleCount;
    ULONG Index;
} FW_VOLUME_SCAN, *PFW_VOLUME_SCAN;

int _wcsicmp(const WCHAR* First, const WCHAR* Second);
BOOLEAN DkRead(PDK_DEVICE Device, ULONGLONG Offset, ULONG Length, PVOID Buffer);
PVOID FsReadFile(PDK_DEVICE Device, PCWSTR Path, PULONG Size);
BOOLEAN FsRewriteFile(PDK_DEVICE Device, PCWSTR Path, const VOID* Data, ULONG Size);
VOID FwFreePages(PVOID Memory, SIZE_T Size);
BOOLEAN FwGetDisk(ULONG Index, PDK_DEVICE Disk);
BOOLEAN FwReadBlocks(PVOID Firmware, ULONGLONG Block, ULONG Count, PVOID Buffer);
BOOLEAN FwWriteBlocks(PVOID Firmware, ULONGLONG Block, ULONG Count, PVOID Buffer);
PVOID FwReadDeviceFile(PVOID Device, PCWSTR Path, PULONG Size);
BOOLEAN FwFileExists(PVOID Device, PCWSTR Path);

static inline ULONG LeUlong(const UCHAR* Data)
{
    return Data[0] | (Data[1] << 8) | (Data[2] << 16) | ((ULONG)Data[3] << 24);
}

static inline ULONGLONG LeUlonglong(const UCHAR* Data)
{
    return LeUlong(Data) | ((ULONGLONG)LeUlong(Data + 4) << 32);
}
