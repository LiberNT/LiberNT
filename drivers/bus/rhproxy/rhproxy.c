/*
 * PROJECT:     LiberNT Resource Hub proxy
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Expose the firmware-declared GPIO pins and I2C buses to user mode
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <initguid.h>
#include <devpropdef.h>
#include <devpkey.h>
#include <acpiioct.h>
#include <spb.h>
#include <gpio.h>
#include <reshub.h>
#include <ntstrsafe.h>
#include <ndk/iofuncs.h>
#include <libernt/drivers/rhproxy.h>

#define NDEBUG
#include <debug.h>

#define RHP_TAG 'PxhR'
#define RHP_I2C_ADDRESS_SLOTS (0x80 + 0x400)
#define RHP_I2C_SLOT_EXCLUSIVE 0x8000
#define RHP_I2C_STANDARD_SPEED 100000
#define RHP_I2C_FAST_SPEED 400000
#define RHP_I2C_TEN_BIT_ADDRESSING 0x0001
#define RHP_DSD_OUTPUT_LENGTH 4096
#define RHP_GPIO_PULL_DEFAULT 0
#define RHP_GPIO_PULL_UP 1
#define RHP_GPIO_PULL_DOWN 2
#define RHP_GPIO_PULL_NONE 3
#define RHP_GPIO_NO_PIN MAXULONG

DEFINE_GUID(RhpDsdPropertiesUuid, 0xdaffd814, 0x6eba, 0x4d8c, 0x8a, 0x91, 0xbc, 0x9b, 0xbf, 0x4a, 0xa3, 0x01);

typedef struct _RHP_I2C_BUS
{
    LIST_ENTRY Link;
    WCHAR NameBuffer[32];
    UNICODE_STRING Name;
    LARGE_INTEGER ConnectionId;
    UNICODE_STRING InterfaceName;
    FAST_MUTEX Lock;
    USHORT AddressUsers[RHP_I2C_ADDRESS_SLOTS];
} RHP_I2C_BUS, *PRHP_I2C_BUS;

typedef struct _RHP_GPIO_PIN
{
    LARGE_INTEGER ConnectionId;
    ULONG PinNumber;
    UCHAR PinConfiguration;
    BOOLEAN Configured;
    BOOLEAN Exclusive;
    ULONG Openers;
    ULONG DriveMode;
    ULONG OutputValue;
    PFILE_OBJECT Target;
    PDEVICE_OBJECT TargetDevice;
} RHP_GPIO_PIN, *PRHP_GPIO_PIN;

typedef struct _RHP_DEVICE_EXTENSION
{
    PDEVICE_OBJECT Self;
    PDEVICE_OBJECT PhysicalDevice;
    PDEVICE_OBJECT LowerDevice;
    IO_REMOVE_LOCK RemoveLock;
    BOOLEAN Started;
    UNICODE_STRING ProxyInterface;
    LIST_ENTRY I2cBuses;
    KMUTEX GpioLock;
    PRHP_GPIO_PIN GpioPins;
    ULONG GpioPinCount;
    ULONG GpioMaximumPin;
    BOOLEAN UseDescriptorPinNumbers;
    ULONG DsdPinCount;
    ULONG SupportedDriveModes;
    UNICODE_STRING GpioInterface;
} RHP_DEVICE_EXTENSION, *PRHP_DEVICE_EXTENSION;

typedef enum _RHP_FILE_KIND
{
    RhpFileI2c,
    RhpFileGpioRoot,
    RhpFileGpioPin
} RHP_FILE_KIND;

typedef struct _RHP_FILE_CONTEXT
{
    RHP_FILE_KIND Kind;
    PRHP_I2C_BUS Bus;
    EX_PUSH_LOCK SettingsLock;
    BOOLEAN SettingsValid;
    RHPROXY_I2C_CONNECTION_SETTINGS Settings;
    LARGE_INTEGER AllocatedConnectionId;
    PFILE_OBJECT Target;
    PDEVICE_OBJECT TargetDevice;
    PRHP_GPIO_PIN Pin;
    BOOLEAN Writer;
} RHP_FILE_CONTEXT, *PRHP_FILE_CONTEXT;

static
NTSTATUS
NTAPI
RhpSignalCompletion(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp,
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(DeviceObject);
    UNREFERENCED_PARAMETER(Irp);
    KeSetEvent((PKEVENT)Context, IO_NO_INCREMENT, FALSE);
    return STATUS_MORE_PROCESSING_REQUIRED;
}

static
NTSTATUS
RhpForwardSynchronously(
    _In_ PRHP_DEVICE_EXTENSION Extension,
    _Inout_ PIRP Irp)
{
    KEVENT Event;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    IoCopyCurrentIrpStackLocationToNext(Irp);
    IoSetCompletionRoutine(Irp, RhpSignalCompletion, &Event, TRUE, TRUE, TRUE);
    Status = IoCallDriver(Extension->LowerDevice, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = Irp->IoStatus.Status;
    }
    return Status;
}

static
NTSTATUS
RhpSendIoctl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_opt_ PFILE_OBJECT FileObject,
    _In_ ULONG IoControlCode,
    _In_reads_bytes_opt_(InputLength) PVOID Input,
    _In_ ULONG InputLength,
    _Out_writes_bytes_opt_(OutputLength) PVOID Output,
    _In_ ULONG OutputLength,
    _Out_opt_ PULONG_PTR Information)
{
    IO_STATUS_BLOCK IoStatus;
    KEVENT Event;
    PIRP Irp;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Information)
        *Information = 0;
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildDeviceIoControlRequest(IoControlCode, DeviceObject, Input, InputLength, Output, OutputLength, FALSE, &Event, &IoStatus);
    if (!Irp)
        return STATUS_INSUFFICIENT_RESOURCES;
    IoGetNextIrpStackLocation(Irp)->FileObject = FileObject;
    Status = IoCallDriver(DeviceObject, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = IoStatus.Status;
    }
    if (Information)
        *Information = IoStatus.Information;
    return Status;
}

static
NTSTATUS
RhpOpenFile(
    _In_ PCWSTR Path,
    _In_ ACCESS_MASK DesiredAccess,
    _Out_ PFILE_OBJECT *FileObject,
    _Out_ PDEVICE_OBJECT *DeviceObject)
{
    UNICODE_STRING Name;
    OBJECT_ATTRIBUTES Attributes;
    IO_STATUS_BLOCK IoStatus;
    HANDLE Handle;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    *FileObject = NULL;
    *DeviceObject = NULL;
    RtlInitUnicodeString(&Name, Path);
    InitializeObjectAttributes(&Attributes, &Name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    Status = ZwCreateFile(&Handle, DesiredAccess, &Attributes, &IoStatus, NULL, FILE_ATTRIBUTE_NORMAL, 0, FILE_OPEN, FILE_NON_DIRECTORY_FILE, NULL, 0);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = ObReferenceObjectByHandle(Handle, 0, *IoFileObjectType, KernelMode, (PVOID *)FileObject, NULL);
    ZwClose(Handle);
    if (!NT_SUCCESS(Status))
        return Status;
    *DeviceObject = IoGetRelatedDeviceObject(*FileObject);
    return STATUS_SUCCESS;
}

static
NTSTATUS
RhpOpenConnection(
    _In_ LARGE_INTEGER ConnectionId,
    _In_ ACCESS_MASK DesiredAccess,
    _Out_ PFILE_OBJECT *FileObject,
    _Out_ PDEVICE_OBJECT *DeviceObject)
{
    WCHAR Path[RESOURCE_HUB_CONNECTION_PATH_CHARS];
    NTSTATUS Status;

    Status = RtlStringCchPrintfW(Path, RTL_NUMBER_OF(Path), L"%s%08lx%08lx", RESOURCE_HUB_DEVICE_NAME_PREFIX,
                                 (ULONG)ConnectionId.HighPart, ConnectionId.LowPart);
    if (!NT_SUCCESS(Status))
        return Status;
    return RhpOpenFile(Path, DesiredAccess, FileObject, DeviceObject);
}

static
NTSTATUS
RhpHubIoctl(
    _In_ ULONG IoControlCode,
    _In_reads_bytes_(InputLength) PVOID Input,
    _In_ ULONG InputLength,
    _Out_writes_bytes_opt_(OutputLength) PVOID Output,
    _In_ ULONG OutputLength,
    _Out_opt_ PULONG_PTR Information)
{
    PFILE_OBJECT Hub;
    PDEVICE_OBJECT HubDevice;
    NTSTATUS Status;

    Status = RhpOpenFile(RESOURCE_HUB_DEVICE_NAME, GENERIC_READ | GENERIC_WRITE, &Hub, &HubDevice);
    if (!NT_SUCCESS(Status))
        return Status;
    Status = RhpSendIoctl(HubDevice, Hub, IoControlCode, Input, InputLength, Output, OutputLength, Information);
    ObDereferenceObject(Hub);
    return Status;
}

static
NTSTATUS
RhpQueryConnectionProperties(
    _In_ LARGE_INTEGER ConnectionId,
    _Out_ PRH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER *Properties)
{
    RH_QUERY_CONNECTION_PROPERTIES_INPUT_BUFFER Input;
    PRH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER Output;
    ULONG OutputLength = 256;
    ULONG_PTR Information;
    NTSTATUS Status;

    *Properties = NULL;
    for (;;)
    {
        Output = ExAllocatePoolWithTag(PagedPool, OutputLength, RHP_TAG);
        if (!Output)
            return STATUS_INSUFFICIENT_RESOURCES;
        RtlZeroMemory(&Input, sizeof(Input));
        Input.Version = RH_QUERY_CONNECTION_PROPERTIES_INPUT_VERSION;
        Input.QueryType = ConnectionIdType;
        Input.u.ConnectionId = ConnectionId;
        Status = RhpHubIoctl(IOCTL_RH_QUERY_CONNECTION_PROPERTIES, &Input, sizeof(Input), Output, OutputLength, &Information);
        if (Status == STATUS_BUFFER_TOO_SMALL && Information >= FIELD_OFFSET(RH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER, ConnectionProperties) &&
            Output->PropertiesLength <= MAXUSHORT && OutputLength < FIELD_OFFSET(RH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER, ConnectionProperties) + Output->PropertiesLength)
        {
            OutputLength = FIELD_OFFSET(RH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER, ConnectionProperties) + Output->PropertiesLength;
            ExFreePoolWithTag(Output, RHP_TAG);
            continue;
        }
        if (!NT_SUCCESS(Status))
        {
            ExFreePoolWithTag(Output, RHP_TAG);
            return Status;
        }
        ASSERT(Output->PropertiesLength <= OutputLength - FIELD_OFFSET(RH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER, ConnectionProperties));
        *Properties = Output;
        return STATUS_SUCCESS;
    }
}

static
NTSTATUS
RhpQueryGpioDescriptor(
    _In_ LARGE_INTEGER ConnectionId,
    _Out_ PUSHORT PinNumber,
    _Out_ PUCHAR PinConfiguration)
{
    PRH_QUERY_CONNECTION_PROPERTIES_OUTPUT_BUFFER Properties;
    PNP_GPIO_INTERRUPT_IO_DESCRIPTOR Descriptor;
    NTSTATUS Status;

    Status = RhpQueryConnectionProperties(ConnectionId, &Properties);
    if (!NT_SUCCESS(Status))
        return Status;
    if (Properties->PropertiesLength < sizeof(Descriptor))
    {
        ExFreePoolWithTag(Properties, RHP_TAG);
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    RtlCopyMemory(&Descriptor, Properties->ConnectionProperties, sizeof(Descriptor));
    if (Descriptor.Tag != GPIO_INTERRUPT_IO_DESCRIPTOR ||
        Descriptor.DescriptorType != PNP_GPIO_IRQ_DESCRIPTOR_TYPE_IO ||
        Descriptor.PinTableOffset < sizeof(Descriptor) ||
        (ULONG)Descriptor.PinTableOffset + sizeof(USHORT) > Properties->PropertiesLength)
    {
        ExFreePoolWithTag(Properties, RHP_TAG);
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    RtlCopyMemory(PinNumber, Properties->ConnectionProperties + Descriptor.PinTableOffset, sizeof(USHORT));
    *PinConfiguration = Descriptor.PinConfiguration;
    ExFreePoolWithTag(Properties, RHP_TAG);
    return STATUS_SUCCESS;
}

static
BOOLEAN
RhpArgumentFits(
    _In_ PACPI_METHOD_ARGUMENT Argument,
    _In_ PUCHAR End)
{
    return (PUCHAR)Argument + FIELD_OFFSET(ACPI_METHOD_ARGUMENT, Data) <= End &&
           (PUCHAR)Argument->Data + Argument->DataLength <= End;
}

static
BOOLEAN
RhpArgumentUlong(
    _In_ PACPI_METHOD_ARGUMENT Value,
    _In_ PUCHAR End,
    _Out_ PULONG Result)
{
    if (Value->Type == ACPI_METHOD_ARGUMENT_INTEGER && Value->DataLength >= sizeof(ULONG))
    {
        *Result = Value->Argument;
        return TRUE;
    }
    if (Value->Type == ACPI_METHOD_ARGUMENT_PACKAGE)
    {
        PACPI_METHOD_ARGUMENT First = (PACPI_METHOD_ARGUMENT)Value->Data;

        if (RhpArgumentFits(First, Value->Data + Value->DataLength) && First->Type == ACPI_METHOD_ARGUMENT_INTEGER &&
            First->DataLength >= sizeof(ULONG) && (PUCHAR)First->Data + First->DataLength <= End)
        {
            *Result = First->Argument;
            return TRUE;
        }
    }
    return FALSE;
}

static
NTSTATUS
RhpAddI2cBus(
    _In_ PRHP_DEVICE_EXTENSION Extension,
    _In_ PCSTR Name,
    _In_ ULONG NameLength,
    _In_ PCM_PARTIAL_RESOURCE_LIST Resources,
    _In_ ULONG ResourceIndex)
{
    PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor;
    PRHP_I2C_BUS Bus;
    ULONG Index;
    NTSTATUS Status;
    BOOLEAN False = FALSE;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (ResourceIndex >= Resources->Count)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    Descriptor = &Resources->PartialDescriptors[ResourceIndex];
    if (Descriptor->Type != CmResourceTypeConnection ||
        Descriptor->u.Connection.Class != CM_RESOURCE_CONNECTION_CLASS_SERIAL ||
        Descriptor->u.Connection.Type != CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C)
    {
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    if (NameLength == 0 || NameLength >= RTL_NUMBER_OF(((PRHP_I2C_BUS)NULL)->NameBuffer))
        return STATUS_DEVICE_CONFIGURATION_ERROR;

    Bus = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Bus), RHP_TAG);
    if (!Bus)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Bus, sizeof(*Bus));
    for (Index = 0; Index < NameLength; Index++)
        Bus->NameBuffer[Index] = (WCHAR)(UCHAR)Name[Index];
    Bus->Name.Buffer = Bus->NameBuffer;
    Bus->Name.Length = (USHORT)(NameLength * sizeof(WCHAR));
    Bus->Name.MaximumLength = sizeof(Bus->NameBuffer);
    Bus->ConnectionId.LowPart = Descriptor->u.Connection.IdLowPart;
    Bus->ConnectionId.HighPart = (LONG)Descriptor->u.Connection.IdHighPart;
    ExInitializeFastMutex(&Bus->Lock);

    Status = IoRegisterDeviceInterface(Extension->PhysicalDevice, &GUID_DEVINTERFACE_RHPROXY_I2C, &Bus->Name, &Bus->InterfaceName);
    if (NT_SUCCESS(Status))
    {
        Status = IoSetDeviceInterfacePropertyData(&Bus->InterfaceName, &DEVPKEY_DeviceInterface_Spb_FriendlyName, LOCALE_NEUTRAL, 0,
                                                  DEVPROP_TYPE_STRING, Bus->Name.Length + sizeof(UNICODE_NULL), Bus->NameBuffer);
    }
    if (NT_SUCCESS(Status))
    {
        Status = IoSetDeviceInterfacePropertyData(&Bus->InterfaceName, &DEVPKEY_DeviceInterface_Restricted, LOCALE_NEUTRAL, 0,
                                                  DEVPROP_TYPE_BOOLEAN, sizeof(False), &False);
    }
    if (!NT_SUCCESS(Status))
    {
        RtlFreeUnicodeString(&Bus->InterfaceName);
        ExFreePoolWithTag(Bus, RHP_TAG);
        return Status;
    }
    InsertTailList(&Extension->I2cBuses, &Bus->Link);
    DPRINT("RHPROXY: I2C bus %wZ on connection %08lx%08lx\n", &Bus->Name, Bus->ConnectionId.HighPart, Bus->ConnectionId.LowPart);
    return STATUS_SUCCESS;
}

static
NTSTATUS
RhpParseDsdProperty(
    _In_ PRHP_DEVICE_EXTENSION Extension,
    _In_ PACPI_METHOD_ARGUMENT Name,
    _In_ PACPI_METHOD_ARGUMENT Value,
    _In_ PUCHAR End,
    _In_ PCM_PARTIAL_RESOURCE_LIST Resources)
{
    static const CHAR BusI2c[] = "bus-I2C-";
    static const CHAR GpioUseDescriptorPinNumbers[] = "GPIO-UseDescriptorPinNumbers";
    static const CHAR GpioPinCount[] = "GPIO-PinCount";
    static const CHAR GpioSupportedDriveModes[] = "GPIO-SupportedDriveModes";
    PCSTR Text = (PCSTR)Name->Data;
    ULONG Length;
    ULONG Number;

    if (Name->DataLength == 0 || Text[Name->DataLength - 1] != ANSI_NULL)
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    Length = (ULONG)strlen(Text);
    if (!RhpArgumentUlong(Value, End, &Number))
        return STATUS_SUCCESS;

    if (Length > sizeof(BusI2c) - 1 && RtlCompareMemory(Text, BusI2c, sizeof(BusI2c) - 1) == sizeof(BusI2c) - 1)
        return RhpAddI2cBus(Extension, Text + sizeof(BusI2c) - 1, Length - (sizeof(BusI2c) - 1), Resources, Number);
    if (Length == sizeof(GpioUseDescriptorPinNumbers) - 1 && _stricmp(Text, GpioUseDescriptorPinNumbers) == 0)
        Extension->UseDescriptorPinNumbers = Number != 0;
    else if (Length == sizeof(GpioPinCount) - 1 && _stricmp(Text, GpioPinCount) == 0)
        Extension->DsdPinCount = Number;
    else if (Length == sizeof(GpioSupportedDriveModes) - 1 && _stricmp(Text, GpioSupportedDriveModes) == 0)
        Extension->SupportedDriveModes = Number;
    /* TODO: bus-SPI- and bus-UART- buses and their per-bus properties */
    return STATUS_SUCCESS;
}

