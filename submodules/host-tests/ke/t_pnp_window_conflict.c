/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A bus window does not conflict with a plain resource of an unrelated device, while a plain resource stays out of another bus's window, related owners keep conflicting and a reservation with no owner still conflicts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/io/pnpmgr/pnpresdb.c"
#include <hostrt.h>
#include "cm_decode.h"

#define PORT_IO_FLAGS (CM_RESOURCE_PORT_IO | CM_RESOURCE_PORT_16_BIT_DECODE)

static CM_PARTIAL_RESOURCE_DESCRIPTOR
MakePort(_In_ ULONG Flags, _In_ ULONG Start, _In_ ULONG Length)
{
    CM_PARTIAL_RESOURCE_DESCRIPTOR Desc;

    RtlZeroMemory(&Desc, sizeof(Desc));
    Desc.Type = CmResourceTypePort;
    Desc.ShareDisposition = CmResourceShareDeviceExclusive;
    Desc.Flags = (USHORT)Flags;
    Desc.u.Port.Start.QuadPart = Start;
    Desc.u.Port.Length = Length;
    return Desc;
}

static CM_PARTIAL_RESOURCE_DESCRIPTOR
MakeMemory(_In_ ULONG Flags, _In_ ULONGLONG Start, _In_ ULONG Length)
{
    CM_PARTIAL_RESOURCE_DESCRIPTOR Desc;

    RtlZeroMemory(&Desc, sizeof(Desc));
    Desc.Type = CmResourceTypeMemory;
    Desc.ShareDisposition = CmResourceShareDeviceExclusive;
    Desc.Flags = (USHORT)Flags;
    Desc.u.Memory.Start.QuadPart = (LONGLONG)Start;
    Desc.u.Memory.Length = Length;
    return Desc;
}

ULONG64
MmGetPhysicalAddressLimit(VOID)
{
    return 1ULL << 40;
}

