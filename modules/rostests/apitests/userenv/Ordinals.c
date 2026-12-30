/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ordinals of the old program group functions are not exported, and those of nameless functions carry no other function
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winuser.h>

static
VOID
CheckNameless(HMODULE Module)
{
    static const USHORT Nameless[] = { 104, 122, 135, 137, 139, 175, 202, 203, 206, 207, 208, 209, 210, 211, 212, 213, 214, 217, 218, 219 };
    PIMAGE_NT_HEADERS Headers = (PIMAGE_NT_HEADERS)((PUCHAR)Module + ((PIMAGE_DOS_HEADER)Module)->e_lfanew);
    PIMAGE_EXPORT_DIRECTORY Exports;
    PULONG Names;
    PUSHORT Ordinals;
    ULONG Index, Number;

    Exports = (PIMAGE_EXPORT_DIRECTORY)((PUCHAR)Module +
                                        Headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress);
    Names = (PULONG)((PUCHAR)Module + Exports->AddressOfNames);
    Ordinals = (PUSHORT)((PUCHAR)Module + Exports->AddressOfNameOrdinals);
    for (Number = 0; Number < ARRAYSIZE(Nameless); Number++)
    {
        PCSTR Name = NULL;

        for (Index = 0; Index < Exports->NumberOfNames; Index++)
        {
            if (Exports->Base + Ordinals[Index] == Nameless[Number])
                Name = (PCSTR)Module + Names[Index];
        }
        ok(Name == NULL, "Ordinal %u is %s\n", Nameless[Number], Name);
    }
}

START_TEST(Ordinals)
{
    HMODULE Module = LoadLibraryW(L"userenv.dll");
    ULONG Ordinal;

    ok(Module != NULL, "userenv.dll was not loaded, error %lu\n", GetLastError());
    if (!Module)
        return;
    for (Ordinal = 101; Ordinal <= 103; Ordinal++)
    {
        FARPROC Function = GetProcAddress(Module, MAKEINTRESOURCEA(Ordinal));
        ok(Function == NULL, "Ordinal %lu is exported at %p\n", Ordinal, Function);
    }
    CheckNameless(Module);
    FreeLibrary(Module);
}
