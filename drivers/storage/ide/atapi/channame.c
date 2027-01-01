/*
 * PROJECT:     LiberNT ATA Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Names under which applications find a channel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "atapi.h"
#include "channel.h"

#define ATA_NAME_LENGTH    sizeof("\\Device\\Ide\\IdePort4294967295")

static
CODE_SEG("PAGE")
VOID
AtaChanMakeName(
    _Out_ PUNICODE_STRING Name,
    _Out_writes_(ATA_NAME_LENGTH) PWCHAR Buffer,
    _In_ PCWSTR Format,
    _In_ ULONG Number)
{
    NTSTATUS Status;

    PAGED_CODE();

    Status = RtlStringCchPrintfW(Buffer, ATA_NAME_LENGTH, Format, Number);
    ASSERT(NT_SUCCESS(Status));
    RtlInitUnicodeString(Name, Buffer);
}

/* A port has the names \Device\ScsiPortN and \DosDevices\ScsiN: with the first number that is free */
CODE_SEG("PAGE")
NTSTATUS
AtaChanCreateLinks(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt)
{
    PCONFIGURATION_INFORMATION Configuration = IoGetConfigurationInformation();
    WCHAR DeviceBuffer[ATA_NAME_LENGTH], LinkBuffer[ATA_NAME_LENGTH];
    UNICODE_STRING DeviceName, LinkName;
    ULONG Number = 0;
    NTSTATUS Status;

    PAGED_CODE();

    /* The link stays when the channel is stopped and started again */
    if ((ChanExt->PortData.PortFlags & PORT_FLAG_SYMLINK_CREATED) != 0)
        return STATUS_SUCCESS;

    AtaChanMakeName(&DeviceName, DeviceBuffer, L"\\Device\\Ide\\IdePort%lu", ChanExt->DeviceObjectNumber);

    do
    {
        AtaChanMakeName(&LinkName, LinkBuffer, L"\\Device\\ScsiPort%lu", Number);
        Status = IoCreateSymbolicLink(&LinkName, &DeviceName);
    } while (!NT_SUCCESS(Status) && ++Number <= Configuration->ScsiPortCount);

    if (!NT_SUCCESS(Status))
        return Status;

    ChanExt->ScsiPortNumber = Number;
    ChanExt->PortData.PortFlags |= PORT_FLAG_SYMLINK_CREATED;
    InterlockedIncrement((PLONG)&Configuration->ScsiPortCount);

    /* The port works without the DOS name */
    AtaChanMakeName(&LinkName, LinkBuffer, L"\\DosDevices\\Scsi%lu:", Number);
    if (NT_SUCCESS(IoCreateSymbolicLink(&LinkName, &DeviceName)))
        ChanExt->PortData.PortFlags |= PORT_FLAG_DOS_LINK_CREATED;

    return STATUS_SUCCESS;
}

CODE_SEG("PAGE")
VOID
AtaChanDeleteLinks(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt)
{
    PATAPORT_PORT_DATA PortData = &ChanExt->PortData;
    WCHAR LinkBuffer[ATA_NAME_LENGTH];
    UNICODE_STRING LinkName;

    PAGED_CODE();

    if (PortData->PortFlags & PORT_FLAG_DOS_LINK_CREATED)
    {
        AtaChanMakeName(&LinkName, LinkBuffer, L"\\DosDevices\\Scsi%lu:", ChanExt->ScsiPortNumber);
        IoDeleteSymbolicLink(&LinkName);
    }

    if (PortData->PortFlags & PORT_FLAG_SYMLINK_CREATED)
    {
        AtaChanMakeName(&LinkName, LinkBuffer, L"\\Device\\ScsiPort%lu", ChanExt->ScsiPortNumber);
        IoDeleteSymbolicLink(&LinkName);
        InterlockedDecrement((PLONG)&IoGetConfigurationInformation()->ScsiPortCount);
    }

    PortData->PortFlags &= ~(PORT_FLAG_SYMLINK_CREATED | PORT_FLAG_DOS_LINK_CREATED);
}

/* The interface is registered once and lives until the removal. A port works without it */
CODE_SEG("PAGE")
VOID
AtaChanEnableInterface(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt)
{
    PUNICODE_STRING Name = &ChanExt->StorageInterfaceName;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();

    if (!Name->Buffer)
        Status = IoRegisterDeviceInterface(ChanExt->Pdo, &GUID_DEVINTERFACE_STORAGEPORT, NULL, Name);

    if (NT_SUCCESS(Status))
        Status = IoSetDeviceInterfaceState(Name, TRUE);

    if (!NT_SUCCESS(Status))
        WARN("CH %lu: No device interface, status 0x%lx\n", ChanExt->PortData.PortNumber, Status);
}

CODE_SEG("PAGE")
VOID
AtaChanDisableInterface(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt)
{
    NTSTATUS Status;

    PAGED_CODE();

    if (!ChanExt->StorageInterfaceName.Buffer)
        return;

    Status = IoSetDeviceInterfaceState(&ChanExt->StorageInterfaceName, FALSE);
    if (!NT_SUCCESS(Status))
        INFO("CH %lu: The device interface was not enabled, status 0x%lx\n", ChanExt->PortData.PortNumber, Status);
}

CODE_SEG("PAGE")
VOID
AtaChanDeleteInterface(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt)
{
    PAGED_CODE();

    AtaChanDisableInterface(ChanExt);
    RtlFreeUnicodeString(&ChanExt->StorageInterfaceName);
}
