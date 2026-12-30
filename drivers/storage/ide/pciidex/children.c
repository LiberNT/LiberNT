/*
 * PROJECT:     LiberNT ATA Bus Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The channel devices of an ATA controller
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "channels.h"

CODE_SEG("PAGE")
IDE_CHANNEL_STATE
PciIdeXGetChannelState(
    _In_ PATA_CONTROLLER Controller,
    _In_ ULONG Channel)
{
    PAGED_CODE();

    if (Controller->Flags & CTRL_FLAG_IS_AHCI)
        return ChannelStateUnknown;

    return PciIdeGetChannelState(Controller, Channel);
}

static
CODE_SEG("PAGE")
VOID
PciIdeXBindChannel(
    _Inout_ PPDO_DEVICE_EXTENSION PdoExt,
    _In_ PATA_CONTROLLER Controller)
{
    PAGED_CODE();

    PdoExt->ChanData = Controller->Channels[PdoExt->Channel];
    if (PdoExt->ChanData)
        PdoExt->ChanData->PdoExt = PdoExt;
}

static
CODE_SEG("PAGE")
PPDO_DEVICE_EXTENSION
PciIdeXCreateChannel(
    _In_ PFDO_DEVICE_EXTENSION FdoExt,
    _In_ ULONG Channel)
{
    static LONG DeviceNumber = -1;
    WCHAR Buffer[sizeof("\\Device\\Ide\\PciIde4294967295Channel4294967295-FFFFFFFF")];
    UNICODE_STRING DeviceName;
    PDEVICE_OBJECT DeviceObject;
    PPDO_DEVICE_EXTENSION PdoExt;
    NTSTATUS Status;

    PAGED_CODE();

    Status = RtlStringCbPrintfW(Buffer,
                                sizeof(Buffer),
                                L"\\Device\\Ide\\PciIde%luChannel%lu-%lx",
                                FdoExt->ControllerNumber,
                                Channel,
                                InterlockedIncrement(&DeviceNumber));
    ASSERT(NT_SUCCESS(Status));
    RtlInitUnicodeString(&DeviceName, Buffer);

    Status = IoCreateDevice(FdoExt->Common.Self->DriverObject,
                            sizeof(*PdoExt),
                            &DeviceName,
                            FILE_DEVICE_CONTROLLER,
                            FILE_DEVICE_SECURE_OPEN,
                            FALSE,
                            &DeviceObject);
    if (!NT_SUCCESS(Status))
        return NULL;

    DeviceObject->AlignmentRequirement = max(FdoExt->Controller.AlignmentRequirement, ATA_MIN_BUFFER_ALIGNMENT);
    DeviceObject->AlignmentRequirement = max(DeviceObject->AlignmentRequirement,
                                             FdoExt->Common.Self->AlignmentRequirement);

    PdoExt = DeviceObject->DeviceExtension;
    RtlZeroMemory(PdoExt, sizeof(*PdoExt));
    PdoExt->Common.Self = DeviceObject;
    PdoExt->Common.FdoExt = FdoExt;
    PdoExt->Channel = Channel;
    IoInitializeRemoveLock(&PdoExt->Common.RemoveLock, TAG_PCIIDEX, 0, 0);
    PciIdeXBindChannel(PdoExt, &FdoExt->Controller);

    InsertTailList(&FdoExt->PdoListHead, &PdoExt->ListEntry);
    DeviceObject->Flags &= ~DO_DEVICE_INITIALIZING;

    return PdoExt;
}

/* The firmware can turn a channel off and on. A device that is gone is left out, and its next remove deletes it */
CODE_SEG("PAGE")
NTSTATUS
PciIdeXReportChannels(
    _In_ PFDO_DEVICE_EXTENSION FdoExt,
    _Inout_ PIRP Irp)
{
    PATA_CONTROLLER Controller = &FdoExt->Controller;
    PDEVICE_RELATIONS Relations;
    PPDO_DEVICE_EXTENSION PdoExt;
    PLIST_ENTRY Entry;
    ULONG i, Missing;

    PAGED_CODE();

    Relations = ExAllocatePoolZero(PagedPool, FIELD_OFFSET(DEVICE_RELATIONS, Objects[MAX_CHANNELS]), TAG_PCIIDEX);
    if (!Relations)
        return STATUS_INSUFFICIENT_RESOURCES;

    ExAcquireFastMutex(&FdoExt->PdoListSyncMutex);

    /* A controller that is stopped says nothing about its channels */
    Missing = Controller->ChanDataBlock ? Controller->ChannelBitmap : 0;

    for (Entry = FdoExt->PdoListHead.Flink; Entry != &FdoExt->PdoListHead; Entry = Entry->Flink)
    {
        PdoExt = CONTAINING_RECORD(Entry, PDO_DEVICE_EXTENSION, ListEntry);
        Missing &= ~(1UL << PdoExt->Channel);

        if (Controller->ChanDataBlock && PciIdeXGetChannelState(Controller, PdoExt->Channel) == ChannelDisabled)
            PdoExt->Flags |= PDO_FLAG_NOT_PRESENT;
    }

    for (i = 0; i < MAX_CHANNELS; ++i)
    {
        if ((Missing & (1UL << i)) && PciIdeXGetChannelState(Controller, i) != ChannelDisabled)
            PciIdeXCreateChannel(FdoExt, i);
    }

    for (Entry = FdoExt->PdoListHead.Flink; Entry != &FdoExt->PdoListHead; Entry = Entry->Flink)
    {
        PdoExt = CONTAINING_RECORD(Entry, PDO_DEVICE_EXTENSION, ListEntry);
        if (PdoExt->Flags & PDO_FLAG_NOT_PRESENT)
        {
            PdoExt->Flags |= PDO_FLAG_REPORTED_MISSING;
            continue;
        }

        ObReferenceObject(PdoExt->Common.Self);
        Relations->Objects[Relations->Count++] = PdoExt->Common.Self;
    }

    ExReleaseFastMutex(&FdoExt->PdoListSyncMutex);

    Irp->IoStatus.Information = (ULONG_PTR)Relations;
    return STATUS_SUCCESS;
}

