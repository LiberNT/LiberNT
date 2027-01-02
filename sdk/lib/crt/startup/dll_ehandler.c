/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Invoke DLL startup where no dynamic function table is owned
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include "ehandler.h"

WINBOOL
__mingw_dll_ehandler(__mingw_dll_startup_callback Callback,
                    HANDLE Module, DWORD Reason, LPVOID Reserved)
{
    if (Reason == DLL_PROCESS_ATTACH && !__mingw_init_ehandler())
        return FALSE;
    return Callback(Module, Reason, Reserved);
}
