/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Build libraries that hold only metadata
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "image.h"

#define SECTION_ADDRESS 0x2000
#define PAGE_BYTES 0x1000
#define VERSION_SIZE 12

static BYTE *
Append(BYTE *Target, const void *Source, ULONG Size)
{
    memcpy(Target, Source, Size);
    return Target + Size;
}

static BYTE *
AppendNumber(BYTE *Target, ULONG Number)
{
    return Append(Target, &Number, sizeof(Number));
}

static BYTE *
AppendStream(BYTE *Target, const char *Name, ULONG Offset, ULONG Size)
{
    Target = AppendNumber(Target, Offset);
    Target = AppendNumber(Target, Size);
    memcpy(Target, Name, strlen(Name));
    return Target + ((strlen(Name) + 4) & ~3);
}

BYTE *
CopyBytes(const BYTE *Image, ULONG Size)
{
    ULONG Pages = (Size + PAGE_BYTES - 1) & ~(PAGE_BYTES - 1);
    BYTE *Block = VirtualAlloc(NULL, Pages + PAGE_BYTES, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    DWORD Old;

    if (!Block)
        return NULL;
    VirtualProtect(Block + Pages, PAGE_BYTES, PAGE_NOACCESS, &Old);
    memcpy(Block + Pages - Size, Image, Size);
    return Block + Pages - Size;
}

void
FreeImage(BYTE *Image)
{
    MEMORY_BASIC_INFORMATION Information;

    if (Image && VirtualQuery(Image, &Information, sizeof(Information)))
        VirtualFree(Information.AllocationBase, 0, MEM_RELEASE);
}

BYTE *
BuildImage(const METADATA_PARTS *Parts, ULONG *ImageSize)
{
    static const char Version[VERSION_SIZE] = "v4.0.30319";
    ULONG Count = 0, Streams = Parts->NoTables ? 3 : 4, Offset, TablesSize, Size, Raw, Total, Index;
    ULONGLONG Valid = 0, Sorted = 0;
    IMAGE_NT_HEADERS32 *Headers;
    IMAGE_SECTION_HEADER *Section;
    IMAGE_COR20_HEADER *Runtime;
    IMAGE_DOS_HEADER *Dos;
    BYTE *Image, *Metadata, *Copy, *Next;

    for (Index = 0; Index < ARRAYSIZE(Parts->Rows); Index++)
    {
        if (Parts->Rows[Index])
        {
            Valid |= 1ULL << Index;
            Count++;
        }
    }
    TablesSize = Parts->NoTables ? 0 : (24 + 4 * Count + Parts->TablesSize + 3) & ~3;
    Offset = 16 + sizeof(Version) + 4 + 20 + 16 + 16 + (Parts->NoTables ? 0 : 12);
    Size = Offset + TablesSize + Parts->StringsSize + Parts->GuidsSize + Parts->BlobsSize;
    Raw = (sizeof(*Runtime) + Size + HEADERS_SIZE - 1) & ~(HEADERS_SIZE - 1);
    Total = HEADERS_SIZE + Raw;

    Image = calloc(1, Total);
    if (!Image)
        return NULL;
    Dos = (IMAGE_DOS_HEADER *)Image;
    Dos->e_magic = IMAGE_DOS_SIGNATURE;
    Dos->e_lfanew = sizeof(*Dos);
    Headers = (IMAGE_NT_HEADERS32 *)(Dos + 1);
    Headers->Signature = IMAGE_NT_SIGNATURE;
    Headers->FileHeader.Machine = IMAGE_FILE_MACHINE_I386;
    Headers->FileHeader.NumberOfSections = 1;
    Headers->FileHeader.SizeOfOptionalHeader = sizeof(Headers->OptionalHeader);
    Headers->FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_DLL;
    Headers->OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR32_MAGIC;
    Headers->OptionalHeader.ImageBase = 0x400000;
    Headers->OptionalHeader.SectionAlignment = SECTION_ADDRESS;
    Headers->OptionalHeader.FileAlignment = HEADERS_SIZE;
    Headers->OptionalHeader.MajorSubsystemVersion = 4;
    Headers->OptionalHeader.SizeOfImage = (SECTION_ADDRESS + Raw + SECTION_ADDRESS - 1) & ~(SECTION_ADDRESS - 1);
    Headers->OptionalHeader.SizeOfHeaders = HEADERS_SIZE;
    Headers->OptionalHeader.Subsystem = IMAGE_SUBSYSTEM_WINDOWS_CUI;
    Headers->OptionalHeader.NumberOfRvaAndSizes = IMAGE_NUMBEROF_DIRECTORY_ENTRIES;
    Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR].VirtualAddress = SECTION_ADDRESS;
    Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_COM_DESCRIPTOR].Size = sizeof(*Runtime);
    Section = (IMAGE_SECTION_HEADER *)(Headers + 1);
    memcpy(Section->Name, ".text", 5);
    Section->Misc.VirtualSize = Raw;
    Section->VirtualAddress = SECTION_ADDRESS;
    Section->SizeOfRawData = Raw;
    Section->PointerToRawData = HEADERS_SIZE;
    Section->Characteristics = IMAGE_SCN_CNT_CODE | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_EXECUTE;
    Runtime = (IMAGE_COR20_HEADER *)(Image + HEADERS_SIZE);
    Runtime->cb = sizeof(*Runtime);
    Runtime->MajorRuntimeVersion = 2;
    Runtime->MinorRuntimeVersion = 5;
    Runtime->MetaData.VirtualAddress = SECTION_ADDRESS + Raw - Size;
    Runtime->MetaData.Size = Size;
    Runtime->Flags = 1;

    Metadata = Image + Total - Size;
    Next = Append(Metadata, "BSJB\1\0\1\0\0\0\0", 12);
    Next = AppendNumber(Next, sizeof(Version));
    Next = Append(Next, Version, sizeof(Version));
    Next = AppendNumber(Next, Streams << 16);
    if (!Parts->NoTables)
        Next = AppendStream(Next, "#~", Offset, TablesSize);
    Offset += TablesSize;
    Next = AppendStream(Next, "#Strings", Offset, Parts->StringsSize);
    Offset += Parts->StringsSize;
    Next = AppendStream(Next, "#GUID", Offset, Parts->GuidsSize);
    Offset += Parts->GuidsSize;
    Next = AppendStream(Next, "#Blob", Offset, Parts->BlobsSize);
    if (!Parts->NoTables)
    {
        BYTE *Tables = Next;

        Next = AppendNumber(Next, 0);
        Next = Append(Next, "\2\0\0\1", 4);
        Next = Append(Next, &Valid, sizeof(Valid));
        Next = Append(Next, &Sorted, sizeof(Sorted));
        for (Index = 0; Index < ARRAYSIZE(Parts->Rows); Index++)
        {
            if (Parts->Rows[Index])
                Next = AppendNumber(Next, Parts->Rows[Index]);
        }
        Append(Next, Parts->Tables, Parts->TablesSize);
        Next = Tables + TablesSize;
    }
    Next = Append(Next, Parts->Strings, Parts->StringsSize);
    Next = Append(Next, Parts->Guids, Parts->GuidsSize);
    Next = Append(Next, Parts->Blobs, Parts->BlobsSize);

    ok(Next == Image + Total, "The image has %Iu bytes instead of %lu\n", Next - Image, Total);
    Copy = CopyBytes(Image, Total);
    free(Image);
    *ImageSize = Total;
    return Copy;
}