static
NTSTATUS
RhpParseDsd(
    _In_ PRHP_DEVICE_EXTENSION Extension,
    _In_ PCM_PARTIAL_RESOURCE_LIST Resources)
{
    ACPI_EVAL_INPUT_BUFFER Input;
    PACPI_EVAL_OUTPUT_BUFFER Output;
    PACPI_METHOD_ARGUMENT Uuid;
    PACPI_METHOD_ARGUMENT Package;
    PACPI_METHOD_ARGUMENT Pair;
    ULONG_PTR Information;
    PUCHAR End;
    NTSTATUS Status = STATUS_SUCCESS;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Output = ExAllocatePoolWithTag(PagedPool, RHP_DSD_OUTPUT_LENGTH, RHP_TAG);
    if (!Output)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(&Input, sizeof(Input));
    RtlZeroMemory(Output, RHP_DSD_OUTPUT_LENGTH);
    Input.Signature = ACPI_EVAL_INPUT_BUFFER_SIGNATURE;
    Input.MethodNameAsUlong = 'DSD_';
    if (!NT_SUCCESS(RhpSendIoctl(Extension->LowerDevice, NULL, IOCTL_ACPI_EVAL_METHOD, &Input, sizeof(Input), Output, RHP_DSD_OUTPUT_LENGTH, &Information)) ||
        Information < sizeof(ACPI_EVAL_OUTPUT_BUFFER) || Output->Signature != ACPI_EVAL_OUTPUT_BUFFER_SIGNATURE || Output->Count < 2)
    {
        ExFreePoolWithTag(Output, RHP_TAG);
        return STATUS_SUCCESS;
    }

    End = (PUCHAR)Output + min(Information, (ULONG_PTR)RHP_DSD_OUTPUT_LENGTH);
    Uuid = Output->Argument;
    while (RhpArgumentFits(Uuid, End) && NT_SUCCESS(Status))
    {
        Package = ACPI_METHOD_NEXT_ARGUMENT(Uuid);
        if (!RhpArgumentFits(Package, End))
            break;
        if (Uuid->Type == ACPI_METHOD_ARGUMENT_BUFFER && Uuid->DataLength == sizeof(GUID) &&
            RtlCompareMemory(Uuid->Data, &RhpDsdPropertiesUuid, sizeof(GUID)) == sizeof(GUID) &&
            Package->Type == ACPI_METHOD_ARGUMENT_PACKAGE)
        {
            PUCHAR PackageEnd = Package->Data + Package->DataLength;

            for (Pair = (PACPI_METHOD_ARGUMENT)Package->Data; RhpArgumentFits(Pair, PackageEnd) && NT_SUCCESS(Status);
                 Pair = ACPI_METHOD_NEXT_ARGUMENT(Pair))
            {
                PUCHAR PairEnd = Pair->Data + Pair->DataLength;
                PACPI_METHOD_ARGUMENT Name = (PACPI_METHOD_ARGUMENT)Pair->Data;
                PACPI_METHOD_ARGUMENT Value;

                if (Pair->Type != ACPI_METHOD_ARGUMENT_PACKAGE || !RhpArgumentFits(Name, PairEnd) || Name->Type != ACPI_METHOD_ARGUMENT_STRING)
                    continue;
                Value = ACPI_METHOD_NEXT_ARGUMENT(Name);
                if (!RhpArgumentFits(Value, PairEnd))
                    continue;
                Status = RhpParseDsdProperty(Extension, Name, Value, PairEnd, Resources);
            }
        }
        Uuid = ACPI_METHOD_NEXT_ARGUMENT(Package);
    }
    ExFreePoolWithTag(Output, RHP_TAG);
    return Status;
}

