/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Devices the firmware announces, asks back and lets go
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "aml_host.h"

static int LbpNotify(AML_CONTEXT *Context, AML_NODE *Node, uint64_t Code) { return 1; }
PBUS_DEVICE LbpController(AML_NODE *Node) { HOST_CHECK(LbpAmlOwned()); return Node->Binding; }
BOOLEAN LbpPciRoot(PBUS_DEVICE Device) { return Device->Address == MAXULONG - 1; }

static BOOLEAN Gone;
static PDEVICE_OBJECT Listed, Asked;
static ULONG Lists, Requests, Checks;

BOOLEAN
LbpConfig(PBUS_DEVICE Device, ULONG Offset, PVOID Buffer, ULONG Size, BOOLEAN Write)
{
    HOST_CHECK(!Offset && Size == sizeof(USHORT) && !Write && !LbpAmlOwned());
    *(PUSHORT)Buffer = Gone ? PCI_INVALID_VENDORID : Device->PciConfig.VendorID;
    return TRUE;
}

VOID NTAPI
IoInvalidateDeviceRelations(PDEVICE_OBJECT Object, DEVICE_RELATION_TYPE Type)
{
    HOST_CHECK(Type == BusRelations);
    Listed = Object;
    ++Lists;
}

VOID NTAPI IoRequestDeviceEject(PDEVICE_OBJECT Object) { Asked = Object; ++Requests; }
VOID LbpRequestCheck(PBUS_DEVICE Bus) { HOST_CHECK(LbpAmlOwned() && Bus && Bus->Fdo && !Bus->Pci); ++Checks; }

#include "slot_integer.h"
#include "ntos/bus/slot.c"

static BUS_DEVICE Devices[8];
static DEVICE_OBJECT Objects[8];

static PBUS_DEVICE
Create(ULONG Index, PCSTR Path, PBUS_DEVICE Parent, BOOLEAN Pci)
{
    PBUS_DEVICE Device = &Devices[Index];

    Device->Self = &Objects[Index];
    Device->Parent = Parent;
    Device->Pci = Pci;
    Device->Address = Device->SlotName = MAXULONG;
    Device->PciConfig.VendorID = 0x1B36;
    if (Path)
    {
        Device->Node = Firmware(Path);
        Device->Node->Binding = Device;
    }
    return Device;
}

static ULONG
Ejected(VOID)
{
    ULONG Value = (ULONG)Firmware("\\EJCT")->Value.Number;

    Firmware("\\EJCT")->Value.Number = 0;
    return Value;
}

/* Who is told to look again, and who to let go */
static VOID
CheckNotify(PCSTR Path, ULONG Code, PBUS_DEVICE Look, PBUS_DEVICE Leave)
{
    Lists = Requests = 0;
    Listed = Asked = NULL;
    LbpAcquireAml();
    LbpNotifySlot(Firmware(Path), Code);
    LbpReleaseAml();
    HOST_CHECK_MSG(Lists == (Look != NULL) && Listed == (Look ? Look->Self : NULL), "%s code %u: look", Path, (unsigned)Code);
    HOST_CHECK_MSG(Requests == (Leave != NULL) && Asked == (Leave ? Leave->Self : NULL), "%s code %u: leave", Path, (unsigned)Code);
}

