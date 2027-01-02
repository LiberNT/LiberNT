/*
 * PROJECT:     LiberNT Local Spooler
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Print-job output path validation
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"
#include "outputpath.h"

BOOL
LntIsOutputPathValid(PCWSTR pwszPath)
{
    DWORD dwAttributes;
    WCHAR wszParent[MAX_PATH];
    PWSTR pwszSlash;

    if (!pwszPath || wcslen(pwszPath) >= ARRAYSIZE(wszParent))
        return TRUE;

    wcscpy(wszParent, pwszPath);
    pwszSlash = wcsrchr(wszParent, L'\\');
    if (pwszSlash && pwszSlash != wszParent)
    {
        *pwszSlash = 0;
        dwAttributes = GetFileAttributesW(wszParent);
        if (dwAttributes == INVALID_FILE_ATTRIBUTES || !(dwAttributes & FILE_ATTRIBUTE_DIRECTORY))
            return FALSE;
    }

    dwAttributes = GetFileAttributesW(pwszPath);
    return dwAttributes == INVALID_FILE_ATTRIBUTES || !(dwAttributes & FILE_ATTRIBUTE_DIRECTORY);
}
