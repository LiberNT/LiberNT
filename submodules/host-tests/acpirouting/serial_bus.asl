/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Exercise GenericSerialBus I2C fields through AML Store and AccessAs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

DefinitionBlock ("", "DSDT", 2, "LBRNT0", "SERIAL01", 1)
{
    Scope (\_SB)
    {
        Device (I2C1)
        {
            Name (_HID, "LBR0001")
            Name (CNT0, Zero)
            Name (STAT, Zero)
            Method (_REG, 2)
            {
                If (Arg0 == 9) { CNT0++ STAT = Arg1 }
            }
            Name (ACC1, ResourceTemplate ()
            {
                I2CSerialBusV2 (0x4A, ControllerInitiated, 400000, AddressingMode7Bit,
                                "\\_SB.I2C1", 0, ResourceConsumer, , Exclusive, )
            })
            OperationRegion (SBUS, GenericSerialBus, 0x10, 0x100)
            Field (SBUS, BufferAcc, NoLock, Preserve)
            {
                Connection (ACC1),
                AccessAs (BufferAcc, AttribByte), BYT0, 8,
                AccessAs (BufferAcc, AttribWord), WRD1, 8,
                AccessAs (BufferAcc, AttribProcessCall), PRC2, 8,
                AccessAs (BufferAcc, AttribBlock), BLK3, 8,
                AccessAs (BufferAcc, AttribRawBytes (2)), RAW4, 8,
                AccessAs (BufferAcc, AttribRawProcessBytes (4)), RWP5, 8,
                Offset (0x44),
                AccessAs (BufferAcc, AttribBytes (4)), AREV, 8,
                AccessAs (BufferAcc, AttribBytes (8)), ASUB, 8,
                Offset (0xF0),
                AccessAs (BufferAcc, AttribByte), OOB0, 8
            }
            OperationRegion (SBZ0, GenericSerialBus, 0, 0x100)
            Field (SBZ0, BufferAcc, NoLock, Preserve)
            {
                Connection (I2CSerialBusV2 (0x234, ControllerInitiated, 100000, AddressingMode10Bit,
                             "\\_SB.I2C1", 0, ResourceConsumer, , Shared, RawDataBuffer () {0xAA, 0xBB})),
                AccessAs (BufferAcc, AttribSendReceive), SND0, 8
            }
            Field (SBZ0, BufferAcc, NoLock, Preserve)
            {
                Connection (ACC1),
                AccessAs (BufferAcc, AttribQuick), QCK0, 8
            }
            Method (WBYT, 1) { Return (Store (Arg0, BYT0)) }
            Method (WWRD, 1) { Return (Store (Arg0, WRD1)) }
            Method (WPRC, 1) { Return (Store (Arg0, PRC2)) }
            Method (WBLK, 1) { Return (Store (Arg0, BLK3)) }
            Method (WRAW, 1) { Return (Store (Arg0, RAW4)) }
            Method (WRWP, 1) { Return (Store (Arg0, RWP5)) }
            Method (WREV, 1) { Return (Store (Arg0, AREV)) }
            Method (WSND, 1) { Return (Store (Arg0, SND0)) }
            Method (DUBL, 1)
            {
                Return (PASS (Arg0, RefOf (PRC2)))
            }
            Method (PASS, 2)
            {
                Local0 = (Arg1 = Arg0)
                Return (Local0)
            }
        }
        Device (CHLD)
        {
            Name (_HID, "LBR0002")
            Name (_DEP, Package () { I2C1 })
        }
    }
}
