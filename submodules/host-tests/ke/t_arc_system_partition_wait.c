/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A RAM disk boot waits for the disk the loader named as system partition before going on without it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#define TRUE 1
#define FALSE 0
#define NTAPI
#define VOID void
#define STATUS_SUCCESS 0
#define KernelMode 0
#define PiActionEnumDeviceTree 0
#define NT_SUCCESS(s) ((s) >= 0)
#define PAGED_CODE()
#define DPRINT(...)
#define DPRINT1(...)
#define ASSERT(x) do { if (!(x)) { printf("%s: ASSERT %s failed\n", Scenario, #x); exit(1); } } while (0)
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
#define _In_
#define IN
#define CODE_SEG(s)
#define _strnicmp strncasecmp
#include <stddef.h>
typedef unsigned char BOOLEAN, *PBOOLEAN;
typedef unsigned long ULONG;
typedef long NTSTATUS;
typedef long long LONGLONG;
typedef const char *PCSTR;
typedef struct { long long QuadPart; } LARGE_INTEGER;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { unsigned short Length, MaximumLength; char *Buffer; } ANSI_STRING, *PANSI_STRING;
typedef struct { LIST_ENTRY ListEntry; char *ArcName; } ARC_DISK_SIGNATURE, *PARC_DISK_SIGNATURE;
typedef struct { LIST_ENTRY DiskSignatureListHead; } ARC_DISK_INFORMATION;
typedef struct { char *ArcBootDeviceName, *ArcHalDeviceName; ARC_DISK_INFORMATION *ArcDiskInformation; } LOADER_PARAMETER_BLOCK, *PLOADER_PARAMETER_BLOCK;
typedef struct { void *PhysicalDeviceObject; } DEVICE_NODE;

#include "arc_system_partition_defines.h"
static const char *Scenario;
static ANSI_STRING IoArcBootDeviceName, IoArcHalDeviceName;
static BOOLEAN IoRemoteBootClient;
static DEVICE_NODE RootNode, *IopRootDeviceNode = &RootNode;
static ULONG Attempts, Delays, SystemAttempt, BootAttempt;

static void RtlInitAnsiString(PANSI_STRING String, char *Source)
{
    String->Buffer = Source;
    String->Length = String->MaximumLength = (unsigned short)strlen(Source);
}
static BOOLEAN IopArcNameIsPrefixOf(PCSTR ArcName, PANSI_STRING Name)
{
    size_t Length = strlen(ArcName);
    return Length <= Name->Length && !strncasecmp(ArcName, Name->Buffer, Length);
}
static NTSTATUS IopCreateArcNamesDisk(PLOADER_PARAMETER_BLOCK LoaderBlock, BOOLEAN SingleDisk, PBOOLEAN FoundBoot)
{
    (void)LoaderBlock; (void)SingleDisk;
    *FoundBoot = Attempts >= BootAttempt;
    Attempts++;
    return STATUS_SUCCESS;
}
static NTSTATUS IopCreateArcNamesCd(PLOADER_PARAMETER_BLOCK LoaderBlock, BOOLEAN SingleDisk, PBOOLEAN FoundBoot)
{
    (void)LoaderBlock; (void)SingleDisk;
    *FoundBoot = FALSE;
    return STATUS_SUCCESS;
}
static BOOLEAN IopArcNameExists(PANSI_STRING ArcName)
{
    (void)ArcName;
    return Attempts > SystemAttempt;
}
static void KeDelayExecutionThread(int Mode, BOOLEAN Alertable, LARGE_INTEGER *Delay) { (void)Mode; (void)Alertable; (void)Delay; Delays++; }
static void PiPerformSyncDeviceAction(void *Device, int Action) { (void)Device; (void)Action; }

#include "arc_system_partition_wait.h"

static void Run(const char *Name, char *Boot, char *Hal, char *DiskName, ULONG BootAt, ULONG SystemAt, ULONG WantAttempts)
{
    static ARC_DISK_INFORMATION Information;
    static ARC_DISK_SIGNATURE Disk;
    LOADER_PARAMETER_BLOCK LoaderBlock = { Boot, Hal, &Information };

    Scenario = Name;
    Information.DiskSignatureListHead.Flink = Information.DiskSignatureListHead.Blink = &Information.DiskSignatureListHead;
    if (DiskName)
    {
        Disk.ArcName = DiskName;
        Disk.ListEntry.Flink = Disk.ListEntry.Blink = &Information.DiskSignatureListHead;
        Information.DiskSignatureListHead.Flink = Information.DiskSignatureListHead.Blink = &Disk.ListEntry;
    }
    memset(&IoArcBootDeviceName, 0, sizeof(IoArcBootDeviceName));
    memset(&IoArcHalDeviceName, 0, sizeof(IoArcHalDeviceName));
    Attempts = Delays = 0;
    BootAttempt = BootAt;
    SystemAttempt = SystemAt;
    IopCreateArcNames(&LoaderBlock);
    if (Attempts != WantAttempts)
    {
        printf("FAIL %s: %lu attempts, expected %lu\n", Name, Attempts, WantAttempts);
        exit(1);
    }
}

int main(void)
{
    Run("RAM disk boot, system disk arrives at the 4th attempt", "ramdisk(0)", "multi(0)disk(0)rdisk(0)partition(1)",
        "multi(0)disk(0)rdisk(0)", 0, 3, 4);
    Run("RAM disk boot, system disk never arrives", "ramdisk(0)", "multi(0)disk(0)rdisk(0)partition(1)",
        "multi(0)disk(0)rdisk(0)", 0, 1000, IOP_BOOT_DEVICE_WAIT_ATTEMPTS + 1);
    Run("RAM disk boot, the loader saw no such disk", "ramdisk(0)", "multi(0)disk(0)rdisk(0)partition(1)",
        "cdrom(0)", 0, 1000, 1);
    Run("RAM disk boot, the RAM disk is the system partition", "ramdisk(0)", "ramdisk(0)", "multi(0)disk(0)rdisk(0)",
        0, 1000, 1);
    Run("disk boot, boot disk arrives at the 3rd attempt", "multi(0)disk(0)rdisk(0)partition(2)",
        "multi(0)disk(0)rdisk(0)partition(1)", "multi(0)disk(0)rdisk(0)", 2, 1000, 3);
    printf("PASS\n");
    return 0;
}
