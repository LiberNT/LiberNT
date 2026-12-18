/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Deleting a mount point writes a live reference, deletes the final one and discards a stale zero-reference entry
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/storage/mountmgr/device.c"
#include <hostrt.h>
#include <stdlib.h>
#include <string.h>

PWSTR DatabasePath = L"DB";

static OBJECT_TYPE *FakeFileObjectType;
POBJECT_TYPE *IoFileObjectType = &FakeFileObjectType;

static DEVICE_OBJECT FakeDeviceObject;
static FILE_OBJECT FakeFileObject;
static LONG LiveAllocations;
static int WriteCalls, DeleteCalls, CloseCalls, GetCalls, FileNameQueryCalls;
static ULONG WrittenReferences;
static PDEVICE_INFORMATION HostInfo, TargetInfo;
static PDATABASE_ENTRY EntryTemplate;
static ULONG EntryTemplateSize;
static UCHAR UniqueBytes[4] = { 0x11, 0x22, 0x33, 0x44 };
static WCHAR HostDeviceText[] = L"\\Device\\HostVolume";
static WCHAR TargetDeviceText[] = L"\\Device\\TargetVolume";
static WCHAR TargetVolumeText[] = L"\\??\\Volume{11111111-2222-3333-4444-555555555555}";
static WCHAR ObjectDeviceText[] = L"\\Device\\HostVolume";
static WCHAR JunctionText[] = L"\\j";

PVOID NTAPI ExAllocatePoolWithTag(POOL_TYPE PoolType, SIZE_T NumberOfBytes, ULONG Tag)
{
    PVOID Block = calloc(1, NumberOfBytes ? NumberOfBytes : 1);
    if (Block)
        LiveAllocations++;
    return Block;
}

VOID NTAPI ExFreePoolWithTag(PVOID P, ULONG Tag)
{
    if (P)
        LiveAllocations--;
    free(P);
}

