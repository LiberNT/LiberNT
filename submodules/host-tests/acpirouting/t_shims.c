/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Verify the built PE bus drivers, COFF definitions and NTOS build inputs
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <err.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

typedef struct
{
    const unsigned char *Data;
    size_t Size;
} VIEW;

typedef struct
{
    VIEW File, Sections, Directories;
    unsigned Width;
    uint32_t Entry;
} IMAGE;

static const char *Current;

static void
Check(int Valid, const char *Reason)
{
    if (!Valid)
        errx(1, "%s: %s", Current, Reason);
}

static VIEW
Read(const char *Path)
{
    long Length;
    unsigned char *Data;
    FILE *File = fopen(Path, "rb");

    Current = Path;
    if (!File || fseek(File, 0, SEEK_END))
        err(1, "%s", Path);
    Length = ftell(File);
    if (Length <= 0 || fseek(File, 0, SEEK_SET))
        errx(1, "Cannot read %s", Path);
    Data = malloc(Length);
    Check(Data && fread(Data, 1, Length, File) == (size_t)Length, "short read");
    fclose(File);
    return (VIEW){Data, (size_t)Length};
}

static VIEW
Slice(VIEW Bytes, size_t Offset, size_t Count, size_t Width)
{
    Check(Offset <= Bytes.Size && Width && Count <= (Bytes.Size - Offset) / Width, "invalid file range");
    return (VIEW){Bytes.Data + Offset, Count * Width};
}

static VIEW
Tail(VIEW Bytes, size_t Offset)
{
    Check(Offset <= Bytes.Size, "invalid offset");
    return Slice(Bytes, Offset, Bytes.Size - Offset, 1);
}

static unsigned
Word(VIEW Bytes, size_t Offset)
{
    const unsigned char *P = Slice(Bytes, Offset, 1, 2).Data;
    return P[0] | (P[1] << 8);
}

static uint32_t
Dword(VIEW Bytes, size_t Offset)
{
    const unsigned char *P = Slice(Bytes, Offset, 1, 4).Data;
    return P[0] | (P[1] << 8) | (P[2] << 16) | ((uint32_t)P[3] << 24);
}

static const char *
String(VIEW Bytes)
{
    Check(memchr(Bytes.Data, 0, Bytes.Size) != NULL, "unterminated name");
    return (const char *)Bytes.Data;
}

static VIEW
Rva(IMAGE Image, uint32_t Address)
{
    for (size_t I = 0; I < Image.Sections.Size; I += 40)
    {
        VIEW Section = Slice(Image.Sections, I, 1, 40);
        uint32_t Base = Dword(Section, 12), Raw = Dword(Section, 16);
        if (Address >= Base && Address - Base < Raw)
            return Tail(Slice(Image.File, Dword(Section, 20), Raw, 1), Address - Base);
    }
    errx(1, "%s: unmapped RVA %#x", Current, Address);
}

static IMAGE
Parse(const char *Name)
{
    IMAGE Image = {.File = Read(Name)};
    Check(Word(Image.File, 0) == 0x5a4d, "missing MZ signature");
    VIEW Nt = Tail(Image.File, Dword(Image.File, 60));
    Check(Dword(Nt, 0) == 0x4550, "missing PE signature");
    VIEW Optional = Slice(Nt, 24, Word(Nt, 20), 1);
    unsigned Magic = Word(Optional, 0);
    Check(Magic == 0x10b || Magic == 0x20b, "invalid optional header");
    Image.Width = Magic == 0x10b ? 4 : 8;
    Image.Entry = Dword(Optional, 16);
    unsigned Start = Image.Width == 4 ? 96 : 112;
    Image.Directories = Slice(Optional, Start, Dword(Optional, Start - 4), 8);
    Image.Sections = Slice(Nt, 24 + Optional.Size, Word(Nt, 6), 40);
    for (size_t I = 0; I < Image.Sections.Size; I += 40)
        Slice(Image.File, Dword(Image.Sections, I + 20), Dword(Image.Sections, I + 16), 1);
    return Image;
}

static void
Imports(IMAGE Image, const char *Entry)
{
    Check(Image.Entry != 0, "no PE entry point");
    Rva(Image, Image.Entry);
    VIEW Directory = Slice(Rva(Image, Dword(Image.Directories, 8)), 0, Dword(Image.Directories, 12), 1);
    Check(Directory.Size >= 40 && !memcmp(Directory.Data + 20, (unsigned char[20]){0}, 20), "expected one import descriptor");
    Check(!strcmp(String(Rva(Image, Dword(Directory, 12))), "ntoskrnl.exe"), "unexpected import library");
    uint32_t Lookup = Dword(Directory, 0), Iat = Dword(Directory, 16);
    VIEW Thunk = Slice(Rva(Image, Lookup ? Lookup : Iat), 0, 2, Image.Width);
    Slice(Rva(Image, Iat), 0, 2, Image.Width);
    Check(!(Dword(Thunk, 0) & 0x80000000u), "ordinal import");
    for (size_t I = 4; I < Thunk.Size; I += 4)
        Check(Dword(Thunk, I) == 0, "unexpected import");
    Check(!strcmp(String(Tail(Rva(Image, Dword(Thunk, 0)), 2)), Entry), "unexpected entry import");
}