static
VOID
RhpAcquireGpioLock(
    _Inout_ PRHP_DEVICE_EXTENSION Extension)
{
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Status = KeWaitForSingleObject(&Extension->GpioLock, Executive, KernelMode, FALSE, NULL);
    ASSERT(Status == STATUS_SUCCESS);
    ASSERT(KeReadStateMutex(&Extension->GpioLock) == 0);
}

static
VOID
RhpReleaseGpioLock(
    _Inout_ PRHP_DEVICE_EXTENSION Extension)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(KeReadStateMutex(&Extension->GpioLock) == 0);
    KeReleaseMutex(&Extension->GpioLock, FALSE);
}

static
NTSTATUS
RhpParseGpioPins(
    _In_ PRHP_DEVICE_EXTENSION Extension,
    _In_ PCM_PARTIAL_RESOURCE_LIST Resources)
{
    ULONG Count = 0;
    ULONG Index;
    ULONG Pin = 0;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    for (Index = 0; Index < Resources->Count; Index++)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor = &Resources->PartialDescriptors[Index];

        if (Descriptor->Type == CmResourceTypeConnection &&
            Descriptor->u.Connection.Class == CM_RESOURCE_CONNECTION_CLASS_GPIO &&
            Descriptor->u.Connection.Type == CM_RESOURCE_CONNECTION_TYPE_GPIO_IO)
        {
            Count++;
        }
    }
    if (Count == 0)
        return STATUS_SUCCESS;

    Extension->GpioPins = ExAllocatePoolWithTag(NonPagedPool, Count * sizeof(RHP_GPIO_PIN), RHP_TAG);
    if (!Extension->GpioPins)
        return STATUS_INSUFFICIENT_RESOURCES;
    RtlZeroMemory(Extension->GpioPins, Count * sizeof(RHP_GPIO_PIN));
    for (Index = 0; Index < Resources->Count; Index++)
    {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR Descriptor = &Resources->PartialDescriptors[Index];
        PRHP_GPIO_PIN Entry;
        USHORT DescriptorPin;

        if (Descriptor->Type != CmResourceTypeConnection ||
            Descriptor->u.Connection.Class != CM_RESOURCE_CONNECTION_CLASS_GPIO ||
            Descriptor->u.Connection.Type != CM_RESOURCE_CONNECTION_TYPE_GPIO_IO)
        {
            continue;
        }
        ASSERT(Pin < Count);
        Entry = &Extension->GpioPins[Pin];
        Entry->ConnectionId.LowPart = Descriptor->u.Connection.IdLowPart;
        Entry->ConnectionId.HighPart = (LONG)Descriptor->u.Connection.IdHighPart;
        Status = RhpQueryGpioDescriptor(Entry->ConnectionId, &DescriptorPin, &Entry->PinConfiguration);
        if (!NT_SUCCESS(Status))
            return STATUS_DEVICE_CONFIGURATION_ERROR;
        Entry->PinNumber = Extension->UseDescriptorPinNumbers ? DescriptorPin : Pin;
        if (Pin == 0 || Entry->PinNumber > Extension->GpioMaximumPin)
            Extension->GpioMaximumPin = Entry->PinNumber;
        Pin++;
    }
    ASSERT(Pin == Count);
    Extension->GpioPinCount = Count;
    /* TODO: connect the GpioInt interrupts paired with the pins for the interrupt count, buffer and notification requests */
    return STATUS_SUCCESS;
}

