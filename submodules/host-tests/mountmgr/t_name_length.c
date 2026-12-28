/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Names near 64 KB do not wrap their 16-bit lengths
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/mountmgr/database.c"
#include "drivers/storage/mountmgr/device.c"
#include <hostrt.h>

#define GUARD_SIZE 0x20000
#define GUARD_BYTE 0xA5
#define VOLUME_NAME L"\\??\\Volume{00000000-0000-0000-0000-000000000001}\\"

typedef struct _BLOCK
{
    LIST_ENTRY Entry;
    SIZE_T Size;
    UCHAR Data[];
} BLOCK, *PBLOCK;

static LIST_ENTRY Blocks = { &Blocks, &Blocks };
static POBJECT_TYPE FileType;
POBJECT_TYPE *IoFileObjectType = &FileType;
static DEVICE_INFORMATION Devices[3];
static ULONG NameLength, Overruns;

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    PBLOCK Block = calloc(1, sizeof(*Block) + NumberOfBytes + GUARD_SIZE);

    Block->Size = NumberOfBytes;
    memset(Block->Data + NumberOfBytes, GUARD_BYTE, GUARD_SIZE);
    InsertTailList(&Blocks, &Block->Entry);
    return Block->Data;
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    PBLOCK Block = CONTAINING_RECORD(P, BLOCK, Data);
    ULONG i;

    for (i = 0; i < GUARD_SIZE && Block->Data[Block->Size + i] == GUARD_BYTE; i++);
    Overruns += i != GUARD_SIZE;
    RemoveEntryList(&Block->Entry);
    free(Block);
}

/* Frees what is left and tells whether nothing was, and whether every block was written within its size */
static BOOLEAN Clean(VOID)
{
    BOOLEAN Empty = IsListEmpty(&Blocks);
    BOOLEAN Result;

    while (!IsListEmpty(&Blocks))
        ExFreePoolWithTag(CONTAINING_RECORD(Blocks.Flink, BLOCK, Entry)->Data, 0);
    Result = Empty && !Overruns;
    Overruns = 0;
    return Result;
}

NTSTATUS NTAPI ZwOpenFile(PHANDLE FileHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                          PIO_STATUS_BLOCK IoStatusBlock, ULONG ShareAccess, ULONG OpenOptions)
{
    *FileHandle = (HANDLE)1;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle) { return STATUS_SUCCESS; }

