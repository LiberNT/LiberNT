/*
 * PROJECT:     LiberNT ATA Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     List of the devices of a channel
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "atapi.h"
#include "channel.h"

/*
 * The list is ordered by path, target and logical unit. A new device can come to a place before the old one is removed,
 * and both are in the list then. IsValid tells them apart: it goes up with every device that comes to a taken place.
 */
#define ATA_FIRST_SERIAL    0xAA

FORCEINLINE
ULONG
AtaListPlace(
    _In_ ATA_SCSI_ADDRESS Address)
{
    Address.IsValid = 0;
    return Address.AsULONG;
}

/* The serial number starts again after 255, and 0 is left out: an address of all zeroes starts a walk */
static
BOOLEAN
AtaListIsBehind(
    _In_ ATA_SCSI_ADDRESS Address,
    _In_ ATA_SCSI_ADDRESS Position)
{
    if (Position.AsULONG == 0)
        return TRUE;

    if (AtaListPlace(Address) != AtaListPlace(Position))
        return AtaListPlace(Address) > AtaListPlace(Position);

    return (SCHAR)(Address.IsValid - Position.IsValid) > 0;
}

static
BOOLEAN
AtaListReference(
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_opt_ PVOID ReferenceTag)
{
    return !ReferenceTag || NT_SUCCESS(IoAcquireRemoveLock(&DevExt->Common.RemoveLock, ReferenceTag));
}

/* Returns the device that works at the address. The caller gives the reference back when it has passed a tag */
DECLSPEC_NOINLINE_FROM_PAGED
PATAPORT_DEVICE_EXTENSION
AtaFdoFindDeviceByPath(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt,
    _In_ ATA_SCSI_ADDRESS AtaScsiAddress,
    _In_ PVOID ReferenceTag)
{
    ULONG Place = AtaListPlace(AtaScsiAddress);
    PATAPORT_DEVICE_EXTENSION DevExt;
    KIRQL OldIrql;

    KeAcquireSpinLock(&ChanExt->PdoListLock, &OldIrql);

    FOR_EACH_DEVICE(DevExt, ChanExt)
    {
        if (AtaListPlace(DevExt->Device.AtaScsiAddress) == Place && !DevExt->ReportedMissing && !DevExt->RemovalPending)
            break;
    }

    if (DevExt && !AtaListReference(DevExt, ReferenceTag))
        DevExt = NULL;

    KeReleaseSpinLock(&ChanExt->PdoListLock, OldIrql);

    return DevExt;
}

/* Returns the device behind the one at the address and moves the address there. The list may change between calls */
DECLSPEC_NOINLINE_FROM_PAGED
PATAPORT_DEVICE_EXTENSION
AtaFdoFindNextDeviceByPath(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt,
    _Inout_ PATA_SCSI_ADDRESS AtaScsiAddress,
    _In_ BOOLEAN SearchRemoveDev,
    _In_ PVOID ReferenceTag)
{
    const ATA_SCSI_ADDRESS Position = *AtaScsiAddress;
    PATAPORT_DEVICE_EXTENSION DevExt;
    KIRQL OldIrql;

    KeAcquireSpinLock(&ChanExt->PdoListLock, &OldIrql);

    FOR_EACH_DEVICE(DevExt, ChanExt)
    {
        if (DevExt->ReportedMissing || (DevExt->RemovalPending && !SearchRemoveDev))
            continue;

        /* A device that is removed just now gets no new reference, and the walk leaves it out */
        if (AtaListIsBehind(DevExt->Device.AtaScsiAddress, Position) && AtaListReference(DevExt, ReferenceTag))
        {
            *AtaScsiAddress = DevExt->Device.AtaScsiAddress;
            break;
        }
    }

    KeReleaseSpinLock(&ChanExt->PdoListLock, OldIrql);

    return DevExt;
}

_Requires_lock_held_(ChanExt->PdoListLock)
static
VOID
AtaListInsert(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt,
    _In_ PATAPORT_DEVICE_EXTENSION DevExt)
{
    PSINGLE_LIST_ENTRY Previous = &ChanExt->PdoList;
    ULONG Place = AtaListPlace(DevExt->Device.AtaScsiAddress);
    UCHAR Serial = ATA_FIRST_SERIAL;

    while (Previous->Next != NULL)
    {
        ATA_SCSI_ADDRESS Address = AtaListEntry(Previous->Next)->Device.AtaScsiAddress;

        if (AtaListPlace(Address) > Place)
            break;

        if (AtaListPlace(Address) == Place)
            Serial = Address.IsValid == MAXUCHAR ? 1 : Address.IsValid + 1;

        Previous = Previous->Next;
    }

    DevExt->Device.AtaScsiAddress.IsValid = Serial;
    DevExt->ListEntry.Next = Previous->Next;
    Previous->Next = &DevExt->ListEntry;
}

_Requires_lock_held_(ChanExt->PdoListLock)
static
VOID
AtaListRemove(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt,
    _In_ PATAPORT_DEVICE_EXTENSION DevExt)
{
    PSINGLE_LIST_ENTRY Previous = &ChanExt->PdoList;

    while (Previous->Next != NULL && Previous->Next != &DevExt->ListEntry)
        Previous = Previous->Next;

    if (Previous->Next == NULL)
        return;

    Previous->Next = DevExt->ListEntry.Next;
    DevExt->ListEntry.Next = NULL;
}

/* Puts a device into the list, or takes it out */
DECLSPEC_NOINLINE_FROM_PAGED
VOID
AtaFdoDeviceListInsert(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt,
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_ BOOLEAN DoInsert)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&ChanExt->PdoListLock, &OldIrql);
    (DoInsert ? AtaListInsert : AtaListRemove)(ChanExt, DevExt);
    KeReleaseSpinLock(&ChanExt->PdoListLock, OldIrql);
}

/* Takes the first device out of the list */
DECLSPEC_NOINLINE_FROM_PAGED
PATAPORT_DEVICE_EXTENSION
AtaChanTakeDevice(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt)
{
    PSINGLE_LIST_ENTRY Entry;
    KIRQL OldIrql;

    KeAcquireSpinLock(&ChanExt->PdoListLock, &OldIrql);
    Entry = PopEntryList(&ChanExt->PdoList);
    KeReleaseSpinLock(&ChanExt->PdoListLock, OldIrql);

    return AtaListEntry(Entry);
}
