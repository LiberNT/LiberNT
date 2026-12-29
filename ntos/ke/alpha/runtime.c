/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Validate and search native Alpha64 image function records
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */

#include <reactos/alpha/runtime.h>

static uint16_t AlphaRead16(const unsigned char *Bytes)
{
    return (uint16_t)((uint16_t)Bytes[0] | ((uint16_t)Bytes[1] << 8));
}

static uint32_t AlphaRead32(const unsigned char *Bytes)
{
    return (uint32_t)Bytes[0] | ((uint32_t)Bytes[1] << 8) |
           ((uint32_t)Bytes[2] << 16) | ((uint32_t)Bytes[3] << 24);
}

static int AlphaSpan(size_t Bytes, size_t Offset, size_t Length)
{
    return Offset <= Bytes && Length <= Bytes - Offset;
}

static int AlphaExecutableRange(const unsigned char *Sections, size_t Count,
                                size_t ImageSize, uint64_t Begin, uint64_t End)
{
    size_t Index;
    for (Index = 0; Index < Count; ++Index)
    {
        const unsigned char *Section = Sections + Index * 40;
        uint32_t VirtualSize = AlphaRead32(Section + 8);
        uint32_t Rva = AlphaRead32(Section + 12);
        uint32_t RawSize = AlphaRead32(Section + 16);
        size_t Size = VirtualSize > RawSize ? VirtualSize : RawSize;
        if ((AlphaRead32(Section + 36) & 0x20000000u) &&
            AlphaSpan(ImageSize, Rva, Size) && Begin >= Rva &&
            End >= Begin && End - Rva <= Size)
            return 1;
    }
    return 0;
}

AlphaRuntimeStatus AlphaRuntimeInitialize(const void *Image, size_t MappedBytes, AlphaRuntimeView *View)
{
    const unsigned char *Bytes = Image;
    const AlphaRuntimeFunction *Entries;
    size_t Pe, Optional, OptionalBytes, SectionCount, Sections, ImageSize, Offset, Count;
    uint32_t DirectoryCount, TableRva, TableBytes;
    uint64_t PreviousEnd = 0;
    uintptr_t Base = (uintptr_t)Image;
    if (!View) return AlphaRuntimeInvalidArgument;
    View->ImageBase = 0;
    View->ImageSize = 0;
    View->Entries = NULL;
    View->Count = 0;
    if (!Image) return AlphaRuntimeInvalidArgument;
    if ((Base & 7) || Base > UINTPTR_MAX - MappedBytes ||
        !AlphaSpan(MappedBytes, 0, 64) || AlphaRead16(Bytes) != 0x5a4d)
        return AlphaRuntimeBadImage;
    Pe = AlphaRead32(Bytes + 60);
    if ((Pe & 0x80000000u) || !AlphaSpan(MappedBytes, Pe, 24) ||
        AlphaRead32(Bytes + Pe) != 0x4550 || AlphaRead16(Bytes + Pe + 4) != 0x284)
        return AlphaRuntimeBadImage;
    SectionCount = AlphaRead16(Bytes + Pe + 6);
    OptionalBytes = AlphaRead16(Bytes + Pe + 20);
    Optional = Pe + 24;
    if (OptionalBytes < 112 || !AlphaSpan(MappedBytes, Optional, OptionalBytes) ||
        AlphaRead16(Bytes + Optional) != 0x20b)
        return AlphaRuntimeBadImage;
    ImageSize = AlphaRead32(Bytes + Optional + 56);
    DirectoryCount = AlphaRead32(Bytes + Optional + 108);
    Sections = Optional + OptionalBytes;
    if (ImageSize > MappedBytes || !AlphaSpan(ImageSize, Optional, OptionalBytes) ||
        DirectoryCount > ((OptionalBytes - 112) >> 3) ||
        !AlphaSpan(ImageSize, Sections, SectionCount * 40))
        return AlphaRuntimeBadImage;
    View->ImageBase = Base;
    View->ImageSize = ImageSize;
    if (DirectoryCount <= 3) return AlphaRuntimeSuccess;
    TableRva = AlphaRead32(Bytes + Optional + 136);
    TableBytes = AlphaRead32(Bytes + Optional + 140);
    if (!TableRva && !TableBytes) return AlphaRuntimeSuccess;
    View->ImageBase = 0;
    View->ImageSize = 0;
    if (!TableRva || !TableBytes || (TableRva & 7) || !AlphaSpan(ImageSize, TableRva, TableBytes))
        return AlphaRuntimeBadImage;
    Entries = (const AlphaRuntimeFunction *)(Bytes + TableRva);
    Count = 0;
    for (Offset = 0; Offset < TableBytes; Offset += 40)
    {
        const AlphaRuntimeFunction *Entry;
        if (TableBytes - Offset < 40) return AlphaRuntimeBadImage;
        Entry = &Entries[Count];
        if (((Entry->BeginAddress | Entry->EndAddress | Entry->PrologEndAddress) & 3) ||
            Entry->BeginAddress < Base || Entry->BeginAddress >= Entry->EndAddress ||
            Entry->EndAddress - Base > ImageSize || Entry->PrologEndAddress < Entry->BeginAddress ||
            Entry->PrologEndAddress > Entry->EndAddress || (Count && Entry->BeginAddress < PreviousEnd) ||
            !AlphaExecutableRange(Bytes + Sections, SectionCount, ImageSize,
                                  Entry->BeginAddress - Base, Entry->EndAddress - Base))
            return AlphaRuntimeBadImage;
        PreviousEnd = Entry->EndAddress;
        ++Count;
    }
    View->ImageBase = Base;
    View->ImageSize = ImageSize;
    View->Entries = Entries;
    View->Count = Count;
    return AlphaRuntimeSuccess;
}

AlphaRuntimeStatus AlphaRuntimeLookup(const AlphaRuntimeView *View, uintptr_t ControlPc,
                                      const AlphaRuntimeFunction **Entry)
{
    size_t Low = 0, High;
    if (!Entry) return AlphaRuntimeInvalidArgument;
    *Entry = NULL;
    if (!View || !View->ImageBase || (View->Count && !View->Entries))
        return AlphaRuntimeInvalidArgument;
    High = View->Count;
    while (Low < High)
    {
        size_t Middle = Low + ((High - Low) >> 1);
        const AlphaRuntimeFunction *Current = &View->Entries[Middle];
        if (ControlPc < Current->BeginAddress) High = Middle;
        else if (ControlPc >= Current->EndAddress) Low = Middle + 1;
        else { *Entry = Current; return AlphaRuntimeSuccess; }
    }
    return AlphaRuntimeNotFound;
}
