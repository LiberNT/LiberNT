/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Power scheme helpers for the System page test (powrprof.h conflicts with the audio headers)
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <windows.h>
#include <powrprof.h>

BOOL
SystemPageActiveScheme(GUID *Scheme)
{
    GUID *Active = NULL;

    if (PowerGetActiveScheme(NULL, &Active) != ERROR_SUCCESS || !Active)
        return FALSE;
    *Scheme = *Active;
    LocalFree(Active);
    return TRUE;
}

BOOL
SystemPageOtherScheme(const GUID *Active, GUID *Other, PWSTR Name, DWORD Count)
{
    for (ULONG i = 0; ; i++)
    {
        DWORD Size = sizeof(*Other), NameSize = Count * sizeof(WCHAR);

        if (PowerEnumerate(NULL, NULL, NULL, ACCESS_SCHEME, i, (UCHAR *)Other, &Size) != ERROR_SUCCESS)
            return FALSE;
        if (!IsEqualGUID(Other, Active) &&
            PowerReadFriendlyName(NULL, Other, NULL, NULL, (UCHAR *)Name, &NameSize) == ERROR_SUCCESS)
            return TRUE;
    }
}

VOID
SystemPageSetScheme(const GUID *Scheme)
{
    PowerSetActiveScheme(NULL, Scheme);
}
