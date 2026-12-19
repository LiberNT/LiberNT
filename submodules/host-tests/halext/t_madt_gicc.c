/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin how the ARM HAL reads MADT GICC entries, the 40-byte ACPI 5.0 ones of the Surface RT included
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef uint8_t UCHAR;
typedef uint16_t USHORT;
typedef uint32_t ULONG;
typedef uint64_t ULONGLONG;
typedef unsigned char BOOLEAN;
typedef void VOID;
#define TRUE 1
#define FALSE 0
#define _In_
#define RtlCopyMemory memcpy
#define FIELD_OFFSET(t, f) ((ULONG)offsetof(t, f))
#define RTL_SIZEOF_THROUGH_FIELD(t, f) (offsetof(t, f) + sizeof(((t *)0)->f))
#define RTL_NUMBER_OF(a) (sizeof(a) / sizeof((a)[0]))
#define UNREFERENCED_PARAMETER(p) ((void)(p))
#define DPRINT1(...) ((void)0)
#define CHECK(x) do { Checks++; if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); Failures++; } } while (0)
#define ASSERT(x) CHECK(x)
#include <stddef.h>
typedef struct { char Signature[4]; ULONG Length; UCHAR Revision, Checksum; char OemId[6], OemTableId[8];
                 ULONG OemRevision, CreatorId, CreatorRevision; } DESCRIPTION_HEADER;
typedef struct { ULONGLONG Mpidr, GicrBase, GiccBase; ULONG Flags, ParkingVersion; ULONGLONG ParkedAddress;
                 ULONG CpuInterfaceNumber; } HALP_ARM64_GICC_ENTRY;
static int Checks, Failures;
static struct { BOOLEAN Present; ULONGLONG GiccBase; ULONG GiccEntryCount; HALP_ARM64_GICC_ENTRY GiccEntries[8]; } HalpArm64GicInfo;
#pragma pack(push, 1)
#include "madt_gicc_types.h"
#pragma pack(pop)
#include "madt_gicc_code.h"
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

    CHECK(sizeof(ARM64_ACPI_MADT) == 44 && FIELD_OFFSET(ARM64_ACPI_MADT_GENERIC_INTERRUPT, BaseAddress) == 32);

    /* ACPI 5.0 GICC entries end at the CPU interface base; a zero base means the MADT's local controller address. */
    Walk(Surface);
    CHECK(HalpArm64GicInfo.Present && HalpArm64GicInfo.GiccBase == 0x50040100);

    /* Each ACPI 5.0 entry still names its processor and parking mailbox; the parking protocol needs no MPIDR. */
    CHECK(HalpArm64GicInfo.GiccEntryCount == 4);
    for (ULONG Entry = 0; Entry < 4; Entry++)
    {
        const HALP_ARM64_GICC_ENTRY *Out = &HalpArm64GicInfo.GiccEntries[Entry];
        CHECK(Out->CpuInterfaceNumber == Entry);
        CHECK(Out->Flags == 1);
        CHECK(Out->ParkingVersion == 1);
        CHECK(Out->ParkedAddress == 0x82001000 + Entry * 0x1000);
        CHECK(Out->GiccBase == 0x50040100);
        CHECK(Out->GicrBase == 0);
        CHECK(Out->Mpidr == 0);
    }

    /* An ACPI 5.0 entry with its own base keeps it. */
    {
        unsigned char Own[sizeof(Surface)];
        memcpy(Own, Surface, sizeof(Own));
        Value = 0x50040100 + 0x1000;
        for (ULONG Entry = 0; Entry < 4; Entry++)
            memcpy(Own + 44 + Entry * 40 + 32, &Value, sizeof(Value));
        Walk(Own);
        CHECK(HalpArm64GicInfo.GiccBase == 0x50041100);
        CHECK(HalpArm64GicInfo.GiccEntryCount == 4 && HalpArm64GicInfo.GiccEntries[3].GiccBase == 0x50041100);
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
    CHECK(HalpArm64GicInfo.GiccEntryCount == 2 && HalpArm64GicInfo.GiccEntries[1].Mpidr == 0x80000001);
    CHECK(HalpArm64GicInfo.GiccEntries[1].CpuInterfaceNumber == 1);
    CHECK(HalpArm64GicInfo.GiccBase == 0 && !HalpArm64GicInfo.Present);

    Value = 0x08010000; memcpy(&Gicc[1].BaseAddress, &Value, 8);
    Walk(Acpi6);
    CHECK(HalpArm64GicInfo.GiccBase == 0x08010000 && HalpArm64GicInfo.Present);

    /* Too short to reach the base: ignored. */
    Gicc[0].Header.Length = 32;
    Madt->Header.Length = sizeof(*Madt) + 32;
    Walk(Acpi6);
    CHECK(HalpArm64GicInfo.GiccEntryCount == 0 && HalpArm64GicInfo.GiccBase == 0 && !HalpArm64GicInfo.Present);
    printf("madt_gicc: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
