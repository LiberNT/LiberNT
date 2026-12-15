# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     The mount manager keeps names near 64 KB within their 16-bit lengths and their buffers
# COPYRIGHT:   Copyright 2026 LiberNT
#
# FILE_NAME_INFORMATION.FileNameLength is a ULONG; FastFAT returns up to
# 65534 bytes (its full name is a UNICODE_STRING). Every buffer the code under
# test allocates gets 128 KB of guard bytes after the size it asked for, so
# a copy or a write past that size shows when the guards are checked.

import argparse
from pathlib import Path
import re
import subprocess
import tempfile


def function(source: str, name: str) -> str:
    match = re.search(r"\nNTSTATUS\n" + name + r"\(", source)
    return source[match.start() + 1:source.index("\n}\n", match.start()) + 3]


parser = argparse.ArgumentParser()
parser.add_argument("--root", type=Path, required=True)
parser.add_argument("--cc", required=True)
args = parser.parse_args()
mountmgr = args.root / "drivers/storage/mountmgr"
database = (mountmgr / "database.c").read_text()
device = (mountmgr / "device.c").read_text()

fixture = r"""
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IN
#define OUT
#define OPTIONAL
typedef void VOID, *PVOID, *HANDLE;
typedef unsigned char UCHAR, BOOLEAN, *PBOOLEAN;
typedef uint16_t USHORT, WCHAR, *PWSTR;
typedef uint32_t ULONG;
typedef int32_t LONG, NTSTATUS;
typedef uintptr_t ULONG_PTR;
typedef int64_t LONGLONG;
typedef union { LONGLONG QuadPart; } LARGE_INTEGER;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct { USHORT Length, MaximumLength; PWSTR Buffer; } UNICODE_STRING, *PUNICODE_STRING;
typedef struct { PUNICODE_STRING ObjectName; ULONG Attributes; HANDLE RootDirectory; } OBJECT_ATTRIBUTES;
typedef struct { NTSTATUS Status; ULONG_PTR Information; } IO_STATUS_BLOCK;
typedef struct { LARGE_INTEGER FileReference; ULONG Tag; } FILE_REPARSE_POINT_INFORMATION, *PFILE_REPARSE_POINT_INFORMATION;
typedef struct { ULONG FileNameLength; WCHAR FileName[1]; } FILE_NAME_INFORMATION, *PFILE_NAME_INFORMATION;
typedef struct { ULONG DeviceType; ULONG Characteristics; } FILE_FS_DEVICE_INFORMATION;
typedef struct { UNICODE_STRING Name; } OBJECT_NAME_INFORMATION, *POBJECT_NAME_INFORMATION;
typedef struct { ULONG ReparseTag; USHORT ReparseDataLength, Reserved;
                 struct { USHORT SubstituteNameOffset, SubstituteNameLength, PrintNameOffset, PrintNameLength; WCHAR PathBuffer[1]; } MountPointReparseBuffer;
               } REPARSE_DATA_BUFFER, *PREPARSE_DATA_BUFFER;
typedef struct { int Dummy; } DEVICE_OBJECT, *PDEVICE_OBJECT;
typedef struct { PDEVICE_OBJECT DeviceObject; } FILE_OBJECT, *PFILE_OBJECT;
typedef struct { struct { struct { ULONG OutputBufferLength, InputBufferLength; } DeviceIoControl; } Parameters; } IO_STACK_LOCATION, *PIO_STACK_LOCATION;
typedef struct { struct { PVOID SystemBuffer; } AssociatedIrp; IO_STATUS_BLOCK IoStatus; IO_STACK_LOCATION Stack; } IRP, *PIRP;
typedef struct { USHORT DeviceNameLength; WCHAR DeviceName[1]; } MOUNTMGR_TARGET_NAME, *PMOUNTMGR_TARGET_NAME;
typedef struct { ULONG MultiSzLength; WCHAR MultiSz[1]; } MOUNTMGR_VOLUME_PATHS, *PMOUNTMGR_VOLUME_PATHS;
typedef struct { USHORT SourceVolumeNameOffset, SourceVolumeNameLength, TargetVolumeNameOffset, TargetVolumeNameLength; } MOUNTMGR_VOLUME_MOUNT_POINT, *PMOUNTMGR_VOLUME_MOUNT_POINT;
typedef struct _DEVICE_INFORMATION { LIST_ENTRY SymbolicLinksListHead; LIST_ENTRY AssociatedDevicesHead; UNICODE_STRING DeviceName; } DEVICE_INFORMATION, *PDEVICE_INFORMATION;
typedef struct { LIST_ENTRY SymbolicLinksListEntry; UNICODE_STRING Name; BOOLEAN Online; } SYMLINK_INFORMATION, *PSYMLINK_INFORMATION;
typedef struct { LIST_ENTRY AssociatedDevicesEntry; PDEVICE_INFORMATION DeviceInformation; UNICODE_STRING String; } ASSOCIATED_DEVICE_ENTRY, *PASSOCIATED_DEVICE_ENTRY;
typedef struct { PDEVICE_INFORMATION Device; } DEVICE_EXTENSION, *PDEVICE_EXTENSION;
#define TRUE 1
#define FALSE 0
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define STATUS_SUCCESS ((NTSTATUS)0)
#define STATUS_PENDING ((NTSTATUS)0x103)
#define STATUS_BUFFER_OVERFLOW ((NTSTATUS)0x80000005)
#define STATUS_INTEGER_OVERFLOW ((NTSTATUS)0xC0000095)
#define STATUS_INVALID_PARAMETER ((NTSTATUS)0xC000000D)
#define STATUS_BUFFER_TOO_SMALL ((NTSTATUS)0xC0000023)
#define STATUS_OBJECT_NAME_NOT_FOUND ((NTSTATUS)0xC0000034)
#define STATUS_INSUFFICIENT_RESOURCES ((NTSTATUS)0xC000009A)
#define STATUS_INFO_LENGTH_MISMATCH ((NTSTATUS)0xC0000004)
#define STATUS_NOT_FOUND ((NTSTATUS)0xC0000225)
#define STATUS_NAME_TOO_LONG ((NTSTATUS)0xC0000106)
#define UNICODE_NULL ((WCHAR)0)
#define UNICODE_STRING_MAX_BYTES ((USHORT)65534)
#define OBJ_KERNEL_HANDLE 0x200
#define OBJ_CASE_INSENSITIVE 0x40
#define SYNCHRONIZE 0x100000
#define FILE_READ_ATTRIBUTES 0x80
#define FILE_SHARE_READ 1
#define FILE_SHARE_WRITE 2
#define FILE_SHARE_DELETE 4
#define FILE_SYNCHRONOUS_IO_NONALERT 0x20
#define FILE_OPEN_REPARSE_POINT 0x200000
#define FILE_OPEN_BY_FILE_ID 0x2000
#define FILE_DEVICE_DISK 7
#define FILE_DEVICE_VIRTUAL_DISK 0x24
#define FILE_REMOTE_DEVICE 0x10
#define FILE_REMOVABLE_MEDIA 1
#define FSCTL_GET_REPARSE_POINT 0x900A8
#define MAXIMUM_REPARSE_DATA_BUFFER_SIZE (16 * 1024)
#define FileNameInformation 9
#define FileFsDeviceInformation 4
#define KernelMode 0
#define LETTER_POSITION 0xC
#define MAX_DEVICES 0x3E8
#define FIELD_OFFSET(t, f) offsetof(t, f)
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
#define IsListEmpty(h) ((h)->Flink == (h))
#define RtlCopyMemory memmove
#define RtlMoveMemory memmove
#define MOUNTMGR_IS_VOLUME_NAME(s) 1
#define MOUNTMGR_IS_DRIVE_LETTER(s) ((s)->Length == 28 && (s)->Buffer[12] >= 'A' && (s)->Buffer[13] == ':')
#define InitializeObjectAttributes(p, n, a, r, s) ((p)->ObjectName = (n), (p)->Attributes = (a), (p)->RootDirectory = (r))
#define IoGetCurrentIrpStackLocation(i) (&(i)->Stack)
static PVOID FileObjectType, *IoFileObjectType = &FileObjectType;

static int Checks, Failures;
static const char *Case;
#define CHECK(x) do { Checks++; if (!(x)) { \
    Failures++; fprintf(stderr, "%s: line %d: %s\n", Case, __LINE__, #x); \
} } while (0)

#define GUARD 0x20000
typedef struct { unsigned char *Base; size_t Size; int Live; } BLOCK;
static BLOCK Blocks[64];
static int BlockCount, Outstanding;
static int GuardsIntact(void)
{
    int i;
    size_t j;
    for (i = 0; i < BlockCount; i++)
        for (j = 0; j < GUARD; j++)
            if (Blocks[i].Base[Blocks[i].Size + j] != 0xA5)
                return 0;
    return 1;
}
static void ResetBlocks(void)
{
    int i;
    for (i = 0; i < BlockCount; i++)
        free(Blocks[i].Base);
    BlockCount = Outstanding = 0;
}
static PVOID AllocatePool(size_t Size)
{
    unsigned char *Base = malloc(Size + GUARD);
    memset(Base, 0, Size);
    memset(Base + Size, 0xA5, GUARD);
    Blocks[BlockCount].Base = Base;
    Blocks[BlockCount].Size = Size;
    Blocks[BlockCount++].Live = 1;
    Outstanding++;
    return Base;
}
static VOID FreePool(PVOID P)
{
    int i;
    for (i = 0; i < BlockCount; i++)
        if (Blocks[i].Base == P && Blocks[i].Live)
        {
            Blocks[i].Live = 0;
            Outstanding--;
        }
}

static ULONG NameLength;
static int Queries;
static NTSTATUS ZwOpenFile(HANDLE *Handle, ULONG Access, OBJECT_ATTRIBUTES *Attributes, IO_STATUS_BLOCK *Iosb, ULONG Share, ULONG Options)
{
    (void)Access; (void)Attributes; (void)Iosb; (void)Share; (void)Options;
    *Handle = (HANDLE)1;
    return NameLength ? STATUS_SUCCESS : STATUS_OBJECT_NAME_NOT_FOUND;
}
static NTSTATUS ZwClose(HANDLE Handle) { (void)Handle; return STATUS_SUCCESS; }
static const WCHAR Target[] = { '\\', '?', '?', '\\', 'V', '\\' };
static NTSTATUS ZwFsControlFile(HANDLE Handle, HANDLE Event, PVOID Apc, PVOID ApcContext, IO_STATUS_BLOCK *Iosb, ULONG Code,
                                PVOID In, ULONG InLength, PVOID Out, ULONG OutLength)
{
    PREPARSE_DATA_BUFFER Reparse = Out;
    (void)Handle; (void)Event; (void)Apc; (void)ApcContext; (void)Iosb; (void)Code; (void)In; (void)InLength; (void)OutLength;
    Reparse->MountPointReparseBuffer.SubstituteNameOffset = 0;
    Reparse->MountPointReparseBuffer.SubstituteNameLength = sizeof(Target);
    memcpy(Reparse->MountPointReparseBuffer.PathBuffer, Target, sizeof(Target));
    return STATUS_SUCCESS;
}
static NTSTATUS ZwQueryInformationFile(HANDLE Handle, IO_STATUS_BLOCK *Iosb, PVOID Buffer, ULONG Length, int Class)
{
    PFILE_NAME_INFORMATION Name = Buffer;
    (void)Handle; (void)Iosb; (void)Class;
    Queries++;
    Name->FileNameLength = NameLength;
    if (Length < offsetof(FILE_NAME_INFORMATION, FileName) + NameLength)
        return STATUS_BUFFER_OVERFLOW;
    memset(Name->FileName, 'a', NameLength);
    return STATUS_SUCCESS;
}
static NTSTATUS ZwQueryVolumeInformationFile(HANDLE Handle, IO_STATUS_BLOCK *Iosb, PVOID Buffer, ULONG Length, int Class)
{
    FILE_FS_DEVICE_INFORMATION *Info = Buffer;
    (void)Handle; (void)Iosb; (void)Length; (void)Class;
    Info->DeviceType = FILE_DEVICE_DISK;
    Info->Characteristics = 0;
    return STATUS_SUCCESS;
}
static DEVICE_OBJECT VolumeDevice;
static FILE_OBJECT VolumeFile = { &VolumeDevice };
static NTSTATUS ObReferenceObjectByHandle(HANDLE Handle, ULONG Access, PVOID Type, int Mode, PVOID *Object, PVOID Info)
{
    (void)Handle; (void)Access; (void)Type; (void)Mode; (void)Info;
    *Object = &VolumeFile;
    return STATUS_SUCCESS;
}
static VOID ObDereferenceObject(PVOID Object) { (void)Object; }
static NTSTATUS ObQueryNameString(PVOID Object, POBJECT_NAME_INFORMATION Info, ULONG Length, ULONG *Returned)
{
    (void)Object; (void)Length; (void)Returned;
    Info->Name.Length = Info->Name.MaximumLength = 0;
    Info->Name.Buffer = NULL;
    return STATUS_SUCCESS;
}
static NTSTATUS QueryDeviceInformation(PUNICODE_STRING Symbolic, PUNICODE_STRING Device, PVOID a, PVOID b, PVOID c, PVOID d, PVOID e, PVOID f)
{
    (void)Symbolic; (void)a; (void)b; (void)c; (void)d; (void)e; (void)f;
    Device->Length = Device->MaximumLength = 2;
    Device->Buffer = AllocatePool(2);
    return STATUS_SUCCESS;
}
static VOID MountMgrNotify(PDEVICE_EXTENSION Extension) { (void)Extension; }
static VOID MountMgrNotifyNameChange(PDEVICE_EXTENSION Extension, PUNICODE_STRING Name, BOOLEAN Validate) { (void)Extension; (void)Name; (void)Validate; }
static NTSTATUS FindDeviceInfo(PDEVICE_EXTENSION Extension, PUNICODE_STRING Name, BOOLEAN DeviceName, PDEVICE_INFORMATION *Information)
{
    (void)Name; (void)DeviceName;
    *Information = Extension->Device;
    return STATUS_SUCCESS;
}
static VOID ReconcileThisDatabaseWithMaster(PDEVICE_EXTENSION Extension, PDEVICE_INFORMATION Information) { (void)Extension; (void)Information; }
static BOOLEAN RtlEqualUnicodeString(PUNICODE_STRING A, PUNICODE_STRING B, BOOLEAN CaseInsensitive) { (void)CaseInsensitive; return A->Length == B->Length && !memcmp(A->Buffer, B->Buffer, A->Length); }
static NTSTATUS RtlAppendUnicodeStringToString(PUNICODE_STRING Destination, PUNICODE_STRING Source)
{
    if (Destination->Length + Source->Length > Destination->MaximumLength)
        return STATUS_BUFFER_TOO_SMALL;
    memmove((char *)Destination->Buffer + Destination->Length, Source->Buffer, Source->Length);
    Destination->Length += Source->Length;
    return STATUS_SUCCESS;
}
static void InitializeListHead(PLIST_ENTRY Head) { Head->Flink = Head->Blink = Head; }
static void InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry) { Entry->Flink = Head; Entry->Blink = Head->Blink; Head->Blink->Flink = Entry; Head->Blink = Entry; }
""" + function(database, "QueryVolumeName") + function(device, "MountMgrQueryDosVolumePath") + \
    function(device, "MountMgrValidateBackPointer") + function(device, "MountMgrVolumeMountPointChanged") + r"""
static WCHAR *Text(size_t Bytes, WCHAR Fill)
{
    WCHAR *Buffer = malloc(Bytes + sizeof(WCHAR));
    size_t i;
    for (i = 0; i < Bytes / sizeof(WCHAR); i++)
        Buffer[i] = Fill;
    return Buffer;
}

int main(void)
{
    static WCHAR SymbolicBuffer[64];
    static WCHAR VolumeDeviceName[] = { '\\','D','e','v','i','c','e','\\','H','a','r','d','d','i','s','k','V','o','l','u','m','e','1' };
    static WCHAR Letter[] = { '\\','D','o','s','D','e','v','i','c','e','s','\\','C',':' };
    UNICODE_STRING Symbolic = { 0, sizeof(SymbolicBuffer), SymbolicBuffer };
    UNICODE_STRING VolumeName;
    FILE_REPARSE_POINT_INFORMATION Reparse = { { 0 }, 0 };
    DEVICE_INFORMATION Devices[3];
    ASSOCIATED_DEVICE_ENTRY Links[2];
    SYMLINK_INFORMATION DriveLetter;
    DEVICE_EXTENSION Extension = { &Devices[0] };
    static union { MOUNTMGR_TARGET_NAME Target; MOUNTMGR_VOLUME_PATHS Paths; MOUNTMGR_VOLUME_MOUNT_POINT Point; unsigned char Bytes[0x30000]; } System;
    IRP Irp;
    BOOLEAN Invalid;
    UNICODE_STRING SourceDevice, SourceSymbolic, TargetVolume;
    NTSTATUS Status;
    int i;

    Case = "volume name of 65534 bytes";
    NameLength = 65534;
    Status = QueryVolumeName(NULL, &Reparse, NULL, &Symbolic, &VolumeName);
    CHECK(GuardsIntact());
    CHECK(Status == STATUS_NAME_TOO_LONG && Outstanding == 0);
    ResetBlocks();

    Case = "volume name of 65532 bytes";
    NameLength = 65532;
    Status = QueryVolumeName(NULL, &Reparse, NULL, &Symbolic, &VolumeName);
    CHECK(Status == STATUS_SUCCESS && VolumeName.Length == 65532 && VolumeName.MaximumLength == 65534 && GuardsIntact());
    ResetBlocks();

    Case = "DOS path through two mount points of 40000 bytes";
    for (i = 0; i < 3; i++)
    {
        InitializeListHead(&Devices[i].SymbolicLinksListHead);
        InitializeListHead(&Devices[i].AssociatedDevicesHead);
    }
    for (i = 0; i < 2; i++)
    {
        Links[i].DeviceInformation = &Devices[i + 1];
        Links[i].String.Length = Links[i].String.MaximumLength = 40000;
        Links[i].String.Buffer = Text(40000, (WCHAR)('a' + i));
        InsertTailList(&Devices[i].AssociatedDevicesHead, &Links[i].AssociatedDevicesEntry);
    }
    DriveLetter.Name.Length = DriveLetter.Name.MaximumLength = sizeof(Letter);
    DriveLetter.Name.Buffer = Letter;
    DriveLetter.Online = TRUE;
    InsertTailList(&Devices[2].SymbolicLinksListHead, &DriveLetter.SymbolicLinksListEntry);
    memset(&Irp, 0, sizeof(Irp));
    Irp.AssociatedIrp.SystemBuffer = &System;
    Irp.Stack.Parameters.DeviceIoControl.InputBufferLength = sizeof(MOUNTMGR_TARGET_NAME);
    Irp.Stack.Parameters.DeviceIoControl.OutputBufferLength = sizeof(System);
    System.Target.DeviceNameLength = 0;
    Status = MountMgrQueryDosVolumePath(&Extension, &Irp);
    CHECK(GuardsIntact());
    CHECK(Status == STATUS_INTEGER_OVERFLOW && Outstanding == 0);
    ResetBlocks();

    Case = "back pointer through a mount point of 65532 bytes";
    Links[0].String.Length = Links[0].String.MaximumLength = 65532;
    free(Links[0].String.Buffer);
    Links[0].String.Buffer = Text(65532, 'a');
    Devices[1].DeviceName.Length = Devices[1].DeviceName.MaximumLength = sizeof(VolumeDeviceName);
    Devices[1].DeviceName.Buffer = VolumeDeviceName;
    NameLength = 0;
    Invalid = FALSE;
    Status = MountMgrValidateBackPointer(&Links[0], &Devices[0], &Invalid);
    CHECK(GuardsIntact());
    CHECK(Status == STATUS_SUCCESS && Invalid && Outstanding == 0);
    ResetBlocks();

    Case = "mount point source of 65534 bytes";
    memset(&System, 0, sizeof(System));
    Irp.Stack.Parameters.DeviceIoControl.InputBufferLength = sizeof(MOUNTMGR_VOLUME_MOUNT_POINT) + 16;
    System.Point.SourceVolumeNameOffset = sizeof(MOUNTMGR_VOLUME_MOUNT_POINT);
    System.Point.SourceVolumeNameLength = 4;
    System.Point.TargetVolumeNameOffset = sizeof(MOUNTMGR_VOLUME_MOUNT_POINT) + 4;
    System.Point.TargetVolumeNameLength = 4;
    NameLength = 65534;
    SourceSymbolic.Length = 0;
    SourceSymbolic.Buffer = NULL;
    Status = MountMgrVolumeMountPointChanged(&Extension, &Irp, STATUS_PENDING, &SourceDevice, &SourceSymbolic, &TargetVolume);
    CHECK(Status == STATUS_NAME_TOO_LONG && SourceSymbolic.Buffer == NULL);
    ResetBlocks();

    printf("mountmgr name length: %d checks, %d failures\n", Checks, Failures);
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