static void
Exports(IMAGE Image, const char *Target, unsigned Expected)
{
    static const char *Handlers[] = {"DeRegisterOpRegionHandler", "RegisterOpRegionHandler"};
    uint32_t Start = Dword(Image.Directories, 0), Size = Dword(Image.Directories, 4);
    unsigned Found = 0;

    if (!Start && !Size)
    {
        Check(!Target && !Expected, "missing exports");
        return;
    }
    Check(Start && Size >= 40, "invalid export directory");
    VIEW Directory = Slice(Rva(Image, Start), 0, Size, 1);
    uint32_t Count = Dword(Directory, 24), Slots = Dword(Directory, 20);
    if (!Target)
        Check(Count == Expected && Slots == Expected && (!Expected || Dword(Directory, 16) == 1), "wrong exports or ordinal base");
    VIEW Functions = Slice(Rva(Image, Dword(Directory, 28)), 0, Slots, 4);
    VIEW Names = Slice(Rva(Image, Dword(Directory, 32)), 0, Count, 4);
    VIEW Ordinals = Slice(Rva(Image, Dword(Directory, 36)), 0, Count, 2);
    for (size_t I = 0; I < Count; ++I)
    {
        const char *Name = String(Rva(Image, Dword(Names, I * 4)));
        unsigned Index = Word(Ordinals, I * 2);
        uint32_t Function = Dword(Functions, (size_t)Index * 4);
        if (Target)
        {
            if (!strcmp(Name, Target))
            {
                Rva(Image, Function);
                ++Found;
            }
        }
        else
        {
            char Forward[96];
            Check(Index < 2 && !(Found & (1u << Index)), "invalid ordinal");
            Check(!strcmp(Name, Handlers[Index]), "handler ordinal mismatch");
            Check(Function >= Start && Function - Start < Size, "missing forwarder");
            snprintf(Forward, sizeof(Forward), "ntoskrnl.LntAcpi%s", Handlers[Index]);
            Check(!strcmp(String(Tail(Directory, Function - Start)), Forward), "incorrect forwarder");
            Found |= 1u << Index;
        }
    }
    if (Target)
        Check(Found == 1, Target);
}

static void
CheckSymbols(const char *Name)
{
    char Path[128];
    snprintf(Path, sizeof(Path), "ntos/CMakeFiles/ntoskrnl.dir/bus/%s.c.obj", Name);
    VIEW File = Read(Path);
    uint32_t Offset = Dword(File, 8), Count = Dword(File, 12);
    Check(Offset && Count, "missing COFF symbols");
    VIEW Symbols = Slice(File, Offset, Count, 18);
    VIEW Strings = Tail(File, Offset + Symbols.Size);
    Strings = Slice(Strings, 0, Dword(Strings, 0), 1);
    Check(Strings.Size >= 4, "invalid string table");
    for (size_t I = 0; I < Symbols.Size; )
    {
        VIEW Symbol = Slice(Symbols, I, 1, 18);
        unsigned Section = Word(Symbol, 12);
        if (!Dword(Symbol, 0))
        {
            uint32_t At = Dword(Symbol, 4);
            Check(At >= 4, "invalid symbol name");
            const char *Text = String(Tail(Strings, At));
            if (!strncmp(Text, ".weak.", 6))
                Text += 6;
            if (Section && Section < 0x8000 && !strncmp(Text, "KeGetCurrentThread", 18))
                Check(Text[18] && strncmp(Text + 18, ".default.", 9) != 0, "defines KeGetCurrentThread");
        }
        I += Slice(Symbols, I, 1 + Symbol.Data[17], 18).Size;
    }
    free((void *)File.Data);
    Current = NULL;
}

typedef struct _EDGE
{
    char *Name, *Inputs;
    struct _EDGE *Next;
    int Visited;
} EDGE;

static EDGE *Edges[65536];
static int Aml;

static EDGE **
Find(const char *Name)
{
    unsigned Hash = 0;
    for (const char *P = Name; *P; ++P)
        Hash = Hash * 33 + (unsigned char)*P;
    EDGE **Link = &Edges[Hash & 65535];
    while (*Link && strcmp((*Link)->Name, Name) != 0)
        Link = &(*Link)->Next;
    return Link;
}

