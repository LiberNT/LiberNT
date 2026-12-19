/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     ARM32 keyboard layout DLLs hand win32k the real KbdTables address, without the Thumb bit
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <hostcheck.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

unsigned int HostChecks, HostCheckFailures;

static unsigned char *Image;
static size_t ImageSize;
static uint32_t SectionTable, SectionCount;

static uint32_t Read16(size_t Offset)
{
    if (Offset + 2 > ImageSize)
    {
        fprintf(stderr, "FAIL read at %#zx is past the end of the image\n", Offset);
        exit(1);
    }
    return Image[Offset] | (Image[Offset + 1] << 8);
}

static uint32_t Read32(size_t Offset)
{
    return Read16(Offset) | (Read16(Offset + 2) << 16);
}

static size_t RvaToOffset(uint32_t Rva)
{
    uint32_t i;

    for (i = 0; i < SectionCount; i++)
    {
        size_t Header = SectionTable + 40 * i;
        uint32_t VirtualSize = Read32(Header + 8), Start = Read32(Header + 12);
        uint32_t RawSize = Read32(Header + 16), Raw = Read32(Header + 20);
        uint32_t Size = VirtualSize > RawSize ? VirtualSize : RawSize;

        if (Rva >= Start && Rva - Start < Size)
            return (size_t)Raw + Rva - Start;
    }
    fprintf(stderr, "FAIL RVA %#x is outside every section\n", Rva);
    exit(1);
}

static uint32_t ThumbMovImmediate(uint32_t Hw1, uint32_t Hw2)
{
    return ((Hw1 & 0xF) << 12) | (((Hw1 >> 10) & 1) << 11) | (((Hw2 >> 12) & 7) << 8) | (Hw2 & 0xFF);
}

int main(int argc, char **argv)
{
    static const struct { const char *Name; uint32_t Displacement; } Pointers[] =
        { { "pusVSCtoVK", 0 }, { "pVSCtoVK_E0", 8 }, { "pVSCtoVK_E1", 12 } };
    uint32_t Pe, Optional, ImageBase, Export, Functions, Names, Ordinals, NameCount, Descriptor = 0, Tables = 0;
    size_t Code, Base, i;
    int FoundExport = 0, FoundTables = 0;
    FILE *File;

    if (argc != 2)
        return 2;
    File = fopen(argv[1], "rb");
    HOST_CHECK_MSG(File != NULL, "cannot open %s", argv[1]);
    if (!File)
        return HOST_CHECK_DONE();
    fseek(File, 0, SEEK_END);
    ImageSize = (size_t)ftell(File);
    fseek(File, 0, SEEK_SET);
    Image = malloc(ImageSize);
    HOST_CHECK(Image != NULL && fread(Image, 1, ImageSize, File) == ImageSize);
    fclose(File);

    Pe = Read32(0x3C);
    SectionCount = Read16(Pe + 6);
    Optional = Pe + 24;
    ImageBase = Read32(Optional + 28);
    SectionTable = Optional + Read16(Pe + 20);

    Export = (uint32_t)RvaToOffset(Read32(Optional + 96));
    NameCount = Read32(Export + 24);
    Functions = Read32(Export + 28);
    Names = Read32(Export + 32);
    Ordinals = Read32(Export + 36);
    for (i = 0; i < NameCount; i++)
    {
        size_t Name = RvaToOffset(Read32(RvaToOffset(Names) + 4 * i));

        if (Name + sizeof("KbdLayerDescriptor") <= ImageSize && !memcmp(Image + Name, "KbdLayerDescriptor", sizeof("KbdLayerDescriptor")))
        {
            Descriptor = Read32(RvaToOffset(Functions) + 4 * Read16(RvaToOffset(Ordinals) + 2 * i));
            FoundExport = 1;
        }
    }
    HOST_CHECK_MSG(FoundExport && (Descriptor & 1), "KbdLayerDescriptor is not exported as Thumb code");
    if (!FoundExport || !(Descriptor & 1))
        return HOST_CHECK_DONE();

    Code = RvaToOffset(Descriptor & ~1u);
    for (i = Code; i < Code + 32; i += 2)
    {
        uint32_t Hw0 = Read16(i), Hw1 = Read16(i + 2), Hw2 = Read16(i + 4), Hw3 = Read16(i + 6);

        if ((Hw0 & 0xFBF0) == 0xF240 && (Hw2 & 0xFBF0) == 0xF2C0)
        {
            Tables = ThumbMovImmediate(Hw0, Hw1) | (ThumbMovImmediate(Hw2, Hw3) << 16);
            FoundTables = 1;
            break;
        }
    }
    HOST_CHECK_MSG(FoundTables, "KbdLayerDescriptor does not load KbdTables with MOVW/MOVT");
    if (!FoundTables)
        return HOST_CHECK_DONE();

    HOST_CHECK_MSG(!(Tables & 1), "KbdLayerDescriptor returns %#x: KbdTables with the Thumb bit set", Tables);
    Base = RvaToOffset((Tables & ~1u) - ImageBase);
    for (i = 0; i < sizeof(Pointers) / sizeof(Pointers[0]); i++)
    {
        uint32_t Pointer = Read32(Base + Pointers[i].Displacement);

        HOST_CHECK_MSG(!(Pointer & 1), "KbdTables.%s is %#x: data pointer with the Thumb bit set", Pointers[i].Name, Pointer);
    }
    free(Image);
    return HOST_CHECK_DONE();
}