NTSTATUS NTAPI ZwOpenFile(PHANDLE FileHandle, ACCESS_MASK DesiredAccess, POBJECT_ATTRIBUTES ObjectAttributes,
                          PIO_STATUS_BLOCK IoStatusBlock, ULONG ShareAccess, ULONG OpenOptions)
{
    *FileHandle = (HANDLE)1;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwClose(HANDLE Handle)
{
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ZwQueryVolumeInformationFile(HANDLE FileHandle, PIO_STATUS_BLOCK IoStatusBlock, PVOID FsInformation,
                                            ULONG Length, FS_INFORMATION_CLASS FsInformationClass)
{
    PFILE_FS_DEVICE_INFORMATION Info = FsInformation;
    RtlZeroMemory(Info, sizeof(*Info));
    Info->DeviceType = FILE_DEVICE_DISK;
    Info->Characteristics = 0;
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObReferenceObjectByHandle(HANDLE Handle, ACCESS_MASK DesiredAccess, POBJECT_TYPE ObjectType,
                                         KPROCESSOR_MODE AccessMode, PVOID *Object,
                                         POBJECT_HANDLE_INFORMATION HandleInformation)
{
    FakeFileObject.DeviceObject = &FakeDeviceObject;
    *Object = &FakeFileObject;
    return STATUS_SUCCESS;
}

LONG_PTR FASTCALL ObfDereferenceObject(PVOID Object)
{
    return 0;
}

NTSTATUS NTAPI ZwQueryInformationFile(HANDLE FileHandle, PIO_STATUS_BLOCK IoStatusBlock, PVOID FileInformation,
                                      ULONG Length, FILE_INFORMATION_CLASS FileInformationClass)
{
    PFILE_NAME_INFORMATION Name = FileInformation;
    ULONG Needed = (ULONG)(sizeof(JunctionText) - sizeof(WCHAR));

    FileNameQueryCalls++;
    Name->FileNameLength = Needed;
    if (FileNameQueryCalls == 1)
        return STATUS_BUFFER_OVERFLOW;
    memcpy(Name->FileName, JunctionText, Needed);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI ObQueryNameString(PVOID Object, POBJECT_NAME_INFORMATION ObjectNameInfo, ULONG Length,
                                 PULONG ReturnLength)
{
    ULONG NameBytes = sizeof(ObjectDeviceText) - sizeof(WCHAR);
    ULONG Needed = sizeof(OBJECT_NAME_INFORMATION) + NameBytes;

    if (Length < Needed)
    {
        *ReturnLength = Needed;
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    ObjectNameInfo->Name.Length = (USHORT)NameBytes;
    ObjectNameInfo->Name.MaximumLength = (USHORT)NameBytes;
    ObjectNameInfo->Name.Buffer = (PWSTR)((PUCHAR)ObjectNameInfo + sizeof(OBJECT_NAME_INFORMATION));
    memcpy(ObjectNameInfo->Name.Buffer, ObjectDeviceText, NameBytes);
    *ReturnLength = Needed;
    return STATUS_SUCCESS;
}

static BOOLEAN SameText(PCUNICODE_STRING String, PCWSTR Text)
{
    SIZE_T Chars = 0;
    while (Text[Chars])
        Chars++;
    return String->Length == Chars * sizeof(WCHAR) && memcmp(String->Buffer, Text, String->Length) == 0;
}

static VOID ReturnAllocatedDeviceName(PUNICODE_STRING DeviceName, PCWSTR Text)
{
    SIZE_T Chars = 0;
    while (Text[Chars])
        Chars++;
    DeviceName->Length = (USHORT)(Chars * sizeof(WCHAR));
    DeviceName->MaximumLength = DeviceName->Length;
    DeviceName->Buffer = AllocatePool(DeviceName->Length);
    memcpy(DeviceName->Buffer, Text, DeviceName->Length);
}

NTSTATUS QueryDeviceInformation(_In_ PUNICODE_STRING SymbolicName,
                                _Out_opt_ PUNICODE_STRING DeviceName,
                                _Out_opt_ PMOUNTDEV_UNIQUE_ID* UniqueId,
                                _Out_opt_ PBOOLEAN Removable,
                                _Out_opt_ PBOOLEAN DriveLetterAllowed,
                                _Out_opt_ PBOOLEAN HasGuid,
                                _Inout_opt_ LPGUID StableGuid,
                                _Out_opt_ PBOOLEAN IsFT)
{
    if (DeviceName)
    {
        if (SameText(SymbolicName, ObjectDeviceText))
            ReturnAllocatedDeviceName(DeviceName, HostDeviceText);
        else
            ReturnAllocatedDeviceName(DeviceName, TargetDeviceText);
    }
    return STATUS_SUCCESS;
}

NTSTATUS FindDeviceInfo(IN PDEVICE_EXTENSION DeviceExtension,
                        IN PUNICODE_STRING SymbolicName,
                        IN BOOLEAN DeviceNameGiven,
                        OUT PDEVICE_INFORMATION * DeviceInformation)
{
    if (SameText(SymbolicName, TargetVolumeText) || SameText(SymbolicName, TargetDeviceText))
        *DeviceInformation = TargetInfo;
    else
        *DeviceInformation = HostInfo;
    return STATUS_SUCCESS;
}

VOID MountMgrNotify(IN PDEVICE_EXTENSION DeviceExtension)
{
}

VOID MountMgrNotifyNameChange(IN PDEVICE_EXTENSION DeviceExtension,
                              IN PUNICODE_STRING DeviceName,
                              IN BOOLEAN ValidateVolume)
{
}

VOID ReconcileThisDatabaseWithMaster(IN PDEVICE_EXTENSION DeviceExtension,
                                     IN PDEVICE_INFORMATION DeviceInformation)
{
}

HANDLE OpenRemoteDatabase(IN PDEVICE_INFORMATION DeviceInformation,
                          IN BOOLEAN MigrateDatabase)
{
    return (HANDLE)2;
}

PDATABASE_ENTRY GetRemoteDatabaseEntry(IN HANDLE Database,
                                       IN LONG StartingOffset)
{
    PDATABASE_ENTRY Copy;

    if (GetCalls++ != 0)
        return NULL;
    Copy = AllocatePool(EntryTemplateSize);
    memcpy(Copy, EntryTemplate, EntryTemplateSize);
    return Copy;
}

NTSTATUS WriteRemoteDatabaseEntry(IN HANDLE Database,
                                  IN LONG Offset,
                                  IN PDATABASE_ENTRY Entry)
{
    WriteCalls++;
    WrittenReferences = Entry->EntryReferences;
    return STATUS_SUCCESS;
}

NTSTATUS DeleteRemoteDatabaseEntry(IN HANDLE Database,
                                   IN LONG StartingOffset)
{
    DeleteCalls++;
    return STATUS_SUCCESS;
}

NTSTATUS CloseRemoteDatabase(IN HANDLE Database)
{
    CloseCalls++;
    return STATUS_SUCCESS;
}

static PVOID Pool(SIZE_T Size)
{
    return ExAllocatePoolWithTag(PagedPool, Size, 'AtnM');
}

static VOID InitUnicode(PUNICODE_STRING String, PCWSTR Text)
{
    SIZE_T Chars = 0;
    while (Text[Chars])
        Chars++;
    String->Length = (USHORT)(Chars * sizeof(WCHAR));
    String->MaximumLength = String->Length;
    String->Buffer = (PWSTR)Text;
}

static PDATABASE_ENTRY MakeEntryTemplate(ULONG References)
{
    ULONG NameBytes = (ULONG)((sizeof(TargetVolumeText) - sizeof(WCHAR)));
    ULONG Size = sizeof(DATABASE_ENTRY) + NameBytes + sizeof(UniqueBytes);
    PDATABASE_ENTRY Entry = calloc(1, Size);

    Entry->EntrySize = Size;
    Entry->EntryReferences = References;
    Entry->SymbolicNameOffset = sizeof(DATABASE_ENTRY);
    Entry->SymbolicNameLength = (USHORT)NameBytes;
    Entry->UniqueIdOffset = (USHORT)(sizeof(DATABASE_ENTRY) + NameBytes);
    Entry->UniqueIdLength = sizeof(UniqueBytes);
    memcpy((PUCHAR)Entry + Entry->SymbolicNameOffset, TargetVolumeText, NameBytes);
    memcpy((PUCHAR)Entry + Entry->UniqueIdOffset, UniqueBytes, sizeof(UniqueBytes));
    EntryTemplateSize = Size;
    return Entry;
}

typedef struct _SCENARIO_STATE {
    DEVICE_INFORMATION Host;
    DEVICE_INFORMATION Target;
    PUNIQUE_ID_REPLICATE Replicate;
    PASSOCIATED_DEVICE_ENTRY Association;
    LONG BaselineAllocations;
} SCENARIO_STATE;

static VOID SetupScenario(SCENARIO_STATE *State, ULONG References, BOOLEAN WithReplica)
{
    static DEVICE_EXTENSION Extension;
    RtlZeroMemory(State, sizeof(*State));
    RtlZeroMemory(&Extension, sizeof(Extension));

    HostInfo = &State->Host;
    TargetInfo = &State->Target;
    InitializeListHead(&HostInfo->DeviceListEntry);
    InitializeListHead(&HostInfo->SymbolicLinksListHead);
    InitializeListHead(&HostInfo->ReplicatedUniqueIdsListHead);
    InitializeListHead(&HostInfo->AssociatedDevicesHead);
    InitializeListHead(&TargetInfo->DeviceListEntry);
    InitializeListHead(&TargetInfo->SymbolicLinksListHead);
    InitializeListHead(&TargetInfo->ReplicatedUniqueIdsListHead);
    InitializeListHead(&TargetInfo->AssociatedDevicesHead);

    if (WithReplica)
    {
        State->Replicate = Pool(sizeof(*State->Replicate));
        State->Replicate->UniqueId = Pool(sizeof(MOUNTDEV_UNIQUE_ID) + sizeof(UniqueBytes));
        State->Replicate->UniqueId->UniqueIdLength = sizeof(UniqueBytes);
        memcpy(State->Replicate->UniqueId->UniqueId, UniqueBytes, sizeof(UniqueBytes));
        InsertTailList(&HostInfo->ReplicatedUniqueIdsListHead, &State->Replicate->ReplicatedUniqueIdsListEntry);
    }

    State->Association = Pool(sizeof(*State->Association));
    State->Association->String.Length = sizeof(JunctionText) - sizeof(WCHAR);
    State->Association->String.MaximumLength = State->Association->String.Length + sizeof(WCHAR);
    State->Association->String.Buffer = Pool(State->Association->String.MaximumLength);
    memcpy(State->Association->String.Buffer, JunctionText, State->Association->String.Length);
    State->Association->String.Buffer[State->Association->String.Length / sizeof(WCHAR)] = 0;
    State->Association->DeviceInformation = HostInfo;
    InsertTailList(&TargetInfo->AssociatedDevicesHead, &State->Association->AssociatedDevicesEntry);

    WriteCalls = DeleteCalls = CloseCalls = GetCalls = 0;
    WrittenReferences = 99;
    EntryTemplate = MakeEntryTemplate(References);
    State->BaselineAllocations = LiveAllocations;
}

static NTSTATUS RunDelete(SCENARIO_STATE *State)
{
    static DEVICE_EXTENSION Extension;
    static IO_STACK_LOCATION Stack;
    static IRP Irp;
    static UCHAR InputBuffer[256];
    PMOUNTMGR_VOLUME_MOUNT_POINT Input = (PMOUNTMGR_VOLUME_MOUNT_POINT)InputBuffer;
    ULONG SourceBytes = sizeof(JunctionText) - sizeof(WCHAR);
    ULONG TargetBytes = sizeof(TargetVolumeText) - sizeof(WCHAR);

    RtlZeroMemory(&Extension, sizeof(Extension));
    InitializeListHead(&Extension.DeviceListHead);
    RtlZeroMemory(&Stack, sizeof(Stack));
    RtlZeroMemory(&Irp, sizeof(Irp));
    RtlZeroMemory(InputBuffer, sizeof(InputBuffer));
    FileNameQueryCalls = 0;

    Input->SourceVolumeNameOffset = sizeof(*Input);
    Input->SourceVolumeNameLength = (USHORT)SourceBytes;
    Input->TargetVolumeNameOffset = (USHORT)(sizeof(*Input) + SourceBytes);
    Input->TargetVolumeNameLength = (USHORT)TargetBytes;
    memcpy(InputBuffer + Input->SourceVolumeNameOffset, JunctionText, SourceBytes);
    memcpy(InputBuffer + Input->TargetVolumeNameOffset, TargetVolumeText, TargetBytes);

    Stack.Parameters.DeviceIoControl.InputBufferLength = Input->TargetVolumeNameOffset + TargetBytes;
    Irp.AssociatedIrp.SystemBuffer = Input;
    Irp.Tail.Overlay.CurrentStackLocation = &Stack;

    return MountMgrVolumeMountPointDeleted(&Extension, &Irp, STATUS_SUCCESS);
}

static VOID TestStaleEntry(BOOLEAN WithReplica)
{
    static SCENARIO_STATE State;
    NTSTATUS Status;
    LONG After, Expected;

    LiveAllocations = 0;
    SetupScenario(&State, 0, WithReplica);
    Expected = State.BaselineAllocations - (WithReplica ? 4 : 2);
    Status = RunDelete(&State);
    After = LiveAllocations;
    HOST_CHECK(Status == STATUS_SUCCESS);
    HOST_CHECK_MSG(DeleteCalls == 1 && WriteCalls == 0,
                   "a stale zero-reference entry wrote %d times with refs %lu and deleted %d times",
                   WriteCalls, (unsigned long)WrittenReferences, DeleteCalls);
    HOST_CHECK_MSG(IsListEmpty(&State.Host.ReplicatedUniqueIdsListHead),
                   "a stale zero-reference entry retained its replicated unique ID");
    HOST_CHECK_MSG(IsListEmpty(&State.Target.AssociatedDevicesHead),
                   "the deleted junction retained its associated device entry");
    HOST_CHECK_MSG(CloseCalls == 1, "the remote database was closed %d times", CloseCalls);
    HOST_CHECK_MSG(After == Expected,
                   "the zero-reference case had allocation balance %ld, expected %ld",
                   (long)After, (long)Expected);
    if (!IsListEmpty(&State.Host.ReplicatedUniqueIdsListHead))
    {
        RemoveEntryList(&State.Replicate->ReplicatedUniqueIdsListEntry);
        FreePool(State.Replicate->UniqueId);
        FreePool(State.Replicate);
    }
    free(EntryTemplate);
}

static VOID TestFinalReferenceWithoutReplica(VOID)
{
    static SCENARIO_STATE State;
    NTSTATUS Status;

    LiveAllocations = 0;
    SetupScenario(&State, 1, FALSE);
    Status = RunDelete(&State);
    HOST_CHECK(Status == STATUS_UNSUCCESSFUL);
    HOST_CHECK_MSG(DeleteCalls == 1 && WriteCalls == 0,
                   "the final reference wrote %d times and deleted %d times", WriteCalls, DeleteCalls);
    HOST_CHECK_MSG(!IsListEmpty(&State.Target.AssociatedDevicesHead),
                   "a final reference without a replicated unique ID dropped its associated device entry");
    HOST_CHECK_MSG(CloseCalls == 1, "the remote database was closed %d times", CloseCalls);
    HOST_CHECK_MSG(LiveAllocations == State.BaselineAllocations,
                   "the final reference without a replica had allocation balance %ld, expected %ld",
                   (long)LiveAllocations, (long)State.BaselineAllocations);
    RemoveEntryList(&State.Association->AssociatedDevicesEntry);
    FreePool(State.Association->String.Buffer);
    FreePool(State.Association);
    free(EntryTemplate);
}

int main(void)
{
    {
        static SCENARIO_STATE State;
        NTSTATUS Status;
        LONG After;

        LiveAllocations = 0;
        SetupScenario(&State, 2, TRUE);
        Status = RunDelete(&State);
        After = LiveAllocations;
        HOST_CHECK(Status == STATUS_SUCCESS);
        HOST_CHECK_MSG(WriteCalls == 1 && WrittenReferences == 1 && DeleteCalls == 0,
                       "a surviving reference wrote %d times with refs %lu and deleted %d times",
                       WriteCalls, (unsigned long)WrittenReferences, DeleteCalls);
        HOST_CHECK_MSG(!IsListEmpty(&State.Host.ReplicatedUniqueIdsListHead),
                       "a surviving reference lost its replicated unique ID");
        HOST_CHECK_MSG(IsListEmpty(&State.Target.AssociatedDevicesHead),
                       "the deleted junction retained its associated device entry");
        HOST_CHECK_MSG(CloseCalls == 1, "the remote database was closed %d times", CloseCalls);
        HOST_CHECK_MSG(After == State.BaselineAllocations - 2,
                       "the surviving-reference case had allocation balance %ld, expected %ld",
                       (long)After, (long)State.BaselineAllocations - 2);
        if (!IsListEmpty(&State.Host.ReplicatedUniqueIdsListHead))
        {
            RemoveEntryList(&State.Replicate->ReplicatedUniqueIdsListEntry);
            FreePool(State.Replicate->UniqueId);
            FreePool(State.Replicate);
        }
        free(EntryTemplate);
    }

    {
        static SCENARIO_STATE State;
        NTSTATUS Status;
        LONG After;

        LiveAllocations = 0;
        SetupScenario(&State, 1, TRUE);
        Status = RunDelete(&State);
        After = LiveAllocations;
        HOST_CHECK(Status == STATUS_SUCCESS);
        HOST_CHECK_MSG(DeleteCalls == 1 && WriteCalls == 0,
                       "the final reference wrote %d times and deleted %d times", WriteCalls, DeleteCalls);
        HOST_CHECK_MSG(IsListEmpty(&State.Host.ReplicatedUniqueIdsListHead),
                       "the final reference retained its replicated unique ID");
        HOST_CHECK_MSG(IsListEmpty(&State.Target.AssociatedDevicesHead),
                       "the deleted junction retained its associated device entry");
        HOST_CHECK_MSG(CloseCalls == 1, "the remote database was closed %d times", CloseCalls);
        HOST_CHECK_MSG(After == State.BaselineAllocations - 4,
                       "the final-reference case had allocation balance %ld, expected %ld",
                       (long)After, (long)State.BaselineAllocations - 4);
        if (!IsListEmpty(&State.Host.ReplicatedUniqueIdsListHead))
        {
            RemoveEntryList(&State.Replicate->ReplicatedUniqueIdsListEntry);
            FreePool(State.Replicate->UniqueId);
            FreePool(State.Replicate);
        }
        free(EntryTemplate);
    }

    TestStaleEntry(TRUE);
    TestStaleEntry(FALSE);
    TestFinalReferenceWithoutReplica();

    {
        int CheckResult = HOST_CHECK_DONE();
        if (!CheckResult)
            puts("PASS: deleting a mount point writes a live reference, deletes the final one and discards a stale zero-reference entry");
        return CheckResult;
    }
}