static
VOID
RhpReleaseGpioTarget(
    _Inout_ PRHP_GPIO_PIN Pin)
{
    if (Pin->Target)
    {
        ObDereferenceObject(Pin->Target);
        Pin->Target = NULL;
        Pin->TargetDevice = NULL;
    }
}

static
VOID
RhpStopDevice(
    _Inout_ PRHP_DEVICE_EXTENSION Extension)
{
    ULONG Index;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    while (!IsListEmpty(&Extension->I2cBuses))
    {
        PRHP_I2C_BUS Bus = CONTAINING_RECORD(RemoveHeadList(&Extension->I2cBuses), RHP_I2C_BUS, Link);

        if (!NT_SUCCESS(IoSetDeviceInterfaceState(&Bus->InterfaceName, FALSE)))
            DPRINT1("RHPROXY: %wZ not disabled\n", &Bus->InterfaceName);
        RtlFreeUnicodeString(&Bus->InterfaceName);
        ExFreePoolWithTag(Bus, RHP_TAG);
    }
    if (Extension->GpioInterface.Buffer)
    {
        if (!NT_SUCCESS(IoSetDeviceInterfaceState(&Extension->GpioInterface, FALSE)))
            DPRINT1("RHPROXY: %wZ not disabled\n", &Extension->GpioInterface);
        RtlFreeUnicodeString(&Extension->GpioInterface);
    }
    if (Extension->GpioPins)
    {
        for (Index = 0; Index < Extension->GpioPinCount; Index++)
        {
            ASSERT(Extension->GpioPins[Index].Openers == 0);
            RhpReleaseGpioTarget(&Extension->GpioPins[Index]);
        }
        ExFreePoolWithTag(Extension->GpioPins, RHP_TAG);
        Extension->GpioPins = NULL;
    }
    Extension->GpioPinCount = 0;
    Extension->GpioMaximumPin = 0;
    Extension->Started = FALSE;
}

static
NTSTATUS
RhpStartDevice(
    _Inout_ PRHP_DEVICE_EXTENSION Extension,
    _In_opt_ PCM_RESOURCE_LIST Translated)
{
    static const CM_PARTIAL_RESOURCE_LIST EmptyList = {0};
    PCM_PARTIAL_RESOURCE_LIST Resources = (PCM_PARTIAL_RESOURCE_LIST)&EmptyList;
    UNICODE_STRING GpioReference = RTL_CONSTANT_STRING(RHPROXY_GPIO_REFERENCE_STRING);
    PLIST_ENTRY Link;
    BOOLEAN False = FALSE;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(!Extension->Started);
    ASSERT(IsListEmpty(&Extension->I2cBuses));
    if (Translated && Translated->Count > 0)
        Resources = &Translated->List[0].PartialResourceList;
    Extension->UseDescriptorPinNumbers = FALSE;
    Extension->DsdPinCount = 0;
    Extension->SupportedDriveModes = RHPROXY_GPIO_DRIVE_MODES_DEFAULT;

    Status = RhpParseDsd(Extension, Resources);
    if (NT_SUCCESS(Status))
        Status = RhpParseGpioPins(Extension, Resources);
    if (NT_SUCCESS(Status) && Extension->GpioPinCount > 0)
    {
        Status = IoRegisterDeviceInterface(Extension->PhysicalDevice, &GUID_DEVINTERFACE_RHPROXY_GPIO, &GpioReference, &Extension->GpioInterface);
        if (NT_SUCCESS(Status))
        {
            Status = IoSetDeviceInterfacePropertyData(&Extension->GpioInterface, &DEVPKEY_DeviceInterface_Restricted, LOCALE_NEUTRAL, 0,
                                                      DEVPROP_TYPE_BOOLEAN, sizeof(False), &False);
        }
        if (NT_SUCCESS(Status))
            Status = IoSetDeviceInterfaceState(&Extension->GpioInterface, TRUE);
    }
    for (Link = Extension->I2cBuses.Flink; NT_SUCCESS(Status) && Link != &Extension->I2cBuses; Link = Link->Flink)
        Status = IoSetDeviceInterfaceState(&CONTAINING_RECORD(Link, RHP_I2C_BUS, Link)->InterfaceName, TRUE);
    if (NT_SUCCESS(Status))
        Status = IoSetDeviceInterfaceState(&Extension->ProxyInterface, TRUE);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("RHPROXY: start failed (0x%08lx)\n", Status);
        RhpStopDevice(Extension);
        return Status;
    }
    Extension->Started = TRUE;
    DPRINT("RHPROXY: %lu GPIO pins, maximum pin %lu\n", Extension->GpioPinCount, Extension->GpioMaximumPin);
    return STATUS_SUCCESS;
}

static
BOOLEAN
RhpConsumePrefix(
    _Inout_ PUNICODE_STRING Name,
    _In_ PCWSTR Prefix,
    _In_ BOOLEAN WholeComponent)
{
    UNICODE_STRING PrefixString;
    UNICODE_STRING Head;

    RtlInitUnicodeString(&PrefixString, Prefix);
    if (Name->Length < PrefixString.Length)
        return FALSE;
    Head.Buffer = Name->Buffer;
    Head.Length = Head.MaximumLength = PrefixString.Length;
    if (!RtlEqualUnicodeString(&Head, &PrefixString, TRUE))
        return FALSE;
    if (WholeComponent && Name->Length > PrefixString.Length && Name->Buffer[PrefixString.Length / sizeof(WCHAR)] != L'\\')
        return FALSE;
    Name->Buffer += PrefixString.Length / sizeof(WCHAR);
    Name->Length -= PrefixString.Length;
    Name->MaximumLength = Name->Length;
    return TRUE;
}

static
NTSTATUS
RhpParseGpioName(
    _In_ PRHP_DEVICE_EXTENSION Extension,
    _In_ PUNICODE_STRING Remainder,
    _Out_ PULONG PinNumber)
{
    UNICODE_STRING Name = *Remainder;
    ULONG Value = 0;
    USHORT Index;

    *PinNumber = RHP_GPIO_NO_PIN;
    if (Name.Length == 0)
        return STATUS_SUCCESS;
    if (!RhpConsumePrefix(&Name, L"\\", FALSE) || !RhpConsumePrefix(&Name, RHPROXY_GPIO_PIN_PREFIX, FALSE) ||
        !RhpConsumePrefix(&Name, L"\\", FALSE) || Name.Length == 0)
    {
        return STATUS_NOT_FOUND;
    }
    for (Index = 0; Index < Name.Length / sizeof(WCHAR); Index++)
    {
        WCHAR Character = Name.Buffer[Index];

        if (Character < L'0' || Character > L'9')
            return STATUS_NOT_FOUND;
        Value = Value * 10 + (Character - L'0');
        if (Value > Extension->GpioMaximumPin)
            return STATUS_NOT_FOUND;
    }
    *PinNumber = Value;
    return STATUS_SUCCESS;
}

