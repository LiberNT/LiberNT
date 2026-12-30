/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     An HD Audio function device answers the standard bus interface query
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <kmt_test.h>
#include <hdaudio.h>

#define NDEBUG
#include <debug.h>

static const GUID AudioCategory =
    { 0x6994AD04, 0x93EF, 0x11D0, { 0xA3, 0xCC, 0x00, 0xA0, 0xC9, 0x22, 0x31, 0x96 } };

static const GUID StandardBusInterface =
    { 0x496B8280, 0x6F25, 0x11D0, { 0xBE, 0xAF, 0x08, 0x00, 0x2B, 0xE2, 0x09, 0x2F } };

static const GUID HdAudioBusInterface =
    { 0xD2EAF88B, 0xAB18, 0x41A8, { 0xB6, 0x64, 0x8D, 0x59, 0x21, 0x67, 0x67, 0x1B } };

typedef struct _CONTROLLER_STATE
{
    BOOLEAN RegistersRead;
    USHORT Gcap;
    USHORT Version;
    ULONG Id;
    UCHAR Revision;
} CONTROLLER_STATE, *PCONTROLLER_STATE;

static
BOOLEAN
IsHdAudioDevice(
    _In_ PDEVICE_OBJECT Pdo)
{
    WCHAR Enumerator[16];
    ULONG Length = 0;
    NTSTATUS Status;

    Status = IoGetDeviceProperty(Pdo, DevicePropertyEnumeratorName, sizeof(Enumerator), Enumerator, &Length);
    return NT_SUCCESS(Status) && _wcsicmp(Enumerator, L"HDAUDIO") == 0;
}

static
NTSTATUS
QueryBusInterface(
    _In_ PDEVICE_OBJECT Pdo,
    _In_ const GUID *InterfaceType,
    _In_ USHORT Size,
    _In_ USHORT Version,
    _Out_writes_bytes_(Size) PINTERFACE Interface)
{
    PDEVICE_OBJECT Top;
    PIO_STACK_LOCATION Stack;
    IO_STATUS_BLOCK Iosb;
    KEVENT Event;
    NTSTATUS Status;
    PIRP Irp;

    RtlZeroMemory(Interface, Size);
    Top = IoGetAttachedDeviceReference(Pdo);
    KeInitializeEvent(&Event, NotificationEvent, FALSE);
    Irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, Top, NULL, 0, NULL, &Event, &Iosb);
    if (Irp == NULL)
    {
        ObDereferenceObject(Top);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    Irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    Stack = IoGetNextIrpStackLocation(Irp);
    Stack->MinorFunction = IRP_MN_QUERY_INTERFACE;
    Stack->Parameters.QueryInterface.InterfaceType = InterfaceType;
    Stack->Parameters.QueryInterface.Size = Size;
    Stack->Parameters.QueryInterface.Version = Version;
    Stack->Parameters.QueryInterface.Interface = Interface;
    Stack->Parameters.QueryInterface.InterfaceSpecificData = NULL;
    Status = IoCallDriver(Top, Irp);
    if (Status == STATUS_PENDING)
    {
        KeWaitForSingleObject(&Event, Executive, KernelMode, FALSE, NULL);
        Status = Iosb.Status;
    }
    ObDereferenceObject(Top);
    return Status;
}

