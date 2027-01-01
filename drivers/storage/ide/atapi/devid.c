/*
 * PROJECT:     LiberNT ATA Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     What a device tells the PnP manager about itself: identifiers, texts, capabilities
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "atapi.h"
#include "device.h"

/* The longest identifier with its end mark, see "Identifiers for IDE Devices" in the driver documentation */
#define ATA_ID_LENGTH       (sizeof("IDE\\Sequential") + ATAPORT_FN_FIELD + ATAPORT_RN_FIELD)
#define ATA_HARDWARE_IDS    5

/* ACPI _ADR has the target in the low bits. A logical unit other than 0 gets an address that no table names */
#define ATA_ADDRESS_LUN_SHIFT 4

/* The time a drive may need to spin up, in units of 100 microseconds */
#define ATA_WAKE_LATENCY    (31 * 10000)

typedef struct _ATA_TEXT
{
    PWCHAR Start;
    PWCHAR End;
    size_t Left;
} ATA_TEXT, *PATA_TEXT;

/* TEXTS **********************************************************************/

/* The memory is zeroed, so that a list of texts ends where the last one is written */
static
CODE_SEG("PAGE")
BOOLEAN
AtaTextAllocate(
    _Out_ PATA_TEXT Text,
    _In_ size_t Length)
{
    PAGED_CODE();

    Text->Left = Length + 1;
    Text->Start = Text->End = ExAllocatePoolZero(PagedPool, Text->Left * sizeof(WCHAR), ATAPORT_TAG);

    return Text->Start != NULL;
}

static
CODE_SEG("PAGE")
VOID
AtaTextAppend(
    _Inout_ PATA_TEXT Text,
    _In_ PCWSTR Format,
    ...)
{
    va_list Arguments;

    PAGED_CODE();

    va_start(Arguments, Format);
    NT_VERIFY(NT_SUCCESS(RtlStringCchVPrintfExW(Text->End, Text->Left, &Text->End, &Text->Left, 0, Format, Arguments)));
    va_end(Arguments);

    Text->End++;
    Text->Left--;
}

/* An identifier has fields of a fixed width and no blanks */
static
CODE_SEG("PAGE")
VOID
AtaIdCopyField(
    _Out_writes_z_(Length + 1) PCHAR Field,
    _In_ PCSTR Source,
    _In_ ULONG Length)
{
    PAGED_CODE();

    *AtaCopyIdStringSafe(Field, (PUCHAR)Source, Length, '_') = ANSI_NULL;
}

CODE_SEG("PAGE")
NTSTATUS
AtaDevQueryId(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _Inout_ PIRP Irp)
{
    BUS_QUERY_ID_TYPE IdType = IoGetCurrentIrpStackLocation(Irp)->Parameters.QueryId.IdType;
    ATA_SCSI_ADDRESS Address = DevExt->Device.AtaScsiAddress;
    PCSTR Type = AtaTypeCodeToName(DevExt, GetDeviceType);
    PCSTR GenericType = AtaTypeCodeToName(DevExt, GetGenericType);
    CHAR Model[ATAPORT_FN_FIELD + 1], Revision[ATAPORT_RN_FIELD + 1];
    ATA_TEXT Text;

    PAGED_CODE();

    if (IdType != BusQueryDeviceID && IdType != BusQueryHardwareIDs &&
        IdType != BusQueryCompatibleIDs && IdType != BusQueryInstanceID)
    {
        return Irp->IoStatus.Status;
    }

    if (!AtaTextAllocate(&Text, ATA_ID_LENGTH * (IdType == BusQueryHardwareIDs ? ATA_HARDWARE_IDS : 1)))
        return STATUS_INSUFFICIENT_RESOURCES;

    AtaIdCopyField(Model, DevExt->FriendlyName, ATAPORT_FN_FIELD);
    AtaIdCopyField(Revision, DevExt->RevisionNumber, ATAPORT_RN_FIELD);

    switch (IdType)
    {
        case BusQueryDeviceID:
            AtaTextAppend(&Text, L"IDE\\%hs%hs%hs", Type, Model, Revision);
            break;

        case BusQueryHardwareIDs:
            AtaTextAppend(&Text, L"IDE\\%hs%hs%hs", Type, Model, Revision);
            AtaTextAppend(&Text, L"IDE\\%hs%hs", Model, Revision);
            AtaTextAppend(&Text, L"IDE\\%hs%hs", Type, Model);
            AtaTextAppend(&Text, L"%hs%hs", Model, Revision);
            AtaTextAppend(&Text, L"%hs", GenericType);
            break;

        case BusQueryCompatibleIDs:
            AtaTextAppend(&Text, L"%hs", GenericType);
            break;

        default:
            AtaTextAppend(&Text, L"%x.%x.%x", Address.PathId, Address.TargetId, Address.Lun);
            break;
    }

    Irp->IoStatus.Information = (ULONG_PTR)Text.Start;
    return STATUS_SUCCESS;
}