/* The channel devices outlive a stop of the controller, the channel data does not */
CODE_SEG("PAGE")
VOID
PciIdeXBindChannels(
    _In_ PFDO_DEVICE_EXTENSION FdoExt)
{
    PLIST_ENTRY Entry;

    PAGED_CODE();

    ExAcquireFastMutex(&FdoExt->PdoListSyncMutex);

    for (Entry = FdoExt->PdoListHead.Flink; Entry != &FdoExt->PdoListHead; Entry = Entry->Flink)
        PciIdeXBindChannel(CONTAINING_RECORD(Entry, PDO_DEVICE_EXTENSION, ListEntry), &FdoExt->Controller);

    ExReleaseFastMutex(&FdoExt->PdoListSyncMutex);
}

CODE_SEG("PAGE")
VOID
PciIdeXUnbindChannels(
    _In_ PFDO_DEVICE_EXTENSION FdoExt)
{
    PAGED_CODE();

    RtlZeroMemory((PVOID)FdoExt->Controller.Channels, sizeof(FdoExt->Controller.Channels));
    PciIdeXBindChannels(FdoExt);
}

/* Returns a channel device with its remove lock held */
static
CODE_SEG("PAGE")
PPDO_DEVICE_EXTENSION
PciIdeXReferenceChannel(
    _In_ PFDO_DEVICE_EXTENSION FdoExt)
{
    PPDO_DEVICE_EXTENSION PdoExt, Found = NULL;
    PLIST_ENTRY Entry;

    PAGED_CODE();

    ExAcquireFastMutex(&FdoExt->PdoListSyncMutex);

    for (Entry = FdoExt->PdoListHead.Flink; Entry != &FdoExt->PdoListHead && !Found; Entry = Entry->Flink)
    {
        PdoExt = CONTAINING_RECORD(Entry, PDO_DEVICE_EXTENSION, ListEntry);
        if (NT_SUCCESS(IoAcquireRemoveLock(&PdoExt->Common.RemoveLock, NULL)))
        {
            PdoExt->Flags |= PDO_FLAG_REPORTED_MISSING;
            Found = PdoExt;
        }
    }

    ExReleaseFastMutex(&FdoExt->PdoListSyncMutex);

    return Found;
}

/* The mutex only guards the search: a device that is removed waits for its requests, and they may need the mutex */
CODE_SEG("PAGE")
VOID
PciIdeXRemoveChannels(
    _In_ PFDO_DEVICE_EXTENSION FdoExt)
{
    PPDO_DEVICE_EXTENSION PdoExt;

    PAGED_CODE();

    while ((PdoExt = PciIdeXReferenceChannel(FdoExt)) != NULL)
        PciIdeXPdoRemoveDevice(PdoExt, NULL, TRUE);
}
