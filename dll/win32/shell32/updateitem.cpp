/*
 * PROJECT:     LiberNT Shell32
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Build item update PIDLs with expanded parent paths
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

LPITEMIDLIST
CreateUpdateItemPidl(LPCWSTR path)
{
    LPCWSTR tilde = wcschr(path, L'~');
    if (tilde)
    {
        LPCWSTR slash = wcsrchr(path, L'\\');
        if (slash && tilde < slash && slash - path < MAX_PATH)
        {
            WCHAR parent[MAX_PATH], expanded[MAX_PATH];
            SIZE_T length = slash - path;
            CopyMemory(parent, path, length * sizeof(WCHAR));
            parent[length] = UNICODE_NULL;

            DWORD count = GetLongPathNameW(parent, expanded, _countof(expanded));
            if (count && count < _countof(expanded) &&
                SUCCEEDED(StringCchCopyW(expanded + count, _countof(expanded) - count, slash)))
            {
                return SHSimpleIDListFromPathW(expanded);
            }
        }
    }

    return SHSimpleIDListFromPathW(path);
}
