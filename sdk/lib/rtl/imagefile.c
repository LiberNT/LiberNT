/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Headers, sections and relocations of image files
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <rtl.h>

#define NDEBUG
#include <debug.h>

#define RTLP_IMAGE_HEADER_LIMIT 0x10000000
#define RTLP_IMAGE_HEADER_FLAGS (RTL_IMAGE_NT_HEADER_EX_FLAG_NO_RANGE_CHECK | RTLP_IMAGE_HEADER_NO_GUARD)

/* A caller marks the base of a view with these bits when it knows how the file is mapped */
#define RTLP_IMAGE_VIEW_AS_DATA ((ULONG_PTR)1)
#define RTLP_IMAGE_VIEW_AS_IMAGE ((ULONG_PTR)2)

NTSTATUS
NTAPI
RtlpImageNtHeaderEx(
    _In_ ULONG Flags,
    _In_ PVOID Base,
    _In_ ULONG64 Size,
    _Out_ PIMAGE_NT_HEADERS *OutHeaders)
{
    PIMAGE_DOS_HEADER DosHeader = Base;
    PIMAGE_NT_HEADERS NtHeaders;
    BOOLEAN RangeCheck = !(Flags & RTL_IMAGE_NT_HEADER_EX_FLAG_NO_RANGE_CHECK);
    ULONG Offset;

    if (OutHeaders == NULL)
        return STATUS_INVALID_PARAMETER;

    *OutHeaders = NULL;
    if ((Flags & ~RTLP_IMAGE_HEADER_FLAGS) || Base == NULL || Base == (PVOID)-1)
        return STATUS_INVALID_PARAMETER;

    if (RangeCheck && Size < sizeof(*DosHeader))
        return STATUS_INVALID_IMAGE_FORMAT;

    if (DosHeader->e_magic != IMAGE_DOS_SIGNATURE)
        return STATUS_INVALID_IMAGE_FORMAT;

    Offset = (ULONG)DosHeader->e_lfanew;
    if (Offset >= RTLP_IMAGE_HEADER_LIMIT)
        return STATUS_INVALID_IMAGE_FORMAT;

    if (RangeCheck && (ULONG64)Offset + FIELD_OFFSET(IMAGE_NT_HEADERS, OptionalHeader) >= Size)
        return STATUS_INVALID_IMAGE_FORMAT;

    NtHeaders = (PIMAGE_NT_HEADERS)((PUCHAR)Base + Offset);
    if (NtHeaders->Signature != IMAGE_NT_SIGNATURE)
        return STATUS_INVALID_IMAGE_FORMAT;

    *OutHeaders = NtHeaders;
    return STATUS_SUCCESS;
}

PIMAGE_NT_HEADERS
NTAPI
RtlImageNtHeader(
    _In_ PVOID Base)
{
    PIMAGE_NT_HEADERS NtHeaders;

    RtlImageNtHeaderEx(RTL_IMAGE_NT_HEADER_EX_FLAG_NO_RANGE_CHECK, Base, 0, &NtHeaders);
    return NtHeaders;
}

PIMAGE_SECTION_HEADER
NTAPI
RtlImageRvaToSection(
    _In_ PIMAGE_NT_HEADERS NtHeaders,
    _In_ PVOID Base,
    _In_ ULONG Rva)
{
    PIMAGE_SECTION_HEADER Section = IMAGE_FIRST_SECTION(NtHeaders);
    ULONG Index;

    UNREFERENCED_PARAMETER(Base);

    for (Index = 0; Index < NtHeaders->FileHeader.NumberOfSections; Index++, Section++)
    {
        if (Rva >= Section->VirtualAddress && Rva < Section->VirtualAddress + Section->SizeOfRawData)
            return Section;
    }

    return NULL;
}

PVOID
NTAPI
RtlImageRvaToVa(
    _In_ PIMAGE_NT_HEADERS NtHeaders,
    _In_ PVOID Base,
    _In_ ULONG Rva,
    _Inout_opt_ PIMAGE_SECTION_HEADER *LastSection)
{
    PIMAGE_SECTION_HEADER Section = (LastSection != NULL) ? *LastSection : NULL;

    if (Section == NULL || Rva < Section->VirtualAddress || Rva >= Section->VirtualAddress + Section->SizeOfRawData)
    {
        Section = RtlImageRvaToSection(NtHeaders, Base, Rva);
        if (Section == NULL)
            return NULL;

        if (LastSection != NULL)
            *LastSection = Section;
    }

    return (PUCHAR)Base + (Rva - Section->VirtualAddress) + Section->PointerToRawData;
}

PVOID
NTAPI
RtlAddressInSectionTable(
    _In_ PIMAGE_NT_HEADERS NtHeaders,
    _In_ PVOID Base,
    _In_ ULONG Rva)
{
    return RtlImageRvaToVa(NtHeaders, Base, Rva, NULL);
}

