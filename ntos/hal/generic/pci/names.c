/*
 * PROJECT:     LiberNT HAL
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Bounded lookup in the PCI ID Project class and device catalogs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntifs.h>
#include <stdio.h>
#include <debug.h>
#include "names.h"
#include "pci_classes.h"
#include "pci_vendors.h"

CODE_SEG("INIT")
static
const UCHAR *
HalpPciFindName(
    _In_ const UCHAR *Line,
    _In_ const UCHAR *End,
    _In_z_ PCSTR Key,
    _Out_writes_z_(Capacity) PCHAR Name,
    _In_ SIZE_T Capacity)
{
    SIZE_T KeyLength = strlen(Key);
    SIZE_T Depth = strspn(Key, "\t");

    ASSERT(Capacity > 0);
    while (Line < End && *Line)
    {
        const UCHAR *Next = memchr(Line, '\n', End - Line);
        const UCHAR *Limit = Next ? Next : End;
        SIZE_T Size = Limit - Line;

        if (Size && *Line != '#')
        {
            if (Size < Depth || memcmp(Line, Key, Depth) != 0)
                break;
            if (Size > KeyLength && memcmp(Line, Key, KeyLength) == 0)
            {
                Size -= KeyLength;
                if (Limit[-1] == '\r' || !Limit[-1])
                    --Size;
                Size = min(Size, Capacity - 1);
                RtlCopyMemory(Name, Line + KeyLength, Size);
                Name[Size] = 0;
                return Next ? Next + 1 : End;
            }
        }
        Line = Next ? Next + 1 : End;
    }
    return End;
}

CODE_SEG("INIT")
VOID
HalpPciLookupNames(
    _In_ const PCI_COMMON_CONFIG *Config,
    _Out_ HALP_PCI_NAMES *Names)
{
    const UCHAR *Cursor, *End;
    CHAR Key[16];

    ASSERT(Config != NULL);
    ASSERT(Names != NULL);
    RtlCopyMemory(Names->Class, "Unknown", sizeof("Unknown"));
    Names->Vendor[0] = 0;
    RtlCopyMemory(Names->Product, "Unknown device", sizeof("Unknown device"));
    RtlCopyMemory(Names->Subsystem, "Unknown", sizeof("Unknown"));

    End = ClassTable + ClassTable_SIZE;
    _snprintf(Key, sizeof(Key), "C %02x  ", Config->BaseClass);
    Cursor = HalpPciFindName(ClassTable, End, Key, Names->Class, sizeof(Names->Class));
    _snprintf(Key, sizeof(Key), "\t%02x  ", Config->SubClass);
    HalpPciFindName(Cursor, End, Key, Names->Class, sizeof(Names->Class));

    End = VendorTable + VendorTable_SIZE;
    _snprintf(Key, sizeof(Key), "%04x  ", Config->VendorID);
    Cursor = HalpPciFindName(VendorTable, End, Key, Names->Vendor, sizeof(Names->Vendor));
    _snprintf(Key, sizeof(Key), "\t%04x  ", Config->DeviceID);
    Cursor = HalpPciFindName(Cursor, End, Key, Names->Product, sizeof(Names->Product));
    if ((Config->HeaderType & ~PCI_MULTIFUNCTION) == PCI_DEVICE_TYPE)
    {
        _snprintf(Key, sizeof(Key), "\t\t%04x %04x  ", Config->u.type0.SubVendorID, Config->u.type0.SubSystemID);
        HalpPciFindName(Cursor, End, Key, Names->Subsystem, sizeof(Names->Subsystem));
    }
}