static
VOID
ReadControllerState(
    _In_ PBUS_INTERFACE_STANDARD Interface,
    _Out_ PCONTROLLER_STATE Controller)
{
    ULONG Bar[2] = { 0, 0 };
    PHYSICAL_ADDRESS BusAddress;
    PHYSICAL_ADDRESS Address;
    ULONG AddressSpace = 0;
    PUCHAR Registers;
    ULONG Read;

    RtlZeroMemory(Controller, sizeof(*Controller));
    Read = Interface->GetBusData(Interface->Context, PCI_WHICHSPACE_CONFIG, &Controller->Id, 0, sizeof(Controller->Id));
    ok_eq_ulong(Read, (ULONG)sizeof(Controller->Id));
    Read = Interface->GetBusData(Interface->Context, PCI_WHICHSPACE_CONFIG, &Controller->Revision,
                                 FIELD_OFFSET(PCI_COMMON_CONFIG, RevisionID), sizeof(Controller->Revision));
    ok_eq_ulong(Read, (ULONG)sizeof(Controller->Revision));
    Read = Interface->GetBusData(Interface->Context, PCI_WHICHSPACE_CONFIG, Bar,
                                 FIELD_OFFSET(PCI_COMMON_CONFIG, u.type0.BaseAddresses), sizeof(Bar));
    ok_eq_ulong(Read, (ULONG)sizeof(Bar));
    if (Read != sizeof(Bar) || (Bar[0] & PCI_ADDRESS_IO_SPACE) != 0)
    {
        skip(FALSE, "No memory BAR0 (0x%08lx)\n", Bar[0]);
        return;
    }
    BusAddress.LowPart = Bar[0] & PCI_ADDRESS_MEMORY_ADDRESS_MASK;
    BusAddress.HighPart = ((Bar[0] & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_64BIT) ? (LONG)Bar[1] : 0;
    if (BusAddress.QuadPart == 0 || Interface->TranslateBusAddress == NULL ||
        !Interface->TranslateBusAddress(Interface->Context, BusAddress, PAGE_SIZE, &AddressSpace, &Address) ||
        AddressSpace != 0)
    {
        skip(FALSE, "BAR0 0x%I64x has no translated memory address\n", BusAddress.QuadPart);
        return;
    }
    Registers = MmMapIoSpace(Address, PAGE_SIZE, MmNonCached);
    if (Registers == NULL)
    {
        skip(FALSE, "Cannot map the controller registers at 0x%I64x\n", Address.QuadPart);
        return;
    }
    Controller->Gcap = READ_REGISTER_USHORT((PUSHORT)Registers);
    Controller->Version = (USHORT)((READ_REGISTER_UCHAR(Registers + 3) << 8) | READ_REGISTER_UCHAR(Registers + 2));
    Controller->RegistersRead = TRUE;
    MmUnmapIoSpace(Registers, PAGE_SIZE);
}

static
VOID
TestDeviceInformation(
    _In_ PHDAUDIO_BUS_INTERFACE Bus,
    _In_ PCONTROLLER_STATE Controller)
{
    union
    {
        HDAUDIO_DEVICE_INFORMATION_V2 Information;
        UCHAR Bytes[sizeof(HDAUDIO_DEVICE_INFORMATION_V2) + 8];
    } Buffer;
    PHDAUDIO_DEVICE_INFORMATION_V2 Information = &Buffer.Information;
    UCHAR CodecAddress = 0xFF;
    UCHAR StartNode = 0xFF;
    ULONG Lines;
    NTSTATUS Status;

    Bus->GetResourceInformation(Bus->Context, &CodecAddress, &StartNode);
    ok(CodecAddress < 15, "Codec address %u\n", CodecAddress);

    RtlFillMemory(&Buffer, sizeof(Buffer), 0xCC);
    Information->Size = sizeof(HDAUDIO_DEVICE_INFORMATION);
    Status = Bus->GetDeviceInformation(Bus->Context, (PHDAUDIO_DEVICE_INFORMATION)Information);
    ok_eq_hex(Status, STATUS_SUCCESS);
    trace("GCAP 0x%04x, version 0x%04x, codec %u: CodecsDetected 0x%04x, IsStripingSupported %u, DeviceVersion 0x%04x, "
          "DriverVersion 0x%04x, Size %u\n", Controller->Gcap, Controller->Version, CodecAddress,
          Information->CodecsDetected, Information->IsStripingSupported, Information->DeviceVersion,
          Information->DriverVersion, Information->Size);
    ok_eq_uint(Information->Size, sizeof(HDAUDIO_DEVICE_INFORMATION));
    ok_eq_hex(Information->DriverVersion, 0x0100);
    if (CodecAddress < 15)
        ok((Information->CodecsDetected & (1 << CodecAddress)) != 0,
           "Codec at SDI %u missing from CodecsDetected 0x%04x\n", CodecAddress, Information->CodecsDetected);
    ok_eq_hex(Information->CodecsDetected & 0x8000, 0);
    ok(Information->IsStripingSupported == FALSE || Information->IsStripingSupported == TRUE,
       "IsStripingSupported %u\n", Information->IsStripingSupported);
    if (Controller->RegistersRead)
    {
        Lines = (Controller->Gcap >> 1) & 3;
        ok_eq_uint(Information->IsStripingSupported, (Lines == 1 || Lines == 2) ? TRUE : FALSE);
        ok_eq_hex(Information->DeviceVersion, Controller->Version);
    }
    ok_eq_hex(Information->CtrlRevision, 0xCC);
    ok_eq_hex(Information->CtrlVendorId, 0xCCCC);

    RtlFillMemory(&Buffer, sizeof(Buffer), 0xCC);
    Information->Size = sizeof(HDAUDIO_DEVICE_INFORMATION_V2);
    Status = Bus->GetDeviceInformation(Bus->Context, (PHDAUDIO_DEVICE_INFORMATION)Information);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_uint(Information->Size, sizeof(HDAUDIO_DEVICE_INFORMATION_V2));
    ok(Controller->Id != 0, "No controller ID to compare with\n");
    if (Controller->Id != 0)
    {
        ok_eq_hex(Information->CtrlVendorId, (USHORT)Controller->Id);
        ok_eq_hex(Information->CtrlDeviceId, (USHORT)(Controller->Id >> 16));
        ok_eq_hex(Information->CtrlRevision, Controller->Revision);
    }

    RtlFillMemory(&Buffer, sizeof(Buffer), 0xCC);
    Information->Size = sizeof(Buffer);
    Status = Bus->GetDeviceInformation(Bus->Context, (PHDAUDIO_DEVICE_INFORMATION)Information);
    ok_eq_hex(Status, STATUS_SUCCESS);
    ok_eq_uint(Information->Size, sizeof(HDAUDIO_DEVICE_INFORMATION_V2));
    ok_eq_hex(Buffer.Bytes[sizeof(HDAUDIO_DEVICE_INFORMATION_V2)], 0xCC);

    RtlFillMemory(&Buffer, sizeof(Buffer), 0xCC);
    Information->Size = sizeof(HDAUDIO_DEVICE_INFORMATION) - 1;
    Status = Bus->GetDeviceInformation(Bus->Context, (PHDAUDIO_DEVICE_INFORMATION)Information);
    ok_eq_hex(Status, STATUS_BUFFER_TOO_SMALL);
    ok_eq_uint(Information->Size, sizeof(HDAUDIO_DEVICE_INFORMATION) - 1);
    ok_eq_hex(Information->CodecsDetected, 0xCCCC);
}

START_TEST(HdAudBusInterface)
{
    BUS_INTERFACE_STANDARD Interface;
    HDAUDIO_BUS_INTERFACE Bus;
    CONTROLLER_STATE Controller;
    PFILE_OBJECT FileObject;
    PDEVICE_OBJECT DeviceObject;
    PDEVICE_OBJECT Pdo;
    UNICODE_STRING Name;
    PZZWSTR List = NULL;
    PWSTR Link;
    BOOLEAN Tested = FALSE;
    ULONG Id;
    ULONG Read;
    NTSTATUS Status;

    Status = IoGetDeviceInterfaces(&AudioCategory, NULL, 0, &List);
    if (!NT_SUCCESS(Status) || List == NULL || *List == UNICODE_NULL)
    {
        skip(FALSE, "No audio device interface (0x%08lx)\n", Status);
        if (List != NULL)
            ExFreePool(List);
        return;
    }

    for (Link = List; *Link != UNICODE_NULL && !Tested; Link += wcslen(Link) + 1)
    {
        RtlInitUnicodeString(&Name, Link);
        Status = IoGetDeviceObjectPointer(&Name, FILE_READ_ATTRIBUTES, &FileObject, &DeviceObject);
        if (!NT_SUCCESS(Status))
            continue;
        Pdo = IoGetDeviceAttachmentBaseRef(DeviceObject);
        if (Pdo != NULL && IsHdAudioDevice(Pdo))
        {
            Tested = TRUE;
            RtlZeroMemory(&Controller, sizeof(Controller));
            Status = QueryBusInterface(Pdo, &StandardBusInterface, sizeof(Interface), 1, (PINTERFACE)&Interface);
            ok_eq_hex(Status, STATUS_SUCCESS);
            if (NT_SUCCESS(Status))
            {
                ok(Interface.Size >= FIELD_OFFSET(BUS_INTERFACE_STANDARD, GetBusData) + sizeof(Interface.GetBusData),
                   "Interface size %u\n", Interface.Size);
                ok(Interface.GetBusData != NULL, "No GetBusData\n");
                ok(Interface.GetDmaAdapter != NULL, "No GetDmaAdapter\n");
                if (Interface.GetBusData != NULL)
                {
                    Id = MAXULONG;
                    Read = Interface.GetBusData(Interface.Context, PCI_WHICHSPACE_CONFIG, &Id, 0, sizeof(Id));
                    ok_eq_ulong(Read, (ULONG)sizeof(Id));
                    ok((Id & 0xFFFF) != PCI_INVALID_VENDORID && (Id & 0xFFFF) != 0,
                       "Controller ID 0x%08lx through %wZ\n", Id, &Name);
                    ReadControllerState(&Interface, &Controller);
                }
                if (Interface.InterfaceDereference != NULL)
                    Interface.InterfaceDereference(Interface.Context);
            }
            Status = QueryBusInterface(Pdo, &HdAudioBusInterface, sizeof(Bus), 0x0100, (PINTERFACE)&Bus);
            ok_eq_hex(Status, STATUS_SUCCESS);
            if (NT_SUCCESS(Status))
            {
                ok(Bus.GetDeviceInformation != NULL && Bus.GetResourceInformation != NULL, "No device information routines\n");
                if (Bus.GetDeviceInformation != NULL && Bus.GetResourceInformation != NULL)
                    TestDeviceInformation(&Bus, &Controller);
                if (Bus.InterfaceDereference != NULL)
                    Bus.InterfaceDereference(Bus.Context);
            }
        }
        if (Pdo != NULL)
            ObDereferenceObject(Pdo);
        ObDereferenceObject(FileObject);
    }
    if (!Tested)
        skip(FALSE, "No HD Audio function device\n");
    ExFreePool(List);
}