static
PRHP_GPIO_PIN
RhpFindPin(
    _In_ PRHP_DEVICE_EXTENSION Extension,
    _In_ ULONG PinNumber)
{
    ULONG Index;

    for (Index = 0; Index < Extension->GpioPinCount; Index++)
    {
        if (Extension->GpioPins[Index].PinNumber == PinNumber)
            return &Extension->GpioPins[Index];
    }
    return NULL;
}

static
ULONG
RhpInitialDriveMode(
    _In_ UCHAR PinConfiguration)
{
    switch (PinConfiguration)
    {
        case RHP_GPIO_PULL_UP:
            return RHPROXY_GPIO_DRIVE_MODE_INPUT_PULL_UP;
        case RHP_GPIO_PULL_DOWN:
            return RHPROXY_GPIO_DRIVE_MODE_INPUT_PULL_DOWN;
        default:
            return RHPROXY_GPIO_DRIVE_MODE_INPUT;
    }
}

static
BOOLEAN
RhpDriveModeIsInput(
    _In_ ULONG DriveMode)
{
    return DriveMode == RHPROXY_GPIO_DRIVE_MODE_INPUT ||
           DriveMode == RHPROXY_GPIO_DRIVE_MODE_INPUT_PULL_UP ||
           DriveMode == RHPROXY_GPIO_DRIVE_MODE_INPUT_PULL_DOWN;
}

static
NTSTATUS
RhpWriteGpioTarget(
    _In_ PRHP_GPIO_PIN Pin,
    _In_ ULONG Value)
{
    UCHAR Buffer = Value ? 1 : 0;

    ASSERT(Pin->Target);
    return RhpSendIoctl(Pin->TargetDevice, Pin->Target, IOCTL_GPIO_WRITE_PINS, &Buffer, sizeof(Buffer), NULL, 0, NULL);
}

static
NTSTATUS
RhpConfigureGpioPin(
    _Inout_ PRHP_GPIO_PIN Pin,
    _In_ ULONG DriveMode)
{
    RH_ALLOCATE_UPDATE_CONNECTION_INPUT_BUFFER Update;
    PFILE_OBJECT Target;
    PDEVICE_OBJECT TargetDevice;
    UCHAR PinConfiguration;
    BOOLEAN Input = RhpDriveModeIsInput(DriveMode);
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    switch (DriveMode)
    {
        case RHPROXY_GPIO_DRIVE_MODE_INPUT_PULL_UP:
            PinConfiguration = RHP_GPIO_PULL_UP;
            break;
        case RHPROXY_GPIO_DRIVE_MODE_INPUT_PULL_DOWN:
            PinConfiguration = RHP_GPIO_PULL_DOWN;
            break;
        case RHPROXY_GPIO_DRIVE_MODE_INPUT:
        case RHPROXY_GPIO_DRIVE_MODE_OUTPUT:
            PinConfiguration = RHP_GPIO_PULL_NONE;
            break;
        default:
            /* TODO: open-drain and open-source output modes */
            return STATUS_NOT_SUPPORTED;
    }

    RtlZeroMemory(&Update, sizeof(Update));
    Update.Version = RH_UPDATE_CONNECTION_PROPERTIES_INPUT_VERSION;
    Update.ConnectionType = GpioIoType;
    Update.u.IoConnection.ConnectionId = Pin->ConnectionId;
    Update.u.IoConnection.UpdateMask = RH_UPDATE_CONNECTIONAL_MASK_ALL;
    Update.u.IoConnection.PinConfiguration = PinConfiguration;
    Status = RhpHubIoctl(IOCTL_RH_UPDATE_CONNECTION_PROPERTIES, &Update, sizeof(Update), NULL, 0, NULL);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = RhpOpenConnection(Pin->ConnectionId, Input ? GENERIC_READ : GENERIC_READ | GENERIC_WRITE, &Target, &TargetDevice);
    if (!NT_SUCCESS(Status))
        return Status;
    RhpReleaseGpioTarget(Pin);
    Pin->Target = Target;
    Pin->TargetDevice = TargetDevice;
    Pin->DriveMode = DriveMode;
    if (!Input)
        Status = RhpWriteGpioTarget(Pin, Pin->OutputValue);
    return Status;
}

static
NTSTATUS
RhpCreateGpio(
    _In_ PRHP_DEVICE_EXTENSION Extension,
    _In_ PIO_STACK_LOCATION IrpStack,
    _In_ PUNICODE_STRING Remainder,
    _Inout_ PRHP_FILE_CONTEXT Context)
{
    ACCESS_MASK DesiredAccess = IrpStack->Parameters.Create.SecurityContext->DesiredAccess;
    USHORT ShareAccess = IrpStack->Parameters.Create.ShareAccess;
    BOOLEAN Writer = (DesiredAccess & (GENERIC_WRITE | FILE_WRITE_DATA)) != 0;
    PRHP_GPIO_PIN Pin;
    ULONG PinNumber;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Extension->GpioPinCount == 0)
        return STATUS_NOT_FOUND;
    Status = RhpParseGpioName(Extension, Remainder, &PinNumber);
    if (!NT_SUCCESS(Status))
        return Status;
    if (PinNumber == RHP_GPIO_NO_PIN)
    {
        Context->Kind = RhpFileGpioRoot;
        return STATUS_SUCCESS;
    }

    RhpAcquireGpioLock(Extension);
    Pin = RhpFindPin(Extension, PinNumber);
    if (!Pin)
    {
        RhpReleaseGpioLock(Extension);
        return STATUS_NOT_FOUND;
    }
    /* FIXME: the sharing rules follow the documented exclusive and shared-read-only pin modes; the Windows 11 status for each conflicting share mask is not established */
    if (Pin->Exclusive || (Writer && (Pin->Openers != 0 || (ShareAccess & (FILE_SHARE_READ | FILE_SHARE_WRITE)) != 0)))
    {
        RhpReleaseGpioLock(Extension);
        return STATUS_SHARING_VIOLATION;
    }
    if (!Pin->Configured)
    {
        Pin->OutputValue = 1;
        Status = RhpConfigureGpioPin(Pin, RhpInitialDriveMode(Pin->PinConfiguration));
        if (!NT_SUCCESS(Status))
        {
            RhpReleaseGpioTarget(Pin);
            RhpReleaseGpioLock(Extension);
            return Status;
        }
        Pin->Configured = TRUE;
    }
    Pin->Openers++;
    ASSERT(Pin->Openers != 0);
    Pin->Exclusive = Writer;
    RhpReleaseGpioLock(Extension);
    Context->Kind = RhpFileGpioPin;
    Context->Pin = Pin;
    Context->Writer = Writer;
    return STATUS_SUCCESS;
}

static
VOID
RhpCloseGpio(
    _In_ PRHP_DEVICE_EXTENSION Extension,
    _In_ PRHP_FILE_CONTEXT Context)
{
    PRHP_GPIO_PIN Pin = Context->Pin;

    ASSERT(Context->Kind == RhpFileGpioPin);
    RhpAcquireGpioLock(Extension);
    ASSERT(Pin->Openers > 0);
    ASSERT(!Context->Writer || Pin->Exclusive);
    Pin->Openers--;
    if (Context->Writer)
        Pin->Exclusive = FALSE;
    if (Pin->Openers == 0)
    {
        RhpReleaseGpioTarget(Pin);
        Pin->Configured = FALSE;
        Pin->DriveMode = 0;
    }
    RhpReleaseGpioLock(Extension);
}

static
PRHP_I2C_BUS
RhpFindI2cBus(
    _In_ PRHP_DEVICE_EXTENSION Extension,
    _In_ PUNICODE_STRING Name)
{
    PLIST_ENTRY Link;

    for (Link = Extension->I2cBuses.Flink; Link != &Extension->I2cBuses; Link = Link->Flink)
    {
        PRHP_I2C_BUS Bus = CONTAINING_RECORD(Link, RHP_I2C_BUS, Link);

        if (RtlEqualUnicodeString(&Bus->Name, Name, TRUE))
            return Bus;
    }
    return NULL;
}

