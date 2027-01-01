/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin how the ARM HAL reads MADT GICC entries, the 40-byte ACPI 5.0 ones of the Surface RT included
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ntos/hal/armcommon/acpi/arm64.c"
#include <hostrt.h>

/* The Surface RT MADT (revision 3, ACPI 5.0), as its firmware publishes it */
static const unsigned char Surface[] =
{
    65, 80, 73, 67, 228, 0, 0, 0, 3, 103, 78, 86, 73, 68, 73, 65, 65, 80, 51, 48, 69, 68, 75, 50, 32, 8, 0, 2, 65,
    80, 51, 48, 151, 0, 0, 0, 0, 1, 4, 80, 0, 0, 0, 0, 11, 40, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0,
    176, 0, 0, 0, 0, 16, 0, 130, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 11, 40, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0,
    0, 1, 0, 0, 0, 177, 0, 0, 0, 0, 32, 0, 130, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 11, 40, 0, 0, 2, 0, 0, 0, 2, 0,
    0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 178, 0, 0, 0, 0, 48, 0, 130, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 11, 40, 0, 0, 3,
    0, 0, 0, 3, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 179, 0, 0, 0, 0, 64, 0, 130, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    12, 24, 0, 0, 0, 0, 0, 0, 0, 16, 4, 80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0
};

static void Walk(const unsigned char *Table)
{
    const ARM64_ACPI_MADT *Madt = (const ARM64_ACPI_MADT *)Table;
    ULONG Offset;

    memset(&HalpArm64GicInfo, 0, sizeof(HalpArm64GicInfo));
    for (Offset = sizeof(*Madt); Offset < Madt->Header.Length; Offset += Table[Offset + 1])
    {
        if (Table[Offset] == 11)
            HalpArm64ParseMadtGicc(Madt, (const ARM64_ACPI_MADT_GENERIC_INTERRUPT *)(Table + Offset));
    }
}

int main(void)
{
    static unsigned char Acpi6[sizeof(ARM64_ACPI_MADT) + 2 * sizeof(ARM64_ACPI_MADT_GENERIC_INTERRUPT)];
    ARM64_ACPI_MADT *Madt = (ARM64_ACPI_MADT *)Acpi6;
    ARM64_ACPI_MADT_GENERIC_INTERRUPT *Gicc = (ARM64_ACPI_MADT_GENERIC_INTERRUPT *)(Madt + 1);
    ULONGLONG Value;

    HOST_CHECK(sizeof(ARM64_ACPI_MADT) == 44 && FIELD_OFFSET(ARM64_ACPI_MADT_GENERIC_INTERRUPT, BaseAddress) == 32);

    /* ACPI 5.0 GICC entries end at the CPU interface base; a zero base means the MADT's local controller address. */
    Walk(Surface);
    HOST_CHECK(HalpArm64GicInfo.Present && HalpArm64GicInfo.GiccBase == 0x50040100);

    /* Each ACPI 5.0 entry still names its processor and parking mailbox; the parking protocol needs no MPIDR. */
    HOST_CHECK(HalpArm64GicInfo.GiccEntryCount == 4);
    for (ULONG Entry = 0; Entry < 4; Entry++)
    {
        const HALP_ARM64_GICC_ENTRY *Out = &HalpArm64GicInfo.GiccEntries[Entry];
        HOST_CHECK(Out->CpuInterfaceNumber == Entry);
        HOST_CHECK(Out->Flags == 1);
        HOST_CHECK(Out->ParkingVersion == 1);
        HOST_CHECK(Out->ParkedAddress == 0x82001000 + Entry * 0x1000);
        HOST_CHECK(Out->GiccBase == 0x50040100);
        HOST_CHECK(Out->GicrBase == 0);
        HOST_CHECK(Out->Mpidr == 0);
    }

    /* An ACPI 5.0 entry with its own base keeps it. */
    {
        unsigned char Own[sizeof(Surface)];
        memcpy(Own, Surface, sizeof(Own));
        Value = 0x50040100 + 0x1000;
        for (ULONG Entry = 0; Entry < 4; Entry++)
            memcpy(Own + 44 + Entry * 40 + 32, &Value, sizeof(Value));
        Walk(Own);
        HOST_CHECK(HalpArm64GicInfo.GiccBase == 0x50041100);
        HOST_CHECK(HalpArm64GicInfo.GiccEntryCount == 4 && HalpArm64GicInfo.GiccEntries[3].GiccBase == 0x50041100);
    }

    /* ACPI 6 entries record each processor; a zero base (GICv3) never takes the header address. */
    Madt->Header.Length = sizeof(Acpi6);
    Madt->LocalInterruptControllerAddress = 0x08010000;
    Gicc[0].Header.Type = Gicc[1].Header.Type = 11;
    Gicc[0].Header.Length = Gicc[1].Header.Length = sizeof(*Gicc);
    Value = 0; memcpy(&Gicc[0].BaseAddress, &Value, 8); memcpy(&Gicc[1].BaseAddress, &Value, 8);
    Value = 0x80000001; memcpy(&Gicc[1].Mpidr, &Value, 8);
    Gicc[1].Flags = 1;
    Gicc[1].CpuInterfaceNumber = 1;
    Walk(Acpi6);
    HOST_CHECK(HalpArm64GicInfo.GiccEntryCount == 2 && HalpArm64GicInfo.GiccEntries[1].Mpidr == 0x80000001);
    HOST_CHECK(HalpArm64GicInfo.GiccEntries[1].CpuInterfaceNumber == 1);
    HOST_CHECK(HalpArm64GicInfo.GiccBase == 0 && !HalpArm64GicInfo.Present);

    Value = 0x08010000; memcpy(&Gicc[1].BaseAddress, &Value, 8);
    Walk(Acpi6);
    HOST_CHECK(HalpArm64GicInfo.GiccBase == 0x08010000 && HalpArm64GicInfo.Present);

    /* Too short to reach the base: ignored. */
    Gicc[0].Header.Length = 32;
    Madt->Header.Length = sizeof(*Madt) + 32;
    Walk(Acpi6);
    HOST_CHECK(HalpArm64GicInfo.GiccEntryCount == 0 && HalpArm64GicInfo.GiccBase == 0 && !HalpArm64GicInfo.Present);
    return HOST_CHECK_DONE();
}
