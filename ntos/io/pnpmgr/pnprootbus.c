/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     The root enumerator, the bus every other bus hangs from
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#include "../ioint.h"
#define NDEBUG
#include <debug.h>

/* PRIVATE DATA ***************************************************************/

typedef struct _PNPROOT_DEVICE
{
    LIST_ENTRY ListEntry;
    UNICODE_STRING DeviceId;
    UNICODE_STRING InstanceId;
    PDEVICE_OBJECT PhysicalDeviceObject;
    PCM_RESOURCE_LIST ResourceList;
    ULONG ResourceListSize;
    PWSTR CompatibleIds;
    ULONG CompatibleIdsSize;
    BOOLEAN FromRegistry;
} PNPROOT_DEVICE, *PPNPROOT_DEVICE;

typedef struct _PNPROOT_EXTENSION
{
    LIST_ENTRY DeviceListHead;
    ULONG DeviceListCount;
    KGUARDED_MUTEX Lock;
} PNPROOT_EXTENSION, *PPNPROOT_EXTENSION;

typedef struct _PNPROOT_PDO_EXTENSION
{
    PPNPROOT_DEVICE Device;
} PNPROOT_PDO_EXTENSION, *PPNPROOT_PDO_EXTENSION;

static PDEVICE_OBJECT PnpRootDeviceObject = NULL;
static PDRIVER_OBJECT PnpRootDriverObject = NULL;
static PNPROOT_EXTENSION PnpRootExtension;

static const UNICODE_STRING PnpRootDeviceName =
    RTL_CONSTANT_STRING(L"\\Device\\PnpRoot");

static const UNICODE_STRING PnpRootDriverName =
    RTL_CONSTANT_STRING(L"\\Driver\\PnpManager");

static const UNICODE_STRING PnpRootEnumerator =
    RTL_CONSTANT_STRING(L"ROOT");

static const UNICODE_STRING PnpRootEnumKeyName =
    RTL_CONSTANT_STRING(ENUM_ROOT L"\\ROOT");

#define PNPROOT_KEY_NAME_CHARS 256

/* PRIVATE FUNCTIONS **********************************************************/

VOID
PnpRootInitializeDevExtension(VOID)
{
    InitializeListHead(&PnpRootExtension.DeviceListHead);
    PnpRootExtension.DeviceListCount = 0;
    KeInitializeGuardedMutex(&PnpRootExtension.Lock);
}

