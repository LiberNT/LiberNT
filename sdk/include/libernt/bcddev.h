/*
 * PROJECT:     LiberNT Boot Configuration Data Device Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Encoding and decoding of BCD device elements
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#define BCDDEV_ELEMENT_MAX      1024
#define BCDDEV_HEADER_SIZE      0x10
#define BCDDEV_PARTITION_SIZE   0x58

typedef enum _BCDDEV_KIND
{
    BcdDevUnknown,
    BcdDevBoot,
    BcdDevPartition,
    BcdDevRamdisk
} BCDDEV_KIND, *PBCDDEV_KIND;

typedef struct _BCDDEV_PARTITION
{
    ULONG Style;
    ULONGLONG Offset;
    GUID PartitionId;
    ULONG Signature;
    GUID DiskId;
} BCDDEV_PARTITION, *PBCDDEV_PARTITION;

typedef struct _BCDDEV_INFO
{
    BCDDEV_KIND Kind;
    GUID Options;
    BCDDEV_PARTITION Partition;
    BCDDEV_KIND ParentKind;
    PCWSTR Path;
    ULONG PathChars;
} BCDDEV_INFO, *PBCDDEV_INFO;

DWORD
BcdDevBuildBoot(
    _Out_writes_bytes_(*Size) PBYTE Element,
    _Inout_ PDWORD Size);

DWORD
BcdDevBuildPartition(
    _In_ const BCDDEV_PARTITION* Partition,
    _Out_writes_bytes_(*Size) PBYTE Element,
    _Inout_ PDWORD Size);

DWORD
BcdDevBuildRamdisk(
    _In_opt_ const GUID* Options,
    _In_reads_bytes_(ParentSize) const BYTE* Parent,
    _In_ DWORD ParentSize,
    _In_ PCWSTR Path,
    _Out_writes_bytes_(*Size) PBYTE Element,
    _Inout_ PDWORD Size);

DWORD
BcdDevQueryVolume(
    _In_ PCWSTR VolumePath,
    _Out_ PBCDDEV_PARTITION Partition);

BOOL
BcdDevParse(
    _In_reads_bytes_(Size) const BYTE* Element,
    _In_ DWORD Size,
    _Out_ PBCDDEV_INFO Info);

BOOL
BcdDevSamePartition(
    _In_ const BCDDEV_PARTITION* First,
    _In_ const BCDDEV_PARTITION* Second);

#ifdef __cplusplus
}
#endif