static
NTSTATUS
NTAPI
RhpCreate(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PRHP_DEVICE_EXTENSION Extension = DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION IrpStack = IoGetCurrentIrpStackLocation(Irp);
    PFILE_OBJECT FileObject = IrpStack->FileObject;
    PRHP_FILE_CONTEXT Context = NULL;
    UNICODE_STRING Name;
    UNICODE_STRING Component;
    UNICODE_STRING Remainder;
    USHORT Index;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Status = IoAcquireRemoveLock(&Extension->RemoveLock, Irp);
    if (!NT_SUCCESS(Status))
    {
        Irp->IoStatus.Status = Status;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return Status;
    }

    Name = FileObject->FileName;
    if (!Extension->Started)
        Status = STATUS_DEVICE_NOT_READY;
    else if (Name.Length == 0)
        Status = STATUS_UNSUCCESSFUL;
    else
    {
        if (Name.Buffer[0] == L'\\')
        {
            Name.Buffer++;
            Name.Length -= sizeof(WCHAR);
        }
        for (Index = 0; Index < Name.Length / sizeof(WCHAR) && Name.Buffer[Index] != L'\\'; Index++)
            ;
        Component.Buffer = Name.Buffer;
        Component.Length = Component.MaximumLength = Index * sizeof(WCHAR);
        Remainder.Buffer = Name.Buffer + Index;
        Remainder.Length = Remainder.MaximumLength = Name.Length - Component.Length;

        Context = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Context), RHP_TAG);
        if (!Context)
            Status = STATUS_INSUFFICIENT_RESOURCES;
        else
        {
            UNICODE_STRING GpioName = RTL_CONSTANT_STRING(RHPROXY_GPIO_REFERENCE_STRING);

            RtlZeroMemory(Context, sizeof(*Context));
            ExInitializePushLock(&Context->SettingsLock);
            if (RtlEqualUnicodeString(&Component, &GpioName, TRUE))
                Status = RhpCreateGpio(Extension, IrpStack, &Remainder, Context);
            else if (Remainder.Length == 0 && (Context->Bus = RhpFindI2cBus(Extension, &Component)) != NULL)
                Context->Kind = RhpFileI2c;
            else
                Status = STATUS_NOT_FOUND;
        }
    }

    if (NT_SUCCESS(Status))
    {
        FileObject->FsContext = Context;
    }
    else
    {
        if (Context)
            ExFreePoolWithTag(Context, RHP_TAG);
        IoReleaseRemoveLock(&Extension->RemoveLock, Irp);
    }
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
VOID
RhpReleaseI2cSlot(
    _In_ PRHP_I2C_BUS Bus,
    _In_ const RHPROXY_I2C_CONNECTION_SETTINGS *Settings)
{
    ULONG Slot = Settings->SlaveAddress + (Settings->AddressingMode == RHPROXY_I2C_ADDRESSING_MODE_10_BIT ? 0x80 : 0);

    ASSERT(Slot < RHP_I2C_ADDRESS_SLOTS);
    ExAcquireFastMutex(&Bus->Lock);
    if (Settings->SharingMode == RHPROXY_I2C_SHARING_MODE_SHARED)
    {
        ASSERT(Bus->AddressUsers[Slot] > 0 && Bus->AddressUsers[Slot] < RHP_I2C_SLOT_EXCLUSIVE);
        Bus->AddressUsers[Slot]--;
    }
    else
    {
        ASSERT(Bus->AddressUsers[Slot] == RHP_I2C_SLOT_EXCLUSIVE);
        Bus->AddressUsers[Slot] = 0;
    }
    ExReleaseFastMutex(&Bus->Lock);
}

static
VOID
RhpFreeI2cConnection(
    _In_ LARGE_INTEGER ConnectionId)
{
    RH_FREE_CONNECTION_INPUT_BUFFER Free;
    NTSTATUS Status;

    Free.Version = RH_FREE_CONNECTION_INPUT_VERSION;
    Free.ConnectionId = ConnectionId;
    Status = RhpHubIoctl(IOCTL_RH_FREE_CONNECTION, &Free, sizeof(Free), NULL, 0, NULL);
    if (!NT_SUCCESS(Status))
        DPRINT1("RHPROXY: connection %08lx%08lx not freed (0x%08lx)\n", ConnectionId.HighPart, ConnectionId.LowPart, Status);
}

static
BOOLEAN
RhpI2cSettingsValid(
    _In_ const RHPROXY_I2C_CONNECTION_SETTINGS *Settings)
{
    if (Settings->AddressingMode == RHPROXY_I2C_ADDRESSING_MODE_7_BIT)
    {
        if (Settings->SlaveAddress >= 0x80)
            return FALSE;
    }
    else if (Settings->AddressingMode == RHPROXY_I2C_ADDRESSING_MODE_10_BIT)
    {
        if (Settings->SlaveAddress >= 0x400)
            return FALSE;
    }
    else
    {
        return FALSE;
    }
    return (Settings->BusSpeed == RHPROXY_I2C_BUS_SPEED_STANDARD || Settings->BusSpeed == RHPROXY_I2C_BUS_SPEED_FAST) &&
           (Settings->SharingMode == RHPROXY_I2C_SHARING_MODE_EXCLUSIVE || Settings->SharingMode == RHPROXY_I2C_SHARING_MODE_SHARED);
}

static
NTSTATUS
RhpI2cSetConnectionSettings(
    _In_ PRHP_DEVICE_EXTENSION Extension,
    _Inout_ PRHP_FILE_CONTEXT Context,
    _In_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IrpStack)
{
    RHPROXY_I2C_CONNECTION_SETTINGS Settings;
    RH_ALLOCATE_UPDATE_CONNECTION_INPUT_BUFFER Allocate;
    RH_ALLOCATE_CONNECTION_OUTPUT_BUFFER Allocated;
    PRHP_I2C_BUS Bus = Context->Bus;
    PFILE_OBJECT Target;
    PDEVICE_OBJECT TargetDevice;
    ULONG Slot;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    ASSERT(KeAreApcsDisabled());
    if (Context->SettingsValid)
        return STATUS_INVALID_DEVICE_STATE;
    if (IrpStack->Parameters.DeviceIoControl.InputBufferLength < sizeof(Settings))
        return STATUS_BUFFER_TOO_SMALL;
    RtlCopyMemory(&Settings, Irp->AssociatedIrp.SystemBuffer, sizeof(Settings));
    if (!RhpI2cSettingsValid(&Settings))
        return STATUS_INVALID_PARAMETER;

    Slot = Settings.SlaveAddress + (Settings.AddressingMode == RHPROXY_I2C_ADDRESSING_MODE_10_BIT ? 0x80 : 0);
    ASSERT(Slot < RHP_I2C_ADDRESS_SLOTS);
    ExAcquireFastMutex(&Bus->Lock);
    if (Settings.SharingMode == RHPROXY_I2C_SHARING_MODE_SHARED ?
        Bus->AddressUsers[Slot] >= RHP_I2C_SLOT_EXCLUSIVE - 1 : Bus->AddressUsers[Slot] != 0)
    {
        ExReleaseFastMutex(&Bus->Lock);
        return STATUS_SHARING_VIOLATION;
    }
    if (Settings.SharingMode == RHPROXY_I2C_SHARING_MODE_SHARED)
        Bus->AddressUsers[Slot]++;
    else
        Bus->AddressUsers[Slot] = RHP_I2C_SLOT_EXCLUSIVE;
    ExReleaseFastMutex(&Bus->Lock);

    RtlZeroMemory(&Allocate, sizeof(Allocate));
    Allocate.Version = RH_ALLOCATE_CONNECTION_INPUT_VERSION;
    Allocate.ConnectionType = I2cConnectionType;
    Allocate.u.I2cConnection.ConnectionId = Bus->ConnectionId;
    Allocate.u.I2cConnection.UpdateMask = RH_UPDATE_CONNECTIONAL_MASK_ALL;
    Allocate.u.I2cConnection.TypeSpecificFlags = Settings.AddressingMode == RHPROXY_I2C_ADDRESSING_MODE_10_BIT ? RHP_I2C_TEN_BIT_ADDRESSING : 0;
    Allocate.u.I2cConnection.ConnectionSpeed = Settings.BusSpeed == RHPROXY_I2C_BUS_SPEED_FAST ? RHP_I2C_FAST_SPEED : RHP_I2C_STANDARD_SPEED;
    Allocate.u.I2cConnection.SlaveAddress = Settings.SlaveAddress;
    RtlZeroMemory(&Allocated, sizeof(Allocated));
    Status = RhpHubIoctl(IOCTL_RH_ALLOCATE_CONNECTION, &Allocate, sizeof(Allocate), &Allocated, sizeof(Allocated), NULL);
    if (!NT_SUCCESS(Status))
    {
        RhpReleaseI2cSlot(Bus, &Settings);
        return Status == STATUS_INSUFFICIENT_RESOURCES ? Status : STATUS_UNSUCCESSFUL;
    }

    Status = RhpOpenConnection(Allocated.ConnectionId, GENERIC_READ | GENERIC_WRITE, &Target, &TargetDevice);
    if (!NT_SUCCESS(Status))
    {
        RhpFreeI2cConnection(Allocated.ConnectionId);
        RhpReleaseI2cSlot(Bus, &Settings);
        return Status == STATUS_INSUFFICIENT_RESOURCES ? Status : STATUS_UNSUCCESSFUL;
    }
    IoAdjustStackSizeForRedirection(Extension->Self, TargetDevice, NULL);
    Context->Settings = Settings;
    Context->AllocatedConnectionId = Allocated.ConnectionId;
    Context->Target = Target;
    Context->TargetDevice = TargetDevice;
    WriteBooleanRelease(&Context->SettingsValid, TRUE);
    return STATUS_SUCCESS;
}

