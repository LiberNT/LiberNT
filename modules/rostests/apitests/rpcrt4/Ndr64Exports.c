/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     The NDR64 server and DCOM async entry points rpcrt4 exports on 64-bit Windows
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <apitest.h>
#include <windows.h>

START_TEST(Ndr64Exports)
{
    static const char *Names[] =
    {
        "Ndr64AsyncServerCall64",
        "Ndr64AsyncServerCallAll",
        "Ndr64DcomAsyncClientCall",
        "Ndr64DcomAsyncStubCall",
        "NdrServerCallNdr64",
    };
    HMODULE Module;
    ULONG Index;

    if (sizeof(PVOID) != 8)
    {
        skip("The NDR64 entry points are exported by 64-bit rpcrt4 only\n");
        return;
    }

    Module = LoadLibraryW(L"rpcrt4.dll");
    ok(Module != NULL, "LoadLibrary(rpcrt4) failed: %lu\n", GetLastError());
    if (Module == NULL)
        return;

    for (Index = 0; Index < ARRAYSIZE(Names); Index++)
    {
        ok(GetProcAddress(Module, Names[Index]) != NULL, "rpcrt4 does not export %s\n", Names[Index]);
    }

    FreeLibrary(Module);
}