NTSTATUS NTAPI ZwFsControlFile(HANDLE FileHandle, HANDLE Event, PIO_APC_ROUTINE ApcRoutine, PVOID ApcContext,
                               PIO_STATUS_BLOCK IoStatusBlock, ULONG FsControlCode, PVOID InputBuffer,
                               ULONG InputBufferLength, PVOID OutputBuffer, ULONG OutputBufferLength)
{
    PREPARSE_DATA_BUFFER Reparse = OutputBuffer;

    Reparse->MountPointReparseBuffer.SubstituteNameLength = sizeof(VOLUME_NAME) - sizeof(WCHAR);
    memcpy(Reparse->MountPointReparseBuffer.PathBuffer, VOLUME_NAME, sizeof(VOLUME_NAME) - sizeof(WCHAR));
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryInformationFile(HANDLE FileHandle, PIO_STATUS_BLOCK IoStatusBlock, PVOID FileInformation,
                                      ULONG Length, FILE_INFORMATION_CLASS FileInformationClass)
{
    PFILE_NAME_INFORMATION Name = FileInformation;

    Name->FileNameLength = NameLength;
    return Length < FIELD_OFFSET(FILE_NAME_INFORMATION, FileName) + NameLength ? STATUS_BUFFER_OVERFLOW : STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryVolumeInformationFile(HANDLE FileHandle, PIO_STATUS_BLOCK IoStatusBlock, PVOID FsInformation, ULONG Length,
                                            FS_INFORMATION_CLASS FsInformationClass)
{
    ((PFILE_FS_DEVICE_INFORMATION)FsInformation)->DeviceType = FILE_DEVICE_DISK;
    ((PFILE_FS_DEVICE_INFORMATION)FsInformation)->Characteristics = 0;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType,
                                         KPROCESSOR_MODE AccessMode, PVOID *Object, POBJECT_HANDLE_INFORMATION Information)
{
    static FILE_OBJECT File;

    *Object = &File;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObQueryNameString(PVOID Object, POBJECT_NAME_INFORMATION Information, ULONG Length, PULONG ReturnLength)
{
    memset(Information, 0, sizeof(*Information));
    return STATUS_SUCCESS;
}

NTSTATUS QueryDeviceInformation(PUNICODE_STRING SymbolicName, PUNICODE_STRING DeviceName, PMOUNTDEV_UNIQUE_ID *UniqueId,
                                PBOOLEAN Removable, PBOOLEAN DriveLetterAllowed, PBOOLEAN HasGuid, LPGUID StableGuid, PBOOLEAN IsFT)
{
    DeviceName->Length = DeviceName->MaximumLength = 2 * sizeof(WCHAR);
    DeviceName->Buffer = AllocatePool(DeviceName->MaximumLength);
    return STATUS_SUCCESS;
}

NTSTATUS FindDeviceInfo(PDEVICE_EXTENSION DeviceExtension, PUNICODE_STRING SymbolicName, BOOLEAN DeviceNameGiven,
                        PDEVICE_INFORMATION *DeviceInformation)
{
    *DeviceInformation = &Devices[0];
    return STATUS_SUCCESS;
}

VOID MountMgrNotify(PDEVICE_EXTENSION DeviceExtension) { }
VOID MountMgrNotifyNameChange(PDEVICE_EXTENSION DeviceExtension, PUNICODE_STRING DeviceName, BOOLEAN ValidateVolume) { }

static VOID SetText(PUNICODE_STRING String, USHORT Length, WCHAR Character)
{
    USHORT i;

    String->Length = String->MaximumLength = Length;
    String->Buffer = malloc(Length);
    for (i = 0; i < Length / sizeof(WCHAR); i++)
        String->Buffer[i] = Character;
}

static NTSTATUS DosPath(USHORT First, USHORT Second, PULONG Length)
{
    static WCHAR Letter[] = L"\\DosDevices\\C:";
    static ASSOCIATED_DEVICE_ENTRY Links[2];
    static SYMLINK_INFORMATION DriveLetter;
    static DEVICE_EXTENSION Extension;
    static UCHAR System[0x30000];
    PIRP Irp = HostAllocateIrp(1);
    PIO_STACK_LOCATION Stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;
    ULONG i;

    for (i = 0; i < RTL_NUMBER_OF(Devices); i++)
    {
        InitializeListHead(&Devices[i].SymbolicLinksListHead);
        InitializeListHead(&Devices[i].AssociatedDevicesHead);
    }
    for (i = 0; i < RTL_NUMBER_OF(Links); i++)
    {
        Links[i].DeviceInformation = &Devices[i + 1];
        SetText(&Links[i].String, i ? Second : First, (WCHAR)(L'a' + i));
        InsertTailList(&Devices[i].AssociatedDevicesHead, &Links[i].AssociatedDevicesEntry);
    }
    RtlInitUnicodeString(&DriveLetter.Name, Letter);
    DriveLetter.Online = TRUE;
    InsertTailList(&Devices[2].SymbolicLinksListHead, &DriveLetter.SymbolicLinksListEntry);
    memset(System, 0, sizeof(System));
    Irp->AssociatedIrp.SystemBuffer = System;
    Stack->Parameters.DeviceIoControl.InputBufferLength = sizeof(MOUNTMGR_TARGET_NAME);
    Stack->Parameters.DeviceIoControl.OutputBufferLength = sizeof(System);
    Status = MountMgrQueryDosVolumePath(&Extension, Irp);
    *Length = ((PMOUNTMGR_VOLUME_PATHS)System)->MultiSzLength;
    free(Irp);
    return Status;
}

int main(void)
{
    static WCHAR SymbolicBuffer[64], DeviceName[] = L"\\Device\\HarddiskVolume1";
    static DEVICE_EXTENSION Extension;
    static struct { MOUNTMGR_VOLUME_MOUNT_POINT Point; WCHAR Names[8]; } Input;
    UNICODE_STRING Symbolic = { 0, sizeof(SymbolicBuffer), SymbolicBuffer };
    UNICODE_STRING VolumeName, SourceDevice, SourceSymbolic = { 0 }, TargetVolume;
    FILE_REPARSE_POINT_INFORMATION Reparse = { 0 };
    ASSOCIATED_DEVICE_ENTRY Link = { .DeviceInformation = &Devices[1] };
    PIO_STACK_LOCATION Stack;
    BOOLEAN Invalid = FALSE;
    NTSTATUS Status;
    ULONG Length;
    PIRP Irp;

    NameLength = 65532;
    Status = QueryVolumeName(NULL, &Reparse, NULL, &Symbolic, &VolumeName);
    HOST_CHECK(Status == STATUS_SUCCESS && VolumeName.Length == 65532 && VolumeName.MaximumLength == 65534);
    FreePool(VolumeName.Buffer);
    HOST_CHECK(Clean());
    NameLength = 65534;
    Status = QueryVolumeName(NULL, &Reparse, NULL, &Symbolic, &VolumeName);
    HOST_CHECK_MSG(Status == STATUS_NAME_TOO_LONG, "a volume name of 65534 bytes gave 0x%08x", (unsigned)Status);
    HOST_CHECK(Clean());

    Status = DosPath(40000, 20000, &Length);
    HOST_CHECK(Status == STATUS_SUCCESS && Length == 60000 + 4 * sizeof(WCHAR));
    HOST_CHECK(Clean());
    Status = DosPath(40000, 40000, &Length);
    HOST_CHECK_MSG(Status == STATUS_INTEGER_OVERFLOW, "a path of 80000 bytes gave 0x%08x", (unsigned)Status);
    HOST_CHECK(Clean());

    InitializeListHead(&Devices[0].SymbolicLinksListHead);
    RtlInitUnicodeString(&Devices[1].DeviceName, DeviceName);
    SetText(&Link.String, 65532, L'a');
    Status = MountMgrValidateBackPointer(&Link, &Devices[0], &Invalid);
    HOST_CHECK(Status == STATUS_SUCCESS && Invalid);
    HOST_CHECK_MSG(Clean(), "the name of a back pointer of 65532 bytes was written past its buffer");

    Irp = HostAllocateIrp(1);
    Stack = IoGetCurrentIrpStackLocation(Irp);
    Input.Point.SourceVolumeNameOffset = Input.Point.TargetVolumeNameOffset = sizeof(Input.Point);
    Input.Point.SourceVolumeNameLength = Input.Point.TargetVolumeNameLength = sizeof(Input.Names);
    Irp->AssociatedIrp.SystemBuffer = &Input;
    Stack->Parameters.DeviceIoControl.InputBufferLength = sizeof(Input);
    Status = MountMgrVolumeMountPointChanged(&Extension, Irp, STATUS_UNSUCCESSFUL, &SourceDevice, &SourceSymbolic, &TargetVolume);
    HOST_CHECK_MSG(Status == STATUS_NAME_TOO_LONG, "a mount point of 65534 bytes gave 0x%08x", (unsigned)Status);
    HOST_CHECK(!SourceSymbolic.Buffer && Clean());
    return HOST_CHECK_DONE();
}
