# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     A created mount point fails cleanly when its unique ID replica cannot be allocated
# COPYRIGHT:   Copyright 2026 LiberNT

import argparse
from pathlib import Path
import re
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
device = (args.root / "drivers/storage/mountmgr/device.c").read_text()
match = re.search(r"\nNTSTATUS\nMountMgrVolumeMountPointCreated\(", device)
routine = device[match.start() + 1:device.index("\n}\n", match.start()) + 3]

fixture = r"""
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IN
#define OUT
typedef void VOID, *PVOID, *HANDLE;
typedef unsigned char UCHAR, BOOLEAN;
typedef uint16_t USHORT, WCHAR, *PWSTR;
typedef uint32_t ULONG;
typedef int32_t LONG, NTSTATUS;
typedef uintptr_t ULONG_PTR;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct { int Dummy; } IRP, *PIRP;
typedef struct { USHORT UniqueIdLength; UCHAR UniqueId[1]; } MOUNTDEV_UNIQUE_ID, *PMOUNTDEV_UNIQUE_ID;
typedef struct { LIST_ENTRY ReplicatedUniqueIdsListEntry; PMOUNTDEV_UNIQUE_ID UniqueId; } UNIQUE_ID_REPLICATE, *PUNIQUE_ID_REPLICATE;
typedef struct { ULONG EntrySize; ULONG EntryReferences; USHORT SymbolicNameOffset, SymbolicNameLength, UniqueIdOffset, UniqueIdLength; } DATABASE_ENTRY, *PDATABASE_ENTRY;
typedef struct _DEVICE_INFORMATION { LIST_ENTRY ReplicatedUniqueIdsListHead; LIST_ENTRY AssociatedDevicesHead; UNICODE_STRING SymbolicName; BOOLEAN SkipNotifications; } DEVICE_INFORMATION, *PDEVICE_INFORMATION;
typedef struct { LIST_ENTRY AssociatedDevicesEntry; PDEVICE_INFORMATION DeviceInformation; UNICODE_STRING String; } ASSOCIATED_DEVICE_ENTRY, *PASSOCIATED_DEVICE_ENTRY;
typedef struct { PDEVICE_INFORMATION Source, Target; } DEVICE_EXTENSION, *PDEVICE_EXTENSION;
#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_PENDING ((NTSTATUS)0x103)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define UNICODE_NULL ((WCHAR)0)
#define RtlCopyMemory memmove

static int Checks, Failures;
static const char *Case;
#define CHECK(x) do { Checks++; if (!(x)) { \
    Failures++; fprintf(stderr, "%s: line %d: %s\n", Case, __LINE__, #x); \
} } while (0)

static int Outstanding, FailReplica, Writes;
static PVOID AllocatePool(size_t Size)
{
    if (FailReplica && Size == sizeof(UNIQUE_ID_REPLICATE))
        return NULL;
    Outstanding++;
    return calloc(1, Size);
}
static VOID FreePool(PVOID P) { Outstanding--; free(P); }

static WCHAR TargetName[] = { '\\', '?', '?', '\\', 'V', 'o', 'l' };
static NTSTATUS MountMgrVolumeMountPointChanged(PDEVICE_EXTENSION Extension, PIRP Irp, NTSTATUS LockStatus,
                                                PUNICODE_STRING SourceDevice, PUNICODE_STRING SourceSymbolic, PUNICODE_STRING TargetVolume)
{
    (void)Extension; (void)Irp; (void)LockStatus;
    SourceDevice->Length = SourceDevice->MaximumLength = 4;
    SourceDevice->Buffer = AllocatePool(4);
    SourceSymbolic->Length = SourceSymbolic->MaximumLength = 8;
    SourceSymbolic->Buffer = AllocatePool(8);
    TargetVolume->Length = TargetVolume->MaximumLength = sizeof(TargetName);
    TargetVolume->Buffer = TargetName;
    return STATUS_SUCCESS;
}
static NTSTATUS FindDeviceInfo(PDEVICE_EXTENSION Extension, PUNICODE_STRING Name, BOOLEAN DeviceName, PDEVICE_INFORMATION *Information)
{
    (void)DeviceName;
    *Information = Name->Buffer == TargetName ? Extension->Target : Extension->Source;
    return STATUS_SUCCESS;
}
static NTSTATUS QueryVolumeName(HANDLE Root, PVOID Reparse, PUNICODE_STRING File, PUNICODE_STRING Symbolic, PUNICODE_STRING Volume)
{
    (void)Root; (void)Reparse; (void)File; (void)Symbolic; (void)Volume;
    return STATUS_INSUFFICIENT_RESOURCES;
}
static NTSTATUS MountMgrQuerySymbolicLink(PUNICODE_STRING Name, PUNICODE_STRING Target) { (void)Name; (void)Target; return STATUS_INSUFFICIENT_RESOURCES; }
static VOID PostOnlineNotification(PDEVICE_EXTENSION Extension, PUNICODE_STRING Name) { (void)Extension; (void)Name; }
static HANDLE OpenRemoteDatabase(PDEVICE_INFORMATION Information, BOOLEAN Migrate) { (void)Information; (void)Migrate; return (HANDLE)1; }
static PDATABASE_ENTRY GetRemoteDatabaseEntry(HANDLE Database, LONG Offset) { (void)Database; (void)Offset; return NULL; }
static NTSTATUS WriteRemoteDatabaseEntry(HANDLE Database, LONG Offset, PDATABASE_ENTRY Entry) { (void)Database; (void)Offset; (void)Entry; return STATUS_SUCCESS; }
static NTSTATUS AddRemoteDatabaseEntry(HANDLE Database, PDATABASE_ENTRY Entry) { (void)Database; (void)Entry; Writes++; return STATUS_SUCCESS; }
static NTSTATUS CloseRemoteDatabase(HANDLE Database) { (void)Database; return STATUS_SUCCESS; }
static BOOLEAN RtlEqualUnicodeString(PUNICODE_STRING A, PUNICODE_STRING B, BOOLEAN CaseInsensitive) { (void)A; (void)B; (void)CaseInsensitive; return FALSE; }
static NTSTATUS QueryDeviceInformation(PUNICODE_STRING Symbolic, PUNICODE_STRING Device, PMOUNTDEV_UNIQUE_ID *UniqueId, PVOID a, PVOID b, PVOID c, PVOID d, PVOID e)
{
    (void)Symbolic; (void)Device; (void)a; (void)b; (void)c; (void)d; (void)e;
    *UniqueId = AllocatePool(sizeof(MOUNTDEV_UNIQUE_ID) + 8);
    (*UniqueId)->UniqueIdLength = 8;
    return STATUS_SUCCESS;
}
static void InitializeListHead(PLIST_ENTRY Head) { Head->Flink = Head->Blink = Head; }
static void InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry) { Entry->Flink = Head; Entry->Blink = Head->Blink; Head->Blink->Flink = Entry; Head->Blink = Entry; }
#define IsListEmpty(h) ((h)->Flink == (h))
""" + routine + r"""
int main(void)
{
    DEVICE_INFORMATION Source, Target;
    DEVICE_EXTENSION Extension = { &Source, &Target };
    IRP Irp;
    NTSTATUS Status;

    memset(&Source, 0, sizeof(Source));
    memset(&Target, 0, sizeof(Target));
    InitializeListHead(&Source.ReplicatedUniqueIdsListHead);
    InitializeListHead(&Source.AssociatedDevicesHead);
    InitializeListHead(&Target.ReplicatedUniqueIdsListHead);
    InitializeListHead(&Target.AssociatedDevicesHead);
    Target.SkipNotifications = TRUE;

    Case = "unique ID replica cannot be allocated";
    FailReplica = 1;
    Status = MountMgrVolumeMountPointCreated(&Extension, &Irp, STATUS_SUCCESS);
    CHECK(Status == STATUS_INSUFFICIENT_RESOURCES);
    CHECK(Writes == 0);
    CHECK(Outstanding == 0 && IsListEmpty(&Source.ReplicatedUniqueIdsListHead) && IsListEmpty(&Target.AssociatedDevicesHead));

    Case = "mount point created";
    FailReplica = 0;
    Writes = 0;
    Status = MountMgrVolumeMountPointCreated(&Extension, &Irp, STATUS_SUCCESS);
    CHECK(Status == STATUS_SUCCESS && Writes == 1 && !IsListEmpty(&Source.ReplicatedUniqueIdsListHead) &&
          !IsListEmpty(&Target.AssociatedDevicesHead));

    printf("mountmgr mount point created: %d checks, %d failures\n", Checks, Failures);
    return Failures ? 1 : 0;
}
"""

with tempfile.TemporaryDirectory() as directory:
    source = Path(directory) / "test.c"
    program = Path(directory) / "test"
    source.write_text(fixture)
    subprocess.run([args.cc, "-std=gnu11", "-Wall", "-Wno-unused-function", "-Wno-unused-variable", "-o", str(program), str(source)],
                   check=True)
    raise SystemExit(subprocess.run([str(program)]).returncode)
