/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Verify LS7A OHCI register selection and port 4 connect-change acknowledgement
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "drivers/usb/usbohci/usbohci.c"
#include <hostrt.h>

static ULONG Bar[0x8000 / sizeof(ULONG)];
static OHCI_EXTENSION Controller;
static PCI_COMMON_HEADER Config;
static MPSTATUS ReadStatus;

static MPSTATUS NTAPI
ReadConfig(PVOID Extension, BOOLEAN Read, PVOID Buffer, ULONG Offset, ULONG Length)
{
    HOST_CHECK(Extension == &Controller && Read && Offset == 0);
    HOST_CHECK(Length > FIELD_OFFSET(PCI_COMMON_HEADER, RevisionID) && Length <= sizeof(Config));
    if (Length > sizeof(Config))
        return MP_STATUS_UNSUCCESSFUL;
    RtlCopyMemory(Buffer, &Config, Length);
    return ReadStatus;
}

static VOID
WritePort(PULONG Address, ULONG Value)
{
    HOST_CHECK(Address == &Bar[0x1060 / sizeof(ULONG)]);
    HOST_CHECK(Value == 0x10000);
    if (Address == &Bar[0x1060 / sizeof(ULONG)])
        *Address &= ~Value;
}

#undef WRITE_REGISTER_ULONG
#define WRITE_REGISTER_ULONG(Address, Value) WritePort((PULONG)(Address), (Value))
#include "drivers/usb/usbohci/roothub.c"

int main(void)
{
    USBPORT_RESOURCES Resources = {0};
    PULONG Port = &Bar[0x1060 / sizeof(ULONG)];

    Resources.ResourceBase = Bar;
    Resources.IoSpaceLength = sizeof(Bar);
    RegPacket.UsbPortReadWriteConfigSpace = ReadConfig;
    Config.VendorID = 0x0014;
    Config.DeviceID = 0x7A24;
    Config.RevisionID = 2;
    ReadStatus = MP_STATUS_SUCCESS;
    Controller.OperationalRegs = OHCI_GetOperationalRegisters(&Controller, &Resources);
    HOST_CHECK((PVOID)Controller.OperationalRegs == (PUCHAR)Bar + 0x1000);
    HOST_CHECK(OHCI_GetOperationalRegisters(&Controller, &Resources) == Controller.OperationalRegs);
    HOST_CHECK(Resources.ResourceBase == Bar);
    *Port = 0x10301;
    if (Controller.OperationalRegs)
        HOST_CHECK(OHCI_RH_ClearFeaturePortConnectChange(&Controller, 4) == MP_STATUS_SUCCESS);
    HOST_CHECK(*Port == 0x301);

    Resources.IoSpaceLength = 0x1000 + sizeof(OHCI_OPERATIONAL_REGISTERS) - 1;
    HOST_CHECK(OHCI_GetOperationalRegisters(&Controller, &Resources) == NULL);
    Resources.IoSpaceLength++;
    HOST_CHECK(OHCI_GetOperationalRegisters(&Controller, &Resources) == Controller.OperationalRegs);
    ReadStatus = MP_STATUS_UNSUCCESSFUL;
    HOST_CHECK((PVOID)OHCI_GetOperationalRegisters(&Controller, &Resources) == Bar);
    ReadStatus = MP_STATUS_SUCCESS;
    Config.RevisionID++;
    HOST_CHECK((PVOID)OHCI_GetOperationalRegisters(&Controller, &Resources) == Bar);
    Config.RevisionID--;
    Config.DeviceID++;
    HOST_CHECK((PVOID)OHCI_GetOperationalRegisters(&Controller, &Resources) == Bar);
    Config.DeviceID--;
    Config.VendorID++;
    HOST_CHECK((PVOID)OHCI_GetOperationalRegisters(&Controller, &Resources) == Bar);
    return HOST_CHECK_DONE();
}