static
PIMAGE_DATA_DIRECTORY
RtlpImageDirectory(
    _In_ PIMAGE_NT_HEADERS NtHeaders,
    _In_ USHORT Directory,
    _Out_ PULONG SizeOfHeaders)
{
    PIMAGE_NT_HEADERS32 Headers32 = (PIMAGE_NT_HEADERS32)NtHeaders;
    PIMAGE_NT_HEADERS64 Headers64 = (PIMAGE_NT_HEADERS64)NtHeaders;

    C_ASSERT(FIELD_OFFSET(IMAGE_NT_HEADERS32, OptionalHeader.Magic) == FIELD_OFFSET(IMAGE_NT_HEADERS64, OptionalHeader.Magic));

    switch (NtHeaders->OptionalHeader.Magic)
    {
        case IMAGE_NT_OPTIONAL_HDR32_MAGIC:
            if (Directory >= Headers32->OptionalHeader.NumberOfRvaAndSizes)
                return NULL;
            *SizeOfHeaders = Headers32->OptionalHeader.SizeOfHeaders;
            return &Headers32->OptionalHeader.DataDirectory[Directory];

        case IMAGE_NT_OPTIONAL_HDR64_MAGIC:
            if (Directory >= Headers64->OptionalHeader.NumberOfRvaAndSizes)
                return NULL;
            *SizeOfHeaders = Headers64->OptionalHeader.SizeOfHeaders;
            return &Headers64->OptionalHeader.DataDirectory[Directory];

        default:
            return NULL;
    }
}

PVOID
NTAPI
RtlImageDirectoryEntryToData(
    _In_ PVOID BaseAddress,
    _In_ BOOLEAN MappedAsImage,
    _In_ USHORT Directory,
    _Out_ PULONG Size)
{
    ULONG_PTR View = (ULONG_PTR)BaseAddress & (RTLP_IMAGE_VIEW_AS_DATA | RTLP_IMAGE_VIEW_AS_IMAGE);
    PVOID Base = (PVOID)((ULONG_PTR)BaseAddress - View);
    PIMAGE_DATA_DIRECTORY Entry;
    PIMAGE_NT_HEADERS NtHeaders;
    ULONG Rva, SizeOfHeaders;

    if (View & RTLP_IMAGE_VIEW_AS_DATA)
        MappedAsImage = FALSE;

    NtHeaders = RtlImageNtHeader(Base);
    if (NtHeaders == NULL)
        return NULL;

    Entry = RtlpImageDirectory(NtHeaders, Directory, &SizeOfHeaders);
    if (Entry == NULL)
        return NULL;

    Rva = Entry->VirtualAddress;
    if (Rva == 0)
        return NULL;

    *Size = Entry->Size;
    if (MappedAsImage || Rva < SizeOfHeaders)
        return (PUCHAR)Base + Rva;

    return RtlImageRvaToVa(NtHeaders, Base, Rva, NULL);
}

PIMAGE_BASE_RELOCATION
NTAPI
LdrProcessRelocationBlockLongLong(
    _In_ ULONG_PTR Address,
    _In_ ULONG Count,
    _In_ PUSHORT TypeOffset,
    _In_ LONGLONG Delta)
{
    LONG Remaining = (LONG)Count;
    PUCHAR Fixup;
    ULONG Value;

    for (; Remaining > 0; Remaining--, TypeOffset++)
    {
        Fixup = (PUCHAR)Address + (*TypeOffset & 0xFFF);
        switch (*TypeOffset >> 12)
        {
            case IMAGE_REL_BASED_ABSOLUTE:
                break;

            case IMAGE_REL_BASED_HIGH:
                *(UNALIGNED USHORT *)Fixup += HIWORD(Delta);
                break;

            case IMAGE_REL_BASED_LOW:
                *(UNALIGNED USHORT *)Fixup += LOWORD(Delta);
                break;

            case IMAGE_REL_BASED_HIGHLOW:
                *(UNALIGNED ULONG *)Fixup += (ULONG)Delta;
                break;

            case IMAGE_REL_BASED_HIGHADJ:
                /* The next entry holds the low half of the address */
                TypeOffset++;
                Remaining--;
                Value = ((ULONG)*(UNALIGNED USHORT *)Fixup << 16) + *TypeOffset + (ULONG)Delta + 0x8000;
                *(UNALIGNED USHORT *)Fixup = HIWORD(Value);
                break;

            case IMAGE_REL_BASED_DIR64:
                *(UNALIGNED ULONGLONG *)Fixup += Delta;
                break;

#ifndef IMAGE_REL_BASED_HIGH3ADJ
#define IMAGE_REL_BASED_HIGH3ADJ 11
#endif
            case IMAGE_REL_BASED_HIGH3ADJ:
            {
                LONGLONG Temp;
                if (Remaining < 3)
                    return NULL;
                TypeOffset++;
                Remaining--;
                Temp = (LONGLONG)(SHORT)*TypeOffset;
                TypeOffset++;
                Remaining--;
                Temp += ((LONGLONG)(SHORT)*TypeOffset << 16);
                Temp += ((LONGLONG)(SHORT)*(UNALIGNED USHORT *)Fixup << 32);
                Temp += Delta;
                Temp += 0x8000LL;
                Temp += 0x80000000LL;
                *(UNALIGNED USHORT *)Fixup = (USHORT)((ULONGLONG)Temp >> 32);
                break;
            }

            default:
                return NULL;
        }
    }

    return (PIMAGE_BASE_RELOCATION)TypeOffset;
}

