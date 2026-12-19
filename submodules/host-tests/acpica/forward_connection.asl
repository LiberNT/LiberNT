/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     GeneralPurposeIo fields whose Connection() names a resource template defined later in the table
 * COPYRIGHT:   Copyright 2026 LiberNT
 *
 * Built with: iasl -f -oa -tc forward_connection.asl (iasl rejects the forward references with error 6142, the
 * Surface RT SSDT was built with the Microsoft compiler)
 */

DefinitionBlock ("", "DSDT", 2, "LIBNT", "FWDCONN", 1)
{
    Scope (\_SB)
    {
        Device (GPIO)
        {
            Name (_HID, "NVDA0103")
            Name (BMOD, ResourceTemplate () { GpioIo (Exclusive, PullDefault, 0x0000, 0x0000, IoRestrictionNone, "\\_SB.GPIO", 0x00, ResourceConsumer, , ) { 0x0010 } })
            OperationRegion (BKIO, GeneralPurposeIo, Zero, One)
            Field (BKIO, ByteAcc, NoLock, Preserve)
            {
                Connection (\_SB.GPIO.BMOD),
                BKWD, 1
            }
            OperationRegion (PMIO, GeneralPurposeIo, Zero, One)
            Field (PMIO, ByteAcc, NoLock, Preserve)
            {
                Connection (\_SB.LID.GMOD),
                LIDS, 1,
                LID2, 1
            }
            OperationRegion (AIOP, GeneralPurposeIo, Zero, One)
            Field (AIOP, ByteAcc, NoLock, Preserve)
            {
                Connection (\_SB.I2C1.SNMU.GPIA),
                AIRL, 1
            }
            OperationRegion (MSIO, GeneralPurposeIo, Zero, One)
            Field (MSIO, ByteAcc, NoLock, Preserve)
            {
                Connection (\_SB.NONE.GPIO),
                MISS, 1
            }
            Method (RBKW, 0, Serialized) { Return (BKWD) }
            Method (RLID, 0, Serialized) { Return (LIDS) }
            Method (RLI2, 0, Serialized) { Return (LID2) }
            Method (RAIR, 0, Serialized) { Return (AIRL) }
            Method (RMIS, 0, Serialized) { Return (MISS) }
        }
        Device (LID)
        {
            Name (_HID, EisaId ("PNP0C0D"))
            Name (GMOD, ResourceTemplate ()
            {
                GpioIo (Shared, PullDefault, 0x0000, 0x0000, IoRestrictionNone, "\\_SB.GPIO", 0x00, ResourceConsumer, , )
                {
                    0x0059, 0x005A
                }
            })
        }
        Device (I2C1)
        {
            Name (_HID, "NVDA0101")
            Device (SNMU)
            {
                Name (_HID, "MSHW0001")
                Name (GPIA, ResourceTemplate ()
                {
                    GpioIo (Shared, PullDefault, 0x0000, 0x0000, IoRestrictionNone, "\\_SB.GPIO", 0x00, ResourceConsumer, , )
                    {
                        0x0090
                    }
                })
            }
        }
    }
}
