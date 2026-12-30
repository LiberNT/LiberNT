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

#define DEVICE_FROM_ENTRY(Entry) CONTAINING_RECORD(Entry, ATAPORT_DEVICE_EXTENSION, ListEntry)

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
    PATAPORT_DEVICE_EXTENSION DevExt, Result = NULL;
    PSINGLE_LIST_ENTRY Entry;
    KIRQL OldIrql;

    KeAcquireSpinLock(&ChanExt->PdoListLock, &OldIrql);

    for (Entry = ChanExt->PdoList.Next; Entry != NULL; Entry = Entry->Next)
    {
        DevExt = DEVICE_FROM_ENTRY(Entry);

        if (AtaListPlace(DevExt->Device.AtaScsiAddress) != AtaListPlace(AtaScsiAddress) ||
            DevExt->ReportedMissing || DevExt->RemovalPending)
        {
            continue;
        }

        if (AtaListReference(DevExt, ReferenceTag))
            Result = DevExt;
        break;
    }

    KeReleaseSpinLock(&ChanExt->PdoListLock, OldIrql);

    return Result;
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
    PATAPORT_DEVICE_EXTENSION DevExt, Result = NULL;
    PSINGLE_LIST_ENTRY Entry;
    KIRQL OldIrql;

    KeAcquireSpinLock(&ChanExt->PdoListLock, &OldIrql);

    for (Entry = ChanExt->PdoList.Next; Entry != NULL && !Result; Entry = Entry->Next)
    {
        DevExt = DEVICE_FROM_ENTRY(Entry);

        if (!AtaListIsBehind(DevExt->Device.AtaScsiAddress, *AtaScsiAddress) ||
            DevExt->ReportedMissing || (DevExt->RemovalPending && !SearchRemoveDev))
        {
            continue;
        }

        if (AtaListReference(DevExt, ReferenceTag))
        {
            *AtaScsiAddress = DevExt->Device.AtaScsiAddress;
            Result = DevExt;
        }
    }

    KeReleaseSpinLock(&ChanExt->PdoListLock, OldIrql);

    return Result;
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
        ATA_SCSI_ADDRESS Address = DEVICE_FROM_ENTRY(Previous->Next)->Device.AtaScsiAddress;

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

DECLSPEC_NOINLINE_FROM_PAGED
VOID
AtaFdoDeviceListInsert(
    _In_ PATAPORT_CHANNEL_EXTENSION ChanExt,
    _In_ PATAPORT_DEVICE_EXTENSION DevExt,
    _In_ BOOLEAN DoInsert)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&ChanExt->PdoListLock, &OldIrql);

    if (DoInsert)
        AtaListInsert(ChanExt, DevExt);
    else
        AtaListRemove(ChanExt, DevExt);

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

    return Entry ? DEVICE_FROM_ENTRY(Entry) : NULL;
}
