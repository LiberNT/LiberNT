/*
 * PROJECT:     LiberNT x86 HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Multiple APIC Description Table records, ACPI 6.6 section 5.2.12
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

enum
{
    HalpMadtLocalApic = 0,
    HalpMadtIoApic = 1,
    HalpMadtInterruptOverride = 2,
    HalpMadtNmiSource = 3,
    HalpMadtLocalApicNmi = 4,
    HalpMadtLocalX2Apic = 9,
    HalpMadtLocalX2ApicNmi = 10
};

#pragma pack(push, 1)
typedef struct _HALP_MADT
{
    DESCRIPTION_HEADER Header;
    ULONG Address;
    ULONG Flags;
} HALP_MADT;

typedef struct _HALP_MADT_ENTRY
{
    UCHAR Type;
    UCHAR Length;
} HALP_MADT_ENTRY;

typedef struct _HALP_MADT_LOCAL_APIC
{
    HALP_MADT_ENTRY Header;
    UCHAR ProcessorId;
    UCHAR Id;
    ULONG LapicFlags;
} HALP_MADT_LOCAL_APIC;

typedef struct _HALP_MADT_IO_APIC
{
    HALP_MADT_ENTRY Header;
    UCHAR Id;
    UCHAR Reserved;
    ULONG Address;
    ULONG GlobalIrqBase;
} HALP_MADT_IO_APIC;

typedef struct _HALP_MADT_INTERRUPT_OVERRIDE
{
    HALP_MADT_ENTRY Header;
    UCHAR Bus;
    UCHAR SourceIrq;
    ULONG GlobalIrq;
    USHORT IntiFlags;
} HALP_MADT_INTERRUPT_OVERRIDE;

typedef struct _HALP_MADT_LOCAL_X2APIC
{
    HALP_MADT_ENTRY Header;
    USHORT Reserved;
    ULONG LocalApicId;
    ULONG LapicFlags;
    ULONG Uid;
} HALP_MADT_LOCAL_X2APIC;
#pragma pack(pop)

C_ASSERT(sizeof(HALP_MADT) == 44);
C_ASSERT(FIELD_OFFSET(HALP_MADT, Address) == 36);
C_ASSERT(sizeof(HALP_MADT_ENTRY) == 2);
C_ASSERT(sizeof(HALP_MADT_LOCAL_APIC) == 8);
C_ASSERT(FIELD_OFFSET(HALP_MADT_LOCAL_APIC, LapicFlags) == 4);
C_ASSERT(sizeof(HALP_MADT_IO_APIC) == 12);
C_ASSERT(FIELD_OFFSET(HALP_MADT_IO_APIC, GlobalIrqBase) == 8);
C_ASSERT(sizeof(HALP_MADT_INTERRUPT_OVERRIDE) == 10);
C_ASSERT(FIELD_OFFSET(HALP_MADT_INTERRUPT_OVERRIDE, IntiFlags) == 8);
C_ASSERT(sizeof(HALP_MADT_LOCAL_X2APIC) == 16);
C_ASSERT(FIELD_OFFSET(HALP_MADT_LOCAL_X2APIC, Uid) == 12);
