/*
 * PROJECT:     LiberNT Security Shell Extension
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The entries of a file as the security page wants them
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include <windef.h>
#include <winbase.h>
#include "filerights.h"

#define GENERIC_RIGHTS (GENERIC_READ | GENERIC_WRITE | GENERIC_EXECUTE | GENERIC_ALL)

VOID
FileRightsToPage(
    _Inout_ PACL Acl)
{
    PACCESS_ALLOWED_ACE Ace;
    DWORD i = 0;

    while (GetAce(Acl, i, (PVOID *)&Ace))
    {
        if (Ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE || Ace->Header.AceType == ACCESS_DENIED_ACE_TYPE)
        {
            if (Ace->Mask == SYNCHRONIZE)
            {
                DeleteAce(Acl, i);
                continue;
            }
            if (!(Ace->Mask & GENERIC_RIGHTS))
                Ace->Mask |= SYNCHRONIZE;
        }
        i++;
    }
}

VOID
FileRightsFromPage(
    _Inout_ PACL Acl)
{
    PACCESS_DENIED_ACE Ace;
    DWORD i;

    for (i = 0; GetAce(Acl, i, (PVOID *)&Ace); i++)
        if (Ace->Header.AceType == ACCESS_DENIED_ACE_TYPE && Ace->Mask != FILE_ALL_ACCESS)
            Ace->Mask &= ~SYNCHRONIZE;
}
