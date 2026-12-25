/*
 * PROJECT:     LiberNT WMI
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Classes that have one object without keys
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stdarg.h>
#include <windef.h>
#include <winbase.h>
#include <wbemcli.h>
#include <wchar.h>
#include "wbemprox_private.h"

static const WCHAR *const Singletons[] =
{
    L"Win32_LocalTime",
    L"Win32_OperatingSystem"
};

BOOL
WmiIsSingleton(const WCHAR *Class)
{
    ULONG i;

    for (i = 0; i < ARRAYSIZE(Singletons); i++)
    {
        if (!_wcsicmp(Singletons[i], Class))
            return TRUE;
    }
    return FALSE;
}

BSTR
WmiKeylessPath(const WCHAR *Class)
{
    static const WCHAR Suffix[] = L"=@";
    SIZE_T Length = wcslen(Class);
    BSTR Path;

    if (!WmiIsSingleton(Class))
        return NULL;
    Path = SysAllocStringLen(NULL, Length + ARRAYSIZE(Suffix) - 1);
    if (Path)
    {
        memcpy(Path, Class, Length * sizeof(WCHAR));
        memcpy(Path + Length, Suffix, sizeof(Suffix));
    }
    return Path;
}
