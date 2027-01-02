/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The Raspberry Pi 5 driver finds its board in the ACPI tables and refuses any other
 * COPYRIGHT:   Copyright 2027 LiberNT
 */

/* On another host than the ARM64 machine of this driver */
#ifndef _M_ARM64
#define _ARM64_BARRIER_SY 0xF
#define __dsb(Type) __sync_synchronize()
#endif

#include "drivers/directx/rpi5vc4/rpi5vc4.c"
#include <hostrt.h>
#include <libernt/drivers/acpi/acpi.h>

LIST_ENTRY HalpAcpiTableCacheList;

typedef struct _ACPI_CACHED_TABLE
{
    LIST_ENTRY Links;
    DESCRIPTION_HEADER Header;
} ACPI_CACHED_TABLE, *PACPI_CACHED_TABLE;

#include <acpilookup.h>

static HAL_DISPATCH Dispatch;
PHAL_DISPATCH HalDispatchTable = &Dispatch;
static ACPI_CACHED_TABLE Fadt;

static PVOID NTAPI Lookup(ULONG Signature, PCSTR OemId, PCSTR OemTableId)
{
    return HalpFindTable(Signature, OemId, OemTableId);
}

static BOOLEAN IsBoard(PCSTR OemId, PCSTR OemTableId)
{
    RtlCopyMemory(Fadt.Header.OEMID, OemId, sizeof(Fadt.Header.OEMID));
    RtlCopyMemory(Fadt.Header.OEMTableID, OemTableId, sizeof(Fadt.Header.OEMTableID));
    return Rpi5Vc4IsRpi5Platform();
}

int main(void)
{
    InitializeListHead(&HalpAcpiTableCacheList);
    Fadt.Header.Signature = RPI5VC4_ACPI_FADT;
    InsertTailList(&HalpAcpiTableCacheList, &Fadt.Links);
    HalGetCachedAcpiTable = Lookup;

    HOST_CHECK_MSG(IsBoard("RPIFDN", "RPI5    "), "the board with one firmware");
    HOST_CHECK_MSG(IsBoard("NXPMX6", "RPI5    "), "the board with the other firmware");
    HOST_CHECK_MSG(!IsBoard("RPIFDN", "RPI4    "), "the board before it");
    HOST_CHECK_MSG(!IsBoard("RPIFDN", "RPI5PLUS"), "a table id that only starts the same way");
    HOST_CHECK_MSG(!IsBoard("BOCHS ", "BXPC    "), "a virtual machine");
    return HOST_CHECK_DONE();
}