CODE_SEG("PAGE")
NTSTATUS
AtaDevQueryText(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _Inout_ PIRP Irp)
{
    DEVICE_TEXT_TYPE TextType = IoGetCurrentIrpStackLocation(Irp)->Parameters.QueryDeviceText.DeviceTextType;
    ATA_SCSI_ADDRESS Address = DevExt->Device.AtaScsiAddress;
    ATA_TEXT Text;

    PAGED_CODE();

    if (TextType != DeviceTextDescription && TextType != DeviceTextLocationInformation)
        return Irp->IoStatus.Status;

    if (!AtaTextAllocate(&Text, max(sizeof("Channel 255, Target 255, Lun 255"), sizeof(DevExt->FriendlyName))))
        return STATUS_INSUFFICIENT_RESOURCES;

    if (TextType == DeviceTextDescription)
        AtaTextAppend(&Text, L"%hs", DevExt->FriendlyName);
    else
        AtaTextAppend(&Text, L"Channel %u, Target %u, Lun %u", Address.PathId, Address.TargetId, Address.Lun);

    Irp->IoStatus.Information = (ULONG_PTR)Text.Start;
    return STATUS_SUCCESS;
}

/* CAPABILITIES AND RELATIONS *************************************************/

/* The power states come from the parent. The rest is what an ATA device can do */
CODE_SEG("PAGE")
NTSTATUS
AtaDevQueryCapabilities(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _Inout_ PIRP Irp)
{
    ATA_SCSI_ADDRESS Address = DevExt->Device.AtaScsiAddress;
    DEVICE_CAPABILITIES Capabilities;
    NTSTATUS Status;

    PAGED_CODE();

    RtlZeroMemory(&Capabilities, sizeof(Capabilities));
    Capabilities.Size = sizeof(Capabilities);
    Capabilities.Version = 1;
    Capabilities.Address = MAXULONG;
    Capabilities.UINumber = MAXULONG;

    Status = AtaPnpRepeatRequest(&DevExt->Common, Irp, &Capabilities);
    if (!NT_SUCCESS(Status))
        return Status;

    Capabilities.Address = (Address.Lun << ATA_ADDRESS_LUN_SHIFT) | Address.TargetId;
    Capabilities.UINumber = Address.TargetId;
    Capabilities.UniqueID = FALSE;
    Capabilities.Removable = (DevExt->Device.DeviceFlags & DEVICE_IS_PDO_REMOVABLE) != 0;
    Capabilities.SurpriseRemovalOK = FALSE;
    Capabilities.D1Latency = ATA_WAKE_LATENCY;
    Capabilities.D2Latency = ATA_WAKE_LATENCY;
    Capabilities.D3Latency = ATA_WAKE_LATENCY;

    *IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceCapabilities.Capabilities = Capabilities;
    return STATUS_SUCCESS;
}

CODE_SEG("PAGE")
NTSTATUS
AtaDevQueryRelations(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _Inout_ PIRP Irp)
{
    PDEVICE_RELATIONS Relations;

    PAGED_CODE();

    if (IoGetCurrentIrpStackLocation(Irp)->Parameters.QueryDeviceRelations.Type != TargetDeviceRelation)
        return Irp->IoStatus.Status;

    Relations = ExAllocatePoolZero(PagedPool, sizeof(*Relations), ATAPORT_TAG);
    if (!Relations)
        return STATUS_INSUFFICIENT_RESOURCES;

    ObReferenceObject(DevExt->Common.Self);
    Relations->Objects[0] = DevExt->Common.Self;
    Relations->Count = 1;

    Irp->IoStatus.Information = (ULONG_PTR)Relations;
    return STATUS_SUCCESS;
}
