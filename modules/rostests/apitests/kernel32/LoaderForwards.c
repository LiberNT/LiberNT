/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     kernel32 passes FreeLibrary and LoadLibraryExW on to kernelbase, never the other way round
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "precomp.h"

typedef BOOL (WINAPI *PFREE_LIBRARY)(HMODULE);
typedef HMODULE (WINAPI *PLOAD_LIBRARY_EX_W)(LPCWSTR, HANDLE, DWORD);

static LONG s_FreeCalls;
static LONG s_LoadCalls;

static BOOL WINAPI CountedFreeLibrary(HMODULE Module)
{
    InterlockedIncrement(&s_FreeCalls);
    return Module == NULL;
}

static HMODULE WINAPI CountedLoadLibraryExW(LPCWSTR Name, HANDLE File, DWORD Flags)
{
    InterlockedIncrement(&s_LoadCalls);
    return (HMODULE)(ULONG_PTR)Flags;
}

static ULONG ReplaceImports(HMODULE Module, PCSTR Function, ULONG_PTR Replacement, ULONG_PTR *Previous)
{
    PUCHAR Base = (PUCHAR)Module;
    PIMAGE_NT_HEADERS Headers = (PIMAGE_NT_HEADERS)(Base + ((PIMAGE_DOS_HEADER)Base)->e_lfanew);
    PIMAGE_DATA_DIRECTORY Directory = &Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    PIMAGE_IMPORT_DESCRIPTOR Import;
    PIMAGE_THUNK_DATA Name, Address;
    ULONG Found = 0;
    DWORD Protection;

    if (Directory->VirtualAddress == 0)
        return 0;
    for (Import = (PIMAGE_IMPORT_DESCRIPTOR)(Base + Directory->VirtualAddress); Import->Name != 0; Import++)
    {
        if (Import->OriginalFirstThunk == 0)
            continue;
        Name = (PIMAGE_THUNK_DATA)(Base + Import->OriginalFirstThunk);
        Address = (PIMAGE_THUNK_DATA)(Base + Import->FirstThunk);
        for (; Name->u1.AddressOfData != 0; Name++, Address++)
        {
            if (IMAGE_SNAP_BY_ORDINAL(Name->u1.Ordinal) ||
                strcmp((const char *)((PIMAGE_IMPORT_BY_NAME)(Base + Name->u1.AddressOfData))->Name, Function) != 0)
            {
                continue;
            }
            Found++;
            if (Replacement == 0)
                continue;
            if (!VirtualProtect(&Address->u1.Function, sizeof(Address->u1.Function), PAGE_READWRITE, &Protection))
            {
                ok(FALSE, "VirtualProtect failed, error %lu\n", GetLastError());
                continue;
            }
            *Previous = Address->u1.Function;
            Address->u1.Function = Replacement;
            VirtualProtect(&Address->u1.Function, sizeof(Address->u1.Function), Protection, &Protection);
        }
    }
    return Found;
}

START_TEST(LoaderForwards)
{
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");
    HMODULE KernelBase = GetModuleHandleW(L"kernelbase.dll");
    PFREE_LIBRARY Kernel32FreeLibrary = (PFREE_LIBRARY)GetProcAddress(Kernel32, "FreeLibrary");
    PLOAD_LIBRARY_EX_W Kernel32LoadLibraryExW = (PLOAD_LIBRARY_EX_W)GetProcAddress(Kernel32, "LoadLibraryExW");
    ULONG_PTR Previous = 0, Ignored = 0;
    HMODULE Module;
    ULONG Found;
    BOOL Result;

    ok(ReplaceImports(KernelBase, "FreeLibrary", 0, NULL) == 0, "kernelbase imports FreeLibrary\n");
    ok(ReplaceImports(KernelBase, "LoadLibraryExW", 0, NULL) == 0, "kernelbase imports LoadLibraryExW\n");

    Found = ReplaceImports(Kernel32, "FreeLibrary", (ULONG_PTR)CountedFreeLibrary, &Previous);
    ok(Found != 0, "kernel32 does not import FreeLibrary\n");
    if (Found)
    {
        Result = Kernel32FreeLibrary(NULL);
        ReplaceImports(Kernel32, "FreeLibrary", Previous, &Ignored);
        ok(Result == TRUE, "FreeLibrary returned %d\n", Result);
        ok(s_FreeCalls == 1, "kernel32 called the imported FreeLibrary %ld times\n", s_FreeCalls);
    }

    Found = ReplaceImports(Kernel32, "LoadLibraryExW", (ULONG_PTR)CountedLoadLibraryExW, &Previous);
    ok(Found != 0, "kernel32 does not import LoadLibraryExW\n");
    if (Found)
    {
        Module = Kernel32LoadLibraryExW(L"version.dll", NULL, 0x1230);
        ReplaceImports(Kernel32, "LoadLibraryExW", Previous, &Ignored);
        ok(Module == (HMODULE)(ULONG_PTR)0x1230, "LoadLibraryExW returned %p\n", Module);
        ok(s_LoadCalls == 1, "kernel32 called the imported LoadLibraryExW %ld times\n", s_LoadCalls);
    }

    SetLastError(0xdeadbeef);
    Result = Kernel32FreeLibrary(NULL);
    ok(Result == FALSE, "FreeLibrary(NULL) returned %d\n", Result);
    ok(GetLastError() == ERROR_MOD_NOT_FOUND, "FreeLibrary(NULL) last error %lu\n", GetLastError());
}