int main(void)
{
    static DEVICE_NODE PciRoot, Bridge, Rtc, OtherBus, RtcChild, SameDevice;
    CM_PARTIAL_RESOURCE_DESCRIPTOR Window, Plain, Other, Reserved, Conflicting;
    CM_RESOURCE_LIST Reservation;

    Window = MakePort(PORT_IO_FLAGS | CM_RESOURCE_PORT_WINDOW_DECODE, 0x70, 8);
    Plain = MakePort(PORT_IO_FLAGS, 0x70, 8);
    HOST_CHECK_MSG(!IopResDbConflict(&Window, &PciRoot, &Plain, &Rtc),
                   "a root bus window conflicts with an unrelated plain port range");
    HOST_CHECK_MSG(IopResDbConflict(&Plain, &Rtc, &Window, &PciRoot),
                   "a plain port range is placed inside an unrelated bus window");

    Other = MakePort(PORT_IO_FLAGS, 0x74, 8);
    HOST_CHECK(IopResDbConflict(&Plain, &Rtc, &Other, &OtherBus));
    Other = MakePort(PORT_IO_FLAGS | CM_RESOURCE_PORT_WINDOW_DECODE, 0x70, 8);
    HOST_CHECK(IopResDbConflict(&Window, &PciRoot, &Other, &OtherBus));

    Bridge.Parent = &PciRoot;
    Other = MakePort(PORT_IO_FLAGS | CM_RESOURCE_PORT_WINDOW_DECODE, 0x70, 8);
    HOST_CHECK(!IopResDbConflict(&Other, &Bridge, &Window, &PciRoot));
    RtcChild.Parent = &PciRoot;
    HOST_CHECK(!IopResDbConflict(&Window, &PciRoot, &Plain, &RtcChild));

    Window = MakeMemory(CM_RESOURCE_MEMORY_WINDOW_DECODE, 0xE0000000, 0x10000000);
    Plain = MakeMemory(CM_RESOURCE_MEMORY_READ_WRITE, 0xE0000000, 0x1000);
    HOST_CHECK_MSG(!IopResDbConflict(&Window, &PciRoot, &Plain, &Rtc),
                   "a memory window conflicts with an unrelated plain memory range");
    HOST_CHECK_MSG(IopResDbConflict(&Plain, &Rtc, &Window, &PciRoot),
                   "a plain memory range is placed inside an unrelated bus window");
    Other = MakeMemory(CM_RESOURCE_MEMORY_WINDOW_DECODE, 0xE0000000, 0x10000000);
    HOST_CHECK(IopResDbConflict(&Window, &PciRoot, &Other, &OtherBus));

    Other = MakePort(PORT_IO_FLAGS | CM_RESOURCE_PORT_WINDOW_DECODE, 0x78, 8);
    Window = MakePort(PORT_IO_FLAGS | CM_RESOURCE_PORT_WINDOW_DECODE, 0x70, 8);
    HOST_CHECK(!IopResDbConflict(&Window, &PciRoot, &Other, &Rtc));
    Plain = MakePort(PORT_IO_FLAGS, 0x70, 8);
    Plain.ShareDisposition = CmResourceShareShared;
    Other = MakePort(PORT_IO_FLAGS, 0x70, 8);
    Other.ShareDisposition = CmResourceShareShared;
    HOST_CHECK(!IopResDbConflict(&Plain, &Rtc, &Other, &OtherBus));

    /* One device's own window and plain range keep conflicting in either order, directly and through the chosen list */
    Window = MakePort(PORT_IO_FLAGS | CM_RESOURCE_PORT_WINDOW_DECODE, 0x70, 8);
    Plain = MakePort(PORT_IO_FLAGS, 0x74, 8);
    HOST_CHECK_MSG(IopResDbConflict(&Window, &SameDevice, &Plain, &SameDevice),
                   "a device's window conflicts with its own earlier plain port range");
    HOST_CHECK_MSG(IopResDbConflict(&Plain, &SameDevice, &Window, &SameDevice),
                   "a device's plain port range conflicts with its own earlier window");
    HOST_CHECK_MSG(IopResDbConflictsWithChosen(&Window, &SameDevice, &Plain, 1),
                   "the chosen list rejects a window over its own plain port range");
    HOST_CHECK_MSG(IopResDbConflictsWithChosen(&Plain, &SameDevice, &Window, 1),
                   "the chosen list rejects a plain port range over its own window");

    Window = MakeMemory(CM_RESOURCE_MEMORY_WINDOW_DECODE, 0x100000, 0x2000);
    Plain = MakeMemory(CM_RESOURCE_MEMORY_READ_WRITE, 0x101000, 0x2000);
    HOST_CHECK_MSG(IopResDbConflict(&Window, &SameDevice, &Plain, &SameDevice),
                   "a device's window conflicts with its own earlier plain memory range");
    HOST_CHECK_MSG(IopResDbConflict(&Plain, &SameDevice, &Window, &SameDevice),
                   "a device's plain memory range conflicts with its own earlier window");
    HOST_CHECK_MSG(IopResDbConflictsWithChosen(&Window, &SameDevice, &Plain, 1),
                   "the chosen list rejects a window over its own plain memory range");
    HOST_CHECK_MSG(IopResDbConflictsWithChosen(&Plain, &SameDevice, &Window, 1),
                   "the chosen list rejects a plain memory range over its own window");

    /* A window still conflicts with a plain range of its parent or child that it does not cover */
    Window = MakePort(PORT_IO_FLAGS | CM_RESOURCE_PORT_WINDOW_DECODE, 0x70, 8);
    Plain = MakePort(PORT_IO_FLAGS, 0x74, 8);
    HOST_CHECK_MSG(IopResDbConflict(&Window, &PciRoot, &Plain, &RtcChild),
                   "a bus window conflicts with a plain port range of its child it does not cover");
    HOST_CHECK_MSG(IopResDbConflict(&Window, &Bridge, &Plain, &PciRoot),
                   "a bus window conflicts with a plain port range of its parent it does not cover");

    Window = MakeMemory(CM_RESOURCE_MEMORY_WINDOW_DECODE, 0x100000, 0x2000);
    Plain = MakeMemory(CM_RESOURCE_MEMORY_READ_WRITE, 0x101000, 0x2000);
    HOST_CHECK_MSG(IopResDbConflict(&Window, &PciRoot, &Plain, &RtcChild),
                   "a bus window conflicts with a plain memory range of its child it does not cover");
    HOST_CHECK_MSG(IopResDbConflict(&Window, &Bridge, &Plain, &PciRoot),
                   "a bus window conflicts with a plain memory range of its parent it does not cover");

    /* A reservation with no owner is not another device: a window that only partly overlaps it keeps conflicting */
    IopResDbInitialize();
    RtlZeroMemory(&Reservation, sizeof(Reservation));
    Reservation.Count = 1;
    Reservation.List[0].InterfaceType = Isa;
    Reservation.List[0].PartialResourceList.Version = 1;
    Reservation.List[0].PartialResourceList.Revision = 1;
    Reservation.List[0].PartialResourceList.Count = 1;
    Reservation.List[0].PartialResourceList.PartialDescriptors[0] = MakePort(PORT_IO_FLAGS, 0x74, 8);
    IopResDbReserveList(NULL, NULL, &Reservation, FALSE, FALSE, NULL);
    Reserved = Reservation.List[0].PartialResourceList.PartialDescriptors[0];

    Window = MakePort(PORT_IO_FLAGS | CM_RESOURCE_PORT_WINDOW_DECODE, 0x70, 8);
    HOST_CHECK_MSG(IopResDbConflict(&Window, &PciRoot, &Reserved, NULL),
                   "a bus window conflicts with a partially overlapping port reservation with no owner");
    HOST_CHECK_MSG(IopResDbConflict(&Reserved, NULL, &Window, &PciRoot),
                   "a port reservation with no owner is placed inside a partially overlapping bus window");
    RtlZeroMemory(&Conflicting, sizeof(Conflicting));
    HOST_CHECK_MSG(IopResDbCheckDescriptor(&Window, &PciRoot, NULL, &Conflicting),
                   "the resource database reports a port window overlapping a reservation with no owner");
    HOST_CHECK_MSG(Conflicting.Type == CmResourceTypePort &&
                   Conflicting.u.Port.Start.QuadPart == 0x74 && Conflicting.u.Port.Length == 8,
                   "the conflicting descriptor is the port reservation with no owner");
    HOST_CHECK_MSG(IopResDbCheckBootDescriptor(&Window, &PciRoot, NULL, FALSE),
                   "a boot port window conflicts with a partially overlapping reservation with no owner");
    Window = MakePort(PORT_IO_FLAGS | CM_RESOURCE_PORT_WINDOW_DECODE, 0x70, 16);
    HOST_CHECK_MSG(!IopResDbConflict(&Window, &PciRoot, &Reserved, NULL) &&
                   !IopResDbCheckDescriptor(&Window, &PciRoot, NULL, NULL),
                   "a bus window that covers the port reservation with no owner accepts it");

    Reservation.List[0].PartialResourceList.PartialDescriptors[0] = MakeMemory(CM_RESOURCE_MEMORY_READ_WRITE, 0x101000, 0x2000);
    IopResDbReserveList(NULL, NULL, &Reservation, FALSE, FALSE, NULL);
    Reserved = Reservation.List[0].PartialResourceList.PartialDescriptors[0];

    Window = MakeMemory(CM_RESOURCE_MEMORY_WINDOW_DECODE, 0x100000, 0x2000);
    HOST_CHECK_MSG(IopResDbConflict(&Window, &PciRoot, &Reserved, NULL),
                   "a bus window conflicts with a partially overlapping memory reservation with no owner");
    HOST_CHECK_MSG(IopResDbConflict(&Reserved, NULL, &Window, &PciRoot),
                   "a memory reservation with no owner is placed inside a partially overlapping bus window");
    RtlZeroMemory(&Conflicting, sizeof(Conflicting));
    HOST_CHECK_MSG(IopResDbCheckDescriptor(&Window, &PciRoot, NULL, &Conflicting),
                   "the resource database reports a memory window overlapping a reservation with no owner");
    HOST_CHECK_MSG(Conflicting.Type == CmResourceTypeMemory &&
                   Conflicting.u.Memory.Start.QuadPart == 0x101000 && Conflicting.u.Memory.Length == 0x2000,
                   "the conflicting descriptor is the memory reservation with no owner");
    HOST_CHECK_MSG(IopResDbCheckBootDescriptor(&Window, &PciRoot, NULL, FALSE),
                   "a boot memory window conflicts with a partially overlapping reservation with no owner");
    Window = MakeMemory(CM_RESOURCE_MEMORY_WINDOW_DECODE, 0x100000, 0x4000);
    HOST_CHECK_MSG(!IopResDbConflict(&Window, &PciRoot, &Reserved, NULL) &&
                   !IopResDbCheckDescriptor(&Window, &PciRoot, NULL, NULL),
                   "a bus window that covers the memory reservation with no owner accepts it");

    return HOST_CHECK_DONE();
}
