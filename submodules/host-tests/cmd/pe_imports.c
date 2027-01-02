/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     cmd must not import a public kernel32 console API from kernelbase
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#ifndef CMD_IMAGE_PATH
#error CMD_IMAGE_PATH is required
#endif

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); exit(1); } } while (0)

typedef struct _IMAGE
{
    unsigned char *Data;
    size_t Size;
    uint16_t Sections;
    uint32_t SectionTable;
    int Pe32Plus;
} IMAGE;

static uint16_t Read16(const unsigned char *Data)
{
    return (uint16_t)(Data[0] | ((uint16_t)Data[1] << 8));
}

static uint32_t Read32(const unsigned char *Data)
{
    return (uint32_t)Data[0] | ((uint32_t)Data[1] << 8) | ((uint32_t)Data[2] << 16) | ((uint32_t)Data[3] << 24);
}

static uint64_t Read64(const unsigned char *Data)
{
    return (uint64_t)Read32(Data) | ((uint64_t)Read32(Data + 4) << 32);
}

static uint32_t RvaToFile(const IMAGE *Image, uint32_t Rva)
{
    uint32_t Index;

    for (Index = 0; Index < Image->Sections; Index++)
    {
        const unsigned char *Section = Image->Data + Image->SectionTable + (size_t)Index * 40;
        uint32_t VirtualSize = Read32(Section + 8);
        uint32_t VirtualAddress = Read32(Section + 12);
        uint32_t RawSize = Read32(Section + 16);
        uint32_t RawAddress = Read32(Section + 20);
        uint32_t Span = VirtualSize > RawSize ? VirtualSize : RawSize;

        if (Rva >= VirtualAddress && Rva - VirtualAddress < Span && Rva - VirtualAddress < RawSize)
        {
            uint64_t Offset = (uint64_t)RawAddress + Rva - VirtualAddress;
            return Offset < Image->Size ? (uint32_t)Offset : UINT32_MAX;
        }
    }
    return UINT32_MAX;
}

static const char *CStringAt(const IMAGE *Image, uint32_t Offset)
{
    if (Offset == UINT32_MAX || Offset >= Image->Size || memchr(Image->Data + Offset, 0, Image->Size - Offset) == NULL)
        return NULL;
    return (const char *)(Image->Data + Offset);
}

static int HasImport(const IMAGE *Image, uint32_t OriginalFirstThunk, uint32_t FirstThunk, const char *Wanted)
{
    uint32_t TableRva = OriginalFirstThunk ? OriginalFirstThunk : FirstThunk;
    uint32_t Table = RvaToFile(Image, TableRva);
    unsigned Width = Image->Pe32Plus ? 8 : 4;
    unsigned Index;

    if (Table == UINT32_MAX)
        return 0;
    for (Index = 0; Index < 4096; Index++)
    {
        uint64_t Value;
        uint32_t NameOffset;
        const char *Name;

        if ((uint64_t)Table + (uint64_t)(Index + 1) * Width > Image->Size)
            break;
        Value = Image->Pe32Plus ? Read64(Image->Data + Table + (size_t)Index * Width) : Read32(Image->Data + Table + (size_t)Index * Width);
        if (!Value)
            break;
        if (Image->Pe32Plus ? (Value & (1ULL << 63)) : (Value & 0x80000000U))
            continue;
        NameOffset = RvaToFile(Image, (uint32_t)Value);
        if (NameOffset == UINT32_MAX || (uint64_t)NameOffset + 2 >= Image->Size)
            continue;
        Name = CStringAt(Image, NameOffset + 2);
        if (Name && !strcmp(Name, Wanted))
            return 1;
    }
    return 0;
}

int main(int argc, char **argv)
{
    const char *Path = argc > 1 ? argv[1] : CMD_IMAGE_PATH;
    FILE *File = fopen(Path, "rb");
    IMAGE Image;
    long End;
    uint32_t Pe, Optional, Magic, ImportRva, Import, Kernel32 = 0, Kernelbase = 0;
    unsigned Index;

    if (!File)
    {
        fprintf(stderr, "cannot open %s\n", Path);
        return 2;
    }
    CHECK(fseek(File, 0, SEEK_END) == 0);
    End = ftell(File);
    CHECK(End > 0);
    CHECK(fseek(File, 0, SEEK_SET) == 0);
    Image.Data = malloc((size_t)End);
    Image.Size = (size_t)End;
    CHECK(Image.Data != NULL);
    CHECK(fread(Image.Data, 1, Image.Size, File) == Image.Size);
    fclose(File);

    CHECK(Image.Size > 0x40 && Image.Data[0] == 'M' && Image.Data[1] == 'Z');
    Pe = Read32(Image.Data + 0x3c);
    CHECK((uint64_t)Pe + 24 + 240 <= Image.Size);
    CHECK(!memcmp(Image.Data + Pe, "PE\0\0", 4));
    Image.Sections = Read16(Image.Data + Pe + 6);
    Magic = Read16(Image.Data + Pe + 24);
    Image.Pe32Plus = Magic == 0x20b;
    CHECK(Magic == 0x10b || Magic == 0x20b);
    Optional = Pe + 24;
    Image.SectionTable = Optional + (Image.Pe32Plus ? 240 : 224);
    CHECK((uint64_t)Image.SectionTable + Image.Sections * 40ULL <= Image.Size);
    ImportRva = Read32(Image.Data + Optional + (Image.Pe32Plus ? 112 : 96) + 8);
    CHECK(ImportRva != 0);
    Import = RvaToFile(&Image, ImportRva);
    CHECK(Import != UINT32_MAX);

    for (Index = 0; Index < 512; Index++)
    {
        const unsigned char *Descriptor;
        uint32_t OriginalFirstThunk;
        uint32_t NameRva;
        uint32_t FirstThunk;
        const char *Dll;

        if ((uint64_t)Import + (uint64_t)(Index + 1) * 20 > Image.Size)
            break;
        Descriptor = Image.Data + Import + (size_t)Index * 20;
        OriginalFirstThunk = Read32(Descriptor);
        NameRva = Read32(Descriptor + 12);
        FirstThunk = Read32(Descriptor + 16);
        if (!OriginalFirstThunk && !NameRva && !FirstThunk)
            break;
        Dll = CStringAt(&Image, RvaToFile(&Image, NameRva));
        if (!Dll)
            continue;
        if (!strcasecmp(Dll, "kernel32.dll"))
            Kernel32 = HasImport(&Image, OriginalFirstThunk, FirstThunk, "VerifyConsoleIoHandle");
        if (!strcasecmp(Dll, "kernelbase.dll"))
            Kernelbase = HasImport(&Image, OriginalFirstThunk, FirstThunk, "VerifyConsoleIoHandle");
    }

    if (Kernelbase)
    {
        fprintf(stderr, "%s imports VerifyConsoleIoHandle from kernelbase.dll\n", Path);
        return 1;
    }
    if (!Kernel32)
    {
        fprintf(stderr, "%s does not import VerifyConsoleIoHandle from kernel32.dll\n", Path);
        return 1;
    }
    printf("%s imports VerifyConsoleIoHandle from kernel32.dll\n", Path);
    free(Image.Data);
    return 0;
}