static
NTSTATUS
RhpForwardToConnection(
    _In_ PRHP_DEVICE_EXTENSION Extension,
    _In_ PRHP_FILE_CONTEXT Context,
    _Inout_ PIRP Irp)
{
    PIO_STACK_LOCATION Next;
    NTSTATUS Status;

    if (!ReadBooleanAcquire(&Context->SettingsValid))
        Status = STATUS_INVALID_DEVICE_STATE;
    else if (Irp->CurrentLocation <= Context->TargetDevice->StackSize)
        Status = NT_SUCCESS(IoAdjustStackSizeForRedirection(Extension->Self, Context->TargetDevice, NULL)) ? STATUS_RETRY : STATUS_UNSUCCESSFUL;
    else
    {
        IoCopyCurrentIrpStackLocationToNext(Irp);
        Next = IoGetNextIrpStackLocation(Irp);
        Next->FileObject = Context->Target;
        return IoCallDriver(Context->TargetDevice, Irp);
    }
    Irp->IoStatus.Status = Status;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
NTSTATUS
RhpGpioControl(
    _In_ PRHP_DEVICE_EXTENSION Extension,
    _In_ PRHP_FILE_CONTEXT Context,
    _Inout_ PIRP Irp,
    _In_ PIO_STACK_LOCATION IrpStack)
{
    ULONG Code = IrpStack->Parameters.DeviceIoControl.IoControlCode;
    PRHP_GPIO_PIN Pin = Context->Pin;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Code == IOCTL_RHPROXY_GPIO_GET_CONTROLLER_INFO)
    {
        PRHPROXY_GPIO_GET_CONTROLLER_INFO_OUTPUT Info = Irp->AssociatedIrp.SystemBuffer;

        if (Context->Kind != RhpFileGpioRoot)
            return STATUS_NOT_SUPPORTED;
        if (IrpStack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(*Info))
            return STATUS_BUFFER_TOO_SMALL;
        RtlZeroMemory(Info, sizeof(*Info));
        Info->PinCount = (USHORT)(Extension->DsdPinCount ? Extension->DsdPinCount : Extension->GpioMaximumPin + 1);
        Info->SupportedDriveModes = Extension->SupportedDriveModes;
        KeQueryPerformanceCounter(&Info->PerformanceCounterFrequency);
        Irp->IoStatus.Information = sizeof(*Info);
        return STATUS_SUCCESS;
    }
    if (Context->Kind != RhpFileGpioPin)
        return STATUS_NOT_SUPPORTED;

    RhpAcquireGpioLock(Extension);
    ASSERT(Pin->Openers > 0);
    ASSERT(Pin->Configured);
    switch (Code)
    {
        case IOCTL_RHPROXY_GPIO_PIN_GET_DRIVE_MODE:
            if (IrpStack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(RHPROXY_GPIO_PIN_GET_DRIVE_MODE_OUTPUT))
            {
                Status = STATUS_BUFFER_TOO_SMALL;
                break;
            }
            ((PRHPROXY_GPIO_PIN_GET_DRIVE_MODE_OUTPUT)Irp->AssociatedIrp.SystemBuffer)->DriveMode = Pin->DriveMode;
            Irp->IoStatus.Information = sizeof(RHPROXY_GPIO_PIN_GET_DRIVE_MODE_OUTPUT);
            Status = STATUS_SUCCESS;
            break;

        case IOCTL_RHPROXY_GPIO_PIN_SET_DRIVE_MODE:
        {
            ULONG DriveMode = (ULONG)(ULONG_PTR)IrpStack->Parameters.DeviceIoControl.Type3InputBuffer;

            if (DriveMode == 0 || DriveMode > RHPROXY_GPIO_DRIVE_MODE_OUTPUT_OPEN_SOURCE_PULL_DOWN || (DriveMode & (DriveMode - 1)) != 0)
                Status = STATUS_INVALID_PARAMETER;
            else if (!(DriveMode & Extension->SupportedDriveModes))
                Status = STATUS_NOT_SUPPORTED;
            else if (DriveMode == Pin->DriveMode)
                Status = STATUS_SUCCESS;
            else
                Status = RhpConfigureGpioPin(Pin, DriveMode);
            break;
        }

        case IOCTL_RHPROXY_GPIO_PIN_READ:
            if (RhpDriveModeIsInput(Pin->DriveMode))
            {
                UCHAR Value = 0;

                Status = RhpSendIoctl(Pin->TargetDevice, Pin->Target, IOCTL_GPIO_READ_PINS, NULL, 0, &Value, sizeof(Value), NULL);
                if (NT_SUCCESS(Status))
                    Irp->IoStatus.Information = Value & 1;
            }
            else
            {
                Irp->IoStatus.Information = Pin->OutputValue;
                Status = STATUS_SUCCESS;
            }
            break;

        case IOCTL_RHPROXY_GPIO_PIN_WRITE_HIGH:
        case IOCTL_RHPROXY_GPIO_PIN_WRITE_LOW:
        {
            ULONG Value = Code == IOCTL_RHPROXY_GPIO_PIN_WRITE_HIGH ? 1 : 0;

            Status = STATUS_SUCCESS;
            if (!RhpDriveModeIsInput(Pin->DriveMode))
                Status = RhpWriteGpioTarget(Pin, Value);
            if (NT_SUCCESS(Status))
                Pin->OutputValue = Value;
            break;
        }

        default:
            /* TODO: interrupt counting, interrupt buffers and value change notifications */
            Status = STATUS_NOT_SUPPORTED;
            break;
    }
    RhpReleaseGpioLock(Extension);
    return Status;
}