static
ULONG
RtlpFixupWidth(
    _In_ USHORT TypeOffset)
{
    switch (TypeOffset >> 12)
    {
        case IMAGE_REL_BASED_HIGH:
        case IMAGE_REL_BASED_LOW:
        case IMAGE_REL_BASED_HIGHADJ:
        case IMAGE_REL_BASED_HIGH3ADJ:
            return sizeof(USHORT);

        case IMAGE_REL_BASED_HIGHLOW:
            return sizeof(ULONG);

        case IMAGE_REL_BASED_DIR64:
            return sizeof(ULONGLONG);

        default:
            return 0;
    }
}

static
BOOLEAN
RtlpRelocateBlock(
    _In_ PUCHAR Base,
    _In_ ULONG SizeOfImage,
    _In_ PIMAGE_BASE_RELOCATION Block,
    _In_ LONGLONG Delta)
{
    ULONG Count = (Block->SizeOfBlock - sizeof(*Block)) / sizeof(USHORT);
    PUSHORT Entries = (PUSHORT)(Block + 1);
    ULONG Index;

    for (Index = 0; Index < Count; Index++)
    {
        ULONG64 End = (ULONG64)Block->VirtualAddress + (Entries[Index] & 0xFFF) + RtlpFixupWidth(Entries[Index]);

        if (RtlpFixupWidth(Entries[Index]) != 0 && End > SizeOfImage)
            return FALSE;

        if ((Entries[Index] >> 12) == IMAGE_REL_BASED_HIGHADJ && ++Index == Count)
            return FALSE;
    }

    return LdrProcessRelocationBlockLongLong((ULONG_PTR)Base + Block->VirtualAddress, Count, Entries, Delta) != NULL;
}

ULONG
NTAPI
LdrRelocateImageWithBias(
    _In_ PVOID BaseAddress,
    _In_ LONGLONG AdditionalBias,
    _In_opt_ PCSTR LoaderName,
    _In_ ULONG Success,
    _In_ ULONG Conflict,
    _In_ ULONG Invalid)
{
    PIMAGE_BASE_RELOCATION Block;
    PIMAGE_NT_HEADERS NtHeaders;
    ULONG Remaining, SizeOfImage;
    ULONGLONG ImageBase;
    LONGLONG Delta;

    UNREFERENCED_PARAMETER(LoaderName);

    NtHeaders = RtlImageNtHeader(BaseAddress);
    if (NtHeaders == NULL)
        return Invalid;

    switch (NtHeaders->OptionalHeader.Magic)
    {
        case IMAGE_NT_OPTIONAL_HDR32_MAGIC:
            ImageBase = ((PIMAGE_NT_HEADERS32)NtHeaders)->OptionalHeader.ImageBase;
            SizeOfImage = ((PIMAGE_NT_HEADERS32)NtHeaders)->OptionalHeader.SizeOfImage;
            break;

        case IMAGE_NT_OPTIONAL_HDR64_MAGIC:
            ImageBase = ((PIMAGE_NT_HEADERS64)NtHeaders)->OptionalHeader.ImageBase;
            SizeOfImage = ((PIMAGE_NT_HEADERS64)NtHeaders)->OptionalHeader.SizeOfImage;
            break;

        default:
            return Invalid;
    }

    Delta = (ULONG_PTR)BaseAddress - ImageBase + AdditionalBias;
    if (Delta == 0)
        return Success;

    if (NtHeaders->FileHeader.Characteristics & IMAGE_FILE_RELOCS_STRIPPED)
        return Conflict;

    Block = RtlImageDirectoryEntryToData(BaseAddress, TRUE, IMAGE_DIRECTORY_ENTRY_BASERELOC, &Remaining);
    if (Block == NULL)
        return Success;

    while (Remaining > sizeof(*Block))
    {
        if (Block->SizeOfBlock < sizeof(*Block) || Block->SizeOfBlock > Remaining || Block->VirtualAddress >= SizeOfImage)
            return Invalid;

        if (!RtlpRelocateBlock(BaseAddress, SizeOfImage, Block, Delta))
            return Invalid;

        Remaining -= Block->SizeOfBlock;
        Block = (PIMAGE_BASE_RELOCATION)((PUCHAR)Block + Block->SizeOfBlock);
    }

    return Success;
}
