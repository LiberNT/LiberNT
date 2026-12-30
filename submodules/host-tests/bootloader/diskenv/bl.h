/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The part of the boot library environment the partition lookup uses, on the host
 * COPYRIGHT:   Copyright 2026 Piery Garot <piery@garot.net>
 */

#pragma once

#include "../biosenv/bl.h"

#define RTL_NUMBER_OF(Array) (sizeof(Array) / sizeof((Array)[0]))
#define RtlEqualMemory(First, Second, Length) (memcmp((First), (Second), (Length)) == 0)
#define _In_reads_bytes_opt_(Size)

typedef enum _BCD_DEVICE_TYPE
{
    BcdDeviceBoot,
    BcdDeviceGptPartition,
    BcdDeviceMbrPartition
} BCD_DEVICE_TYPE;

typedef struct _BCD_DEVICE
{
    BCD_DEVICE_TYPE Type;
    UCHAR Partition[16];
    UCHAR Disk[16];
    ULONGLONG PartitionOffset;
    ULONG Signature;
} BCD_DEVICE, *PBCD_DEVICE;

PVOID FwAllocate(SIZE_T Size);
VOID FwFree(PVOID Memory);
PVOID FwAllocatePages(SIZE_T Size);
BOOLEAN FwFlushBlocks(PVOID Firmware);
BOOLEAN FwBufferAligned(PVOID Firmware, PVOID Buffer);
BOOLEAN FwRescanDisks(VOID);
BOOLEAN FwGetBootDiskIndex(PULONG Index);
BOOLEAN FwGetBootDevice(PDK_DEVICE Device);
BOOLEAN FwGetBootPartition(PULONG Number, PUCHAR Signature, PBOOLEAN IsGpt);
BOOLEAN DkOpenPartition(PDK_DEVICE Disk, ULONGLONG Offset, ULONGLONG Length, ULONG Number, PDK_DEVICE Partition);
BOOLEAN GptFindPartition(PDK_DEVICE Disk, const UCHAR* DiskId, const UCHAR* PartitionId, PDK_DEVICE Partition);
BOOLEAN DkLocateBootPartition(PDK_DEVICE Partition);
ULONG RtlComputeCrc32(ULONG Initial, const VOID* Data, ULONG Length);