static int
Ends(const char *Name, const char *Suffix)
{
    size_t Length = strlen(Name), Size = strlen(Suffix);
    return Length >= Size && !strcmp(Name + Length - Size, Suffix);
}

static void
Visit(const char *Name)
{
    EDGE *Edge = *Find(Name);
    if (Ends(Name, ".c"))
    {
        Check(!strstr(Name, "/acpica/"), Name);
        if (strstr(Name, "/drivers/bus/acpi/") || strstr(Name, "/drivers/bus/pci/"))
            Check(Ends(Name, "/entry.c"), Name);
        Aml |= Ends(Name, "/ntos/bus/aml.c");
    }
    if (!Edge || Edge->Visited)
        return;
    Edge->Visited = 1;
    char *State = NULL;
    for (char *Input = strtok_r(Edge->Inputs, " \n", &State); Input; Input = strtok_r(NULL, " \n", &State))
        if (Input[0] != '|')
            Visit(Input);
}

static void
BuildInputs(void)
{
    Current = "build.ninja";
    FILE *File = fopen(Current, "r");
    char *Line = NULL;
    size_t Capacity = 0;
    if (!File)
        err(1, "%s", Current);
    while (getline(&Line, &Capacity, File) >= 0)
    {
        if (strncmp(Line, "build ", 6) != 0)
            continue;
        for (char *P = Line; *P; ++P)
        {
            if (*P == '$' && P[1] == ' ')
                P[1] = '\t';
            else if (*P == '\\')
                *P = '/';
        }
        char *End = strstr(Line, ": ");
        Check(End != NULL, "invalid build rule");
        *End = 0;
        char *Inputs = strchr(End + 2, ' '), *State = NULL;
        if (!Inputs)
            continue;
        for (char *Output = strtok_r(Line + 6, " ", &State); Output; Output = strtok_r(NULL, " ", &State))
        {
            if (*Output == '|' || *Output == '$')
                continue;
            EDGE **Link = Find(Output);
            Check(!*Link, "duplicate build output");
            EDGE *Edge = calloc(1, sizeof(*Edge));
            if (!Edge)
                err(1, "build graph");
            Edge->Name = strdup(Output);
            Edge->Inputs = strdup(Inputs);
            if (!Edge->Name || !Edge->Inputs)
                err(1, "build graph");
            *Link = Edge;
        }
    }
    Check(feof(File), "read error");
    fclose(File);
    free(Line);
    Check(*Find("ntoskrnl") && *Find("acpi") && *Find("pci"), "missing target");
    Visit("ntoskrnl");
    Visit("acpi");
    Visit("pci");
    Check(Aml, "missing NTOS AML implementation");
    for (size_t I = 0; I < sizeof(Edges) / sizeof(*Edges); ++I)
    {
        while (Edges[I])
        {
            EDGE *Edge = Edges[I];
            Edges[I] = Edge->Next;
            free(Edge->Name);
            free(Edge->Inputs);
            free(Edge);
        }
    }
}

int
main(int argc, char **argv)
{
    if (argc != 2 || chdir(argv[1]))
        errx(1, "expected a build directory");
    const char *KernelPath = "ntos/ntoskrnl.exe";
    if (access(KernelPath, F_OK) && access("drivers/bus/pci/pci.sys", F_OK) && access("drivers/bus/acpi/acpi.sys", F_OK))
    {
        puts("skipped: this build directory has no kernel and bus driver images");
        return 77;
    }
    IMAGE Kernel = Parse(KernelPath);
    for (unsigned Acpi = 0; Acpi < 2; ++Acpi)
    {
        const char *Entry = Acpi ? "LntAcpiDriverEntry" : "LntPciDriverEntry";
        IMAGE Driver = Parse(Acpi ? "drivers/bus/acpi/acpi.sys" : "drivers/bus/pci/pci.sys");
        Imports(Driver, Entry);
        Exports(Driver, NULL, 2 * Acpi);
        free((void *)Driver.File.Data);
        Current = KernelPath;
        Exports(Kernel, Entry, 0);
        if (Acpi)
        {
            Exports(Kernel, "LntAcpiDeRegisterOpRegionHandler", 0);
            Exports(Kernel, "LntAcpiRegisterOpRegionHandler", 0);
        }
        printf("%s.sys forwards to %s, %u forwarded exports\n", Acpi ? "acpi" : "pci", Entry, Acpi * 2);
    }
    free((void *)Kernel.File.Data);
    CheckSymbols("acpi");
    CheckSymbols("bus");
    CheckSymbols("eval");
    CheckSymbols("pci");
    BuildInputs();
    puts("NTOS AML linked, no legacy PCI, ACPI or ACPICA C input");
    return 0;
}
