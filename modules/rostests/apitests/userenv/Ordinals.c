/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The ordinals of the old program group functions are not exported
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <winuser.h>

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
    FreeLibrary(Module);
}
