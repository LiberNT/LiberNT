/*
 * PROJECT:     LiberNT Mono host
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Find the Windows Runtime contract assemblies when Mono and the application have none
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdarg.h>
#include <string.h>

#define COBJMACROS

#include "windef.h"
#include "winbase.h"
#include "winnls.h"
#include "ole2.h"
#include "shlwapi.h"
#include "strsafe.h"
#include "mscoree.h"
#include "metahost.h"
#include "corhdr.h"
#include "cordebug.h"
#include "wine/list.h"
#include "monohost.h"

static const struct
{
    const char *name;
    const WCHAR *token;
} contracts[] =
{
    { "System.Runtime.WindowsRuntime", L"b77a5c561934e089" },
    { "Windows.Foundation.FoundationContract", L"" },
    { "Windows.Foundation.UniversalApiContract", L"" },
};

static BOOL file_exists(const WCHAR *directory, const WCHAR *subdirectory, const char *name)
{
    WCHAR path[MAX_PATH];

    if (FAILED(StringCchPrintfW(path, ARRAY_SIZE(path), L"%s\\%s%S.dll", directory, subdirectory, name)))
        return FALSE;
    return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

static BOOL application_has_copy(const char *name, WCHAR *const *private_path, char *const *assemblies_path)
{
    WCHAR directory[MAX_PATH], *slash;
    DWORD length;
    int i;

    length = GetModuleFileNameW(NULL, directory, ARRAY_SIZE(directory));
    if (length && length < ARRAY_SIZE(directory) && (slash = wcsrchr(directory, '\\')))
    {
        *slash = 0;
        if (file_exists(directory, L"", name))
            return TRUE;
    }

    for (i = 0; private_path && private_path[i]; i++)
    {
        if (file_exists(private_path[i], L"", name))
            return TRUE;
    }

    for (i = 0; assemblies_path && assemblies_path[i]; i++)
    {
        if (MultiByteToWideChar(CP_UTF8, 0, assemblies_path[i], -1, directory, ARRAY_SIZE(directory)) &&
            file_exists(directory, L"", name))
            return TRUE;
    }

    return FALSE;
}

static BOOL mono_has_copy(const char *name)
{
    WCHAR directory[MAX_PATH];

    if (!get_mono_path(directory, FALSE))
        return FALSE;
    return file_exists(directory, L"lib\\mono\\4.5\\Facades\\", name) ||
           file_exists(directory, L"lib\\mono\\4.5\\", name);
}

BOOL libernt_find_contract(const char *name, const char *culture, const WCHAR *token,
                           WCHAR *const *private_path, char *const *assemblies_path,
                           WCHAR *path, DWORD count)
{
    WCHAR windows[MAX_PATH];
    UINT length;
    int i;

    assert(name != NULL);
    assert(path != NULL && count != 0);

    if (culture && culture[0])
        return FALSE;

    for (i = 0; i < ARRAY_SIZE(contracts); i++)
    {
        if (strcmp(name, contracts[i].name))
            continue;
        if (token && token[0] && _wcsicmp(token, contracts[i].token))
            return FALSE;
        if (application_has_copy(name, private_path, assemblies_path) || mono_has_copy(name))
            return FALSE;

        length = GetSystemWindowsDirectoryW(windows, ARRAY_SIZE(windows));
        if (!length || length >= ARRAY_SIZE(windows))
            return FALSE;
        if (FAILED(StringCchPrintfW(path, count, L"%s\\Microsoft.NET\\LiberNT\\%S.dll", windows, name)))
            return FALSE;
        return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
    }

    return FALSE;
}