static
NTSTATUS
NTAPI
RhpDispatchIo(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PRHP_DEVICE_EXTENSION Extension = DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION IrpStack = IoGetCurrentIrpStackLocation(Irp);
    PRHP_FILE_CONTEXT Context = IrpStack->FileObject ? IrpStack->FileObject->FsContext : NULL;
    NTSTATUS Status;

    Irp->IoStatus.Information = 0;
    if (!Context)
    {
        Status = STATUS_INVALID_DEVICE_REQUEST;
    }
    else if (Context->Kind == RhpFileI2c)
    {
        ULONG Code = IrpStack->Parameters.DeviceIoControl.IoControlCode;

        if (IrpStack->MajorFunction != IRP_MJ_DEVICE_CONTROL || Code == IOCTL_SPB_EXECUTE_SEQUENCE || Code == IOCTL_SPB_FULL_DUPLEX)
            return RhpForwardToConnection(Extension, Context, Irp);
        if (Code == IOCTL_RHPROXY_I2C_SET_CONNECTION_SETTINGS)
        {
            KeEnterCriticalRegion();
            ExAcquirePushLockExclusive(&Context->SettingsLock);
            Status = RhpI2cSetConnectionSettings(Extension, Context, Irp, IrpStack);
            ExReleasePushLockExclusive(&Context->SettingsLock);
            KeLeaveCriticalRegion();
        }
        else if (Code == IOCTL_RHPROXY_I2C_GET_CONNECTION_SETTINGS)
        {
            if (!ReadBooleanAcquire(&Context->SettingsValid))
                Status = STATUS_INVALID_DEVICE_STATE;
            else if (IrpStack->Parameters.DeviceIoControl.OutputBufferLength < sizeof(Context->Settings))
                Status = STATUS_BUFFER_TOO_SMALL;
            else
            {
                RtlCopyMemory(Irp->AssociatedIrp.SystemBuffer, &Context->Settings, sizeof(Context->Settings));
                Irp->IoStatus.Information = sizeof(Context->Settings);
                Status = STATUS_SUCCESS;
            }
        }
        else
        {
            Status = STATUS_NOT_SUPPORTED;
        }
    }
    else if (IrpStack->MajorFunction == IRP_MJ_DEVICE_CONTROL)
    {
        Status = RhpGpioControl(Extension, Context, Irp, IrpStack);
    }
    else
    {
        Status = STATUS_INVALID_DEVICE_REQUEST;
    }
    Irp->IoStatus.Status = Status;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return Status;
}

static
NTSTATUS
NTAPI
RhpClose(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PRHP_DEVICE_EXTENSION Extension = DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION IrpStack = IoGetCurrentIrpStackLocation(Irp);
    PRHP_FILE_CONTEXT Context = IrpStack->FileObject->FsContext;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    if (Context)
    {
        IrpStack->FileObject->FsContext = NULL;
        if (Context->Kind == RhpFileI2c && Context->SettingsValid)
        {
            ObDereferenceObject(Context->Target);
            RhpFreeI2cConnection(Context->AllocatedConnectionId);
            RhpReleaseI2cSlot(Context->Bus, &Context->Settings);
        }
        else if (Context->Kind == RhpFileGpioPin)
        {
            RhpCloseGpio(Extension, Context);
        }
        ExFreePoolWithTag(Context, RHP_TAG);
        IoReleaseRemoveLock(&Extension->RemoveLock, Irp);
    }
    Irp->IoStatus.Status = STATUS_SUCCESS;
    Irp->IoStatus.Information = 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static
NTSTATUS
NTAPI
RhpPnp(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PRHP_DEVICE_EXTENSION Extension = DeviceObject->DeviceExtension;
    PIO_STACK_LOCATION IrpStack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS Status;

    switch (IrpStack->MinorFunction)
    {
        case IRP_MN_START_DEVICE:
            Status = RhpForwardSynchronously(Extension, Irp);
            if (NT_SUCCESS(Status))
                Status = RhpStartDevice(Extension, IrpStack->Parameters.StartDevice.AllocatedResourcesTranslated);
            Irp->IoStatus.Status = Status;
            IoCompleteRequest(Irp, IO_NO_INCREMENT);
            return Status;

        case IRP_MN_STOP_DEVICE:
        case IRP_MN_SURPRISE_REMOVAL:
            if (Extension->Started)
            {
                if (!NT_SUCCESS(IoSetDeviceInterfaceState(&Extension->ProxyInterface, FALSE)))
                    DPRINT1("RHPROXY: %wZ not disabled\n", &Extension->ProxyInterface);
                RhpStopDevice(Extension);
            }
            Irp->IoStatus.Status = STATUS_SUCCESS;
            break;

        case IRP_MN_REMOVE_DEVICE:
            Status = IoAcquireRemoveLock(&Extension->RemoveLock, Irp);
            if (NT_SUCCESS(Status))
                IoReleaseRemoveLockAndWait(&Extension->RemoveLock, Irp);
            if (Extension->Started)
            {
                if (!NT_SUCCESS(IoSetDeviceInterfaceState(&Extension->ProxyInterface, FALSE)))
                    DPRINT1("RHPROXY: %wZ not disabled\n", &Extension->ProxyInterface);
                RhpStopDevice(Extension);
            }
            Irp->IoStatus.Status = STATUS_SUCCESS;
            IoSkipCurrentIrpStackLocation(Irp);
            Status = IoCallDriver(Extension->LowerDevice, Irp);
            IoDetachDevice(Extension->LowerDevice);
            RtlFreeUnicodeString(&Extension->ProxyInterface);
            IoDeleteDevice(DeviceObject);
            return Status;
    }
    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Extension->LowerDevice, Irp);
}

static
NTSTATUS
NTAPI
RhpPower(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PRHP_DEVICE_EXTENSION Extension = DeviceObject->DeviceExtension;

    PoStartNextPowerIrp(Irp);
    IoSkipCurrentIrpStackLocation(Irp);
    return PoCallDriver(Extension->LowerDevice, Irp);
}

static
NTSTATUS
NTAPI
RhpSystemControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _Inout_ PIRP Irp)
{
    PRHP_DEVICE_EXTENSION Extension = DeviceObject->DeviceExtension;

    IoSkipCurrentIrpStackLocation(Irp);
    return IoCallDriver(Extension->LowerDevice, Irp);
}

static
NTSTATUS
NTAPI
RhpAddDevice(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PDEVICE_OBJECT PhysicalDeviceObject)
{
    PRHP_DEVICE_EXTENSION Extension;
    PDEVICE_OBJECT DeviceObject;
    NTSTATUS Status;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    Status = IoCreateDevice(DriverObject, sizeof(RHP_DEVICE_EXTENSION), NULL, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE, &DeviceObject);
    if (!NT_SUCCESS(Status))
        return Status;
    Extension = DeviceObject->DeviceExtension;
    RtlZeroMemory(Extension, sizeof(*Extension));
    Extension->Self = DeviceObject;
    Extension->PhysicalDevice = PhysicalDeviceObject;
    InitializeListHead(&Extension->I2cBuses);
    KeInitializeMutex(&Extension->GpioLock, 0);
    IoInitializeRemoveLock(&Extension->RemoveLock, RHP_TAG, 0, 0);
    Extension->LowerDevice = IoAttachDeviceToDeviceStack(DeviceObject, PhysicalDeviceObject);
    if (!Extension->LowerDevice)
    {
        IoDeleteDevice(DeviceObject);
        return STATUS_NO_SUCH_DEVICE;
    }
    Status = IoRegisterDeviceInterface(PhysicalDeviceObject, &GUID_DEVINTERFACE_RHPROXY, NULL, &Extension->ProxyInterface);
    if (!NT_SUCCESS(Status))
    {
        IoDetachDevice(Extension->LowerDevice);
        IoDeleteDevice(DeviceObject);
        return Status;
    }
    DeviceObject->Flags |= DO_BUFFERED_IO | DO_POWER_PAGABLE;
    DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
DriverEntry(
    _In_ PDRIVER_OBJECT DriverObject,
    _In_ PUNICODE_STRING RegistryPath)
{
    UNREFERENCED_PARAMETER(RegistryPath);
    DriverObject->DriverExtension->AddDevice = RhpAddDevice;
    DriverObject->MajorFunction[IRP_MJ_CREATE] = RhpCreate;
    DriverObject->MajorFunction[IRP_MJ_CLOSE] = RhpClose;
    DriverObject->MajorFunction[IRP_MJ_READ] = RhpDispatchIo;
    DriverObject->MajorFunction[IRP_MJ_WRITE] = RhpDispatchIo;
    DriverObject->MajorFunction[IRP_MJ_DEVICE_CONTROL] = RhpDispatchIo;
    DriverObject->MajorFunction[IRP_MJ_PNP] = RhpPnp;
    DriverObject->MajorFunction[IRP_MJ_POWER] = RhpPower;
    DriverObject->MajorFunction[IRP_MJ_SYSTEM_CONTROL] = RhpSystemControl;
    return STATUS_SUCCESS;
}
