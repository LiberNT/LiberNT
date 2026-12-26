/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <apitest.h>
#include <windows.h>
#include <cpl.h>

START_TEST(TimeDateApplet)
{
    HMODULE module = LoadLibraryExW(L"timedate.cpl", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    ok(module != NULL, "Could not load timedate.cpl, error %lu\n", GetLastError());
    if (!module)
        return;

    APPLET_PROC applet = (APPLET_PROC)GetProcAddress(module, "CPlApplet");
    ok(applet != NULL, "timedate.cpl has no CPlApplet export\n");
    if (applet)
    {
        LONG initialized = applet(NULL, CPL_INIT, 0, 0);
        ok(initialized != 0, "CPL_INIT returned %ld\n", initialized);
        if (initialized)
        {
            ok_long(applet(NULL, CPL_GETCOUNT, 0, 0), 1);
            applet(NULL, CPL_EXIT, 0, 0);
        }
    }
    ok(FreeLibrary(module), "Could not unload timedate.cpl, error %lu\n", GetLastError());
}