int
main(void)
{
    static BUS_DEVICE Acpi, Pci, Behind;
    static DEVICE_OBJECT Physical[3];
    PBUS_DEVICE Host, Port, Card, Keep, Dock, Fixed, Bays, Plain;

    LoadFirmware(TEST_AML);
    Acpi.Fdo = Pci.Fdo = Pci.Pci = Behind.Fdo = Behind.Pci = TRUE;
    Host = Create(0, "\\_SB.PCI0", &Acpi, FALSE);
    Host->Address = MAXULONG - 1;
    Port = Create(1, "\\_SB.PCI0.PORT", &Pci, TRUE);
    Port->PciConfig.HeaderType = PCI_BRIDGE_TYPE;
    Card = Create(2, "\\_SB.PCI0.PORT.CARD", &Behind, TRUE);
    Keep = Create(3, "\\_SB.PCI0.PORT.KEEP", &Behind, TRUE);
    Dock = Create(4, "\\_SB.PCI0.DOCK", &Pci, TRUE);
    Fixed = Create(5, "\\_SB.PCI0.FIXD", &Pci, TRUE);
    Bays = Create(6, "\\_SB.BAYS", &Acpi, FALSE);
    Plain = Create(7, NULL, &Pci, TRUE);
    Physical[1].Flags = 0;
    Pci.Physical = Host->Self;
    Behind.Physical = Port->Self;
    KeInitializeMutex(&Behind.Lock, 0);

    for (ULONG I = 1; I < 8; ++I)
        if (Devices[I].Pci)
            LbpReadSlot(&Devices[I]);
    HOST_CHECK(!LbpAmlOwned());
    HOST_CHECK(Card->Ejectable && Card->Removable && Card->SlotName == 7);
    HOST_CHECK(Keep->Ejectable && Keep->Removable && Keep->SlotName == MAXULONG);
    HOST_CHECK(!Dock->Ejectable && Dock->Removable && Dock->SlotName == 0x1234);
    HOST_CHECK(!Fixed->Ejectable && !Fixed->Removable && Fixed->SlotName == MAXULONG);
    HOST_CHECK(!Plain->Ejectable && !Plain->Removable && Plain->SlotName == MAXULONG);
    Bays->Ejectable = TRUE;

    /* A device check names the device, a bus check a bus or something above it */
    CheckNotify("\\_SB.PCI0.PORT.CARD", 1, Port, NULL);
    CheckNotify("\\_SB.PCI0.PORT.CARD", 0, Port, NULL);
    CheckNotify("\\_SB.PCI0.PORT", 1, Host, NULL);
    CheckNotify("\\_SB.PCI0.PORT", 0, Port, NULL);
    CheckNotify("\\_SB.PCI0", 0, Host, NULL);
    CheckNotify("\\_SB.PCI0", 1, NULL, NULL);
    CheckNotify("\\_SB.PCI0.DOCK", 0, Host, NULL);
    CheckNotify("\\_SB.BAYS", 0, NULL, NULL);
    CheckNotify("\\_SB.BAYS", 1, NULL, NULL);
    /* The slot is announced before its function has a device */
    Card->Node->Binding = NULL;
    CheckNotify("\\_SB.PCI0.PORT.CARD", 1, Port, NULL);
    CheckNotify("\\_SB.PCI0.PORT.CARD", 3, NULL, NULL);
    Card->Node->Binding = Card;
    Port->Absent = TRUE;
    CheckNotify("\\_SB.PCI0.PORT.CARD", 1, Host, NULL);
    Port->Absent = FALSE;

    CheckNotify("\\_SB.PCI0.PORT.CARD", 3, NULL, Card);
    CheckNotify("\\_SB.BAYS", 3, NULL, Bays);
    CheckNotify("\\_SB.PCI0.DOCK", 3, NULL, NULL);
    CheckNotify("\\_SB.PCI0.PORT.CARD", 2, NULL, NULL);
    CheckNotify("\\_SB.PCI0.PORT.CARD", 0x80, NULL, NULL);
    Card->Absent = TRUE;
    CheckNotify("\\_SB.PCI0.PORT.CARD", 3, NULL, NULL);
    Card->Absent = FALSE;
    Card->Missing = TRUE;
    CheckNotify("\\_SB.PCI0.PORT.CARD", 3, NULL, NULL);
    Card->Missing = FALSE;

    Card->Bridge = Port;
    Port->Messages.Slot.PowerControllerPresent = TRUE;
    WriteRelease(&Port->NativeSlot, TRUE);
    LbpReadSlot(Card);
    CheckNotify("\\_SB.PCI0.PORT.CARD", 1, NULL, NULL);
    CheckNotify("\\_SB.PCI0.PORT.CARD", 3, NULL, NULL);
    CheckNotify("\\_SB.PCI0.PORT", 0, NULL, NULL);
    CheckNotify("\\_SB.PCI0.DOCK", 0, Host, NULL);
    WriteRelease(&Port->NativeSlot, FALSE);
    Card->NativeEject = FALSE;
    Card->Bridge = NULL;

    /* Off the bus, with the bus told to look; still there although the method ran; still there for the firmware */
    Lists = 0;
    Gone = TRUE;
    HOST_CHECK(LbpEject(Card) == STATUS_SUCCESS && Ejected() == 0x101 && Lists == 1 && Listed == Port->Self);
    HOST_CHECK(Card->Absent && !Card->Missing);
    Card->Absent = FALSE;
    Gone = FALSE;
    HOST_CHECK(LbpEject(Card) == STATUS_UNSUCCESSFUL && Ejected() == 0x101 && Lists == 2);
    Gone = TRUE;
    HOST_CHECK(LbpEject(Keep) == STATUS_UNSUCCESSFUL && Ejected() == 0x201 && Lists == 3);
    HOST_CHECK(!Card->Absent && !Keep->Absent);
    HOST_CHECK(!Checks);
    HOST_CHECK(LbpEject(Bays) == STATUS_SUCCESS && Ejected() == 0x301 && Lists == 3 && Checks == 1);
    HOST_CHECK(!LbpAmlOwned());
    /* Its table was unloaded in between */
    Card->Node = NULL;
    HOST_CHECK(LbpEject(Card) == STATUS_UNSUCCESSFUL && !Ejected());
    return HOST_CHECK_DONE();
}
