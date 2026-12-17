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

#define MAX_SLOTS 4

typedef struct _IMPORT_SLOTS
{
    ULONG Count;
    PULONG_PTR Slot[MAX_SLOTS];
    ULONG_PTR Previous[MAX_SLOTS];
} IMPORT_SLOTS, *PIMPORT_SLOTS;

/* Every import address slot of Function in Module, which may import it from more than one descriptor */
static ULONG FindImports(HMODULE Module, PCSTR Function, PIMPORT_SLOTS Slots)
{
    PUCHAR Base = (PUCHAR)Module;
    PIMAGE_NT_HEADERS Headers = (PIMAGE_NT_HEADERS)(Base + ((PIMAGE_DOS_HEADER)Base)->e_lfanew);
    PIMAGE_DATA_DIRECTORY Directory = &Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    PIMAGE_IMPORT_DESCRIPTOR Import;
    PIMAGE_THUNK_DATA Name, Address;
    ULONG Count = 0;

    ZeroMemory(Slots, sizeof(*Slots));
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
            if (Count < MAX_SLOTS)
            {
                Slots->Slot[Count] = (PULONG_PTR)&Address->u1.Function;
                Slots->Previous[Count] = Address->u1.Function;
            }
            Count++;
        }
    }
    Slots->Count = Count < MAX_SLOTS ? Count : MAX_SLOTS;
    return Count;
}

static BOOL SetImport(PULONG_PTR Slot, ULONG_PTR Value)
{
    DWORD Protection;

    if (!VirtualProtect(Slot, sizeof(*Slot), PAGE_READWRITE, &Protection))
        return FALSE;
    *Slot = Value;
    ok(VirtualProtect(Slot, sizeof(*Slot), Protection, &Protection), "the protection of the import is not restored, error %lu\n",
       GetLastError());
    return TRUE;
}

/* Each slot gets back the value it had */
static BOOL RestoreImports(PIMPORT_SLOTS Slots, ULONG Replaced)
{
    BOOL Restored = TRUE;
    ULONG Index;

    for (Index = 0; Index < Replaced; Index++)
        Restored &= SetImport(Slots->Slot[Index], Slots->Previous[Index]);
    return Restored;
}

/* Replace every import of Function in kernel32, or none */
static BOOL ReplaceImports(HMODULE Module, PCSTR Function, ULONG_PTR Replacement, PIMPORT_SLOTS Slots)
{
    ULONG Count, Index;

    Count = FindImports(Module, Function, Slots);
    ok(Count != 0 && Count <= MAX_SLOTS, "kernel32 imports %s %lu times\n", Function, Count);
    if (Count == 0 || Count > MAX_SLOTS)
        return FALSE;
    for (Index = 0; Index < Slots->Count; Index++)
    {
        if (!SetImport(Slots->Slot[Index], Replacement))
        {
            ok(FALSE, "the import of %s cannot be replaced, error %lu\n", Function, GetLastError());
            ok(RestoreImports(Slots, Index), "the import of %s is not restored, error %lu\n", Function, GetLastError());
            return FALSE;
        }
    }
    return TRUE;
}

START_TEST(LoaderForwards)
{
    HMODULE Kernel32 = GetModuleHandleW(L"kernel32.dll");
    HMODULE KernelBase = GetModuleHandleW(L"kernelbase.dll");
    PFREE_LIBRARY Kernel32FreeLibrary = (PFREE_LIBRARY)GetProcAddress(Kernel32, "FreeLibrary");
    PLOAD_LIBRARY_EX_W Kernel32LoadLibraryExW = (PLOAD_LIBRARY_EX_W)GetProcAddress(Kernel32, "LoadLibraryExW");
    IMPORT_SLOTS Slots;
    HMODULE Module;
    ULONG Count;
    BOOL Result;

    Count = FindImports(KernelBase, "FreeLibrary", &Slots);
    ok(Count == 0, "kernelbase imports FreeLibrary %lu times\n", Count);
    Count = FindImports(KernelBase, "LoadLibraryExW", &Slots);
    ok(Count == 0, "kernelbase imports LoadLibraryExW %lu times\n", Count);

    if (ReplaceImports(Kernel32, "FreeLibrary", (ULONG_PTR)CountedFreeLibrary, &Slots))
    {
        Result = Kernel32FreeLibrary(NULL);
        ok(RestoreImports(&Slots, Slots.Count), "the import of FreeLibrary is not restored, error %lu\n", GetLastError());
        ok(Result == TRUE, "FreeLibrary returned %d\n", Result);
        ok(s_FreeCalls == 1, "kernel32 called the imported FreeLibrary %ld times\n", s_FreeCalls);
    }

    if (ReplaceImports(Kernel32, "LoadLibraryExW", (ULONG_PTR)CountedLoadLibraryExW, &Slots))
    {
        Module = Kernel32LoadLibraryExW(L"version.dll", NULL, 0x1230);
        ok(RestoreImports(&Slots, Slots.Count), "the import of LoadLibraryExW is not restored, error %lu\n", GetLastError());
        ok(Module == (HMODULE)(ULONG_PTR)0x1230, "LoadLibraryExW returned %p\n", Module);
        ok(s_LoadCalls == 1, "kernel32 called the imported LoadLibraryExW %ld times\n", s_LoadCalls);
    }

    SetLastError(0xdeadbeef);
    Result = Kernel32FreeLibrary(NULL);
    ok(Result == FALSE, "FreeLibrary(NULL) returned %d\n", Result);
    ok(GetLastError() == ERROR_MOD_NOT_FOUND, "FreeLibrary(NULL) last error %lu\n", GetLastError());
}
