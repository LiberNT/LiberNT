/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The D3DX libraries import only what every d3dcompiler_47.dll exports
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <stdio.h>

static const char *const Published[] =
{
    "D3DAssemble", "D3DCompile", "D3DCompile2", "D3DCompileFromFile", "D3DCompressShaders", "D3DCreateBlob",
    "D3DCreateFunctionLinkingGraph", "D3DCreateLinker", "D3DDecompressShaders", "D3DDisassemble",
    "D3DDisassemble10Effect", "D3DDisassemble11Trace", "D3DDisassembleRegion", "D3DGetBlobPart", "D3DGetDebugInfo",
    "D3DGetInputAndOutputSignatureBlob", "D3DGetInputSignatureBlob", "D3DGetOutputSignatureBlob",
    "D3DGetTraceInstructionOffsets", "D3DLoadModule", "D3DPreprocess", "D3DReadFileToBlob", "D3DReflect",
    "D3DReflectLibrary", "D3DSetBlobPart", "D3DStripShader", "D3DWriteBlobToFile",
};

static BOOL IsPublished(const char *Name)
{
    UINT i;

    for (i = 0; i < _countof(Published); ++i)
    {
        if (!strcmp(Name, Published[i]))
            return TRUE;
    }
    return FALSE;
}

static void CheckImports(const char *Library, const BYTE *Base)
{
    const IMAGE_NT_HEADERS *Headers = (const IMAGE_NT_HEADERS *)(Base + ((const IMAGE_DOS_HEADER *)Base)->e_lfanew);
    const IMAGE_DATA_DIRECTORY *Directory = &Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    const IMAGE_IMPORT_DESCRIPTOR *Import = (const IMAGE_IMPORT_DESCRIPTOR *)(Base + Directory->VirtualAddress);

    if (!Directory->VirtualAddress)
        return;
    for (; Import->Name; ++Import)
    {
        const IMAGE_THUNK_DATA *Thunk = (const IMAGE_THUNK_DATA *)(Base + Import->OriginalFirstThunk);

        if (_stricmp((const char *)Base + Import->Name, "d3dcompiler_47.dll"))
            continue;
        for (; Thunk->u1.AddressOfData; ++Thunk)
        {
            const BOOL Ordinal = IMAGE_SNAP_BY_ORDINAL(Thunk->u1.Ordinal);
            const char *Name = Ordinal ? "an ordinal" : (const char *)((const IMAGE_IMPORT_BY_NAME *)(Base + Thunk->u1.AddressOfData))->Name;

            ok(!Ordinal && IsPublished(Name), "%s imports %s\n", Library, Name);
        }
    }
}

START_TEST(d3dx_imports)
{
    static const char *const Families[] = { "d3dx9_%u.dll", "d3dx10_%u.dll", "d3dx11_%u.dll" };
    char Library[32];
    UINT Family, Version;
    HMODULE Module;

    for (Family = 0; Family < _countof(Families); ++Family)
    {
        for (Version = 24; Version <= 43; ++Version)
        {
            sprintf(Library, Families[Family], Version);
            Module = LoadLibraryExA(Library, NULL, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
            if (!Module)
                continue;
            CheckImports(Library, (const BYTE *)((ULONG_PTR)Module & ~(ULONG_PTR)3));
            FreeLibrary(Module);
        }
    }
}