static
NTSTATUS
PnpRootDuplicateString(
    _In_ PCUNICODE_STRING Source,
    _Out_ PUNICODE_STRING Target)
{
    PWCHAR Buffer;

    RtlInitEmptyUnicodeString(Target, NULL, 0);

    Buffer = ExAllocatePoolZero(PagedPool,
                                Source->Length + sizeof(WCHAR),
                                TAG_PNP_ROOT);
    if (Buffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    RtlCopyMemory(Buffer, Source->Buffer, Source->Length);

    Target->Buffer = Buffer;
    Target->Length = Source->Length;
    Target->MaximumLength = Source->Length + sizeof(WCHAR);

    return STATUS_SUCCESS;
}

NTSTATUS
PnpRootCreateDeviceObject(
    OUT PDEVICE_OBJECT *DeviceObject)
{
    NTSTATUS Status;

    PAGED_CODE();

    *DeviceObject = NULL;

    if (PnpRootDeviceObject != NULL)
    {
        *DeviceObject = PnpRootDeviceObject;
        return STATUS_SUCCESS;
    }

    if (PnpRootDriverObject == NULL) return STATUS_UNSUCCESSFUL;

    Status = IoCreateDevice(PnpRootDriverObject,
                            0,
                            (PUNICODE_STRING)&PnpRootDeviceName,
                            FILE_DEVICE_CONTROLLER,
                            FILE_DEVICE_SECURE_OPEN,
                            FALSE,
                            &PnpRootDeviceObject);
    if (!NT_SUCCESS(Status)) return Status;

    InterlockedOr((PLONG)&PnpRootDeviceObject->Flags, DO_BUS_ENUMERATED_DEVICE);

    *DeviceObject = PnpRootDeviceObject;

    return STATUS_SUCCESS;
}

static
PPNPROOT_DEVICE
PnpRootFindDevice(
    _In_ PCUNICODE_STRING DeviceName,
    _In_ PCUNICODE_STRING InstanceName);

static
VOID
PnpRootFreeRecord(
    _In_ PPNPROOT_DEVICE Device)
{
    if (Device->DeviceId.Buffer != NULL)
    {
        ExFreePoolWithTag(Device->DeviceId.Buffer, TAG_PNP_ROOT);
    }

    if (Device->InstanceId.Buffer != NULL)
    {
        ExFreePoolWithTag(Device->InstanceId.Buffer, TAG_PNP_ROOT);
    }

    if (Device->ResourceList != NULL)
    {
        ExFreePoolWithTag(Device->ResourceList, TAG_PNP_ROOT);
    }

    if (Device->CompatibleIds != NULL)
    {
        ExFreePoolWithTag(Device->CompatibleIds, TAG_PNP_ROOT);
    }

    ExFreePoolWithTag(Device, TAG_PNP_ROOT);
}

static
VOID
PnpRootFormatInstance(
    _In_ ULONG Number,
    _Out_writes_(4) PWCHAR Digits)
{
    ULONG Index;

    for (Index = 4; Index-- > 0; Number /= 10)
    {
        Digits[Index] = L'0' + (WCHAR)(Number % 10);
    }
}

/* A reported device is ROOT\<service>\<the lowest four-digit number no other device of that service holds> */
NTSTATUS
PnpRootCreateDevice(
    _In_ PCUNICODE_STRING ServiceName,
    _In_reads_bytes_opt_(CompatibleIdsSize) PCWSTR CompatibleIds,
    _In_ ULONG CompatibleIdsSize,
    _Out_ PDEVICE_OBJECT *PhysicalDeviceObject,
    _Out_opt_ PUNICODE_STRING FullInstancePath)
{
    PPNPROOT_PDO_EXTENSION PdoExtension;
    PDEVICE_OBJECT Pdo = NULL;
    PPNPROOT_DEVICE Device;
    NTSTATUS Status;
    USHORT Length;
    PWCHAR Buffer;
    PWCHAR PathBuffer = NULL;
    ULONG Number;

    PAGED_CODE();

    *PhysicalDeviceObject = NULL;

    if (FullInstancePath != NULL)
    {
        RtlInitEmptyUnicodeString(FullInstancePath, NULL, 0);
    }

    Device = ExAllocatePoolZero(PagedPool,
                                sizeof(PNPROOT_DEVICE),
                                TAG_PNP_ROOT);
    if (Device == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    InitializeListHead(&Device->ListEntry);

    Length = PnpRootEnumerator.Length + sizeof(WCHAR) + ServiceName->Length +
             sizeof(WCHAR);

    Buffer = ExAllocatePoolZero(PagedPool, Length, TAG_PNP_ROOT);
    if (Buffer != NULL)
    {
        RtlInitEmptyUnicodeString(&Device->DeviceId, Buffer, Length);
        RtlAppendUnicodeStringToString(&Device->DeviceId,
                                       (PUNICODE_STRING)&PnpRootEnumerator);
        RtlAppendUnicodeToString(&Device->DeviceId, L"\\");
        RtlAppendUnicodeStringToString(&Device->DeviceId, ServiceName);
    }

    Buffer = ExAllocatePoolZero(PagedPool, 5 * sizeof(WCHAR), TAG_PNP_ROOT);
    if (Buffer != NULL)
    {
        Device->InstanceId.Buffer = Buffer;
        Device->InstanceId.Length = 4 * sizeof(WCHAR);
        Device->InstanceId.MaximumLength = 5 * sizeof(WCHAR);
    }

    if (CompatibleIds != NULL && CompatibleIdsSize != 0)
    {
        Device->CompatibleIds = ExAllocatePoolZero(PagedPool,
                                                   CompatibleIdsSize,
                                                   TAG_PNP_ROOT);
        if (Device->CompatibleIds != NULL)
        {
            RtlCopyMemory(Device->CompatibleIds, CompatibleIds, CompatibleIdsSize);
            Device->CompatibleIdsSize = CompatibleIdsSize;
        }
    }

    if (Device->DeviceId.Buffer == NULL || Device->InstanceId.Buffer == NULL ||
        (CompatibleIds != NULL && CompatibleIdsSize != 0 &&
         Device->CompatibleIds == NULL))
    {
        PnpRootFreeRecord(Device);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    /* Nothing may fail any more once the device is on the list */
    Length = Device->DeviceId.Length + sizeof(WCHAR) +
             Device->InstanceId.Length + sizeof(WCHAR);

    if (FullInstancePath != NULL)
    {
        PathBuffer = ExAllocatePoolZero(PagedPool, Length, TAG_PNP_ROOT);
        if (PathBuffer == NULL)
        {
            PnpRootFreeRecord(Device);
            return STATUS_INSUFFICIENT_RESOURCES;
        }
    }

    Status = IoCreateDevice(PnpRootDriverObject,
                            sizeof(PNPROOT_PDO_EXTENSION),
                            NULL,
                            FILE_DEVICE_CONTROLLER,
                            FILE_AUTOGENERATED_DEVICE_NAME,
                            FALSE,
                            &Pdo);
    if (!NT_SUCCESS(Status))
    {
        if (PathBuffer != NULL) ExFreePoolWithTag(PathBuffer, TAG_PNP_ROOT);
        PnpRootFreeRecord(Device);
        return Status;
    }

    PdoExtension = Pdo->DeviceExtension;
    PdoExtension->Device = Device;

    Device->PhysicalDeviceObject = Pdo;

    InterlockedOr((PLONG)&Pdo->Flags, DO_BUS_ENUMERATED_DEVICE);
    InterlockedAnd((PLONG)&Pdo->Flags, ~DO_DEVICE_INITIALIZING);

    KeAcquireGuardedMutex(&PnpRootExtension.Lock);

    for (Number = 0; Number < 10000; Number++)
    {
        PnpRootFormatInstance(Number, Device->InstanceId.Buffer);

        if (PnpRootFindDevice(ServiceName, &Device->InstanceId) == NULL)
        {
            InsertTailList(&PnpRootExtension.DeviceListHead, &Device->ListEntry);
            PnpRootExtension.DeviceListCount++;
            break;
        }
    }

    KeReleaseGuardedMutex(&PnpRootExtension.Lock);

    if (Number == 10000)
    {
        PdoExtension->Device = NULL;
        IoDeleteDevice(Pdo);
        if (PathBuffer != NULL) ExFreePoolWithTag(PathBuffer, TAG_PNP_ROOT);
        PnpRootFreeRecord(Device);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    *PhysicalDeviceObject = Pdo;

    if (FullInstancePath == NULL) return STATUS_SUCCESS;

    RtlInitEmptyUnicodeString(FullInstancePath, PathBuffer, Length);
    RtlAppendUnicodeStringToString(FullInstancePath, &Device->DeviceId);
    RtlAppendUnicodeToString(FullInstancePath, L"\\");
    RtlAppendUnicodeStringToString(FullInstancePath, &Device->InstanceId);

    return STATUS_SUCCESS;
}

/* The device of one instance key under the enumerator's own key; the caller holds the lock */
static
PPNPROOT_DEVICE
PnpRootFindDevice(
    _In_ PCUNICODE_STRING DeviceName,
    _In_ PCUNICODE_STRING InstanceName)
{
    PPNPROOT_DEVICE Device;
    UNICODE_STRING Tail;
    PLIST_ENTRY Entry;
    USHORT Prefix = PnpRootEnumerator.Length + sizeof(WCHAR);

    for (Entry = PnpRootExtension.DeviceListHead.Flink;
         Entry != &PnpRootExtension.DeviceListHead;
         Entry = Entry->Flink)
    {
        Device = CONTAINING_RECORD(Entry, PNPROOT_DEVICE, ListEntry);

        if (Device->DeviceId.Length != Prefix + DeviceName->Length) continue;

        Tail.Buffer = Device->DeviceId.Buffer + Prefix / sizeof(WCHAR);
        Tail.Length = DeviceName->Length;
        Tail.MaximumLength = DeviceName->Length;

        if (RtlEqualUnicodeString(&Tail, DeviceName, TRUE) &&
            RtlEqualUnicodeString(&Device->InstanceId, InstanceName, TRUE))
        {
            return Device;
        }
    }

    return NULL;
}

static
NTSTATUS
PnpRootOpenInstanceKey(
    _In_ PCUNICODE_STRING DeviceName,
    _In_ PCUNICODE_STRING InstanceName,
    _Out_ PHANDLE InstanceKey)
{
    NTSTATUS Status;
    HANDLE RootKey;
    HANDLE DeviceKey;

    PAGED_CODE();

    *InstanceKey = NULL;

    Status = IopOpenRegistryKeyEx(&RootKey,
                                  NULL,
                                  (PUNICODE_STRING)&PnpRootEnumKeyName,
                                  KEY_READ);
    if (!NT_SUCCESS(Status)) return Status;

    Status = IopOpenRegistryKeyEx(&DeviceKey,
                                  RootKey,
                                  (PUNICODE_STRING)DeviceName,
                                  KEY_READ);
    ZwClose(RootKey);

    if (!NT_SUCCESS(Status)) return Status;

    Status = IopOpenRegistryKeyEx(InstanceKey,
                                  DeviceKey,
                                  (PUNICODE_STRING)InstanceName,
                                  KEY_READ);
    ZwClose(DeviceKey);

    return Status;
}

/* A device the registry records under the enumerator's key gets its device object */
static
NTSTATUS
PnpRootCreateRegistryDevice(
    _In_ PCUNICODE_STRING DeviceName,
    _In_ PCUNICODE_STRING InstanceName)
{
    PPNPROOT_PDO_EXTENSION PdoExtension;
    PPNPROOT_DEVICE Device;
    PDEVICE_OBJECT Pdo = NULL;
    NTSTATUS Status;
    USHORT Length;
    PWCHAR Buffer;

    PAGED_CODE();

    Device = ExAllocatePoolZero(PagedPool,
                                sizeof(PNPROOT_DEVICE),
                                TAG_PNP_ROOT);
    if (Device == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    Length = PnpRootEnumerator.Length + sizeof(WCHAR) + DeviceName->Length +
             sizeof(WCHAR);

    Buffer = ExAllocatePoolZero(PagedPool, Length, TAG_PNP_ROOT);
    if (Buffer == NULL)
    {
        ExFreePoolWithTag(Device, TAG_PNP_ROOT);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlInitEmptyUnicodeString(&Device->DeviceId, Buffer, Length);
    RtlAppendUnicodeStringToString(&Device->DeviceId,
                                   (PUNICODE_STRING)&PnpRootEnumerator);
    RtlAppendUnicodeToString(&Device->DeviceId, L"\\");
    RtlAppendUnicodeStringToString(&Device->DeviceId, DeviceName);

    Status = PnpRootDuplicateString(InstanceName, &Device->InstanceId);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Buffer, TAG_PNP_ROOT);
        ExFreePoolWithTag(Device, TAG_PNP_ROOT);
        return Status;
    }

    /* TODO: the boot configuration the instance records under LogConf is not handed out */
    Device->FromRegistry = TRUE;

    Status = IoCreateDevice(PnpRootDriverObject,
                            sizeof(PNPROOT_PDO_EXTENSION),
                            NULL,
                            FILE_DEVICE_CONTROLLER,
                            FILE_AUTOGENERATED_DEVICE_NAME,
                            FALSE,
                            &Pdo);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Device->InstanceId.Buffer, TAG_PNP_ROOT);
        ExFreePoolWithTag(Buffer, TAG_PNP_ROOT);
        ExFreePoolWithTag(Device, TAG_PNP_ROOT);
        return Status;
    }

    PdoExtension = Pdo->DeviceExtension;
    PdoExtension->Device = Device;

    Device->PhysicalDeviceObject = Pdo;

    InterlockedOr((PLONG)&Pdo->Flags, DO_BUS_ENUMERATED_DEVICE);
    InterlockedAnd((PLONG)&Pdo->Flags, ~DO_DEVICE_INITIALIZING);

    KeAcquireGuardedMutex(&PnpRootExtension.Lock);
    InsertTailList(&PnpRootExtension.DeviceListHead, &Device->ListEntry);
    PnpRootExtension.DeviceListCount++;
    KeReleaseGuardedMutex(&PnpRootExtension.Lock);

    return STATUS_SUCCESS;
}

static
BOOLEAN
PnpRootIsValueSet(
    _In_ HANDLE Key,
    _In_ PCWSTR ValueName)
{
    PKEY_VALUE_FULL_INFORMATION Information;
    BOOLEAN Set = FALSE;

    if (!NT_SUCCESS(IopGetRegistryValue(Key, (PWSTR)ValueName, &Information)))
    {
        return FALSE;
    }

    if (Information->Type == REG_DWORD &&
        Information->DataLength >= sizeof(ULONG))
    {
        Set = (*(PULONG)((PUCHAR)Information + Information->DataOffset) != 0);
    }

    ExFreePool(Information);

    return Set;
}

static
NTSTATUS
PnpRootEnumerateKeyName(
    _In_ HANDLE Key,
    _In_ ULONG Index,
    _Out_writes_bytes_(BufferSize) PKEY_BASIC_INFORMATION Buffer,
    _In_ ULONG BufferSize,
    _Out_ PUNICODE_STRING Name)
{
    NTSTATUS Status;
    ULONG Length;

    Status = ZwEnumerateKey(Key,
                            Index,
                            KeyBasicInformation,
                            Buffer,
                            BufferSize,
                            &Length);
    if (!NT_SUCCESS(Status)) return Status;

    if (Buffer->NameLength > MAXUSHORT) return STATUS_NAME_TOO_LONG;

    Name->Buffer = Buffer->Name;
    Name->Length = (USHORT)Buffer->NameLength;
    Name->MaximumLength = Name->Length;

    return STATUS_SUCCESS;
}

/*
 * Every instance the registry keeps under the enumerator's key is a device of
 * this bus, except one that is only a record: a phantom that nothing has
 * registered yet, or the trace of a device a driver reports by itself and will
 * report again.
 */
static
VOID
PnpRootScanRegistry(VOID)
{
    UCHAR DeviceBuffer[sizeof(KEY_BASIC_INFORMATION) +
                       PNPROOT_KEY_NAME_CHARS * sizeof(WCHAR)];
    UCHAR InstanceBuffer[sizeof(KEY_BASIC_INFORMATION) +
                         PNPROOT_KEY_NAME_CHARS * sizeof(WCHAR)];
    UNICODE_STRING DeviceName;
    UNICODE_STRING InstanceName;
    BOOLEAN Known;
    BOOLEAN Record;
    NTSTATUS Status;
    HANDLE RootKey;
    HANDLE DeviceKey;
    HANDLE InstanceKey;
    ULONG DeviceIndex;
    ULONG InstanceIndex;

    PAGED_CODE();

    Status = IopOpenRegistryKeyEx(&RootKey,
                                  NULL,
                                  (PUNICODE_STRING)&PnpRootEnumKeyName,
                                  KEY_READ);
    if (!NT_SUCCESS(Status)) return;

    for (DeviceIndex = 0; ; DeviceIndex++)
    {
        Status = PnpRootEnumerateKeyName(RootKey,
                                         DeviceIndex,
                                         (PKEY_BASIC_INFORMATION)DeviceBuffer,
                                         sizeof(DeviceBuffer),
                                         &DeviceName);
        if (Status == STATUS_NO_MORE_ENTRIES) break;
        if (!NT_SUCCESS(Status)) continue;

        Status = IopOpenRegistryKeyEx(&DeviceKey,
                                      RootKey,
                                      &DeviceName,
                                      KEY_READ);
        if (!NT_SUCCESS(Status)) continue;

        for (InstanceIndex = 0; ; InstanceIndex++)
        {
            Status = PnpRootEnumerateKeyName(
                DeviceKey,
                InstanceIndex,
                (PKEY_BASIC_INFORMATION)InstanceBuffer,
                sizeof(InstanceBuffer),
                &InstanceName);
            if (Status == STATUS_NO_MORE_ENTRIES) break;
            if (!NT_SUCCESS(Status)) continue;

            Status = IopOpenRegistryKeyEx(&InstanceKey,
                                          DeviceKey,
                                          &InstanceName,
                                          KEY_READ);
            if (!NT_SUCCESS(Status)) continue;

            Record = PnpRootIsValueSet(InstanceKey, L"Phantom") ||
                     PnpRootIsValueSet(InstanceKey, L"Legacy");

            ZwClose(InstanceKey);

            if (Record) continue;

            KeAcquireGuardedMutex(&PnpRootExtension.Lock);
            Known = (PnpRootFindDevice(&DeviceName, &InstanceName) != NULL);
            KeReleaseGuardedMutex(&PnpRootExtension.Lock);

            if (!Known) PnpRootCreateRegistryDevice(&DeviceName, &InstanceName);
        }

        ZwClose(DeviceKey);
    }

    ZwClose(RootKey);
}

BOOLEAN
PnpRootForgetDevice(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PAGED_CODE();

    if (DeviceObject->DriverObject != PnpRootDriverObject) return FALSE;

    PnpRootRetireDevice(DeviceObject);
    IoDeleteDevice(DeviceObject);
    return TRUE;
}

/*
 * An instance registered while the system runs becomes a device at once, a
 * phantom included: registering it is what makes it real. The path is the
 * instance path, ROOT\<device>\<instance>.
 */
NTSTATUS
PnpRootCreateInstance(
    _In_ PCUNICODE_STRING InstancePath)
{
    UNICODE_STRING Enumerator;
    UNICODE_STRING DeviceName;
    UNICODE_STRING InstanceName;
    BOOLEAN Known;
    NTSTATUS Status;
    HANDLE InstanceKey;
    USHORT Count = InstancePath->Length / sizeof(WCHAR);
    USHORT First;
    USHORT Second;

    PAGED_CODE();

    for (First = 0; First < Count; First++)
    {
        if (InstancePath->Buffer[First] == OBJ_NAME_PATH_SEPARATOR) break;
    }

    for (Second = First + 1; Second < Count; Second++)
    {
        if (InstancePath->Buffer[Second] == OBJ_NAME_PATH_SEPARATOR) break;
    }

    if (First == 0 || Second >= Count - 1 || Second == First + 1)
    {
        return STATUS_NO_SUCH_DEVICE;
    }

    Enumerator.Buffer = InstancePath->Buffer;
    Enumerator.Length = First * sizeof(WCHAR);
    Enumerator.MaximumLength = Enumerator.Length;

    if (!RtlEqualUnicodeString(&Enumerator, &PnpRootEnumerator, TRUE))
    {
        return STATUS_NO_SUCH_DEVICE;
    }

    DeviceName.Buffer = &InstancePath->Buffer[First + 1];
    DeviceName.Length = (Second - First - 1) * sizeof(WCHAR);
    DeviceName.MaximumLength = DeviceName.Length;

    InstanceName.Buffer = &InstancePath->Buffer[Second + 1];
    InstanceName.Length = (Count - Second - 1) * sizeof(WCHAR);
    InstanceName.MaximumLength = InstanceName.Length;

    Status = PnpRootOpenInstanceKey(&DeviceName, &InstanceName, &InstanceKey);
    if (!NT_SUCCESS(Status)) return STATUS_NO_SUCH_DEVICE;

    ZwClose(InstanceKey);

    KeAcquireGuardedMutex(&PnpRootExtension.Lock);
    Known = (PnpRootFindDevice(&DeviceName, &InstanceName) != NULL);
    KeReleaseGuardedMutex(&PnpRootExtension.Lock);

    if (Known) return STATUS_SUCCESS;

    return PnpRootCreateRegistryDevice(&DeviceName, &InstanceName);
}

/* The identifier list a registry instance carries is the one its installer wrote */
static
NTSTATUS
PnpRootQueryRegistryIds(
    _In_ PPNPROOT_DEVICE Device,
    _In_ PCWSTR ValueName,
    _Out_ PWSTR *Id)
{
    PKEY_VALUE_FULL_INFORMATION Information;
    UNICODE_STRING DeviceName;
    NTSTATUS Status;
    HANDLE InstanceKey;
    PWCHAR Buffer;
    USHORT Prefix = PnpRootEnumerator.Length + sizeof(WCHAR);

    PAGED_CODE();

    DeviceName.Buffer = Device->DeviceId.Buffer + Prefix / sizeof(WCHAR);
    DeviceName.Length = Device->DeviceId.Length - Prefix;
    DeviceName.MaximumLength = DeviceName.Length;

    Status = PnpRootOpenInstanceKey(&DeviceName,
                                    &Device->InstanceId,
                                    &InstanceKey);
    if (!NT_SUCCESS(Status)) return STATUS_NOT_SUPPORTED;

    Status = IopGetRegistryValue(InstanceKey, (PWSTR)ValueName, &Information);
    ZwClose(InstanceKey);

    if (!NT_SUCCESS(Status)) return STATUS_NOT_SUPPORTED;

    if (Information->Type != REG_MULTI_SZ ||
        Information->DataLength < 2 * sizeof(WCHAR))
    {
        ExFreePool(Information);
        return STATUS_NOT_SUPPORTED;
    }

    Buffer = ExAllocatePoolZero(PagedPool,
                                Information->DataLength + 2 * sizeof(WCHAR),
                                TAG_PNP_ROOT);
    if (Buffer == NULL)
    {
        ExFreePool(Information);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    RtlCopyMemory(Buffer,
                  (PUCHAR)Information + Information->DataOffset,
                  Information->DataLength & ~(sizeof(WCHAR) - 1));

    ExFreePool(Information);

    *Id = Buffer;

    return STATUS_SUCCESS;
}

NTSTATUS
PnpRootRegisterDevice(
    IN PDEVICE_OBJECT DeviceObject)
{
    PPNPROOT_PDO_EXTENSION PdoExtension;

    PAGED_CODE();

    if (DeviceObject->DriverObject != PnpRootDriverObject)
    {
        return STATUS_INVALID_PARAMETER;
    }

    PdoExtension = DeviceObject->DeviceExtension;
    if (PdoExtension == NULL || PdoExtension->Device == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    KeAcquireGuardedMutex(&PnpRootExtension.Lock);

    if (IsListEmpty(&PdoExtension->Device->ListEntry))
    {
        InsertTailList(&PnpRootExtension.DeviceListHead,
                       &PdoExtension->Device->ListEntry);
        PnpRootExtension.DeviceListCount++;
    }

    KeReleaseGuardedMutex(&PnpRootExtension.Lock);

    return STATUS_SUCCESS;
}

VOID
PnpRootRetireDevice(
    _In_ PDEVICE_OBJECT DeviceObject)
{
    PPNPROOT_PDO_EXTENSION PdoExtension;
    PPNPROOT_DEVICE Device;

    PAGED_CODE();

    if (DeviceObject->DriverObject != PnpRootDriverObject) return;

    PdoExtension = DeviceObject->DeviceExtension;
    if (PdoExtension == NULL || PdoExtension->Device == NULL) return;

    Device = PdoExtension->Device;
    PdoExtension->Device = NULL;

    KeAcquireGuardedMutex(&PnpRootExtension.Lock);

    RemoveEntryList(&Device->ListEntry);
    InitializeListHead(&Device->ListEntry);

    if (PnpRootExtension.DeviceListCount != 0)
    {
        PnpRootExtension.DeviceListCount--;
    }

    KeReleaseGuardedMutex(&PnpRootExtension.Lock);

    PnpRootFreeRecord(Device);
}

NTSTATUS
NTAPI
PnpRootAddDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT PhysicalDeviceObject)
{
    UNREFERENCED_PARAMETER(DriverObject);
    UNREFERENCED_PARAMETER(PhysicalDeviceObject);

    return STATUS_SUCCESS;
}

static
NTSTATUS
PnpRootQueryId(
    _In_ PPNPROOT_DEVICE Device,
    _In_ BUS_QUERY_ID_TYPE IdType,
    _Out_ PWSTR *Id)
{
    PWCHAR Buffer;
    USHORT Length;

    *Id = NULL;

    if (Device->FromRegistry && IdType == BusQueryHardwareIDs)
    {
        return PnpRootQueryRegistryIds(Device, L"HardwareID", Id);
    }

    if (Device->FromRegistry && IdType == BusQueryCompatibleIDs)
    {
        return PnpRootQueryRegistryIds(Device, L"CompatibleIDs", Id);
    }

    if (IdType == BusQueryCompatibleIDs && Device->CompatibleIds != NULL)
    {
        Buffer = ExAllocatePoolZero(PagedPool,
                                    Device->CompatibleIdsSize,
                                    TAG_PNP_ROOT);
        if (Buffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;

        RtlCopyMemory(Buffer, Device->CompatibleIds, Device->CompatibleIdsSize);
        *Id = Buffer;
        return STATUS_SUCCESS;
    }

    switch (IdType)
    {
        case BusQueryDeviceID:
            Length = Device->DeviceId.Length + sizeof(WCHAR);
            break;

        case BusQueryInstanceID:
            Length = Device->InstanceId.Length + sizeof(WCHAR);
            break;

        case BusQueryHardwareIDs:
            Length = Device->DeviceId.Length + 2 * sizeof(WCHAR);
            break;

        default:
            return STATUS_NOT_SUPPORTED;
    }

    Buffer = ExAllocatePoolZero(PagedPool, Length, TAG_PNP_ROOT);
    if (Buffer == NULL) return STATUS_INSUFFICIENT_RESOURCES;

    if (IdType == BusQueryInstanceID)
    {
        RtlCopyMemory(Buffer,
                      Device->InstanceId.Buffer,
                      Device->InstanceId.Length);
    }
    else
    {
        RtlCopyMemory(Buffer,
                      Device->DeviceId.Buffer,
                      Device->DeviceId.Length);
    }

    *Id = Buffer;

    return STATUS_SUCCESS;
}

static
NTSTATUS
PnpRootQueryDeviceRelations(
    _In_ PIRP Irp)
{
    PDEVICE_RELATIONS Relations;
    PPNPROOT_DEVICE Device;
    PLIST_ENTRY Entry;
    ULONG Count;
    ULONG Index = 0;
    ULONG Size;

    PAGED_CODE();

    PnpRootScanRegistry();

    KeAcquireGuardedMutex(&PnpRootExtension.Lock);

    Count = PnpRootExtension.DeviceListCount;

    Size = (ULONG)(FIELD_OFFSET(DEVICE_RELATIONS, Objects) +
                   Count * sizeof(PDEVICE_OBJECT));

    Relations = ExAllocatePoolZero(PagedPool, Size, TAG_PNP_ROOT);
    if (Relations == NULL)
    {
        KeReleaseGuardedMutex(&PnpRootExtension.Lock);
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    Entry = PnpRootExtension.DeviceListHead.Flink;
    while (Entry != &PnpRootExtension.DeviceListHead && Index < Count)
    {
        Device = CONTAINING_RECORD(Entry, PNPROOT_DEVICE, ListEntry);
        Entry = Entry->Flink;

        if (Device->PhysicalDeviceObject == NULL) continue;

        ObReferenceObject(Device->PhysicalDeviceObject);
        Relations->Objects[Index] = Device->PhysicalDeviceObject;
        Index++;
    }

    Relations->Count = Index;

    KeReleaseGuardedMutex(&PnpRootExtension.Lock);

    Irp->IoStatus.Information = (ULONG_PTR)Relations;

    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
PnpRootPnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION StackPtr = IoGetCurrentIrpStackLocation(Irp);
    PPNPROOT_PDO_EXTENSION PdoExtension;
    NTSTATUS Status = Irp->IoStatus.Status;
    PWSTR Id = NULL;

    PAGED_CODE();

    if (DeviceObject == PnpRootDeviceObject)
    {
        switch (StackPtr->MinorFunction)
        {
            case IRP_MN_QUERY_DEVICE_RELATIONS:
                if (StackPtr->Parameters.QueryDeviceRelations.Type !=
                    BusRelations)
                {
                    break;
                }

                Status = PnpRootQueryDeviceRelations(Irp);
                break;

            case IRP_MN_START_DEVICE:
            case IRP_MN_QUERY_REMOVE_DEVICE:
            case IRP_MN_REMOVE_DEVICE:
            case IRP_MN_CANCEL_REMOVE_DEVICE:
            case IRP_MN_STOP_DEVICE:
            case IRP_MN_QUERY_STOP_DEVICE:
            case IRP_MN_CANCEL_STOP_DEVICE:
            case IRP_MN_SURPRISE_REMOVAL:
                Status = STATUS_SUCCESS;
                break;

            default:
                break;
        }

        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);

        return Status;
    }

    PdoExtension = DeviceObject->DeviceExtension;

    switch (StackPtr->MinorFunction)
    {
        case IRP_MN_QUERY_ID:
            if (PdoExtension == NULL || PdoExtension->Device == NULL)
            {
                Status = STATUS_NO_SUCH_DEVICE;
                break;
            }

            /* A reported device has no hardware IDs of its own; the ones a driver above it supplied stand */
            if (!PdoExtension->Device->FromRegistry && StackPtr->Parameters.QueryId.IdType == BusQueryHardwareIDs)
            {
                Status = Irp->IoStatus.Status;
                break;
            }

            Status = PnpRootQueryId(PdoExtension->Device,
                                    StackPtr->Parameters.QueryId.IdType,
                                    &Id);
            if (NT_SUCCESS(Status)) Irp->IoStatus.Information = (ULONG_PTR)Id;
            break;

        case IRP_MN_QUERY_CAPABILITIES:
        {
            PDEVICE_CAPABILITIES Capabilities =
                StackPtr->Parameters.DeviceCapabilities.Capabilities;

            if (Capabilities->Version != 1)
            {
                Status = STATUS_UNSUCCESSFUL;
                break;
            }

            Capabilities->UniqueID = TRUE;
            Capabilities->SilentInstall = TRUE;
            Capabilities->RawDeviceOK = FALSE;
            Capabilities->Address = (ULONG)-1;
            Capabilities->UINumber = (ULONG)-1;

            Status = STATUS_SUCCESS;
            break;
        }

        case IRP_MN_QUERY_RESOURCES:
            if (PdoExtension == NULL || PdoExtension->Device == NULL)
                break;

            /* A device without a boot configuration has nothing to report, which is not a failure */
            if (PdoExtension->Device->ResourceList != NULL)
            {
                ULONG Size = PnpDetermineResourceListSize(PdoExtension->Device->ResourceList);
                PCM_RESOURCE_LIST Copy;

                ASSERT(Size >= FIELD_OFFSET(CM_RESOURCE_LIST, List));
                Copy = ExAllocatePoolWithTag(PagedPool, Size, TAG_PNP_ROOT);
                if (Copy == NULL)
                {
                    Status = STATUS_INSUFFICIENT_RESOURCES;
                    break;
                }

                RtlCopyMemory(Copy, PdoExtension->Device->ResourceList, Size);
                Irp->IoStatus.Information = (ULONG_PTR)Copy;
            }
            Status = STATUS_SUCCESS;
            break;

        case IRP_MN_QUERY_RESOURCE_REQUIREMENTS:
            if (PdoExtension == NULL || PdoExtension->Device == NULL)
                break;

            /* TODO: the requirements of a registry instance's LogConf are not reported */
            Status = STATUS_SUCCESS;
            break;

        case IRP_MN_QUERY_DEVICE_RELATIONS:
            if (StackPtr->Parameters.QueryDeviceRelations.Type !=
                TargetDeviceRelation)
            {
                break;
            }

            {
                PDEVICE_RELATIONS Relations;

                Relations = ExAllocatePoolZero(PagedPool,
                                               sizeof(DEVICE_RELATIONS),
                                               TAG_PNP_ROOT);
                if (Relations == NULL)
                {
                    Status = STATUS_INSUFFICIENT_RESOURCES;
                    break;
                }

                ObReferenceObject(DeviceObject);

                Relations->Count = 1;
                Relations->Objects[0] = DeviceObject;

                Irp->IoStatus.Information = (ULONG_PTR)Relations;
                Status = STATUS_SUCCESS;
            }
            break;

        case IRP_MN_START_DEVICE:
        case IRP_MN_QUERY_REMOVE_DEVICE:
        case IRP_MN_CANCEL_REMOVE_DEVICE:
        case IRP_MN_STOP_DEVICE:
        case IRP_MN_QUERY_STOP_DEVICE:
        case IRP_MN_CANCEL_STOP_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
            Status = STATUS_SUCCESS;
            break;

        case IRP_MN_REMOVE_DEVICE:

            /* A registry instance stays a device of the bus until it is uninstalled */
            if (PdoExtension != NULL &&
                PdoExtension->Device != NULL &&
                PdoExtension->Device->FromRegistry)
            {
                Status = STATUS_SUCCESS;
                break;
            }

            PnpRootRetireDevice(DeviceObject);
            Status = STATUS_SUCCESS;
            break;

        case IRP_MN_QUERY_PNP_DEVICE_STATE:
            Status = STATUS_SUCCESS;
            break;

        default:
            break;
    }

    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);

    return Status;
}

static
NTSTATUS
NTAPI
PnpRootPower(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PIO_STACK_LOCATION StackPtr = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status = Irp->IoStatus.Status;

    UNREFERENCED_PARAMETER(DeviceObject);

    if (StackPtr->MinorFunction == IRP_MN_SET_POWER ||
        StackPtr->MinorFunction == IRP_MN_QUERY_POWER)
    {
        Status = STATUS_SUCCESS;
        Irp->IoStatus.Status = Status;
    }

    PoStartNextPowerIrp(Irp);
    IoCompleteRequest(Irp, IO_NO_INCREMENT);

    return Status;
}

/* PUBLIC FUNCTIONS ***********************************************************/

NTSTATUS
NTAPI
PnpRootDriverEntry(
   IN PDRIVER_OBJECT DriverObject,
   IN PUNICODE_STRING RegistryPath)
{
    ULONG Index;

    PAGED_CODE();

    UNREFERENCED_PARAMETER(RegistryPath);

    if (DriverObject == NULL)
    {
        return IoCreateDriver((PUNICODE_STRING)&PnpRootDriverName,
                              PnpRootDriverEntry);
    }

    PnpRootDriverObject = DriverObject;
    IopRootDriverObject = DriverObject;

    for (Index = 0; Index <= IRP_MJ_MAXIMUM_FUNCTION; Index++)
    {
        DriverObject->MajorFunction[Index] = IopInvalidDeviceRequest;
    }

    DriverObject->MajorFunction[IRP_MJ_PNP] = PnpRootPnp;
    DriverObject->MajorFunction[IRP_MJ_POWER] = PnpRootPower;

    IoGetDrvObjExtension(DriverObject)->AddDevice = PnpRootAddDevice;

    return STATUS_SUCCESS;
}
