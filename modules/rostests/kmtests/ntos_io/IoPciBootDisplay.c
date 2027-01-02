/*
 * PROJECT:     LiberNT kernel-mode tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The PCI function that shows the boot screen keeps answering when its device is disabled
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

#include <kmt_test.h>

#define NDEBUG
#include <debug.h>

static VOID
CheckPower(ULONG Bus, PCI_SLOT_NUMBER Slot, const PCI_COMMON_HEADER *Header)
{
    UCHAR Offset = Header->u.type0.CapabilitiesPtr & ~3;
    ULONG Left;

    if (!(Header->Status & PCI_STATUS_CAPABILITIES_LIST))
        return;
    for (Left = 48; Offset >= PCI_COMMON_HDR_LENGTH && Left; --Left)
    {
        PCI_PM_CAPABILITY Power;
        ULONG Length = HalGetBusDataByOffset(PCIConfiguration, Bus, Slot.u.AsULONG, &Power, Offset, sizeof(Power));

        ok_eq_ulong(Length, sizeof(Power));
        if (Length != sizeof(Power))
            return;
        if (Power.Header.CapabilityID == PCI_CAPABILITY_ID_POWER_MANAGEMENT)
        {
            ok_eq_uint(Power.PMCSR.ControlStatus.PowerState, 0);
            return;
        }
        Offset = Power.Header.Next & ~3;
    }
}

static VOID
CheckPixel(PHYSICAL_ADDRESS Screen)
{
    static const ULONG Values[] = { 0x00a55a3c, 0x005aa5c3 };
    volatile ULONG *Pixel = MmMapIoSpace(Screen, PAGE_SIZE, MmNonCached);
    ULONG Saved, Index;

    ok(Pixel != NULL, "The boot screen cannot be mapped\n");
    if (!Pixel)
        return;
    Saved = *Pixel;
    for (Index = 0; Index < RTL_NUMBER_OF(Values); ++Index)
    {
        ULONG Read;

        *Pixel = Values[Index];
        KeMemoryBarrier();
        Read = *Pixel;
        ok((Read & 0xffffff) == Values[Index], "The boot screen holds %08lx, written %08lx\n", Read, Values[Index]);
    }
    *Pixel = Saved;
    MmUnmapIoSpace((PVOID)Pixel, PAGE_SIZE);
}

START_TEST(IoPciBootDisplay)
{
    RTL_QUERY_REGISTRY_TABLE Query[2] = {0};
    SYSTEM_BOOT_GRAPHICS_INFORMATION Graphics;
    PCI_COMMON_HEADER Header;
    PCI_SLOT_NUMBER Slot = {0};
    ULONG Location = MAXULONG, Bus, Length, Index;
    BOOLEAN Shown = FALSE;
    NTSTATUS Status;

    Query[0].Flags = RTL_QUERY_REGISTRY_DIRECT | RTL_QUERY_REGISTRY_REQUIRED | RTL_QUERY_REGISTRY_TYPECHECK;
    Query[0].Name = L"Location";
    Query[0].EntryContext = &Location;
    Query[0].DefaultType = REG_DWORD << RTL_QUERY_REGISTRY_TYPECHECK_SHIFT;
    Status = RtlQueryRegistryValues(RTL_REGISTRY_ABSOLUTE, L"\\Registry\\Machine\\SOFTWARE\\KmtIoPciBootDisplay", Query, NULL, NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;
    Status = ZwQuerySystemInformation(SystemBootGraphicsInformation, &Graphics, sizeof(Graphics), NULL);
    ok_eq_hex(Status, STATUS_SUCCESS);
    if (!NT_SUCCESS(Status))
        return;

    Bus = Location >> 24;
    Slot.u.bits.DeviceNumber = (Location >> 16) & 31;
    Slot.u.bits.FunctionNumber = Location & 7;
    Length = HalGetBusDataByOffset(PCIConfiguration, Bus, Slot.u.AsULONG, &Header, 0, sizeof(Header));
    ok_eq_ulong(Length, sizeof(Header));
    if (Length != sizeof(Header))
        return;
    ok(Header.BaseClass == PCI_CLASS_DISPLAY_CTLR, "Class %x\n", Header.BaseClass);
    for (Index = 0; Index < PCI_TYPE0_ADDRESSES && !Shown; ++Index)
    {
        ULONG Low = Header.u.type0.BaseAddresses[Index];
        ULONGLONG Base = Low & PCI_ADDRESS_MEMORY_ADDRESS_MASK;

        if (Low & PCI_ADDRESS_IO_SPACE)
            continue;
        if ((Low & PCI_ADDRESS_MEMORY_TYPE_MASK) == PCI_TYPE_64BIT && Index + 1 < PCI_TYPE0_ADDRESSES)
            Base |= (ULONGLONG)Header.u.type0.BaseAddresses[++Index] << 32;
        Shown = Base && Base == (ULONGLONG)Graphics.FrameBuffer.QuadPart;
    }
    trace("Display %lu:%lx command %04x, boot screen at %I64x\n", Bus, Slot.u.AsULONG, Header.Command, Graphics.FrameBuffer.QuadPart);
    if (skip(Shown, "The boot screen is not at the start of a range of this function\n"))
        return;
    ok(Header.Command & PCI_ENABLE_MEMORY_SPACE, "The memory of the boot display is off, command %04x\n", Header.Command);
    CheckPower(Bus, Slot, &Header);
    CheckPixel(Graphics.FrameBuffer);
}