BYTE *
GetMetadata(BYTE *Image, ULONG *Size)
{
    const IMAGE_COR20_HEADER *Runtime = (const IMAGE_COR20_HEADER *)(Image + HEADERS_SIZE);

    *Size = Runtime->MetaData.Size;
    return Image + HEADERS_SIZE + Runtime->MetaData.VirtualAddress - SECTION_ADDRESS;
}

ULONG *
FindStream(BYTE *Metadata, const char *Name)
{
    BYTE *Next = Metadata + 16 + VERSION_SIZE + 4;
    ULONG Count = *(USHORT *)(Next - 2);

    while (Count--)
    {
        if (!strcmp((char *)Next + 8, Name))
            return (ULONG *)Next;
        Next += 8 + ((strlen((char *)Next + 8) + 4) & ~3);
    }
    return NULL;
}

HRESULT
OpenImageWithFlags(const BYTE *Image, ULONG Size, DWORD Flags, REFIID Interface, void **Object)
{
    IMetaDataDispenserEx *Dispenser = NULL;
    HRESULT Result;

    *Object = NULL;
    Result = MetaDataGetDispenser(&CLSID_CorMetaDataDispenser, &IID_IMetaDataDispenserEx, (void **)&Dispenser);
    if (FAILED(Result))
        return Result;
    Result = IMetaDataDispenserEx_OpenScopeOnMemory(Dispenser, Image, Size, Flags, Interface, (IUnknown **)Object);
    IMetaDataDispenserEx_Release(Dispenser);
    return Result;
}

HRESULT
OpenImage(const BYTE *Image, ULONG Size, REFIID Interface, void **Object)
{
    return OpenImageWithFlags(Image, Size, OPEN_READ, Interface, Object);
}
