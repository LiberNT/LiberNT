/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     PCI configuration regions below roots and functions whose numbers are methods
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

/* QEMU q35 with -device pxb-pcie,bus_nr=128,id=pxb -device pcie-root-port,bus=pxb,addr=0.0,chassis=9 */
DefinitionBlock ("", "SSDT", 2, "LBRNT0", "PCIROOT1", 1)
{
    External (\_SB.PCI0, DeviceObj)
    Scope (\_SB.PCI0)
    {
        Name (URXX, 1)
        Method (UR00, 0) { Return (\_SB.URA0.SEEN) }
        Method (UR01, 0) { Return (\_SB.URA0.GET ()) }
        Method (UR02, 0) { Return (\_SB.URA1.SEEN) }
        Method (UR03, 0) { Return (\_SB.URA1.GET ()) }
        Method (UR04, 0) { Return (\_SB.URA2.SEEN) }
        Method (UR05, 0) { Return (\_SB.URA2.GET ()) }
        Method (UR06, 0) { Return (\_SB.URA3.SEEN) }
        Method (UR07, 0) { Return (\_SB.URA3.GET ()) }
        Method (UR08, 0) { Return (\_SB.URA4.GET ()) }
        Method (UR09, 0) { Return (\_SB.URA5.GET ()) }
        Method (UR10, 0) { Return (\_SB.URA6.GET ()) }
        Method (UR11, 0) { Return (\_SB.URA7.GET ()) }
        Method (UR12, 0) { Return (\_SB.URA8.GET ()) }
        Method (UR13, 0) { Return (\_SB.URA7.FUNC.CLAS) }
        Method (UR14, 0) { Return (\_SB.URA9.GET ()) }
        Method (UR15, 0) { Return (\_SB.URAA.GET ()) }
        Method (UR16, 0) { Return (\_SB.URAB.GET ()) }
        Method (UR17, 0) { If (CondRefOf (\_SB.URAC.FUNC.HERE)) { Return (1) } Return (0) }
        Method (UR18, 0) { Return (\_SB.URAC.FUNC.IDEN) }
        Method (UR19, 0) { Return (\_SB.URAC.FUNC.CLAS) }
        Method (UR20, 0) { Return (\_SB.URAC.FUNC.IDEB) }
        Method (UR21, 0) { Return (\_SB.URAC.FUNC.CLAB) }
        Method (UR22, 0) { Return (\_SB.URAC.FUNC.IDEW) }
        Method (UR23, 0) { Return (\_SB.URAC.FUNC.CLAW) }
        Method (UR24, 0) { \_SB.URAC.FUNC.LINE = 5  Return (\_SB.URAC.FUNC.LINE) }
        Method (UR25, 0) { \_SB.URAC.FUNC.VEND = 5  Return (\_SB.URAC.FUNC.VEND) }
        Method (UR26, 0) { Return (\_SB.URAC.FUNC.BELO.IDEN) }
        Method (UR27, 0) { Return (\_SB.URAC.FUNC.BELO.IDEB) }
        Method (UR28, 0) { \_SB.URAC.FUNC.BELO.LINE = 5  Return (\_SB.URAC.FUNC.BELO.LINE) }
        Method (UR29, 0) { Return (\_SB.URAC.LAST) }
    }

#define FUNCTION(Address)                                           \
        Device (FUNC)                                               \
        {                                                           \
            Address                                                 \
            OperationRegion (CONF, PCI_Config, 0, 0x40)             \
            Field (CONF, DWordAcc, NoLock, Preserve) { IDEN, 32, Offset (8), CLAS, 32 } \
        }                                                           \
        Name (SEEN, 0)                                              \
        Method (GET, 0, Serialized)                                 \
        {                                                           \
            SEEN = 1                                                \
            SEEN = ^FUNC.IDEN                                       \
            Return (SEEN)                                           \
        }

#define ROOT(Unit)                                                  \
        Name (_HID, EisaId ("PNP0A03"))                             \
        Name (_UID, Unit)                                           \
        Name (_STA, 0)

    /* The regions below take their address from a configuration read while the table loads */
    Device (\_SB.URA0)
    {
        ROOT (0xA0)
        Method (_BBN) { Return (0) }
        FUNCTION (Name (_ADR, 0x001F0000))
        OperationRegion (MEMR, SystemMemory, ((GET () & 0) + 0xFED00000), 0x10)
    }
    Device (\_SB.URA1)
    {
        ROOT (0xA1)
        Method (NUMB) { Return (0x80) }
        Method (_BBN) { Return (NUMB ()) }
        FUNCTION (Name (_ADR, 0))
        OperationRegion (MEMR, SystemMemory, ((GET () & 0) + 0xFED00000), 0x10)
    }
    Device (\_SB.URA2)
    {
        ROOT (0xA2)
        Name (_BBN, 0x80)
        Method (_SEG) { Return (0) }
        FUNCTION (Name (_ADR, 0))
        OperationRegion (MEMR, SystemMemory, ((GET () & 0) + 0xFED00000), 0x10)
    }
    Device (\_SB.URA3)
    {
        ROOT (0xA3)
        Name (_BBN, 0)
        FUNCTION (Method (_ADR) { Return (0x001F0000) })
        OperationRegion (MEMR, SystemMemory, ((GET () & 0) + 0xFED00000), 0x10)
    }

    /* A number that cannot be had, or that is wider than its field */
    Device (\_SB.URA4)
    {
        ROOT (0xA4)
        Method (_BBN) { Local0 = 0 Return (1 / Local0) }
        FUNCTION (Name (_ADR, 0x001F0000))
    }
    Device (\_SB.URA5)
    {
        ROOT (0xA5)
        Name (_BBN, 0)
        Method (_SEG) { Local0 = 0 Return (1 / Local0) }
        FUNCTION (Name (_ADR, 0x001F0000))
    }
    Device (\_SB.URA6)
    {
        ROOT (0xA6)
        Name (_BBN, 0)
        FUNCTION (Method (_ADR) { Local0 = 0 Return (1 / Local0) })
    }
    Device (\_SB.URA7)
    {
        ROOT (0xA7)
        Name (_BBN, 0x180)
        FUNCTION (Name (_ADR, 0))
    }
    Device (\_SB.URA8)
    {
        ROOT (0xA8)
        Method (_BBN) { Return (0x180) }
        FUNCTION (Name (_ADR, 0))
    }
    Device (\_SB.URA9)
    {
        ROOT (0xA9)
        Name (_BBN, 0)
        Name (_SEG, 0x10000)
        FUNCTION (Name (_ADR, 0x001F0000))
    }

    /* Only its identifier, which is a method, tells that this is a root */
    Device (\_SB.URAA)
    {
        Method (_HID) { Return (EisaId ("PNP0A03")) }
        Name (_UID, 0xAA)
        Name (_STA, 0)
        FUNCTION (Name (_ADR, 0x001F0000))
    }
    Device (\_SB.URAB)
    {
        ROOT (0xAB)
        FUNCTION (Name (_ADR, 0x001F0000))
    }

    /* A function that is not there, and one behind it; the table asks for it while it loads */
    Device (\_SB.URAC)
    {
        ROOT (0xAC)
        Device (FUNC)
        {
            Name (_ADR, 0x001D0006)
            OperationRegion (CONF, PCI_Config, 0, 0x100)
            Field (CONF, DWordAcc, NoLock, Preserve) { IDEN, 32, Offset (8), CLAS, 32 }
            Field (CONF, ByteAcc, NoLock, Preserve) { IDEB, 32, Offset (8), CLAB, 32, Offset (0x3C), LINE, 8, Offset (0x40), VEND, 8 }
            Field (CONF, WordAcc, NoLock, Preserve) { IDEW, 32, Offset (8), CLAW, 32 }
            Device (BELO)
            {
                Name (_ADR, 0)
                OperationRegion (CONF, PCI_Config, 0, 0x100)
                Field (CONF, DWordAcc, NoLock, Preserve) { IDEN, 32 }
                Field (CONF, ByteAcc, NoLock, Preserve) { IDEB, 32, Offset (0x3C), LINE, 8 }
            }
            If (IDEB != 0xFFFFFFFF)
            {
                Name (HERE, 1)
            }
        }
        Name (LAST, 0x5A)
    }
}
