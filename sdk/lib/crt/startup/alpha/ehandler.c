/*
 * PROJECT:     LiberNT Runtime Library
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Validate the native Alpha static function directory at startup
 * COPYRIGHT:   Copyright 2026 LiberNT contributors
 */
#include "../ehandler.h"
#include <reactos/alpha/runtime.h>

PBYTE _GetPEImageBase(void);

int
__mingw_init_ehandler(void)
{
    PBYTE Image = _GetPEImageBase();
    PIMAGE_NT_HEADERS Headers;
    AlphaRuntimeView View;
    if (!Image) return 0;
    Headers = (PIMAGE_NT_HEADERS)(Image + ((PIMAGE_DOS_HEADER)Image)->e_lfanew);
    return AlphaRuntimeInitialize(Image, Headers->OptionalHeader.SizeOfImage,
                                  &View) == AlphaRuntimeSuccess;
}
