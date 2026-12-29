/*
 * PROJECT:     LiberNT Kernel tests
 * LICENSE:     GPL-3.0 (https://spdx.org/licenses/GPL-3.0)
 * PURPOSE:     Bound PE export lookup to the pages made resident for binding
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

static inline BOOLEAN
KiProbeExportWindow(PUCHAR Base, ULONG ImageSize, ULONG Start, ULONG Size)
{
    PIMAGE_EXPORT_DIRECTORY Directory;
    PUCHAR Names;
    ULONG Index;

    if (!Start || (Start & 3) || Size < sizeof(*Directory) || !PeImageRange(ImageSize, Start, Size))
        return FALSE;
    Directory = (PIMAGE_EXPORT_DIRECTORY)(Base + Start);
    if (!Directory->NumberOfNames || !Directory->NumberOfFunctions ||
        !PeImageRange(Size, Directory->AddressOfNames - Start, (ULONG64)Directory->NumberOfNames * sizeof(ULONG)) ||
        !PeImageRange(Size, Directory->AddressOfNameOrdinals - Start, (ULONG64)Directory->NumberOfNames * sizeof(USHORT)) ||
        !PeImageRange(Size, Directory->AddressOfFunctions - Start, (ULONG64)Directory->NumberOfFunctions * sizeof(ULONG)))
    {
        return FALSE;
    }
    Names = Base + Directory->AddressOfNames;
    for (Index = 0; Index < Directory->NumberOfNames; ++Index)
    {
        if (PeExportDword(Names, Index) - Start >= Size)
            return FALSE;
    }
    return TRUE;
}
