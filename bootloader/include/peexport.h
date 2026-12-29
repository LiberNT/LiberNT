/*
 * PROJECT:     LiberNT Boot Loader
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Bounded lookups in a mapped Portable Executable export directory
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#pragma once

static inline
BOOLEAN
PeImageRange(
    _In_ ULONG ImageSize,
    _In_ ULONG_PTR Rva,
    _In_ ULONGLONG Size)
{
    return Rva <= ImageSize && Size <= ImageSize - Rva;
}

static inline
PCSTR
PeImageString(
    _In_ PUCHAR Base,
    _In_ ULONG ImageSize,
    _In_ ULONG_PTR Rva)
{
    if (Rva >= ImageSize || !memchr(Base + Rva, ANSI_NULL, ImageSize - Rva))
        return NULL;

    return (PCSTR)(Base + Rva);
}

static inline
ULONG
PeExportDword(
    _In_ PUCHAR Table,
    _In_ ULONG Index)
{
    ULONG Value;

    RtlCopyMemory(&Value, Table + Index * sizeof(Value), sizeof(Value));
    return Value;
}

static inline
ULONG
PeExportRva(
    _In_ PUCHAR Base,
    _In_ ULONG ImageSize,
    _In_ PIMAGE_EXPORT_DIRECTORY Exports,
    _In_ ULONG Size,
    _In_opt_ PCSTR Name,
    _In_ ULONG Ordinal)
{
    PUCHAR Names, Functions, Ordinals;
    USHORT NameOrdinal;
    PCSTR ExportName;
    ULONG Index, Rva;
    LONG Low, High, Middle, Compare;

    if (!Exports || Size < sizeof(*Exports) ||
        !PeImageRange(ImageSize, Exports->AddressOfNames, (ULONGLONG)Exports->NumberOfNames * sizeof(ULONG)) ||
        !PeImageRange(ImageSize, Exports->AddressOfNameOrdinals, (ULONGLONG)Exports->NumberOfNames * sizeof(USHORT)) ||
        !PeImageRange(ImageSize, Exports->AddressOfFunctions, (ULONGLONG)Exports->NumberOfFunctions * sizeof(ULONG)))
        return 0;

    Names = Base + Exports->AddressOfNames;
    Ordinals = Base + Exports->AddressOfNameOrdinals;
    Functions = Base + Exports->AddressOfFunctions;

    if (Name)
    {
        Index = MAXULONG;
        Low = 0;
        High = (LONG)Exports->NumberOfNames - 1;
        while (Low <= High)
        {
            Middle = Low + (High - Low) / 2;
            ExportName = PeImageString(Base, ImageSize, PeExportDword(Names, Middle));
            if (!ExportName)
                return 0;
            Compare = strcmp(Name, ExportName);
            if (Compare == 0)
            {
                RtlCopyMemory(&NameOrdinal, Ordinals + Middle * sizeof(NameOrdinal), sizeof(NameOrdinal));
                Index = NameOrdinal;
                break;
            }

            if (Compare < 0)
                High = Middle - 1;
            else
                Low = Middle + 1;
        }
    }
    else
    {
        if (Ordinal < Exports->Base)
            return 0;
        Index = Ordinal - Exports->Base;
    }

    if (Index >= Exports->NumberOfFunctions)
        return 0;

    Rva = PeExportDword(Functions, Index);
    if (Rva >= ImageSize)
        return 0;

    return Rva;
}
